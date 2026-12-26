"""
offline_test.py - checks the whole software chain on a laptop, with no device, no accounts and no internet.

  1. AQI maths: the ESP32's aqi.h and the Python features.py give the same AQI
  2. Training: train_models.py runs on generated station data and saves a model
  3. Forecast: forecast.py reads generated ThingSpeak data and prints what it would write
  4. Web page: index.html renders its demo data with no script errors   (needs: pip install playwright)
  5. QR sticker: make_qr.py writes a PNG                                 (needs: pip install qrcode pillow)

Run from the project folder:   python tests/offline_test.py            (about 1-3 minutes)
                               python tests/offline_test.py --quick    (skips the LSTM)
Nothing in the project folder is changed: everything runs in a temporary copy.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
import pandas as pd

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QUICK = "--quick" in sys.argv
results = []


def report(name, ok, detail=""):
    results.append((name, ok))
    print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f" - {detail}" if detail else ""))


def run(cmd, cwd, env=None, timeout=900):
    e = dict(os.environ, **(env or {}))
    p = subprocess.run(cmd, cwd=cwd, env=e, capture_output=True, text=True, timeout=timeout)
    return p.returncode, p.stdout + p.stderr


def synthetic_pm(index, seed):
    """Bengaluru-like PM: morning and evening traffic peaks, cleaner afternoons, a monsoon dip, noise."""
    rng = np.random.default_rng(seed)
    h = index.hour.to_numpy() + index.minute.to_numpy() / 60
    doy = index.dayofyear.to_numpy()
    daily = 1 + 0.45 * np.exp(-((h - 9) ** 2) / 4) + 0.55 * np.exp(-((h - 20.5) ** 2) / 5) - 0.25 * np.exp(-((h - 15) ** 2) / 6)
    season = 1 + 0.35 * np.cos(2 * np.pi * (doy - 15) / 365)          # dirtier in winter, cleaner in monsoon
    weekend = np.where(index.dayofweek.to_numpy() >= 5, 0.85, 1.0)
    walk = np.cumsum(rng.normal(0, 0.02, len(index)))                  # slow weather swings
    walk = walk - pd.Series(walk).rolling(24 * 7, min_periods=1).mean().to_numpy()
    pm25 = np.clip(38 * daily * season * weekend * np.exp(walk) + rng.normal(0, 3, len(index)), 3, None)
    pm10 = np.clip(pm25 * rng.normal(1.8, 0.12, len(index)), 5, None)
    return pm25, pm10


# ------------------------------------------------------------------ 1. AQI maths
def test_aqi_parity(tmp):
    sys.path.insert(0, os.path.join(ROOT, "ml"))
    from features import aqi_from_pollutants
    cpp = os.path.join(tmp, "aqi_check.cpp")
    with open(cpp, "w") as f:
        f.write('#include <cstdio>\n#include "aqi.h"\nint main(){for(int i=0;i<=600;i+=3){float x=i;'
                'printf("%g %g %g %g\\n",x,subIndexPM25(x),subIndexPM10(x),subIndexCO(x/10.0f));}}\n')
    exe = os.path.join(tmp, "aqi_check")
    if not shutil.which("g++"):
        report("AQI maths: ESP32 = Python", True, "skipped (no g++ on this computer)")
        return
    code, out = run(["g++", "-std=c++17", "-I", os.path.join(ROOT, "firmware", "air_monitor"), cpp, "-o", exe], tmp)
    if code:
        report("AQI maths: ESP32 = Python", False, out[-400:])
        return
    rows = np.array([list(map(float, l.split())) for l in subprocess.check_output([exe], text=True).split("\n") if l])
    x = rows[:, 0]
    py25 = aqi_from_pollutants(pd.DataFrame({"pm25": x, "pm10": np.zeros_like(x)}))
    py10 = aqi_from_pollutants(pd.DataFrame({"pm25": np.zeros_like(x), "pm10": x}))
    pyco = aqi_from_pollutants(pd.DataFrame({"pm25": np.zeros_like(x), "pm10": np.zeros_like(x), "co_mg": x / 10}))
    worst = max(np.abs(rows[:, 1] - py25).max(), np.abs(rows[:, 2] - py10).max(), np.abs(rows[:, 3] - pyco).max())
    report("AQI maths: ESP32 = Python", worst < 0.01, f"largest difference {worst:.4f} AQI over {len(x)} values")
    sub = rows[np.isclose(x, 75)][0][1]
    report("AQI worked example (PM2.5 75 -> 149)", round(sub) == 150 or round(sub) == 149, f"aqi.h gives {sub:.1f}")


# ------------------------------------------------------------------ 2. Training
def test_training(work):
    idx = pd.date_range("2025-10-01", "2026-09-30 23:00", freq="1h")
    pm25, pm10 = synthetic_pm(idx, 1)
    df = pd.DataFrame({"pm25": pm25.round(1), "pm10": pm10.round(1)}, index=idx)
    df = df.drop(df.sample(frac=0.03, random_state=2).index)          # missing hours, like a real station
    df.to_csv(os.path.join(work, "station_hourly.csv"), index_label="datetime", date_format="%Y-%m-%d %H:%M")
    code, out = run([sys.executable, "train_models.py"], work, {"SKIP_LSTM": "1"} if QUICK else None)
    print("\n".join("    " + l for l in out.strip().splitlines()[-9:]))
    meta_path = os.path.join(work, "models", "meta.json")
    if code or not os.path.exists(meta_path):
        report("Training", False, out[-600:])
        return None
    meta = json.load(open(meta_path))
    report("Training", True, f"best {meta['model']}, MAE {meta['mae_avg']:.1f} vs baseline {meta['baseline_mae_avg']:.1f}")
    report("Best model beats persistence", meta["mae_avg"] < meta["baseline_mae_avg"])
    return meta


# ------------------------------------------------------------------ 3. Forecast
def test_forecast(work):
    end = pd.Timestamp.now(tz="UTC").floor("5min")
    idx = pd.date_range(end - pd.Timedelta(hours=83), end, freq="5min")
    pm25, pm10 = synthetic_pm(idx.tz_convert("Asia/Kolkata").tz_localize(None), 3)
    feeds = [{"created_at": t.strftime("%Y-%m-%dT%H:%M:%SZ"), "entry_id": i + 1,
              "field1": f"{a:.1f}", "field2": f"{b:.1f}", "field3": "0.60", "field4": "1",
              "field5": "27.0", "field6": "64", "field7": "", "field8": "100"}
             for i, (t, a, b) in enumerate(zip(idx, pm25, pm10))]
    with open(os.path.join(work, "feeds.json"), "w") as f:
        json.dump({"channel": {"id": 0}, "feeds": feeds}, f)
    code, out = run([sys.executable, "forecast.py"], work, {"TEST_FEEDS_JSON": "feeds.json", "DRY_RUN": "1"})
    print("\n".join("    " + l for l in out.strip().splitlines()[-8:]))
    ok = code == 0 and "would write" in out and "AQI now" in out
    report("Forecast job (dry run)", ok, "" if ok else out[-600:])

    # Silent device: fewer than 24 continuous hours -> must fall back to persistence, not crash
    with open(os.path.join(work, "short.json"), "w") as f:
        json.dump({"feeds": feeds[-100:]}, f)
    code, out = run([sys.executable, "forecast.py"], work, {"TEST_FEEDS_JSON": "short.json", "DRY_RUN": "1"})
    report("Forecast with < 24 h of data", code == 0 and "persistence" in out, "" if code == 0 else out[-400:])


# ------------------------------------------------------------------ 4. Web page
def test_web_page(tmp):
    try:
        from playwright.sync_api import sync_playwright
    except ImportError:
        report("Web page (demo data)", True, "skipped (pip install playwright)")
        return
    errors = []
    with sync_playwright() as p:
        b = p.chromium.launch()
        page = b.new_page(viewport={"width": 390, "height": 844})
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
        page.goto("file://" + os.path.join(ROOT, "index.html") + "?demo")
        page.wait_for_timeout(1500)
        body = page.inner_text("body")
        page.screenshot(path=os.path.join(tmp, "web_demo.png"), full_page=True)
        b.close()
    errors = [e for e in errors if "fonts.g" not in e and "net::" not in e]   # offline: web fonts may not load
    ok = not errors and "demo data" in body and "AQI" in body.upper()
    report("Web page (demo data)", ok, "; ".join(errors[:3]) if errors else "renders on a phone-sized screen")


# ------------------------------------------------------------------ 5. QR sticker
def test_qr(tmp):
    try:
        import qrcode  # noqa: F401
    except ImportError:
        report("QR sticker", True, "skipped (pip install qrcode pillow)")
        return
    code, out = run([sys.executable, os.path.join(ROOT, "tools", "make_qr.py"), "https://example.github.io/air-quality-monitor/"], tmp)
    report("QR sticker", code == 0 and os.path.exists(os.path.join(tmp, "qr_sticker.png")), out[-300:] if code else "")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work = os.path.join(tmp, "ml")
        shutil.copytree(os.path.join(ROOT, "ml"), work, ignore=shutil.ignore_patterns("models", "*.csv", "__pycache__"))
        print("== 1. AQI maths");  test_aqi_parity(tmp)
        print("== 2. Training" + (" (quick: no LSTM)" if QUICK else " (with LSTM, takes a minute or two)"))
        if test_training(work):
            print("== 3. Forecast");  test_forecast(work)
        print("== 4. Web page");  test_web_page(tmp)
        print("== 5. QR sticker");  test_qr(tmp)
    failed = [n for n, ok in results if not ok]
    print(f"\n{len(results) - len(failed)} of {len(results)} checks passed" + (f"; FAILED: {', '.join(failed)}" if failed else ""))
    sys.exit(1 if failed else 0)
