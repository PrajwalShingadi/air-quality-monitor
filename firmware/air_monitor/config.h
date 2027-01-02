// ============================================================
//  config.h  -  every setting you need to change is in this file
// ============================================================
#pragma once

// ---------- Wi-Fi and ThingSpeak keys ----------
// They live in secrets.h, which git ignores, so they can never end up on GitHub.
// First time: copy secrets.example.h to secrets.h in this folder and fill it in.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "secrets.h not found: copy secrets.example.h to secrets.h and fill it in (building with placeholders)"
#include "secrets.example.h"
#endif

// ---------- Timing ----------
#define READING_INTERVAL_S     300    // one reading every 5 minutes, on the clock (:00, :05 ...)
#define PMS_WAKE_BEFORE_S       40    // PMS7003 fan starts 40 s before each reading
#define PMS_SETTLE_S            30    // ... and its first 30 s of data are discarded
#define CO_WARMUP_S            300    // ZE07-CO readings ignored for 5 min after power-up

// ---------- Calibration (fill in after section 5) ----------
// PM correction from co-location with a CPCB station (calibrate_pm.py prints these):
// corrected = A * raw + B * humidity(%) + C      (defaults = no correction)
#define PM25_A       1.0
#define PM25_B_RH    0.0
#define PM25_C       0.0
#define PM10_A       1.0
#define PM10_B_RH    0.0
#define PM10_C       0.0
// ZE07-CO zero offset vs the CPCB station (calibrate_pm.py prints it, section 5)
#define CO_OFFSET_PPM  0.0

// ---------- Outputs ----------
// Status LEDs: 4 LEDs cut from a 5 V strip (WS2812B type), one data wire from GPIO 10.
// LED 1-3 show the air quality colour, LED 4 the battery.
#define LED_BRIGHTNESS_DAY  150     // 0-255, by day, so the colour shows outdoors
#define LED_BRIGHTNESS_DIM   40     // early morning and evening, or when the battery is low
#define DAY_START_HOUR        7     // bright from 07:00 ...
#define DAY_END_HOUR         18     // ... to 18:00 (IST)
#define BATT_GOOD_PCT        50     // battery LED: green from 50 % up, yellow below ...
#define BATT_LOW_PCT         20     // ... red below 20 %
#define NIGHT_START_HOUR     22     // screen, LEDs and buzzer off from 22:00 ...
#define NIGHT_END_HOUR        6     // ... to 06:00 (IST)
#define TZ_OFFSET_S       19800     // IST = UTC + 5:30

// ---------- Offline storage ----------
#define QUEUE_MAX_BYTES  550000     // per queue file; about 4 weeks offline. Two queues plus the
                                    // copy made while uploading must fit the 2 MB SPIFFS partition
#define UPLOAD_BATCH         60     // readings per ThingSpeak bulk upload
