// Sensirion SHT4x (the reTerminal E1001's onboard temperature / humidity sensor, I2C 0x44): the measurement command, the CRC and the sensor's own conversion. Pure functions, host-tested.
// A configurable temperature offset compensates for heat from the device electronics.
#pragma once
#include <stdint.h>

namespace rt {
namespace sht4x {

constexpr uint8_t kAddr = 0x44;
constexpr uint8_t kCmdMeasureHighPrecision = 0xFD;     // T + RH, high repeatability, 8.3 ms typical (10 ms is safe)
constexpr uint32_t kMeasureGapUs = 10000;

// CRC-8 of the data sheet: polynomial 0x31, initial value 0xFF, no reflection, no final XOR (0xBE 0xEF -> 0x92).
inline uint8_t crc8(const uint8_t* d, int n) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
  }
  return crc;
}

struct Reading {
  bool ok = false;
  int tenthC = 0;          // temperature in tenths of a degree, the offset applied
  int rawTenthC = 0;       // as the sensor says
  int rhPct = 0;           // 0..100
  int64_t epoch = 0;       // when this reading was taken (used only by the last-good cache)
};

inline int roundTenths(float v) { return (int)(v >= 0 ? v + 0.5f : v - 0.5f); }

// The six bytes of a measurement: T (2 bytes + CRC), RH (2 bytes + CRC). T = -45 + 175 * S / 65535 degrees C, RH = -6 + 125 * S / 65535 percent (clamped to 0..100, as the data sheet says).
// `offsetTenths` is ADDED to the temperature: the unit's own electronics warm the sensor, so a measured bias is cancelled with a negative value (`set tempoffset -0.5` shows 0.5 degrees less).
inline Reading decode(const uint8_t b[6], int offsetTenths = 0) {
  Reading r;
  if (crc8(b, 2) != b[2] || crc8(b + 3, 2) != b[5]) return r;
  const uint32_t st = (uint32_t)b[0] << 8 | b[1], sh = (uint32_t)b[3] << 8 | b[4];
  const float t = -45.0f + 175.0f * (float)st / 65535.0f;
  float rh = -6.0f + 125.0f * (float)sh / 65535.0f;
  if (rh < 0) rh = 0;
  if (rh > 100) rh = 100;
  if (t < -40.0f || t > 125.0f) return r;                 // outside the sensor's range: not a reading
  r.rawTenthC = roundTenths(t * 10.0f);
  r.tenthC = r.rawTenthC + offsetTenths;
  r.rhPct = (int)(rh + 0.5f);
  r.ok = true;
  return r;
}

// Whole degrees for the screen (22.4 -> 22, 22.5 -> 23, -0.4 -> 0: never "-0").
inline int wholeDegrees(int tenthC) {
  const int a = tenthC < 0 ? -tenthC : tenthC;
  const int w = (a + 5) / 10;
  return tenthC < 0 && w != 0 ? -w : w;
}

constexpr int64_t kLastGoodMaxAgeSec = 7 * 3600;
inline Reading lastGood(const Reading& fresh, const Reading& cached, int64_t now) {
  if (fresh.ok) return fresh;
  const int64_t age = now - cached.epoch;
  if (cached.ok && cached.epoch > 0 && age >= -120 && age <= kLastGoodMaxAgeSec) return cached;
  return Reading();
}

}  // namespace sht4x
}  // namespace rt
