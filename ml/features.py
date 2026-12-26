"""
features.py - shared by train_models.py and forecast.py
Turns an hourly table of pollutant values into model inputs, so training
and live forecasting always build features in exactly the same way.
"""
import numpy as np
import pandas as pd

WINDOW = 24                 # hours of history the model looks at
HORIZONS = [1, 3, 6]        # hours ahead to forecast

# CPCB breakpoints (same as aqi.h on the ESP32); np.interp clamps at 500
_PM25 = ([0, 30, 60, 90, 120, 250, 380], [0, 50, 100, 200, 300, 400, 500])
_PM10 = ([0, 100, 250, 350, 430, 510], [0, 100, 200, 300, 400, 500])
_CO_MG = ([0, 1, 2, 10, 17, 34, 51], [0, 50, 100, 200, 300, 400, 500])


def aqi_from_pollutants(df: pd.DataFrame) -> pd.Series:
    """Indicative AQI = highest sub-index of PM2.5, PM10 and (if present) CO in mg/m3."""
    subs = [np.interp(df["pm25"], *_PM25), np.interp(df["pm10"], *_PM10)]
    if "co_mg" in df and df["co_mg"].notna().any():
        subs.append(np.interp(df["co_mg"].fillna(0), *_CO_MG))
    return pd.Series(np.max(np.vstack(subs), axis=0), index=df.index)


def to_hourly(df: pd.DataFrame) -> pd.DataFrame:
    """df has a DatetimeIndex (IST) and columns pm25, pm10 [, co_mg, temp, rh]."""
    h = df.resample("1h").mean()
    h[["pm25", "pm10"]] = h[["pm25", "pm10"]].interpolate(limit=3)   # fill gaps up to 3 h
    h = h.dropna(subset=["pm25", "pm10"])
    h["aqi"] = aqi_from_pollutants(h)
    hr = h.index.hour + h.index.minute / 60
    h["hour_sin"], h["hour_cos"] = np.sin(2 * np.pi * hr / 24), np.cos(2 * np.pi * hr / 24)
    dow = h.index.dayofweek
    h["dow_sin"], h["dow_cos"] = np.sin(2 * np.pi * dow / 7), np.cos(2 * np.pi * dow / 7)
    return h


SEQ_COLS = ["aqi", "pm25", "pm10", "hour_sin", "hour_cos", "dow_sin", "dow_cos"]


def _continuous(index: pd.DatetimeIndex, end: int, length: int) -> bool:
    """True if the hours index[end-length+1 .. end] have no gaps."""
    span = index[end] - index[end - length + 1]
    return span == pd.Timedelta(hours=length - 1)


def make_samples(h: pd.DataFrame):
    """Build (X_seq, X_flat, y, times) for every hour that has 24 h of history and all targets."""
    vals = h[SEQ_COLS].to_numpy(dtype=np.float32)
    aqi = h["aqi"].to_numpy(dtype=np.float32)
    pos = {t: i for i, t in enumerate(h.index)}
    X_seq, y, times = [], [], []
    for i in range(WINDOW - 1, len(h)):
        if not _continuous(h.index, i, WINDOW):
            continue
        targets = []
        for k in HORIZONS:
            j = pos.get(h.index[i] + pd.Timedelta(hours=k))
            if j is None:
                break
            targets.append(aqi[j])
        if len(targets) != len(HORIZONS):
            continue
        X_seq.append(vals[i - WINDOW + 1: i + 1])
        y.append(targets)
        times.append(h.index[i])
    X_seq = np.array(X_seq)
    return X_seq, flatten(X_seq), np.array(y), pd.DatetimeIndex(times)


def flatten(X_seq: np.ndarray) -> np.ndarray:
    """Tabular features for Linear Regression / Random Forest:
    all 24 AQI lags + last 6 h of PM2.5 and PM10 + current time features."""
    aqi_lags = X_seq[:, :, 0]
    pm25_6 = X_seq[:, -6:, 1]
    pm10_6 = X_seq[:, -6:, 2]
    time_now = X_seq[:, -1, 3:7]
    return np.hstack([aqi_lags, pm25_6, pm10_6, time_now])


def latest_window(h: pd.DataFrame):
    """The most recent 24 continuous hours, shaped for one prediction (or None)."""
    if len(h) < WINDOW or not _continuous(h.index, len(h) - 1, WINDOW):
        return None
    seq = h[SEQ_COLS].to_numpy(dtype=np.float32)[-WINDOW:][None, ...]
    return seq, flatten(seq)
