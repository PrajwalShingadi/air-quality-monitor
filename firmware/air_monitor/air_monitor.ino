// ============================================================
//  IoT Air Quality Monitor  -  ESP32-S3 firmware (v3)
//  Air     : PMS5003 (PM2.5/PM10, UART2), ZE07-CO (CO, UART1),
//            SGP41 (VOC + NOx index, I2C), SHT40 (temperature, humidity, I2C)
//  Power   : Waveshare Solar Power Manager (C); INA219 x2 (load and solar power),
//            MAX17048 (battery), DS3231 (clock)
//  Outputs : OLED, 4 status LEDs (3 air quality + 1 battery), buzzer
//  Cloud   : ThingSpeak bulk upload from an offline queue, so no reading is lost
//
//  Board   : ESP32-S3 DevKitC-1 on the expansion board, Arduino-ESP32 core 3.x
//  Tools menu:  Board "ESP32S3 Dev Module"
//               USB CDC On Boot "Disabled" -> plug into the USB port marked UART/COM
//                 (or "Enabled" if you use the port marked USB)
//               Flash Size "4MB" (works on every module), PSRAM "Disabled"
//               Partition Scheme "No OTA (2MB APP/2MB SPIFFS)"
//  Wi-Fi and ThingSpeak keys live in secrets.h (copy secrets.example.h), never on GitHub.
// ============================================================
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <esp_sntp.h>
#include <time.h>
#include <sys/time.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <PMS.h>
#include <SensirionI2CSgp41.h>
#include <SensirionI2cSht4x.h>
#include <VOCGasIndexAlgorithm.h>
#include <NOxGasIndexAlgorithm.h>
#include <Adafruit_INA219.h>
#include <Adafruit_MAX1704X.h>
#include <RTClib.h>
#include <ArduinoJson.h>
#include "config.h"
#include "aqi.h"

// ---------------- Pin map: ESP32-S3, right-hand edge header (wiring guide) ----------------
// Kept free on purpose: GPIO 0, 3, 45, 46 (boot), 19/20 (USB), 35-37 (PSRAM), 43/44 (serial)
const int PIN_SDA = 8, PIN_SCL = 9;                         // I2C bus -> clock board
const int PIN_PMS_RX = 16, PIN_PMS_TX = 17;                 // UART2 <-> PMS5003 (TX pin 5, RX pin 4)
const int PIN_CO_RX = 4, PIN_CO_TX = 5;                     // UART1 <-> ZE07-CO (TXD pin 8, RXD pin 7)
const int PIN_LED = 10;                                     // data wire of the status LEDs, through 220 ohm
const int LED_AQI = 3, LED_COUNT = LED_AQI + 1;             // LED 1-3 = air quality, LED 4 = battery
const int PIN_BUZZER = 13;                                  // via BC547

const uint32_t EPOCH_2025 = 1735689600UL;                   // any clock older than this is "not set"

// ---------------- Devices ----------------
Adafruit_SSD1306 display(128, 64, &Wire, -1, 100000UL, 100000UL);   // keep I2C at 100 kHz
PMS pms(Serial2);
PMS::DATA pmsData;
SensirionI2CSgp41 sgp41;
SensirionI2cSht4x sht4x;
VOCGasIndexAlgorithm vocAlgorithm;
NOxGasIndexAlgorithm noxAlgorithm;
Adafruit_INA219 inaLoad(0x40), inaSolar(0x41);
Adafruit_MAX17048 fuelGauge;
RTC_DS3231 rtc;
bool hasOled, hasRtc, hasSht, hasSgp, hasInaLoad, hasInaSolar, hasGauge;

// ---------------- Averages ----------------
struct Avg {                       // average over one 5-minute interval
  double sum = 0; uint32_t n = 0;
  void add(float x) { if (!isnan(x)) { sum += x; n++; } }
  float get() const { return n ? (float)(sum / n) : NAN; }
  void reset() { sum = 0; n = 0; }
};
Avg aPm25, aPm10, aCo, aCoRaw, aVoc, aNox, aTemp, aRh, aLoadW, aSolarW;

struct Rolling {                   // last hour = 12 five-minute values, for the AQI
  float v[12]; int count = 0, idx = 0;
  void add(float x) { if (isnan(x)) return; v[idx] = x; idx = (idx + 1) % 12; if (count < 12) count++; }
  float avg() const { if (!count) return NAN; float s = 0; for (int i = 0; i < count; i++) s += v[i]; return s / count; }
};
Rolling hPm25, hPm10, hCoMg;

// ---------------- Latest values (for display and serial) ----------------
float lastT = NAN, lastRh = NAN, lastPm25 = NAN, lastPm10 = NAN, lastCo = NAN;
float lastNox = NAN, lastVoc = NAN, lastAqi = NAN, lastBattPct = NAN;
int   lastCategory = -1;
uint32_t lastReadingTs = 0, nextReadingTs = 0;

// ---------------- State shared with the network task ----------------
SemaphoreHandle_t fsMutex;
const char *AIR_Q = "/air.csv", *HEALTH_Q = "/health.csv", *TMP_Q = "/tmp.csv";
volatile uint32_t airQueued = 0, healthQueued = 0;
volatile bool rtcNeedsUpdate = false;

// ---------------- Sensor state ----------------
bool pmsAwake = false;
uint32_t pmsWokeAt = 0, bootMs = 0, lastTickMs = 0, lastDisplayMs = 0;
int sgpConditioning = 0;
uint8_t coFrame[9]; int coPos = 0;

// ============================================================
//  Small helpers
// ============================================================
bool clockValid() { return time(nullptr) > (time_t)EPOCH_2025; }
uint32_t nowUtc() { return (uint32_t)time(nullptr); }
int localHour(uint32_t utc) { return ((utc + TZ_OFFSET_S) / 3600) % 24; }
bool isNight() {
  if (!clockValid()) return false;
  int h = localHour(nowUtc());
  return h >= NIGHT_START_HOUR || h < NIGHT_END_HOUR;
}
uint32_t nextBoundaryAfter(uint32_t t) { return (t / READING_INTERVAL_S + 1) * READING_INTERVAL_S; }
String fmt(float v, int decimals) { return isnan(v) ? String("") : String(v, decimals); }
String dash(float v, int decimals) { return isnan(v) ? String("--") : String(v, decimals); }   // for the screen

String isoTime(uint32_t ts) {
  time_t t = ts; struct tm g; gmtime_r(&t, &g);
  char buf[24]; strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &g);
  return String(buf);
}

// Sends one colour per LED down the chain. Bit times in 0.1 us: 1 = 0.8 high + 0.4 low, 0 = 0.3 high + 0.9 low
void showLeds(const uint8_t rgb[LED_COUNT][3]) {
  static rmt_data_t bits[LED_COUNT * 24];
  int n = 0;
  for (int i = 0; i < LED_COUNT; i++) {
    const uint8_t grb[3] = {rgb[i][1], rgb[i][0], rgb[i][2]};   // these LEDs take green first
    for (uint8_t v : grb) {
      for (int bit = 7; bit >= 0; bit--, n++) {
        bool one = v & (1 << bit);
        bits[n].level0 = 1; bits[n].duration0 = one ? 8 : 3;
        bits[n].level1 = 0; bits[n].duration1 = one ? 4 : 9;
      }
    }
  }
  if (rmtInit(PIN_LED, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_2, 10000000)) rmtWrite(PIN_LED, bits, RMT_SYMBOLS_OF(bits), 100);
}

// LED 1-3: air quality colour. LED 4: battery. Off at night, bright by day, dim in the evening or on a low battery.
void updateLeds() {
  // CPCB order: Good, Satisfactory, Moderate, Poor, Very Poor, Severe (less green than on a screen, or yellow looks lime)
  static const uint8_t AQI_RGB[6][3] = {{0, 180, 20}, {110, 200, 0}, {255, 150, 0}, {255, 60, 0}, {255, 0, 0}, {192, 0, 0}};
  static const uint8_t GOOD[3] = {0, 180, 20}, HALF[3] = {255, 150, 0}, EMPTY[3] = {255, 0, 0};
  uint8_t out[LED_COUNT][3] = {};                     // all off
  if (!isNight()) {
    int h = clockValid() ? localHour(nowUtc()) : DAY_START_HOUR;
    bool battLow = lastBattPct < BATT_LOW_PCT;        // false while the battery level is unknown (NAN)
    int level = (h >= DAY_START_HOUR && h < DAY_END_HOUR && !battLow) ? LED_BRIGHTNESS_DAY : LED_BRIGHTNESS_DIM;
    const uint8_t *air = lastCategory >= 0 && lastCategory <= 5 ? AQI_RGB[lastCategory] : nullptr;
    const uint8_t *batt = isnan(lastBattPct) ? nullptr : battLow ? EMPTY : lastBattPct < BATT_GOOD_PCT ? HALF : GOOD;
    for (int i = 0; i < LED_COUNT; i++) {
      const uint8_t *c = i < LED_AQI ? air : batt;
      for (int k = 0; c && k < 3; k++) out[i][k] = c[k] * level / 255;
    }
  }
  showLeds(out);
}

void beep(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(PIN_BUZZER, HIGH); delay(150);
    digitalWrite(PIN_BUZZER, LOW);  delay(150);
  }
}

// ============================================================
//  Offline queue in flash (LittleFS) - shared by both tasks
// ============================================================
uint32_t countLines(const char *path) {
  uint32_t n = 0;
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return 0;
  while (f.available()) if (f.read() == '\n') n++;
  f.close();
  return n;
}

void appendLine(const char *path, const String &line, volatile uint32_t &counter) {
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  File f = LittleFS.open(path, FILE_APPEND);
  if (f && f.size() < QUEUE_MAX_BYTES) { f.print(line); f.print('\n'); counter = counter + 1; }
  else Serial.printf("Queue %s full or not writable - reading not stored\n", path);
  if (f) f.close();
  xSemaphoreGive(fsMutex);
}

int readBatch(const char *path, String *lines, int maxLines) {
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  int n = 0;
  File f = LittleFS.open(path, FILE_READ);
  while (f && f.available() && n < maxLines) {
    String s = f.readStringUntil('\n'); s.trim();
    if (s.length()) lines[n++] = s;
  }
  if (f) f.close();
  xSemaphoreGive(fsMutex);
  return n;
}

void dropFirstLines(const char *path, int n, volatile uint32_t &counter) {
  xSemaphoreTake(fsMutex, portMAX_DELAY);
  File src = LittleFS.open(path, FILE_READ);
  File dst = LittleFS.open(TMP_Q, FILE_WRITE);
  int skipped = 0;
  while (src && src.available()) {
    String s = src.readStringUntil('\n'); s.trim();
    if (!s.length()) continue;
    if (skipped < n) { skipped++; continue; }
    if (dst) { dst.print(s); dst.print('\n'); }
  }
  if (src) src.close();
  if (dst) dst.close();
  LittleFS.remove(path);
  LittleFS.rename(TMP_Q, path);
  counter = (counter >= (uint32_t)skipped) ? counter - skipped : 0;
  xSemaphoreGive(fsMutex);
}

// ============================================================
//  Network task (runs on core 0, so sensor timing on core 1 never stalls)
// ============================================================
void connectWiFi() {
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_STA);
#if WIFI_ENTERPRISE
  WiFi.begin(WIFI_SSID, WPA2_AUTH_PEAP, EAP_IDENTITY, EAP_USERNAME, EAP_PASSWORD);
#else
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
#endif
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) {   // wait up to 20 s
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("Wi-Fi connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  else
    Serial.println("Wi-Fi not connected - readings stay in the queue");
}

// Upload up to UPLOAD_BATCH queued readings to one channel with ThingSpeak bulk update
bool postBulk(const char *channelId, const char *writeKey, const char *path,
              volatile uint32_t &counter, int &rejects) {
  static String lines[UPLOAD_BATCH];
  int n = readBatch(path, lines, UPLOAD_BATCH);
  if (n == 0) return true;

  JsonDocument doc;
  doc["write_api_key"] = writeKey;
  JsonArray updates = doc["updates"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject u = updates.add<JsonObject>();
    int field = 0, start = 0;
    String &s = lines[i];
    while (start <= (int)s.length()) {               // split "ts,f1,f2,...,f8"
      int comma = s.indexOf(',', start);
      if (comma < 0) comma = s.length();
      String token = s.substring(start, comma);
      if (field == 0) u["created_at"] = isoTime(token.toInt());
      else if (token.length() && field <= 8) u["field" + String(field)] = token;
      field++; start = comma + 1;
    }
  }
  String body;
  serializeJson(doc, body);

  WiFiClientSecure client;
  client.setInsecure();                              // encrypted, certificate not checked
  HTTPClient http;
  http.setTimeout(15000);
  http.begin(client, String("https://api.thingspeak.com/channels/") + channelId + "/bulk_update.json");
  http.addHeader("Content-Type", "application/json");
  esp_task_wdt_reset();
  int code = http.POST(body);
  String resp = http.getString();
  http.end();
  esp_task_wdt_reset();
  Serial.printf("Bulk upload %d readings to channel %s: HTTP %d %s\n", n, channelId, code, resp.c_str());

  if (code == 200 || code == 202) { dropFirstLines(path, n, counter); rejects = 0; return true; }
  if (code >= 400 && code < 500 && ++rejects >= 3) {   // ThingSpeak refuses this batch for good
    Serial.println("Batch rejected 3 times - dropping it so newer readings can upload");
    dropFirstLines(path, n, counter);
    rejects = 0;
  }
  return false;
}

void netTask(void *) {
  esp_task_wdt_add(NULL);
  uint32_t nextWifiTry = 0, backoff = 10000, lastAirPost = 0, lastHealthPost = 0;
  int airRejects = 0, healthRejects = 0;
  bool sntpStarted = false;
  for (;;) {
    esp_task_wdt_reset();
    if (WiFi.status() != WL_CONNECTED) {
      if (millis() >= nextWifiTry) {
        connectWiFi();
        if (WiFi.status() == WL_CONNECTED) backoff = 10000;
        else { nextWifiTry = millis() + backoff; backoff = min(backoff * 2, (uint32_t)300000); }
      }
    } else {
      if (!sntpStarted) {                             // SNTP then re-syncs every hour by itself
        configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
        sntpStarted = true;
      }
      if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        Serial.println("Clock synchronised from the internet");
        rtcNeedsUpdate = true;                        // main task copies it into the DS3231
      }
      uint32_t now = millis();
      if (clockValid() && airQueued > 0 && now - lastAirPost > 20000 && now - lastHealthPost > 16000) {
        postBulk(TS_AIR_CHANNEL_ID, TS_AIR_WRITE_KEY, AIR_Q, airQueued, airRejects);
        lastAirPost = millis();
      } else if (clockValid() && healthQueued > 0 && now - lastHealthPost > 20000 && now - lastAirPost > 16000) {
        postBulk(TS_HEALTH_CHANNEL_ID, TS_HEALTH_WRITE_KEY, HEALTH_Q, healthQueued, healthRejects);
        lastHealthPost = millis();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// ============================================================
//  Sensors
// ============================================================
void pollPms() {                                      // non-blocking; PMS5003 streams frames when awake
  if (pms.read(pmsData) && pmsAwake && nowUtc() - pmsWokeAt >= PMS_SETTLE_S) {
    aPm25.add(pmsData.PM_AE_UG_2_5);
    aPm10.add(pmsData.PM_AE_UG_10_0);
  }
}

void pollCo() {                                       // ZE07-CO sends a 9-byte frame every second
  while (Serial1.available()) {
    uint8_t b = Serial1.read();
    if (coPos == 0 && b != 0xFF) continue;
    coFrame[coPos++] = b;
    if (coPos < 9) continue;
    coPos = 0;
    uint8_t sum = 0;
    for (int i = 1; i < 8; i++) sum += coFrame[i];
    sum = (uint8_t)(~sum + 1);
    if (sum != coFrame[8] || coFrame[1] != 0x04) continue;          // bad checksum or not CO
    float ppm = ((coFrame[4] << 8) | coFrame[5]) / powf(10, coFrame[3]);
    if (millis() - bootMs < CO_WARMUP_S * 1000UL) continue;
    aCoRaw.add(ppm);
    aCo.add(fmaxf(0, ppm - CO_OFFSET_PPM));
  }
}

void readEverySecond() {
  float t, h;
  if (hasSht && sht4x.measureHighPrecision(t, h) == 0) {
    lastT = t; lastRh = h;
    aTemp.add(t); aRh.add(h);
  }
  if (hasSgp) {
    // humidity and temperature compensation for the SGP41, in its own "ticks"
    uint16_t rhTicks = isnan(lastRh) ? 0x8000 : (uint16_t)(constrain(lastRh, 0.0f, 100.0f) * 65535 / 100);
    uint16_t tTicks  = isnan(lastT)  ? 0x6666 : (uint16_t)((constrain(lastT, -45.0f, 130.0f) + 45) * 65535 / 175);
    uint16_t srawVoc = 0, srawNox = 0;
    if (sgpConditioning < 10) {                       // NOx conditioning: first 10 s only (datasheet)
      sgp41.executeConditioning(rhTicks, tTicks, srawVoc);
      sgpConditioning++;
    } else if (sgp41.measureRawSignals(rhTicks, tTicks, srawVoc, srawNox) == 0) {
      int32_t voc = vocAlgorithm.process(srawVoc);
      int32_t nox = noxAlgorithm.process(srawNox);
      if (voc > 0) aVoc.add(voc);                     // 0 = algorithm still starting up
      if (nox > 0) aNox.add(nox);
    }
  }
  if (hasInaLoad)  aLoadW.add(inaLoad.getPower_mW() / 1000.0f);
  if (hasInaSolar) aSolarW.add(inaSolar.getPower_mW() / 1000.0f);
}

// ============================================================
//  One reading every 5 minutes
// ============================================================
float correctPm(float raw, float a, float bRh, float c) {
  if (isnan(raw)) return NAN;
  float rh = isnan(aRh.get()) ? lastRh : aRh.get();
  float v = a * raw + (isnan(rh) ? 0 : bRh * rh) + c;
  return fmaxf(0, v);
}

void takeReading(uint32_t ts) {
  pms.sleep(); pmsAwake = false;                      // fan off until the next reading

  float rawPm25 = aPm25.get(), rawPm10 = aPm10.get();
  float pm25 = correctPm(rawPm25, PM25_A, PM25_B_RH, PM25_C);
  float pm10 = correctPm(rawPm10, PM10_A, PM10_B_RH, PM10_C);
  float co = aCo.get(), coRaw = aCoRaw.get(), nox = aNox.get(), voc = aVoc.get();
  float temp = aTemp.get(), rh = aRh.get();
  float loadW = aLoadW.get(), solarW = aSolarW.get();
  float battV = hasGauge ? fuelGauge.cellVoltage() : NAN;
  float battPct = hasGauge ? constrain(fuelGauge.cellPercent(), 0.0f, 100.0f) : NAN;
  float rssi = WiFi.status() == WL_CONNECTED ? (float)WiFi.RSSI() : NAN;

  // Indicative live AQI: highest sub-index of the 1-hour averages
  hPm25.add(pm25); hPm10.add(pm10); hCoMg.add(isnan(co) ? NAN : coPpmToMg(co));
  float aqi = NAN, p25 = hPm25.avg(), p10 = hPm10.avg(), coMg = hCoMg.avg();
  if (!isnan(p25)) aqi = subIndexPM25(p25);
  if (!isnan(p10)) aqi = isnan(aqi) ? subIndexPM10(p10) : fmaxf(aqi, subIndexPM10(p10));
  if (!isnan(coMg)) aqi = isnan(aqi) ? subIndexCO(coMg) : fmaxf(aqi, subIndexCO(coMg));

  for (Avg *a : {&aPm25, &aPm10, &aCo, &aCoRaw, &aVoc, &aNox, &aTemp, &aRh, &aLoadW, &aSolarW}) a->reset();

  if (ts <= lastReadingTs) return;                    // clock moved backwards - skip, never duplicate
  lastReadingTs = ts;

  // Channel 1 (air):    ts, PM2.5, PM10, CO, NOx index, temp, RH, AQI, VOC index
  appendLine(AIR_Q, String(ts) + "," + fmt(pm25, 1) + "," + fmt(pm10, 1) + "," + fmt(co, 2) + "," +
                    fmt(nox, 0) + "," + fmt(temp, 1) + "," + fmt(rh, 1) + "," + fmt(aqi, 0) + "," +
                    fmt(voc, 0), airQueued);
  // Channel 3 (health): ts, battery V, battery %, load W, solar W, RSSI, queue, raw PM2.5, raw PM10
  appendLine(HEALTH_Q, String(ts) + "," + fmt(battV, 3) + "," + fmt(battPct, 0) + "," + fmt(loadW, 3) + "," +
                       fmt(solarW, 3) + "," + fmt(rssi, 0) + "," + String((uint32_t)airQueued) + "," +
                       fmt(rawPm25, 1) + "," + fmt(rawPm10, 1), healthQueued);

  lastPm25 = pm25; lastPm10 = pm10; lastCo = co; lastNox = nox; lastVoc = voc;
  lastAqi = aqi; lastBattPct = battPct;
  int cat = isnan(aqi) ? -1 : aqiCategory(aqi);
  if (cat >= 3 && cat > lastCategory && !isNight()) beep(3);   // air turned Poor or worse
  lastCategory = cat;
  updateLeds();

  Serial.printf("[%s] PM2.5 %.1f (raw %.1f)  PM10 %.1f  CO %.2f ppm (raw %.2f)  NOx %.0f  VOC %.0f  "
                "T %.1f  RH %.1f  AQI %.0f  Batt %.2f V %.0f%%  Load %.2f W  Solar %.2f W  Queue %u\n",
                isoTime(ts).c_str(), pm25, rawPm25, pm10, co, coRaw, nox, voc, temp, rh, aqi,
                battV, battPct, loadW, solarW, (unsigned)airQueued);
}

// ============================================================
//  Display
// ============================================================
void updateDisplay() {
  if (!hasOled) return;
  if (isNight()) { display.ssd1306_command(SSD1306_DISPLAYOFF); return; }
  display.ssd1306_command(SSD1306_DISPLAYON);
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (!clockValid()) {
    display.println("Waiting for the clock");
    display.println("Connect Wi-Fi once.");
    display.println();
    display.println("MAC for IT:");
    display.println(WiFi.macAddress());
    display.display();
    return;
  }
  // 128 x 64 px, 21 characters a line at size 1. Rows 0-15 hold only the top line, so on
  // two-colour (yellow/blue) modules the big number never straddles the colour boundary.
  uint32_t local = nowUtc() + TZ_OFFSET_S;
  display.printf("AQI %-12s%02lu:%02lu", isnan(lastAqi) ? "warming up" : aqiCategoryName(aqiCategory(lastAqi)),
                 (unsigned long)((local / 3600) % 24), (unsigned long)((local / 60) % 60));
  // Rows 16-39: AQI in big digits, temperature and humidity beside it
  display.setTextSize(3);
  display.setCursor(0, 16);
  if (isnan(lastAqi)) display.print("--"); else display.print((int)lastAqi);
  display.setTextSize(1);
  display.setCursor(74, 18);
  display.printf("T %sC", dash(lastT, 1).c_str());
  display.setCursor(74, 30);
  display.printf("RH %s%%", dash(lastRh, 0).c_str());
  // Rows 40-63: the other readings and the device state (each line kept to 21 characters)
  display.setCursor(0, 40);
  display.printf("PM2.5 %s  PM10 %s\n", dash(lastPm25, 0).c_str(), dash(lastPm10, 0).c_str());
  display.printf("CO %s NOx %s VOC %s\n", dash(lastCo, (!isnan(lastCo) && lastCo >= 10) ? 0 : 1).c_str(),
                 dash(lastNox, 0).c_str(), dash(lastVoc, 0).c_str());
  display.printf("WiFi %s Bat %s%% Q%u", WiFi.status() == WL_CONNECTED ? "ok" : "--",
                 dash(lastBattPct, 0).c_str(), airQueued > 999 ? 999u : (unsigned)airQueued);
  display.display();
}

void showSelfCheck() {
  const char *ok[] = {"--", "ok"};
  Serial.printf("OLED %s  RTC %s  SHT40 %s  SGP41 %s  INA219 load %s solar %s  MAX17048 %s\n",
                ok[hasOled], ok[hasRtc], ok[hasSht], ok[hasSgp], ok[hasInaLoad], ok[hasInaSolar], ok[hasGauge]);
  Serial.printf("Wi-Fi MAC address (give this to college IT): %s\n", WiFi.macAddress().c_str());
  if (!hasOled) return;
  display.clearDisplay(); display.setTextSize(1); display.setTextColor(SSD1306_WHITE); display.setCursor(0, 0);
  display.printf("Self-check\nRTC %s  SHT40 %s\nSGP41 %s\nINA load %s solar %s\nGauge %s\nMAC %s\n",
                 ok[hasRtc], ok[hasSht], ok[hasSgp], ok[hasInaLoad], ok[hasInaSolar], ok[hasGauge],
                 WiFi.macAddress().c_str());
  display.display();
}

// ============================================================
//  Setup and loop
// ============================================================
void setup() {
  rgbLedWrite(48, 0, 0, 0);   // the S3 board's own RGB LED (GPIO 48, or 38 on v1.1 boards) can light
  rgbLedWrite(38, 0, 0, 0);   // white at power-up and wastes about 40 mA: switch it off
  Serial.begin(115200);
  bootMs = millis();
  pinMode(PIN_BUZZER, OUTPUT);
  updateLeds();                                       // off: these LEDs keep their last colour through a restart

  Wire.begin(PIN_SDA, PIN_SCL, 100000);
  Wire.beginTransmission(0x3C);                       // display.begin() succeeds even with no OLED
  hasOled = Wire.endTransmission() == 0 && display.begin(SSD1306_SWITCHCAPVCC, 0x3C, true, false);

  hasRtc = rtc.begin(&Wire);
  if (hasRtc && !rtc.lostPower()) {                   // start the system clock from the DS3231
    uint32_t t = rtc.now().unixtime();
    if (t > EPOCH_2025) { struct timeval tv = {(time_t)t, 0}; settimeofday(&tv, nullptr); }
  }

  sht4x.begin(Wire, SHT40_I2C_ADDR_44);
  float t, h;
  hasSht = sht4x.measureHighPrecision(t, h) == 0;
  sgp41.begin(Wire);
  uint16_t selfTest = 0;
  hasSgp = sgp41.executeSelfTest(selfTest) == 0 && selfTest == 0xD400;
  hasInaLoad = inaLoad.begin(&Wire);
  hasInaSolar = inaSolar.begin(&Wire);
  hasGauge = fuelGauge.begin(&Wire);

  Serial2.begin(9600, SERIAL_8N1, PIN_PMS_RX, PIN_PMS_TX);
  delay(1000);                                        // let the PMS5003 finish booting
  pms.activeMode();
  delay(100);
  pms.sleep();
  Serial1.begin(9600, SERIAL_8N1, PIN_CO_RX, PIN_CO_TX);
  gpio_pullup_en((gpio_num_t)PIN_PMS_RX);             // RX lines idle-high: no noise if a sensor drops off
  gpio_pullup_en((gpio_num_t)PIN_CO_RX);

  fsMutex = xSemaphoreCreateMutex();
  if (!LittleFS.begin(true)) Serial.println("LittleFS failed - check the partition scheme");
  airQueued = countLines(AIR_Q);
  healthQueued = countLines(HEALTH_Q);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  showSelfCheck();
  delay(4000);
  if (hasGauge) lastBattPct = constrain(fuelGauge.cellPercent(), 0.0f, 100.0f);   // battery LED from the start

  esp_task_wdt_config_t wdt = {.timeout_ms = 90000, .idle_core_mask = 0, .trigger_panic = true};
  esp_task_wdt_reconfigure(&wdt);                     // restart automatically if anything hangs
  esp_task_wdt_add(NULL);
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
  lastTickMs = millis();
}

void loop() {
  esp_task_wdt_reset();
  pollPms();
  pollCo();

  if (millis() - lastTickMs >= 1000) {
    lastTickMs += 1000;
    if (rtcNeedsUpdate && clockValid()) {             // copy internet time into the DS3231
      if (hasRtc) rtc.adjust(DateTime(nowUtc()));
      rtcNeedsUpdate = false;
    }
    readEverySecond();

    if (clockValid()) {
      uint32_t now = nowUtc();
      if (nextReadingTs == 0 || nextReadingTs > now + READING_INTERVAL_S + 60)   // first run or clock jump
        nextReadingTs = nextBoundaryAfter(now + 60);
      if (!pmsAwake && nextReadingTs - now <= PMS_WAKE_BEFORE_S) {
        pms.wakeUp(); pmsAwake = true; pmsWokeAt = now;
      }
      if (now >= nextReadingTs) {
        takeReading((now / READING_INTERVAL_S) * READING_INTERVAL_S);
        nextReadingTs = nextBoundaryAfter(now);
      }
    }
    if (millis() - lastDisplayMs >= 5000) { lastDisplayMs = millis(); updateDisplay(); updateLeds(); }
  }
  delay(5);
}
