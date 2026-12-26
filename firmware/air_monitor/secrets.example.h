// ============================================================
//  secrets.example.h  -  template. Copy this file to secrets.h in the same folder,
//  then put your real values in secrets.h. git ignores secrets.h, so your keys
//  stay on your computer and on the ESP32 only. Never paste keys into chat or GitHub.
// ============================================================
#pragma once

// ---------- Wi-Fi (2.4 GHz) ----------
// Normal password-only network (WPA2-Personal), e.g. an IoT network from college IT:
#define WIFI_SSID          "your-wifi-name"
#define WIFI_PASSWORD      "your-wifi-password"
// Campus network that asks for a username AND password (WPA2-Enterprise / PEAP):
// set WIFI_ENTERPRISE to 1 and fill these in (WIFI_PASSWORD is then ignored)
#define WIFI_ENTERPRISE    0
#define EAP_IDENTITY       "your-college-username"
#define EAP_USERNAME       "your-college-username"
#define EAP_PASSWORD       "your-college-password"

// ---------- ThingSpeak ----------
#define TS_AIR_CHANNEL_ID      "0000000"            // Channel 1: AQM air data
#define TS_AIR_WRITE_KEY       "XXXXXXXXXXXXXXXX"
#define TS_HEALTH_CHANNEL_ID   "0000000"            // Channel 3: AQM device health
#define TS_HEALTH_WRITE_KEY    "XXXXXXXXXXXXXXXX"

