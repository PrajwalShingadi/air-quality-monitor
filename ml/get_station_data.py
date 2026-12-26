"""
get_station_data.py - download hourly PM2.5 / PM10 of the nearest CPCB station
from OpenAQ (which republishes CPCB data). Free API key: explore.openaq.org/register

Run:  OPENAQ_API_KEY=your_key python get_station_data.py
      (or press "Run workflow" on "Train forecast model" in the GitHub Actions tab: the key
       is read from the repository secret OPENAQ_API_KEY, so it never needs to be on a laptop)
Optional settings: DAYS (history to download, default 540), STATION_ID (force one station)
Output: station_hourly.csv  (datetime [IST], pm25, pm10)
"""
import os
import sys
import time
from datetime import datetime, timedelta, timezone

import pandas as pd
import requests

LAT, LON = 12.963, 77.506          # approx. Dr. AIT - copy exact values from Google Maps
RADIUS_M = 25000                   # OpenAQ allows up to 25 km
DAYS = int(os.environ.get("DAYS", "540"))  # about 18 months: covers every season at least once
_now = datetime.now(timezone.utc)
DATE_FROM, DATE_TO = (_now - timedelta(days=DAYS)).strftime("%Y-%m-%d"), _now.strftime("%Y-%m-%d")
API = "https://api.openaq.org/v3"
if not os.environ.get("OPENAQ_API_KEY"):
    sys.exit("OPENAQ_API_KEY is not set: add it as a repository secret (or export it on your laptop)")
HEAD = {"X-API-Key": os.environ["OPENAQ_API_KEY"]}


def get(path, **params):
    for attempt in range(5):
        r = requests.get(API + path, headers=HEAD, params=params, timeout=60)
        if r.status_code == 429:               # rate limit: wait and retry
            time.sleep(10 * (attempt + 1))
            continue
        r.raise_for_status()
        return r.json()
    raise RuntimeError("OpenAQ kept rate-limiting; try again later")


# 1) stations near the campus that measure PM2.5 (parameter id 2)
locs = get("/locations", coordinates=f"{LAT},{LON}", radius=RADIUS_M, parameters_id=2, limit=100)["results"]
locs = [l for l in locs if l.get("isMonitor")] or locs          # prefer reference monitors
locs.sort(key=lambda l: l.get("distance") or 0)                  # nearest first
if not locs:
    sys.exit(f"No PM2.5 station within {RADIUS_M / 1000:.0f} km of {LAT}, {LON}")
print(f"Stations found (history {DATE_FROM} to {DATE_TO}):")
for l in locs:
    km = (l.get("distance") or 0) / 1000
    print(f"  {l['id']:>8}  {km:5.1f} km  {l['name']}  ({l.get('provider', {}).get('name', '')})")
want = os.environ.get("STATION_ID", "").strip()
station = next((l for l in locs if str(l["id"]) == want), locs[0])   # nearest, unless STATION_ID is set
print(f"\nUsing: {station['name']} (id {station['id']})")

# 2) its PM2.5 and PM10 sensors
sensors = {s["parameter"]["name"]: s["id"] for s in station["sensors"]}


def hourly(sensor_id):
    rows, page = [], 1
    while True:
        res = get(f"/sensors/{sensor_id}/hours", datetime_from=DATE_FROM, datetime_to=DATE_TO,
                  limit=1000, page=page)["results"]
        rows += [(r["period"]["datetimeFrom"]["utc"], r["value"]) for r in res]
        if len(res) < 1000:
            return rows
        page += 1


data = {}
for p in ["pm25", "pm10"]:
    if p in sensors:
        s = pd.DataFrame(hourly(sensors[p]), columns=["utc", p])
        s["datetime"] = pd.to_datetime(s["utc"], utc=True).dt.tz_convert("Asia/Kolkata").dt.tz_localize(None)
        data[p] = s.set_index("datetime")[p]
        print(f"{p}: {len(s)} hours")

out = pd.DataFrame(data).sort_index()
out = out[(out > 0) & (out < 1000)]                 # drop impossible values
out.to_csv("station_hourly.csv", index_label="datetime", date_format="%Y-%m-%d %H:%M")
print(f"Saved station_hourly.csv with {len(out)} rows")
