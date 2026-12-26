// ============================================================
//  aqi.h  -  CPCB National AQI sub-index calculation
//  Breakpoints: CPCB National Air Quality Index (2014)
//  PM2.5 and PM10 in ug/m3, CO in mg/m3
// ============================================================
#pragma once

// Linear interpolation between two breakpoints
inline float lerpIndex(float c, float cLo, float cHi, float iLo, float iHi) {
  return iLo + (c - cLo) * (iHi - iLo) / (cHi - cLo);
}

inline float capAQI(float a) { return a < 0 ? 0 : (a > 500 ? 500 : a); }

// PM2.5 (24-h breakpoints): 0-30, 30-60, 60-90, 90-120, 120-250, 250+
inline float subIndexPM25(float x) {
  if (x <= 30)  return capAQI(lerpIndex(x,   0,  30,   0,  50));
  if (x <= 60)  return capAQI(lerpIndex(x,  30,  60,  50, 100));
  if (x <= 90)  return capAQI(lerpIndex(x,  60,  90, 100, 200));
  if (x <= 120) return capAQI(lerpIndex(x,  90, 120, 200, 300));
  if (x <= 250) return capAQI(lerpIndex(x, 120, 250, 300, 400));
  return capAQI(lerpIndex(x, 250, 380, 400, 500));
}

// PM10 (24-h breakpoints): 0-50, 50-100, 100-250, 250-350, 350-430, 430+
inline float subIndexPM10(float x) {
  if (x <= 100) return capAQI(x);                      // 1:1 up to 100
  if (x <= 250) return capAQI(lerpIndex(x, 100, 250, 100, 200));
  if (x <= 350) return capAQI(lerpIndex(x, 250, 350, 200, 300));
  if (x <= 430) return capAQI(lerpIndex(x, 350, 430, 300, 400));
  return capAQI(lerpIndex(x, 430, 510, 400, 500));
}

// CO (8-h breakpoints, mg/m3): 0-1, 1-2, 2-10, 10-17, 17-34, 34+
inline float subIndexCO(float mg) {
  if (mg <= 1)  return capAQI(lerpIndex(mg,  0,  1,   0,  50));
  if (mg <= 2)  return capAQI(lerpIndex(mg,  1,  2,  50, 100));
  if (mg <= 10) return capAQI(lerpIndex(mg,  2, 10, 100, 200));
  if (mg <= 17) return capAQI(lerpIndex(mg, 10, 17, 200, 300));
  if (mg <= 34) return capAQI(lerpIndex(mg, 17, 34, 300, 400));
  return capAQI(lerpIndex(mg, 34, 51, 400, 500));
}

// CO ppm -> mg/m3 at 25 C and 1 atm (molar mass 28.01 g/mol, molar volume 24.45 L)
inline float coPpmToMg(float ppm) { return ppm * 28.01f / 24.45f; }

// 0 Good, 1 Satisfactory, 2 Moderate, 3 Poor, 4 Very Poor, 5 Severe
inline int aqiCategory(float aqi) {
  if (aqi <= 50)  return 0;
  if (aqi <= 100) return 1;
  if (aqi <= 200) return 2;
  if (aqi <= 300) return 3;
  if (aqi <= 400) return 4;
  return 5;
}

inline const char* aqiCategoryName(int c) {
  static const char* names[] = {"Good", "Satisfactory", "Moderate",
                                "Poor", "Very Poor", "Severe"};
  return (c >= 0 && c <= 5) ? names[c] : "--";
}
