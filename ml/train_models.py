"""
train_models.py - train and compare AQI forecasting models
(Persistence baseline, Linear Regression, Random Forest, LSTM)

Input : station_hourly.csv  (datetime, pm25, pm10)  from get_station_data.py
        device_hourly.csv   optional - your own calibrated device data, same columns
Output: models/best_model.(joblib|keras), models/scaler.joblib, models/meta.json, results.csv

Run in Google Colab or on a laptop:  python train_models.py
"""
import json
import os

import joblib
import numpy as np
import pandas as pd
from sklearn.ensemble import RandomForestRegressor
from sklearn.linear_model import LinearRegression
from sklearn.metrics import mean_absolute_error, mean_squared_error, r2_score
from sklearn.preprocessing import MinMaxScaler

from features import HORIZONS, WINDOW, make_samples, to_hourly

os.makedirs("models", exist_ok=True)
np.random.seed(42)

# ---------------- 1. Load and combine data ----------------
frames = []
for name in ["station_hourly.csv", "device_hourly.csv"]:
    if os.path.exists(name):
        d = pd.read_csv(name, parse_dates=["datetime"]).set_index("datetime").sort_index()
        frames.append(to_hourly(d[["pm25", "pm10"]]))
        print(f"{name}: {len(frames[-1])} hourly rows")

samples = [make_samples(h) for h in frames]          # build windows per file, never across files
X_seq = np.concatenate([s[0] for s in samples])
X_flat = np.concatenate([s[1] for s in samples])
y = np.concatenate([s[2] for s in samples])
times = np.concatenate([s[3] for s in samples])
order = np.argsort(times)
X_seq, X_flat, y = X_seq[order], X_flat[order], y[order]
print(f"Samples: {len(y)}  (each = {WINDOW} h of history -> AQI at +{HORIZONS} h)")

# ---------------- 2. Time-ordered split (never shuffle time series) ----------------
cut = int(len(y) * 0.8)
Xs_tr, Xs_te = X_seq[:cut], X_seq[cut:]
Xf_tr, Xf_te = X_flat[:cut], X_flat[cut:]
y_tr, y_te = y[:cut], y[cut:]


def score(name, pred):
    row = {"model": name}
    for k, h in enumerate(HORIZONS):
        row[f"MAE_{h}h"] = mean_absolute_error(y_te[:, k], pred[:, k])
        row[f"RMSE_{h}h"] = mean_squared_error(y_te[:, k], pred[:, k]) ** 0.5
        row[f"R2_{h}h"] = r2_score(y_te[:, k], pred[:, k])
    row["MAE_avg"] = np.mean([row[f"MAE_{h}h"] for h in HORIZONS])
    return row


results, models = [], {}

# Baseline: "the next hours will be like the last hour"
persist = np.repeat(Xs_te[:, -1, 0:1], len(HORIZONS), axis=1)
results.append(score("Persistence (baseline)", persist))

# Linear Regression
lr = LinearRegression().fit(Xf_tr, y_tr)
results.append(score("Linear Regression", lr.predict(Xf_te))); models["Linear Regression"] = lr

# Random Forest
rf = RandomForestRegressor(n_estimators=200, max_depth=12, min_samples_leaf=3, n_jobs=-1, random_state=42)
rf.fit(Xf_tr, y_tr)
results.append(score("Random Forest", rf.predict(Xf_te))); models["Random Forest"] = rf

# LSTM
try:
    if os.environ.get("SKIP_LSTM") == "1":         # quick runs: SKIP_LSTM=1 python train_models.py
        raise ImportError
    import tensorflow as tf
    tf.random.set_seed(42)
    n_feat = X_seq.shape[2]
    scaler = MinMaxScaler().fit(Xs_tr.reshape(-1, n_feat))
    sc = lambda X: scaler.transform(X.reshape(-1, n_feat)).reshape(X.shape)
    y_scale = 500.0                                   # AQI range, keeps targets in 0-1
    lstm = tf.keras.Sequential([
        tf.keras.layers.Input(shape=(WINDOW, n_feat)),
        tf.keras.layers.LSTM(48),
        tf.keras.layers.Dropout(0.2),
        tf.keras.layers.Dense(32, activation="relu"),
        tf.keras.layers.Dense(len(HORIZONS)),
    ])
    lstm.compile(optimizer="adam", loss="mae")
    lstm.fit(sc(Xs_tr), y_tr / y_scale, validation_split=0.15, epochs=60, batch_size=64, verbose=0,
             callbacks=[tf.keras.callbacks.EarlyStopping(patience=8, restore_best_weights=True)])
    results.append(score("LSTM", lstm.predict(sc(Xs_te), verbose=0) * y_scale))
    models["LSTM"] = lstm
    joblib.dump(scaler, "models/scaler.joblib")
except ImportError:
    print("Skipping LSTM (TensorFlow not installed, or SKIP_LSTM=1)")
except Exception as e:                                # a TensorFlow problem must not stop the other models
    print(f"LSTM failed and was left out: {type(e).__name__}: {e}")

# ---------------- 3. Compare and save the best ----------------
table = pd.DataFrame(results).set_index("model").round(2)
table.to_csv("results.csv")
print("\n", table[[c for c in table.columns if c.startswith(("MAE", "R2"))]].to_string())

best = table.drop("Persistence (baseline)")["MAE_avg"].idxmin()
model_id = {"Linear Regression": 1, "Random Forest": 2, "LSTM": 3}[best]
if best == "LSTM":
    models[best].save("models/best_model.keras")
else:
    joblib.dump(models[best], "models/best_model.joblib", compress=3)   # smaller file for GitHub
meta = {"model": best, "model_id": model_id, "window": WINDOW, "horizons": HORIZONS,
        "mae_avg": float(table.loc[best, "MAE_avg"]),
        "baseline_mae_avg": float(table.loc["Persistence (baseline)", "MAE_avg"]),
        "train_samples": int(cut), "test_samples": int(len(y) - cut)}
json.dump(meta, open("models/meta.json", "w"), indent=2)
print(f"\nBest model: {best} (average MAE {meta['mae_avg']:.1f} AQI points, "
      f"baseline {meta['baseline_mae_avg']:.1f}) -> saved in models/")
