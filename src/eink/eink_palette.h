#pragma once
#include <stdint.h>

namespace eink {

enum Color : uint8_t { Black = 0, White = 1, Red = 2, Green = 3, Blue = 4, Yellow = 5, kColorCount = 6 };
struct Rgb { uint8_t r, g, b; };
constexpr Rgb kPaletteRgb[kColorCount] = {{0, 0, 0}, {255, 255, 255}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}};
constexpr int kPigmentLuma[kColorCount] = {20, 800, 120, 180, 100, 550};
constexpr int contrastX100(Color a, Color b) {
  return (kPigmentLuma[a] > kPigmentLuma[b] ? (kPigmentLuma[a] + 50) * 100 / (kPigmentLuma[b] + 50) : (kPigmentLuma[b] + 50) * 100 / (kPigmentLuma[a] + 50));
}
enum class Profile : uint8_t { Color6 = 0, Mono = 1 };
constexpr Color monoInk(Color c) { return c == Black || c == Red || c == Green || c == Blue ? Black : White; }
enum class FillPattern : uint8_t { Solid = 0, Amber25, Amber37, Amber50 };
inline bool amberIsRed(FillPattern f, int x, int y) {
  static const uint8_t bayer4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  switch (f) {
    case FillPattern::Amber25: return (x & 1) == 0 && (y & 1) == 0;
    case FillPattern::Amber37: return bayer4[y & 3][x & 3] < 6;
    case FillPattern::Amber50: return ((x + y) & 1) != 0;
    default: return false;
  }
}

}  // namespace eink
