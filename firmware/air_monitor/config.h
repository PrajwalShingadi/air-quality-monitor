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
#define LED_STRIP             1     // 1 = one LED cut from a 5 V strip (+5V, DI, GND), DI on GPIO 10
                                    // 0 = 4-leg common-cathode LED on GPIO 10, 11, 12
#define LED_BRIGHTNESS       60     // RGB LED, 0-255
#define NIGHT_START_HOUR     22     // screen, LED and buzzer off from 22:00 ...
#define NIGHT_END_HOUR        6     // ... to 06:00 (IST)
#define TZ_OFFSET_S       19800     // IST = UTC + 5:30

// ---------- Offline storage ----------
#define QUEUE_MAX_BYTES  550000     // per queue file; about 4 weeks offline. Two queues plus the
                                    // copy made while uploading must fit the 2 MB SPIFFS partition
#define UPLOAD_BATCH         60     // readings per ThingSpeak bulk upload
