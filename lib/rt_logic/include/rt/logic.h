#pragma once
#include <stdint.h>

namespace rt {

struct BatPoint { int mv; int pct; };
static const BatPoint kBatCurve[] = {{4200, 100}, {4100, 88}, {4000, 74}, {3900, 58}, {3800, 40}, {3700, 25}, {3600, 12}, {3500, 6}, {3400, 3}, {3300, 0}};
inline int batteryPctFromMv(int mv) {
  const int n = (int)(sizeof(kBatCurve) / sizeof(kBatCurve[0]));
  if (mv >= kBatCurve[0].mv) return 100;
  if (mv <= kBatCurve[n - 1].mv) return 0;
  for (int i = 0; i + 1 < n; i++) {
    const BatPoint& a = kBatCurve[i]; const BatPoint& b = kBatCurve[i + 1];
    if (mv <= a.mv && mv >= b.mv) return b.pct + (a.pct - b.pct) * (mv - b.mv) / (a.mv - b.mv);
  }
  return 0;
}
inline int batteryDisplayPct(int pct) { return pct <= 0 ? 0 : pct >= 100 ? 100 : ((pct + 2) / 5) * 5; }
inline int batteryMvFromPinMv(int pinMv) { return pinMv * 2; }
inline int medianOf(const int* v, int n) {
  int t[16]; if (n > 16) n = 16;
  for (int i = 0; i < n; i++) t[i] = v[i];
  for (int i = 1; i < n; i++) for (int j = i; j > 0 && t[j - 1] > t[j]; j--) { int x = t[j]; t[j] = t[j - 1]; t[j - 1] = x; }
  if (!n) return 0;
  return (n & 1) ? t[n / 2] : (t[n / 2 - 1] + t[n / 2]) / 2;
}

enum class KeyEv : uint8_t { None = 0, K2Short, K1Short, GShort, GLong2, G3, G5, Both5 };
class KeyMachine {
 public:
  static const uint32_t kDebounceMs = 30, kWhiteLongMs = 1500, kGreenLongMs = 2000, kGreen3Ms = 3000, kGreen5Ms = 5000, kBothMs = 5000, kStuckMs = 15000;
  void begin(uint32_t nowMs, bool k0, bool k1, bool k2, uint8_t wakeMask) {
    const bool lv[3] = {k0, k1, k2}; int downN = 0;
    for (int i = 0; i < 3; i++) {
      raw_[i] = stable_[i] = lv[i]; rawChange_[i] = pressMs_[i] = nowMs;
      needRelease_[i] = tainted_[i] = false; fired_[i] = 0;
      if (lv[i]) { downN++; if (!((wakeMask >> i) & 1)) needRelease_[i] = true; }
    }
    if (downN > 1) for (int i = 0; i < 3; i++) if (lv[i]) tainted_[i] = true;
    if (lv[1] && lv[2] && !lv[0] && (wakeMask & 0b110)) { needRelease_[1] = needRelease_[2] = false; pressMs_[1] = pressMs_[2] = 0; }
    bothFired_ = false;
  }
  KeyEv update(uint32_t nowMs, bool k0, bool k1, bool k2) {
    const bool lv[3] = {k0, k1, k2};
    for (int i = 0; i < 3; i++) {
      if (lv[i] != raw_[i]) { raw_[i] = lv[i]; rawChange_[i] = nowMs; }
      if (raw_[i] != stable_[i] && nowMs - rawChange_[i] >= kDebounceMs) {
        stable_[i] = raw_[i];
        if (stable_[i]) {
          pressMs_[i] = nowMs; fired_[i] = 0; tainted_[i] = false;
          for (int j = 0; j < 3; j++) if (j != i && stable_[j]) tainted_[i] = tainted_[j] = true;
        } else {
          const bool wasHeldOver = needRelease_[i]; needRelease_[i] = false;
          if (i != 0) bothFired_ = false;
          if (!wasHeldOver && !tainted_[i]) {
            const uint32_t held = nowMs - pressMs_[i];
            if (held < kStuckMs) {
              if (i == 0 && held < kGreenLongMs && fired_[0] == 0) return KeyEv::GShort;
              if (i == 1 && held < kWhiteLongMs) return KeyEv::K1Short;
              if (i == 2 && held < kWhiteLongMs) return KeyEv::K2Short;
            }
          }
        }
      }
    }
    if (stable_[0] && !needRelease_[0] && !tainted_[0]) {
      const uint32_t held = nowMs - pressMs_[0];
      if (held >= kStuckMs) fired_[0] = 7;
      else if (held >= kGreenLongMs && !(fired_[0] & 1)) { fired_[0] |= 1; return KeyEv::GLong2; }
      else if (held >= kGreen3Ms && !(fired_[0] & 2)) { fired_[0] |= 2; return KeyEv::G3; }
      else if (held >= kGreen5Ms && !(fired_[0] & 4)) { fired_[0] |= 4; return KeyEv::G5; }
    }
    if (stable_[1] && stable_[2] && !stable_[0] && !bothFired_ && !needRelease_[1] && !needRelease_[2]) {
      const uint32_t since = pressMs_[1] > pressMs_[2] ? pressMs_[1] : pressMs_[2];
      if (nowMs - since >= kBothMs && nowMs - since < kStuckMs) { bothFired_ = true; return KeyEv::Both5; }
    }
    return KeyEv::None;
  }
  bool anyDown() const { return stable_[0] || stable_[1] || stable_[2]; }
 private:
  bool raw_[3], stable_[3], needRelease_[3], tainted_[3], bothFired_ = false;
  uint8_t fired_[3];
  uint32_t rawChange_[3], pressMs_[3];
};

}  // namespace rt
