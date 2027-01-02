# IoT and ML Air Quality Monitor

A solar-powered ESP32-S3 air monitor for the Dr. AIT campus. It measures PM2.5, PM10, CO, VOC and NOx index,
temperature and humidity, works out the CPCB AQI, and uploads every 5 minutes to ThingSpeak. Every hour a
GitHub Actions job forecasts the AQI 1, 3 and 6 hours ahead and sends a Telegram alert when air is about to
get worse. Students see it all on a web page opened from a QR code.

Mini project, Dept. of EEE, Dr. Ambedkar Institute of Technology: Prajwal S, Sankeeth, Pushpalatha.

## Hardware

| Part | Job |
| --- | --- |
| ESP32-S3 DevKitC-1 on its expansion board | Brain, Wi-Fi |
| PMS5003 | PM2.5 and PM10 (UART) |
| ZE07-CO | Carbon monoxide (UART) |
| SGP41 + SHT40 | VOC and NOx index, temperature and humidity (I2C, on the shield side of the sensor box) |
| DS3231 | Clock that keeps time without Wi-Fi |
| 0.96" OLED, 4 status LEDs, buzzer | Local display, AQI colour (3 LEDs) and battery (1 LED) |
| Waveshare Solar Power Manager (C), 3 × 18650, 20 W panel | Solar power |
| INA219 × 2, MAX17048 | Solar power in, load power out, battery charge |

**Wiring:** [`wiring/wiring_guide.html`](wiring/wiring_guide.html) has the power and signal diagrams, the hub and
lid boards and all 35 wires pin to pin (also as [`wire_schedule.csv`](wiring/wire_schedule.csv) to print and tick off).
Once GitHub Pages is on it opens at `https://prajwalshingadi.github.io/air-quality-monitor/wiring/wiring_guide.html`.

ESP32-S3 pins (all on the right-hand edge header of the expansion board):

| GPIO | Job |
| --- | --- |
| 8 / 9 | I2C SDA / SCL → clock board, where all I2C modules meet |
| 16 / 17 | UART RX / TX ↔ PMS5003 TX (pin 5) / RX (pin 4) |
| 4 / 5 | UART RX / TX ↔ ZE07-CO TXD (pin 8) / RXD (pin 7) |
| 10 | Data wire of 4 status LEDs cut from a 5 V strip (WS2812B type), through 220 Ω: LED 1–3 air quality, LED 4 battery |
| 13 | Buzzer (through a BC547) |

Kept free on purpose: GPIO 0, 3, 45, 46 (boot pins), 19/20 (USB), 35–37 (PSRAM), 43/44 (serial).
I2C addresses: OLED 0x3C, MAX17048 0x36, INA219 0x40 (load) and 0x41 (solar), SHT40 0x44, DS3231 0x68 (+ 0x57), SGP41 0x59.

## Folders

| Folder / file | What it is |
| --- | --- |
| `firmware/air_monitor/` | Main ESP32-S3 firmware: `config.h` (settings), `secrets.example.h` (template for your keys), `aqi.h`, `air_monitor.ino` |
| `firmware/hw_test/` | Hardware test: checks each module as you wire it and names the wire to look at when one is missing |
| `ml/` | Python: station data download (OpenAQ), sensor calibration, model training (Linear Regression, Random Forest, LSTM), hourly forecast |
| `.github/workflows/forecast.yml` | Runs `ml/forecast.py` every hour |
| `.github/workflows/train.yml` | "Train forecast model" button: station data download + model training |
| `index.html` | Student web page (GitHub Pages) |
| `tools/make_qr.py` | Printable QR sticker for the web page |
| `tests/offline_test.py` | Tests the whole software chain on a laptop, no device or accounts needed |
| `wiring/` | Wiring guide and wire list for the S3 build |
| `enclosure/` | 3D-printable enclosure (drawn for the earlier power layout; see its README) |

## Flashing the ESP32-S3 (Arduino IDE 2)

1. **Board package:** Boards Manager → install **esp32 by Espressif Systems**, version 3.x.
2. **Libraries** (Library Manager): Adafruit SSD1306, Adafruit GFX Library, PMS Library, Sensirion I2C SGP41,
   Sensirion I2C SHT4x, Sensirion Gas Index Algorithm, Adafruit INA219, Adafruit MAX1704X, RTClib, ArduinoJson.
3. **Tools menu:** Board **ESP32S3 Dev Module** · USB CDC On Boot **Disabled** (plug into the USB port marked
   UART/COM; pick Enabled if you use the port marked USB) · Flash Size **4MB** · PSRAM **Disabled** ·
   Partition Scheme **No OTA (2MB APP/2MB SPIFFS)**.
4. **Your keys:** copy `firmware/air_monitor/secrets.example.h` to `secrets.h` in the same folder and fill in
   Wi-Fi and the ThingSpeak Channel 1 and 3 IDs and write keys. git ignores `secrets.h`, so it never reaches GitHub.
   To let `hw_test` try your real Wi-Fi, copy the same `secrets.h` into `firmware/hw_test/`.

Both sketches compile for the ESP32-S3 with core 3.3.13: `hw_test` uses 45% of the app space, `air_monitor` 54%.

## Build order: wire one part, test it, then the next

Upload `firmware/hw_test` first, open the Serial Monitor at 115200 baud, type the letter and press Enter.
It also runs every check once at power-up and prints a PASS / WARN / FAIL summary.

| Stage | Wire | Type | Expect |
| --- | --- | --- | --- |
| 1 | S3 alone on laptop USB (pull the IO19/IO20 jumpers first) | `w` | Your Wi-Fi in the list, its signal (aim for −70 dBm or better), the MAC address for college IT |
| 2 | Hub board + DS3231 (I01–I04) | `i`, `r`, `t` | Bus lines pass; 0x68 and 0x57 found; `t` sets the clock |
| 3 | OLED on hub P1 (I05) | `o` | 0x3C found, test pattern on screen |
| 4 | Shield board: SHT40 + SGP41 (S1–S3) | `s`, `g` | 0x44 and 0x59; humidity jumps when you breathe on it |
| 5 | Both INA219s, I2C only (I06, I07; A0 bridged on the solar one) | `n` | 0x40 and 0x41; 0 V is normal until stage 8 |
| 6 | Lid board: status LEDs + buzzer | `l`, `b` | LED 1 to 4 in turn, then red, green, blue, then the AQI and battery colours; three beeps. Red, green, blue also show at every start, with no laptop needed |
| 7 | PMS5003, then ZE07-CO | `p`, `c` | PM values and the fan stops on sleep; one CO frame a second |
| 8 | Power, laptop unplugged: (C) → USB-A breakout → INA219 0x40 → buses (P05–P10), P11, then the panel (P01–P04) | `m`, `n` | 0x36 appears; 5 V rail 4.6–5.4 V; solar watts in daylight |
| 9 | Everything | `a` | All PASS, then upload `firmware/air_monitor` |

`v` prints every reading every 2 s, handy while you close the box.

## Cloud setup

**ThingSpeak** (free account), three channels. The code writes the fields by position:

| Channel | Sharing | Fields 1–8 |
| --- | --- | --- |
| 1 · AQM air data (ID 3629594) | Public | PM2.5, PM10, CO, NOx index, Temperature, Humidity, AQI, VOC index |
| 2 · AQM forecast (ID 3629595) | Public | AQI +1 h, AQI +3 h, AQI +6 h, AQI now, Model, Last alert, Model error |
| 3 · AQM device health (ID 3629605) | Public (nothing sensitive in it) | Battery V, Battery %, Load W, Solar W, Wi-Fi RSSI, Queue, Raw PM2.5, Raw PM10 |

**GitHub** → Settings → Secrets and variables → Actions:

| Kind | Name | Value |
| --- | --- | --- |
| Secret | `TS_FORECAST_WRITE_KEY` | Channel 2 write key |
| Secret | `TELEGRAM_BOT_TOKEN` | From @BotFather |
| Secret | `OPENAQ_API_KEY` | From explore.openaq.org |
| Variable | `TS_DATA_CHANNEL_ID` | `3629594` (the hourly forecast stays off until this is set) |
| Variable | `TS_FORECAST_CHANNEL_ID` | `3629595` |
| Variable | `TELEGRAM_CHAT_ID` | Your chat ID |
| Variable | `SITE_URL` | `https://prajwalshingadi.github.io/air-quality-monitor/` |

Keys go only in GitHub Secrets and in `secrets.h` on your computer, never in code, issues or chat.

**GitHub Pages:** Settings → Pages → Source "Deploy from a branch", branch `main`, folder `/ (root)`.
The web page reads all three channels and shows labelled demo data until the monitor sends its first reading.

## Train the forecast model

Actions tab → **Train forecast model** → **Run workflow**. It downloads about 18 months of hourly PM2.5 / PM10
from the nearest CPCB station (OpenAQ, using the `OPENAQ_API_KEY` secret), trains the persistence baseline,
Linear Regression, Random Forest and LSTM, shows the comparison table in the run summary, and saves the best
model in `ml/models/`, where the hourly forecast picks it up. The station data is attached to the run as
`station-data` for the calibration step. Run it again later with your own device data to retrain.

## Test the software without hardware

```
pip install numpy pandas scikit-learn joblib requests playwright qrcode pillow   # add tensorflow for the LSTM
python tests/offline_test.py            # add --quick to skip the LSTM
```
