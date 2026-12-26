"""
calibrate_pm.py - find the PM correction constants for config.h
corrected = A * raw + B * humidity + C      (fitted against a CPCB reference station)

Inputs (put all three CSV files next to this script):
  air_feeds.csv       ThingSpeak export of Channel 1 (air data)       - humidity is field6
  health_feeds.csv    ThingSpeak export of Channel 3 (device health)  - raw PM2.5 / PM10 are field7 / field8
  station_hourly.csv  hourly data of the CPCB station: datetime, pm25, pm10  (IST)
                      optional extra column co_mg (station CO in mg/m3) -> also prints CO_OFFSET_PPM
                      (run with CO_OFFSET_PPM 0.0 in config.h, so field3 is the uncorrected CO)

Export from ThingSpeak: open the channel -> Data Import / Export -> Export recent data.
Run:  python calibrate_pm.py
"""
import numpy as np
import pandas as pd


def load_export(path, cols):
    d = pd.read_csv(path)
    d["time"] = pd.to_datetime(d["created_at"], utc=True).dt.tz_convert("Asia/Kolkata").dt.tz_localize(None)
    return d.set_index("time")[list(cols)].rename(columns=cols).apply(pd.to_numeric, errors="coerce")


air = load_export("air_feeds.csv", {"field3": "co", "field6": "rh"})
health = load_export("health_feeds.csv", {"field7": "pm25_raw", "field8": "pm10_raw"})
dev = health.join(air, how="inner").resample("1h").mean()

ref = pd.read_csv("station_hourly.csv")
ref["time"] = pd.to_datetime(ref["datetime"])
ref = ref.set_index("time")[[c for c in ["pm25", "pm10", "co_mg"] if c in ref]].apply(pd.to_numeric, errors="coerce")

joined = dev.join(ref, how="inner")
both = joined.dropna(subset=["pm25_raw", "pm10_raw", "rh", "pm25", "pm10"])
print(f"Matched hours: {len(both)}  (aim for at least 72, ideally 168)")
if len(both) < 24:
    raise SystemExit("Too few matching hours - check that the files cover the same dates and the station times are IST.")


def report(name, pred, y):
    mae = np.mean(np.abs(pred - y))
    r2 = 1 - np.sum((y - pred) ** 2) / np.sum((y - y.mean()) ** 2)
    print(f"  {name:<28} MAE {mae:5.1f} ug/m3   R2 {r2:5.2f}")


for p in ["pm25", "pm10"]:
    raw, rh, y = both[f"{p}_raw"].values, both["rh"].values, both[p].values
    print(f"\n{p.upper()}  (station mean {y.mean():.1f} ug/m3)")
    report("raw, no correction", raw, y)
    a1, c1 = np.polyfit(raw, y, 1)
    report("A * raw + C", a1 * raw + c1, y)
    X = np.column_stack([raw, rh, np.ones_like(raw)])
    (a, b, c), *_ = np.linalg.lstsq(X, y, rcond=None)
    report("A * raw + B * RH + C", X @ np.array([a, b, c]), y)
    print(f"#define {p.upper()}_A     {a:.4f}")
    print(f"#define {p.upper()}_B_RH  {b:.4f}")
    print(f"#define {p.upper()}_C     {c:.3f}")

if "co_mg" in joined:
    co = joined.dropna(subset=["co", "co_mg"])
    if len(co) >= 24:
        offset = (co["co"] - co["co_mg"] * 24.45 / 28.01).mean()      # station mg/m3 -> ppm
        print(f"\nCO: {len(co)} matched hours, device minus station = {offset:+.2f} ppm")
        print(f"#define CO_OFFSET_PPM  {offset:.2f}")
