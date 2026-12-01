// Software rasteriser for an eink::Scene: writes palette indices (eink::Color) for a band of rows. Pure C++17, host-testable.
// The firmware calls it once per GxEPD2 page; flat colours only, no dithering, no anti-aliasing (text bitmaps are 1 bit).
#pragma once
#include <stdint.h>
#include "eink_layout.h"

namespace eink {

// Renders rows [y0, y1) of the scene into `out` (kWidth * (y1 - y0) bytes, one Color per pixel; initialised to White first).
void rasterBand(const Scene& scene, int y0, int y1, uint8_t* out, Profile profile = Profile::Color6);

}  // namespace eink
