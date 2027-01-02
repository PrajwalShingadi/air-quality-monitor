// ============================================================
//  hw_test  -  hardware check for the IoT Air Quality Monitor
//
//  Upload this BEFORE the main firmware, and again after each wiring step.
//  It tests every module on its own and tells you which wire to check
//  when something is missing.  Nothing here writes to ThingSpeak.
//
//  Board: ESP32-S3 DevKitC-1 on the expansion board, Arduino-ESP32 core 3.x
//    Tools: Board "ESP32S3 Dev Module", USB CDC On Boot "Disabled" (use the USB port
//    marked UART/COM; choose "Enabled" if you use the port marked USB), Flash "4MB", PSRAM "Disabled"
//  The hints name the board and the pin to check, as on the soldering drawings.
//  Serial Monitor: 115200 baud, line ending "Newline" (or any)
//  Type one letter and press Enter:
//    a  all checks + summary          i  I2C bus and address scan
//    w  Wi-Fi scan (+ connect test)   o  OLED test pattern
//    l  status LEDs                   b  buzzer
//    s  SHT40   g  SGP41   p  PMS5003   c  ZE07-CO
//    n  INA219 x2   m  MAX17048   r  DS3231   t  set DS3231 to upload time
//    v  live view on/off (all readings every 2 s)       h  this menu
//  Without a laptop (powered from the 5 V bus): after the startup checks the OLED
//  shows a power page, updated every 2 s: 5 V bus volts and mA, its lowest value,
//  solar volts and watts, battery volts and %, and the time since power-on.
//  "POWER #1" means no restarts since power-on; #2 or more means the board restarted
//  (the summary screen says why, e.g. BROWNOUT = the 5 V dipped).
// ============================================================
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_system.h>
#include <esp_attr.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <PMS.h>
#include <SensirionI2CSgp41.h>
#include <SensirionI2cSht4x.h>
#include <Adafruit_INA219.h>
#include <Adafruit_MAX1704X.h>
#include <RTClib.h>

// ---------- Optional: test your real network ----------
// Copy your filled-in ../air_monitor/secrets.h into this folder too (git ignores it).
// Without it the Wi-Fi test only scans.
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifdef WIFI_SSID
#define TEST_WIFI_SSID      WIFI_SSID
#define TEST_WIFI_PASSWORD  WIFI_PASSWORD
#else
#define TEST_WIFI_SSID      ""
#define TEST_WIFI_PASSWORD  ""
#endif

// ---------- Pin map: same as the main firmware (ESP32-S3, right-hand edge header) ----------
const int PIN_SDA = 8, PIN_SCL = 9;              // I2C bus, to the clock board
const int PIN_PMS_RX = 16, PIN_PMS_TX = 17;     // RX2 <- PMS5003 TX (pin 5), TX2 -> PMS5003 RX (pin 4)
const int PIN_CO_RX = 4, PIN_CO_TX = 5;         // RX1 <- ZE07-CO TXD (pin 8), TX1 -> ZE07-CO RXD (pin 7)
const int PIN_LED = 10;                          // data wire of the status LEDs (5 V strip, WS2812B type), through 220 ohm
const int LED_AQI = 3, LED_COUNT = LED_AQI + 1;  // LED 1-3 = air quality, LED 4 = battery
const int PIN_BUZZER = 13;                       // on the lid board, through the BC547

Adafruit_SSD1306 display(128, 64, &Wire, -1, 100000UL, 100000UL);
PMS pms(Serial2);
SensirionI2CSgp41 sgp41;
SensirionI2cSht4x sht4x;
Adafruit_INA219 inaLoad(0x40), inaSolar(0x41);
Adafruit_MAX17048 gauge;
RTC_DS3231 rtc;

enum Result { R_NOT_RUN, R_PASS, R_WARN, R_FAIL };
const char *RES_TXT[] = {"  -  ", "PASS ", "WARN ", "FAIL "};

struct Check { const char *name; Result res; String detail; };
Check checks[] = {
  {"I2C bus lines", R_NOT_RUN, ""}, {"OLED 0x3C", R_NOT_RUN, ""}, {"DS3231 0x68", R_NOT_RUN, ""},
  {"SHT40 0x44", R_NOT_RUN, ""}, {"SGP41 0x59", R_NOT_RUN, ""}, {"INA219 load 0x40", R_NOT_RUN, ""},
  {"INA219 solar 0x41", R_NOT_RUN, ""}, {"MAX17048 0x36", R_NOT_RUN, ""}, {"PMS5003", R_NOT_RUN, ""},
  {"ZE07-CO", R_NOT_RUN, ""}, {"Wi-Fi", R_NOT_RUN, ""},
};
enum { C_BUS, C_OLED, C_RTC, C_SHT, C_SGP, C_INA_L, C_INA_S, C_GAUGE, C_PMS, C_CO, C_WIFI, C_COUNT };

bool hasOled = false, liveView = false;
bool shtReady = false, gaugeReady = false, inaReady[2] = {false, false};   // a library is used only after its begin()
uint32_t lastLive = 0;
uint32_t lastPowerPage = 0, oledHoldUntil = 0;   // the power page waits while a test result is on the OLED
float lowestBus = NAN;
RTC_NOINIT_ATTR uint32_t startCount;            // survives resets (not power-off): counts restarts since power-on

const char *resetText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power-on";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "CRASH";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "WATCHDOG";
    case ESP_RST_EXT:      return "reset pin";
    default:               return "other";
  }
}

// While the startup checks run, the OLED says which one (so a hang or a restart loop is visible)
void oledStatus(const char *step) {
  if (!hasOled) return;
  unsigned s = millis() / 1000;
  display.clearDisplay(); display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);  display.printf("HW TEST  up %02u:%02u", s / 60, s % 60);
  display.setCursor(0, 18); display.print("Checking:");
  display.setTextSize(2); display.setCursor(0, 30); display.print(step); display.setTextSize(1);
  display.setCursor(0, 54); display.printf("start %u: %s", (unsigned)startCount, resetText());
  display.display();
}

void setResult(int i, Result r, const String &d) { checks[i].res = r; checks[i].detail = d; }
void line() { Serial.println(F("------------------------------------------------------------")); }
bool present(uint8_t addr) { Wire.beginTransmission(addr); return Wire.endTransmission() == 0; }

// ============================================================
//  I2C
// ============================================================
void checkBusLines() {
  // Read SDA/SCL before the I2C driver takes them.
  // With the ESP32's weak pull-DOWN on, a line still reads HIGH only if a board's pull-up holds it.
  // With the weak pull-UP on, a line reads LOW only if something shorts it to GND.
  Wire.end();
  pinMode(PIN_SDA, INPUT_PULLDOWN); pinMode(PIN_SCL, INPUT_PULLDOWN); delay(5);
  bool sdaUp = digitalRead(PIN_SDA), sclUp = digitalRead(PIN_SCL);
  pinMode(PIN_SDA, INPUT_PULLUP); pinMode(PIN_SCL, INPUT_PULLUP); delay(5);
  bool sdaShort = !digitalRead(PIN_SDA), sclShort = !digitalRead(PIN_SCL);
  Wire.begin(PIN_SDA, PIN_SCL, 100000);

  if (sdaShort || sclShort) {
    setResult(C_BUS, R_FAIL, String(sdaShort ? "SDA " : "") + (sclShort ? "SCL " : "") +
              "held LOW: short to GND, swapped wire, or an unpowered module on the bus");
  } else if (!sdaUp || !sclUp) {
    setResult(C_BUS, R_FAIL, String("no pull-up on ") + (!sdaUp ? "SDA " : "") + (!sclUp ? "SCL" : "") +
              ": no I2C module powered? check 3.3 V and GND at the clock board");
  } else {
    setResult(C_BUS, R_PASS, "SDA and SCL idle HIGH, pull-ups present");
  }
}

const char *nameOf(uint8_t a) {
  switch (a) {
    case 0x36: return "MAX17048 battery gauge";
    case 0x3C: return "OLED";
    case 0x3D: return "OLED at 0x3D (firmware expects 0x3C)";
    case 0x40: return "INA219 load (A0/A1 open)";
    case 0x41: return "INA219 solar (A0 bridged)";
    case 0x44: return "SHT40";
    case 0x45: return "SHT40 variant at 0x45, or INA219 with A0+A1 bridged";
    case 0x57: return "DS3231 board EEPROM (normal)";
    case 0x59: return "SGP41";
    case 0x68: return "DS3231 clock";
    default:   return "unknown device";
  }
}

void scanI2C(bool verbose) {
  checkBusLines();
  if (verbose) {
    line(); Serial.printf("I2C bus lines: %s\n", checks[C_BUS].detail.c_str());
    Serial.println(F("Scanning 0x08-0x77 at 100 kHz ..."));
  }
  int found = 0;
  for (uint8_t a = 0x08; a < 0x78; a++) {
    if (present(a)) {
      found++;
      if (verbose) Serial.printf("  0x%02X  %s\n", a, nameOf(a));
    }
  }
  if (verbose) {
    Serial.printf("%d device(s) found. Expected 7 (+0x57): 0x36 0x3C 0x40 0x41 0x44 0x59 0x68\n", found);
    if (present(0x40) && !present(0x41))
      Serial.println(F("  Only one INA219: if both are wired, the solar one still has address 0x40 -> bridge its A0 pads."));
    if (!present(0x36))
      Serial.println(F("  No 0x36: the fuel gauge chip runs from the BATTERY. Fit the cells, check the wire from the cell holder + tab to the gauge, then scan again."));
    if (present(0x3D)) Serial.println(F("  OLED answers at 0x3D: tell Claude, or move its address jumper to 0x3C."));
  }
}

// ============================================================
//  Outputs
// ============================================================
void testOled() {
  line();
  // display.begin() reports success even when nothing is connected, so ask the bus first
  hasOled = present(0x3C) && display.begin(SSD1306_SWITCHCAPVCC, 0x3C, true, false);
  if (!hasOled) { setResult(C_OLED, R_FAIL, "no answer at 0x3C: check the 4 OLED wires on the lid board (SDA and SCL swapped?)"); Serial.println(checks[C_OLED].detail); return; }
  display.clearDisplay();
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);
  display.fillRect(4, 4, 30, 20, SSD1306_WHITE);
  display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(40, 6);  display.print("OLED test");
  display.setCursor(40, 18); display.print("128 x 64");
  display.setTextSize(2); display.setCursor(8, 38); display.print("AQI 149");
  display.display();
  oledHoldUntil = millis() + 10000;
  setResult(C_OLED, R_PASS, "test pattern shown: a box, a filled square and 'AQI 149'");
  Serial.println("OLED: " + checks[C_OLED].detail + ". If the screen stays dark, check its 3.3 V pin.");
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
void allLeds(uint8_t r, uint8_t g, uint8_t b) {
  uint8_t c[LED_COUNT][3];
  for (auto &led : c) { led[0] = r; led[1] = g; led[2] = b; }
  showLeds(c);
}

// Runs at every start and needs no laptop: the OLED names the colour all four LEDs should show
void ledStartCheck() {
  const struct { const char *n; uint8_t r, g, b; } seq[] = {{"LED RED", 60, 0, 0}, {"LED GREEN", 0, 60, 0}, {"LED BLUE", 0, 0, 60}};
  for (auto &s : seq) { oledStatus(s.n); allLeds(s.r, s.g, s.b); delay(1000); }
  allLeds(0, 0, 0);
}

void testLed() {
  line();
  Serial.println(F("STATUS LEDs 1. One at a time, in white:"));
  for (int i = 0; i < LED_COUNT; i++) {
    uint8_t c[LED_COUNT][3] = {};
    c[i][0] = c[i][1] = c[i][2] = 40;
    Serial.printf("  now: LED %d only (%s)\n", i + 1, i < LED_AQI ? "air quality" : "battery");
    showLeds(c); delay(1500);
  }
  Serial.println(F("STATUS LEDs 2. All four together:"));
  const struct { const char *n; uint8_t r, g, b; } all[] = {{"RED", 60, 0, 0}, {"GREEN", 0, 60, 0}, {"BLUE", 0, 0, 60}};
  for (auto &s : all) { Serial.printf("  now: %s\n", s.n); allLeds(s.r, s.g, s.b); delay(1500); }
  Serial.println(F("STATUS LEDs 3. LED 1-3 air quality colour, LED 4 battery colour:"));
  // LEDs need less green than a screen for yellow and orange
  const uint8_t GOOD[3] = {0, 180, 20}, HALF[3] = {255, 150, 0}, LOW_[3] = {255, 0, 0};
  const struct { const char *n; uint8_t rgb[3]; const char *bn; const uint8_t *b; } seq[] = {
    {"Good - green", {0, 180, 20}, "green, above 50 %", GOOD}, {"Satisfactory - light green", {110, 200, 0}, "green", GOOD},
    {"Moderate - yellow", {255, 150, 0}, "yellow, 20 to 50 %", HALF}, {"Poor - orange", {255, 60, 0}, "yellow", HALF},
    {"Very Poor - red", {255, 0, 0}, "red, below 20 %", LOW_}, {"Severe - dark red", {192, 0, 0}, "red", LOW_}};
  for (auto &s : seq) {
    uint8_t c[LED_COUNT][3];
    for (int i = 0; i < LED_COUNT; i++)
      for (int k = 0; k < 3; k++) c[i][k] = (i < LED_AQI ? s.rgb[k] : s.b[k]) * 60 / 255;
    Serial.printf("  now: air %s, battery %s\n", s.n, s.bn);
    showLeds(c); delay(2000);
  }
  allLeds(0, 0, 0);
  Serial.println(F("  All dark? 1. The wires go on the DI end of LED 1 (its arrow points away from them)."));
  Serial.println(F("            2. The board has no 5 V on laptop USB: for this test put the strip's +5V wire on a 3V3 pin."));
  Serial.println(F("  Dark from one LED onwards? Check the three links just before the first dark one (DO to DI, GND, +5V)."));
  Serial.println(F("  Red and green swapped? Tell Claude (one line to change)."));
  Serial.println(F("  Flicker or random colours on 5 V? Put a 1N4007 diode in the strip's +5V wire, stripe toward the LED."));
}

void testBuzzer() {
  line();
  Serial.println(F("Buzzer: 3 short beeps now."));
  for (int i = 0; i < 3; i++) { digitalWrite(PIN_BUZZER, HIGH); delay(150); digitalWrite(PIN_BUZZER, LOW); delay(200); }
  Serial.println(F("  Silent? Check: buzzer + to 5 V, - to BC547 collector, emitter to GND, 1 kOhm from GPIO 13 to base (all on the lid board)."));
  Serial.println(F("  A clicking sound only = passive buzzer; the design needs an ACTIVE buzzer."));
}

// ============================================================
//  I2C sensors
// ============================================================
void testSht(bool verbose) {
  if (!present(0x44)) { setResult(C_SHT, R_FAIL, "no answer at 0x44: check the shield cable and the 4 pins of the SHT40"); if (verbose) { line(); Serial.println("SHT40: " + checks[C_SHT].detail); } return; }
  sht4x.begin(Wire, SHT40_I2C_ADDR_44); shtReady = true;
  float t = NAN, h = NAN; int bad = 0;
  if (verbose) { line(); Serial.println(F("SHT40: 5 readings, 1 s apart")); }
  for (int i = 0; i < (verbose ? 5 : 1); i++) {
    if (sht4x.measureHighPrecision(t, h) != 0) bad++;
    else if (verbose) Serial.printf("  %.2f C   %.1f %%RH\n", t, h);
    if (verbose) delay(1000);
  }
  if (bad || isnan(t)) setResult(C_SHT, R_FAIL, "answers but reading failed: loose SDA/SCL?");
  else if (t < 5 || t > 60 || h <= 0 || h > 100) setResult(C_SHT, R_WARN, String("odd value: ") + String(t, 1) + " C " + String(h, 0) + " %RH");
  else setResult(C_SHT, R_PASS, String(t, 1) + " C, " + String(h, 0) + " %RH");
  if (verbose) Serial.println(F("  Breathe on it: humidity should jump within 5 s."));
}

void testSgp(bool verbose) {
  if (!present(0x59)) { setResult(C_SGP, R_FAIL, "no answer at 0x59: check the shield cable and the 4 pins of the SGP41"); if (verbose) { line(); Serial.println("SGP41: " + checks[C_SGP].detail); } return; }
  sgp41.begin(Wire);
  uint16_t st = 0;
  uint16_t err = sgp41.executeSelfTest(st);           // takes about 320 ms
  if (err || st != 0xD400) { setResult(C_SGP, R_FAIL, String("self-test failed, code 0x") + String(st, HEX)); }
  else setResult(C_SGP, R_PASS, "self-test OK (0xD400)");
  if (!verbose) return;
  line();
  Serial.printf("SGP41: %s\n", checks[C_SGP].detail.c_str());
  Serial.println(F("  10 s conditioning, then 10 raw readings (numbers around 25000-35000 are normal;"));
  Serial.println(F("  the VOC/NOx INDEX needs the main firmware and about 1 hour to learn)."));
  uint16_t voc = 0, nox = 0;
  for (int i = 0; i < 10; i++) { sgp41.executeConditioning(0x8000, 0x6666, voc); delay(1000); }
  for (int i = 0; i < 10; i++) {
    if (sgp41.measureRawSignals(0x8000, 0x6666, voc, nox) == 0) Serial.printf("  SRAW_VOC %u   SRAW_NOX %u\n", voc, nox);
    else Serial.println(F("  read error"));
    delay(1000);
  }
}

void testIna(bool verbose) {
  Adafruit_INA219 *inas[2] = {&inaLoad, &inaSolar};
  const char *names[2] = {"Load  0x40 (USB-A breakout 5 V -> 5 V bus)", "Solar 0x41 (fuse -> (C) solar in +)"};
  int ids[2] = {C_INA_L, C_INA_S};
  uint8_t addr[2] = {0x40, 0x41};
  if (verbose) { line(); Serial.println(F("INA219 power sensors: 5 readings each")); }
  for (int k = 0; k < 2; k++) {
    if (!present(addr[k])) {
      setResult(ids[k], R_FAIL, k == 0 ? "no answer at 0x40: check the load INA219 on the power board" : "no answer at 0x41: check the solar INA219 on the power board; its two A0 pads must be joined");
      if (verbose) Serial.printf("  %s: %s\n", names[k], checks[ids[k]].detail.c_str());
      continue;
    }
    inaReady[k] = inas[k]->begin(&Wire);              // 32 V / 2 A range: fine for the 20 W panel (about 1.1 A, Voc under 26 V)
    float v = 0, mv = 0, ma = 0, mw = 0;
    for (int i = 0; i < (verbose ? 5 : 1); i++) {
      v = inas[k]->getBusVoltage_V(); mv = inas[k]->getShuntVoltage_mV();
      ma = inas[k]->getCurrent_mA(); mw = inas[k]->getPower_mW();
      if (verbose) { Serial.printf("  %s: %.2f V  %.0f mA  %.0f mW  (shunt %.2f mV)\n", names[k], v + mv / 1000, ma, mw, mv); delay(500); }
    }
    String d = String(v, 2) + " V, " + String(ma, 0) + " mA";
    if (ma < -5) setResult(ids[k], R_WARN, d + ": current negative -> VIN+ and VIN- are swapped");
    else if (k == 0 && v < 0.5) setResult(ids[k], R_WARN, d + ": no voltage yet (fine before the (C) is wired)");
    else if (k == 0 && (v < 4.6 || v > 5.4)) setResult(ids[k], R_WARN, d + ": 5 V rail out of range (4.6-5.4 V)");
    else if (k == 1 && v > 25.0) setResult(ids[k], R_FAIL, d + ": above 25 V! INA219 max is 26 V - disconnect the panel");
    else setResult(ids[k], R_PASS, d);
    if (verbose) Serial.printf("  -> %s %s\n", RES_TXT[checks[ids[k]].res], checks[ids[k]].detail.c_str());
  }
  if (verbose) Serial.println(F("  Solar reads 0 V at night or indoors: that is normal."));
}

void testGauge(bool verbose) {
  if (!present(0x36)) {
    setResult(C_GAUGE, R_FAIL, "no answer at 0x36: cells fitted? wire from the cell holder + tab to the fuel gauge?");
    if (verbose) { line(); Serial.println("MAX17048: " + checks[C_GAUGE].detail); }
    return;
  }
  gaugeReady = gauge.begin(&Wire);
  if (!gaugeReady) { setResult(C_GAUGE, R_FAIL, "answers but not a MAX17048?"); return; }
  delay(200);
  float v = gauge.cellVoltage(), pct = gauge.cellPercent();
  String d = String(v, 3) + " V, " + String(pct, 0) + " %";
  if (v < 2.9 || v > 4.25) setResult(C_GAUGE, R_WARN, d + ": cell voltage outside 2.9-4.25 V");
  else setResult(C_GAUGE, R_PASS, d);
  if (verbose) {
    line();
    Serial.printf("MAX17048 (IC version 0x%04X): %s\n", gauge.getICversion(), d.c_str());
    Serial.printf("  charge rate %.1f %%/h (positive = charging)\n", gauge.chargeRate());
    Serial.println(F("  The % is rough for the first few hours after the cells are connected; it learns."));
  }
}

void testRtc(bool verbose) {
  if (!present(0x68)) { setResult(C_RTC, R_FAIL, "no answer at 0x68: check the DS3231 on the clock board"); if (verbose) { line(); Serial.println("DS3231: " + checks[C_RTC].detail); } return; }
  rtc.begin(&Wire);
  DateTime n = rtc.now();
  char buf[32]; snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d UTC", n.year(), n.month(), n.day(), n.hour(), n.minute(), n.second());
  if (rtc.lostPower() || n.year() < 2025) setResult(C_RTC, R_WARN, String(buf) + ": time not set (normal on first use; 't' sets it)");
  else setResult(C_RTC, R_PASS, buf);
  if (verbose) {
    line();
    Serial.printf("DS3231: %s   chip temperature %.2f C\n", buf, rtc.getTemperature());
    Serial.println(F("  The main firmware sets it from the internet automatically. Fit the CR2032 so it keeps time."));
  }
}

void setRtcFromUpload() {
  line();
  if (!present(0x68)) { Serial.println(F("DS3231 not found.")); return; }
  rtc.begin(&Wire);
  DateTime ist(F(__DATE__), F(__TIME__));            // time on your PC when this sketch was compiled (IST)
  rtc.adjust(DateTime(ist.unixtime() - 19800));        // the DS3231 keeps UTC
  Serial.println(F("DS3231 set to the compile time (a minute or so behind; the main firmware corrects it online)."));
}

// ============================================================
//  UART sensors
// ============================================================
void testPms(bool verbose) {
  if (verbose) { line(); Serial.println(F("PMS5003: waking the fan, waiting up to 15 s for data ...")); }
  while (Serial2.available()) Serial2.read();
  pms.wakeUp(); delay(50); pms.activeMode();
  PMS::DATA d; int frames = 0; uint32_t start = millis(), bytes = 0;
  while (millis() - start < 15000 && frames < (verbose ? 8 : 2)) {
    if (Serial2.available()) bytes++;
    if (pms.read(d)) {
      frames++;
      if (verbose) Serial.printf("  PM1.0 %u   PM2.5 %u   PM10 %u  ug/m3\n", d.PM_AE_UG_1_0, d.PM_AE_UG_2_5, d.PM_AE_UG_10_0);
    }
    delay(2);
  }
  if (frames > 0) {
    setResult(C_PMS, R_PASS, String("data OK, PM2.5 ") + d.PM_AE_UG_2_5 + " ug/m3");
    if (verbose) {
      Serial.println(F("  Now sending SLEEP: the fan should stop within 2 s."));
      pms.sleep();
      Serial.println(F("  Fan still running? Check PMS5003 RX (pin 4) <- GPIO 17. It must sleep to save power."));
    } else pms.sleep();
  } else if (bytes > 0) {
    setResult(C_PMS, R_FAIL, "bytes arrive but no valid frame: loose or swapped TX/RX wire");
  } else {
    setResult(C_PMS, R_FAIL, "no data: 5 V on pin 1? GND on pin 2? TX (pin 5) -> GPIO 16?");
  }
  if (verbose) Serial.printf("  -> %s %s\n", RES_TXT[checks[C_PMS].res], checks[C_PMS].detail.c_str());
}

bool readCoFrame(uint8_t *f, uint32_t timeoutMs, uint32_t &bytes, int &badSum) {
  int pos = 0; uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    if (!Serial1.available()) { delay(2); continue; }
    uint8_t b = Serial1.read(); bytes++;
    if (pos == 0 && b != 0xFF) continue;
    f[pos++] = b;
    if (pos < 9) continue;
    pos = 0;
    uint8_t sum = 0; for (int i = 1; i < 8; i++) sum += f[i];
    if ((uint8_t)(~sum + 1) == f[8] && f[1] == 0x04) return true;
    badSum++;
  }
  return false;
}

void testCo(bool verbose) {
  if (verbose) { line(); Serial.println(F("ZE07-CO: listening 10 s (it sends one frame per second) ...")); }
  while (Serial1.available()) Serial1.read();
  uint8_t f[9]; uint32_t bytes = 0; int badSum = 0, good = 0; float ppm = NAN;
  uint32_t start = millis();
  while (millis() - start < (verbose ? 10000UL : 3500UL)) {
    if (readCoFrame(f, 1500, bytes, badSum)) {
      good++;
      ppm = ((f[4] << 8) | f[5]) / powf(10, f[3]);
      if (verbose) Serial.printf("  frame %02X %02X %02X %02X %02X %02X %02X %02X %02X  ->  CO %.1f ppm\n",
                                 f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], ppm);
    }
  }
  if (good) setResult(C_CO, R_PASS, String("CO ") + String(ppm, 1) + " ppm (ignore values in the first 5 min)");
  else if (bytes) setResult(C_CO, R_FAIL, String(bytes) + " bytes but " + badSum + " bad frames: noise, or another device on GPIO 4");
  else setResult(C_CO, R_FAIL, "no data: Vin (pin 15) on 5 V? GND pins 5, 14? TXD (pin 8) -> GPIO 4?");
  if (verbose) {
    Serial.printf("  -> %s %s\n", RES_TXT[checks[C_CO].res], checks[C_CO].detail.c_str());
    Serial.println(F("  Clean indoor air reads 0-2 ppm. Near a lit incense stick it should rise."));
  }
}

// ============================================================
//  Wi-Fi
// ============================================================
void testWifi(bool verbose) {
  WiFi.mode(WIFI_STA); WiFi.disconnect(); delay(100);
  if (verbose) {
    line(); Serial.printf("Wi-Fi MAC address (give this to college IT): %s\n", WiFi.macAddress().c_str());
    if (strlen(TEST_WIFI_SSID)) Serial.printf("secrets.h found: will test your network '%s'\n", TEST_WIFI_SSID);
    else Serial.println(F("No secrets.h next to hw_test.ino (or it has no WIFI_SSID): only scanning. Check the IDE shows a secrets.h tab."));
    Serial.println(F("Scanning 2.4 GHz ..."));
  }
  int n = WiFi.scanNetworks();
  int targetRssi = 0; bool enterprise = false;
  for (int i = 0; i < n; i++) {
    bool ent = WiFi.encryptionType(i) == WIFI_AUTH_WPA2_ENTERPRISE;
    if (verbose) Serial.printf("  %-32s %4d dBm  ch %2d  %s\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i),
                               ent ? "username+password (set WIFI_ENTERPRISE 1)" : WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "password");
    if (strlen(TEST_WIFI_SSID) && WiFi.SSID(i) == TEST_WIFI_SSID && (!targetRssi || WiFi.RSSI(i) > targetRssi)) { targetRssi = WiFi.RSSI(i); enterprise = ent; }
  }
  if (n <= 0) { setResult(C_WIFI, R_FAIL, "no networks found: antenna or 2.4 GHz coverage"); return; }
  if (!strlen(TEST_WIFI_SSID)) { setResult(C_WIFI, R_PASS, String(n) + " networks seen (set TEST_WIFI_SSID to test yours)"); return; }
  if (!targetRssi) { setResult(C_WIFI, R_FAIL, String("'") + TEST_WIFI_SSID + "' not seen: name must match exactly (capitals, spaces), 2.4 GHz, in range"); return; }
  String quality = targetRssi >= -67 ? "good" : targetRssi >= -75 ? "usable" : "too weak (need about -70 dBm)";
  if (enterprise) { setResult(C_WIFI, R_WARN, String(targetRssi) + " dBm, " + quality + "; needs username login: test with the main firmware"); return; }

  if (verbose) Serial.printf("Connecting to %s ...\n", TEST_WIFI_SSID);
  WiFi.begin(TEST_WIFI_SSID, TEST_WIFI_PASSWORD);
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  if (WiFi.status() != WL_CONNECTED) { setResult(C_WIFI, R_FAIL, String(targetRssi) + " dBm but could not join: password, or IT blocks unknown MACs"); return; }

  WiFiClientSecure client; client.setInsecure();
  HTTPClient http; http.setTimeout(10000);
  http.begin(client, "https://api.thingspeak.com/channels/9/feeds.json?results=1");   // ThingSpeak's public demo channel
  int code = http.GET(); http.end();
  if (code == 200) setResult(C_WIFI, R_PASS, String(WiFi.RSSI()) + " dBm (" + quality + "), ThingSpeak reachable over HTTPS");
  else setResult(C_WIFI, R_FAIL, String("joined, but ThingSpeak gave ") + code + ": a captive login page or a firewall?");
  WiFi.disconnect();
}

// ============================================================
//  Summary, live view, menu
// ============================================================
void runAll() {
  Serial.println(); line(); Serial.println(F("Running all checks (about 40 s) ...")); line();
  scanI2C(true);
  testOled(); delay(2000);                       // leave the test pattern up long enough to see
  ledStartCheck();
  oledStatus("Sensors"); testRtc(false); testSht(false); testSgp(false); testIna(false); testGauge(false);
  oledStatus("PMS 15s"); testPms(false);
  oledStatus("CO"); testCo(false);
  oledStatus("Wi-Fi"); testWifi(false);

  Serial.println(); line(); Serial.println(F("SUMMARY")); line();
  int pass = 0;
  for (int i = 0; i < C_COUNT; i++) {
    Serial.printf("%s %-18s %s\n", RES_TXT[checks[i].res], checks[i].name, checks[i].detail.c_str());
    if (checks[i].res == R_PASS) pass++;
  }
  line();
  Serial.printf("%d of %d checks passed. Fix FAILs from the top: a bus fault hides everything below it.\n", pass, C_COUNT);
  Serial.println(F("Then test outputs by eye: 'l' status LEDs, 'b' buzzer.  'h' shows all commands."));

  if (hasOled) {
    display.clearDisplay(); display.setTextSize(1); display.setTextColor(SSD1306_WHITE); display.setCursor(0, 0);
    display.printf("HW test %d/%d pass\n", pass, C_COUNT);
    const char *s[] = {"--", "ok", "??", "XX"};
    display.printf("Bus %s OLED %s RTC %s\n", s[checks[C_BUS].res], s[checks[C_OLED].res], s[checks[C_RTC].res]);
    display.printf("SHT %s SGP %s Gauge %s\n", s[checks[C_SHT].res], s[checks[C_SGP].res], s[checks[C_GAUGE].res]);
    display.printf("INA L %s S %s\n", s[checks[C_INA_L].res], s[checks[C_INA_S].res]);
    display.printf("PMS %s  CO %s\n", s[checks[C_PMS].res], s[checks[C_CO].res]);
    display.printf("WiFi %s\n", s[checks[C_WIFI].res]);
    display.printf("Start %u: %s\n", (unsigned)startCount, resetText());
    display.print(WiFi.macAddress());
    display.display();
    oledHoldUntil = millis() + 10000;
  }
}

// OLED power page: lets you check the power path with no laptop connected
void powerPage() {
  if (!hasOled || (int32_t)(millis() - oledHoldUntil) < 0 || millis() - lastPowerPage < 2000) return;
  lastPowerPage = millis();
  if (!inaReady[0] && present(0x40)) inaReady[0] = inaLoad.begin(&Wire);    // modules wired since the last check
  if (!inaReady[1] && present(0x41)) inaReady[1] = inaSolar.begin(&Wire);
  if (!gaugeReady && present(0x36)) gaugeReady = gauge.begin(&Wire);
  unsigned s = millis() / 1000;
  display.clearDisplay(); display.setTextSize(1); display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);  display.printf("POWER #%u up %02u:%02u:%02u", (unsigned)startCount % 10, s / 3600, (s / 60) % 60, s % 60);
  display.setCursor(0, 18);
  if (inaReady[0] && present(0x40)) {
    float v = inaLoad.getBusVoltage_V(), ma = inaLoad.getCurrent_mA();
    if (v > 0.5 && (isnan(lowestBus) || v < lowestBus)) lowestBus = v;
    display.printf("5V bus %.2fV %4.0fmA\n", v, ma);
    if (isnan(lowestBus)) display.print("  lowest --\n"); else display.printf("  lowest %.2fV\n", lowestBus);
  } else display.print("5V bus: no 0x40\n\n");
  display.setCursor(0, 38);
  if (inaReady[1] && present(0x41)) display.printf("Solar  %.2fV %5.2fW\n", inaSolar.getBusVoltage_V(), inaSolar.getPower_mW() / 1000);
  else display.print("Solar: no 0x41\n");
  display.setCursor(0, 50);
  if (gaugeReady && present(0x36)) display.printf("Batt   %.2fV %3.0f%%", gauge.cellVoltage(), gauge.cellPercent());
  else display.print("Batt: no 0x36");
  display.display();
}

void liveTick() {
  if (!liveView || millis() - lastLive < 2000) return;
  lastLive = millis();
  float t = NAN, h = NAN;
  if (shtReady && present(0x44)) sht4x.measureHighPrecision(t, h);
  PMS::DATA d; bool pmsOk = false;
  while (Serial2.available()) if (pms.read(d)) pmsOk = true;
  uint8_t f[9]; uint32_t bytes = 0; int bad = 0; float co = NAN;
  if (readCoFrame(f, 1200, bytes, bad)) co = ((f[4] << 8) | f[5]) / powf(10, f[3]);
  Serial.printf("T %s C  RH %s %%  PM2.5 %s  PM10 %s  CO %s ppm  Load %s W  Solar %s W  Batt %s V\n",
                isnan(t) ? "--" : String(t, 1).c_str(), isnan(h) ? "--" : String(h, 0).c_str(),
                pmsOk ? String(d.PM_AE_UG_2_5).c_str() : "--", pmsOk ? String(d.PM_AE_UG_10_0).c_str() : "--",
                isnan(co) ? "--" : String(co, 1).c_str(),
                inaReady[0] && present(0x40) ? String(inaLoad.getPower_mW() / 1000, 2).c_str() : "--",
                inaReady[1] && present(0x41) ? String(inaSolar.getPower_mW() / 1000, 2).c_str() : "--",
                gaugeReady && present(0x36) ? String(gauge.cellVoltage(), 2).c_str() : "--");
}

void help() {
  Serial.println();
  line();
  Serial.println(F("Air Quality Monitor - hardware test.  Type a letter, then Enter:"));
  Serial.println(F("  a  all checks + summary          i  I2C bus and address scan"));
  Serial.println(F("  w  Wi-Fi scan (+ connect test)   o  OLED test pattern"));
  Serial.println(F("  l  status LEDs                   b  buzzer"));
  Serial.println(F("  s  SHT40   g  SGP41   p  PMS5003   c  ZE07-CO"));
  Serial.println(F("  n  INA219 x2   m  MAX17048   r  DS3231   t  set DS3231 to upload time"));
  Serial.println(F("  v  live view on/off (all readings every 2 s)"));
  Serial.println(F("  The OLED shows a power page (5 V bus, solar, battery) between tests."));
  line();
}

void setup() {
  rgbLedWrite(48, 0, 0, 0);   // the S3 board's own RGB LED (GPIO 48, or 38 on v1.1 boards) can light
  rgbLedWrite(38, 0, 0, 0);   // white at power-up and wastes about 40 mA: switch it off
  if (esp_reset_reason() == ESP_RST_POWERON) startCount = 0;
  startCount++;
  Serial.begin(115200);
  delay(1500);
  Serial.printf("\nStart %u since power-on, last reset: %s\n", (unsigned)startCount, resetText());
  pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW);
  allLeds(0, 0, 0);
  Wire.begin(PIN_SDA, PIN_SCL, 100000);
  Serial2.begin(9600, SERIAL_8N1, PIN_PMS_RX, PIN_PMS_TX);
  Serial1.begin(9600, SERIAL_8N1, PIN_CO_RX, PIN_CO_TX);
  gpio_pullup_en((gpio_num_t)PIN_PMS_RX);       // hold the RX lines idle-high so an unconnected
  gpio_pullup_en((gpio_num_t)PIN_CO_RX);        // sensor reads as "no data", not as noise
  help();
  runAll();
  help();
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r' || c == ' ') return;
    switch (c) {
      case 'a': runAll(); break;
      case 'i': scanI2C(true); break;
      case 'w': testWifi(true); line(); Serial.printf("Wi-Fi: %s %s\n", RES_TXT[checks[C_WIFI].res], checks[C_WIFI].detail.c_str()); break;
      case 'o': testOled(); break;
      case 'l': testLed(); break;
      case 'b': testBuzzer(); break;
      case 's': testSht(true); break;
      case 'g': testSgp(true); break;
      case 'p': testPms(true); break;
      case 'c': testCo(true); break;
      case 'n': testIna(true); break;
      case 'm': testGauge(true); break;
      case 'r': testRtc(true); break;
      case 't': setRtcFromUpload(); testRtc(true); break;
      case 'v':
        liveView = !liveView;
        if (liveView) {
          testSht(false); testIna(false); testGauge(false);   // start whichever modules are connected now
          pms.wakeUp(); pms.activeMode(); Serial.println(F("Live view ON ('v' again to stop; PMS fan runs)"));
        }
        else { pms.sleep(); Serial.println(F("Live view OFF")); }
        break;
      case 'h': case '?': help(); break;
      default: Serial.printf("Unknown command '%c' - 'h' for the menu\n", c);
    }
  }
  liveTick();
  powerPage();
  delay(5);
}
