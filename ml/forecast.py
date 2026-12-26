"""
forecast.py - runs every hour on GitHub Actions (section 8)
1. reads the last ~3 days of sensor data from ThingSpeak Channel 1
2. predicts AQI for +1 h, +3 h and +6 h with the saved model
3. writes the forecast to ThingSpeak Channel 2 (the web page reads it)
4. sends a Telegram alert if the air is predicted to get bad

Local test without internet:  TEST_FEEDS_JSON=feeds.json DRY_RUN=1 python forecast.py
"""
import json
import os
import sys
import time

import joblib
import numpy as np
import pandas as pd
import requests

from features import HORIZONS, latest_window, to_hourly

DATA_CH = os.environ.get("TS_DATA_CHANNEL_ID", "")
FC_CH = os.environ.get("TS_FORECAST_CHANNEL_ID", "")
FC_KEY = os.environ.get("TS_FORECAST_WRITE_KEY", "")
TG_TOKEN = os.environ.get("TELEGRAM_BOT_TOKEN", "")
TG_CHAT = os.environ.get("TELEGRAM_CHAT_ID", "")
SITE_URL = os.environ.get("SITE_URL", "")
ALERT_MIN_AQI = float(os.environ.get("ALERT_MIN_AQI", "101"))   # Moderate and above
COOLDOWN_H = 6                                                   # at most one alert per 6 h
DRY_RUN = os.environ.get("DRY_RUN") == "1"
TEST_JSON = os.environ.get("TEST_FEEDS_JSON")
TS = "https://api.thingspeak.com"

CATS = [(50, "Good", "Air is clean - a good time for outdoor activity."),
        (100, "Satisfactory", "Fine for most people; sensitive people should watch for discomfort."),
        (200, "Moderate", "People with asthma or heart problems should reduce long outdoor activity."),
        (300, "Poor", "Avoid jogging or exercise outdoors; wear a mask on busy roads."),
        (400, "Very Poor", "Stay indoors as much as possible; wear an N95 mask if going out."),
        (500, "Severe", "Avoid going outside; keep windows closed.")]


def category(aqi):
    for limit, name, advice in CATS:
        if aqi <= limit:
            return name, advice
    return CATS[-1][1], CATS[-1][2]


# ---------------- 1. Read sensor data ----------------
if TEST_JSON:
    feeds = json.load(open(TEST_JSON))["feeds"]
else:
    r = requests.get(f"{TS}/channels/{DATA_CH}/feeds.json", params={"results": 1000}, timeout=30)
    r.raise_for_status()
    feeds = r.json()["feeds"]
if not feeds:
    print("No data in Channel 1 yet - nothing to forecast")
    sys.exit(0)                      # not an error: the device simply hasn't uploaded yet

df = pd.DataFrame(feeds)
df["time"] = pd.to_datetime(df["created_at"], utc=True).dt.tz_convert("Asia/Kolkata").dt.tz_localize(None)
df = df.set_index("time").rename(columns={"field1": "pm25", "field2": "pm10"})
df = df[["pm25", "pm10"]].apply(pd.to_numeric, errors="coerce")

last_seen = pd.to_datetime(feeds[-1]["created_at"], utc=True)
age_min = (pd.Timestamp.now(tz="UTC") - last_seen).total_seconds() / 60
if age_min > 30 and not TEST_JSON:
    print(f"Device has been silent for {age_min:.0f} min - no forecast written")
    sys.exit(0)                      # not an error for the workflow: no fresh data, no forecast

hourly = to_hourly(df)
aqi_now = float(hourly["aqi"].iloc[-1])

# ---------------- 2. Predict ----------------
meta = json.load(open("models/meta.json")) if os.path.exists("models/meta.json") else None
window = latest_window(hourly)
if meta is None:
    print("No trained model yet (run train_models.py) - using persistence (AQI stays as now)")
    meta = {}
    preds, model_id = np.full(len(HORIZONS), aqi_now), 0
elif window is None:
    print("Less than 24 continuous hours of data - using persistence (AQI stays as now)")
    preds, model_id = np.full(len(HORIZONS), aqi_now), 0
else:
    seq, flat = window
    if meta["model"] == "LSTM":
        import tensorflow as tf
        model = tf.keras.models.load_model("models/best_model.keras")
        scaler = joblib.load("models/scaler.joblib")
        n = seq.shape[2]
        seq_s = scaler.transform(seq.reshape(-1, n)).reshape(seq.shape)
        preds = model.predict(seq_s, verbose=0)[0] * 500.0
    else:
        preds = joblib.load("models/best_model.joblib").predict(flat)[0]
    model_id = meta["model_id"]
preds = np.clip(preds, 0, 500)
print(f"AQI now {aqi_now:.0f}; forecast " + ", ".join(f"+{h} h: {p:.0f}" for h, p in zip(HORIZONS, preds)))

# ---------------- 3. Decide on a Telegram alert ----------------
last_alert = 0.0
if FC_CH and not TEST_JSON:
    last = requests.get(f"{TS}/channels/{FC_CH}/feeds/last.json", timeout=30).json()
    if isinstance(last, dict) and last.get("field6"):
        last_alert = float(last["field6"])

worst = float(preds.max())
send_alert = worst >= ALERT_MIN_AQI and worst > aqi_now and time.time() - last_alert > COOLDOWN_H * 3600
if send_alert:
    name, advice = category(worst)
    when = HORIZONS[int(preds.argmax())]
    text = (f"Air quality alert - campus monitor\n"
            f"AQI now: {aqi_now:.0f} ({category(aqi_now)[0]})\n"
            f"Expected in about {when} h: {worst:.0f} ({name})\n"
            f"Advice: {advice}\n" + (f"Live page: {SITE_URL}" if SITE_URL else ""))
    if DRY_RUN or not TG_TOKEN:
        print("[alert not sent - dry run]\n" + text)
    else:
        requests.post(f"https://api.telegram.org/bot{TG_TOKEN}/sendMessage",
                      data={"chat_id": TG_CHAT, "text": text}, timeout=30).raise_for_status()
        print("Telegram alert sent")
    last_alert = time.time()

# ---------------- 4. Write the forecast to Channel 2 ----------------
payload = {"api_key": FC_KEY, "field1": round(preds[0]), "field2": round(preds[1]),
           "field3": round(preds[2]), "field4": round(aqi_now), "field5": model_id,
           "field6": int(last_alert), "field7": meta.get("mae_avg", "")}
if DRY_RUN:
    print("[dry run] would write:", {k: v for k, v in payload.items() if k != "api_key"})
else:
    r = requests.post(f"{TS}/update", data=payload, timeout=30)
    print("ThingSpeak entry:", r.text)
