#include "eink_raster.h"
#include <string.h>
#include <algorithm>

namespace eink {
namespace {

struct Band {
  uint8_t* px; int y0, y1;
  bool mono = false;
  Color ink(Color c) const { return mono ? monoInk(c) : c; }
  void set(int x, int y, Color c) {
    if (x < 0 || x >= kWidth || y < y0 || y >= y1) return;
    px[(y - y0) * kWidth + x] = ink(c);
  }
  void rect(int x, int y, int w, int h, Color c0) {
    const Color c = ink(c0);
    const int xa = std::max(0, x), xb = std::min(kWidth, x + w);
    const int ya = std::max(y0, y), yb = std::min(y1, y + h);
    for (int yy = ya; yy < yb; yy++) memset(px + (yy - y0) * kWidth + xa, c, xb > xa ? xb - xa : 0);
  }
  // Amber: `base` (yellow) with the minor ink (red) dithered in; the pattern is anchored to SCREEN coordinates, so neighbouring bands match.
  void amber(int x, int y, int w, int h, Color base, FillPattern p) {
    const int xa = std::max(0, x), xb = std::min(kWidth, x + w);
    const int ya = std::max(y0, y), yb = std::min(y1, y + h);
    for (int yy = ya; yy < yb; yy++) {
      uint8_t* row = px + (yy - y0) * kWidth;
      for (int xx = xa; xx < xb; xx++) row[xx] = ink(amberIsRed(p, xx, yy) ? Red : base);
    }
  }
};

void thickLine(Band& b, const Item& it0) {
  Item it = it0;
  if (b.mono && strstr(it0.tag, ".check")) it.color = White;           // the check mark sits on the black can-take block: white

  const double hx = it.thick / 2.0;
  const double dx = it.x1 - it.x0, dy = it.y1 - it.y0;
  const double len2 = dx * dx + dy * dy;
  const int xa = it.r.x, xb = it.r.right(), ya = std::max(b.y0, it.r.y), yb = std::min(b.y1, it.r.bottom());
  for (int y = ya; y < yb; y++)
    for (int x = xa; x < xb; x++) {
      const double px = x + 0.5 - it.x0, py = y + 0.5 - it.y0;
      double t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
      t = std::min(1.0, std::max(0.0, t));
      const double ex = px - t * dx, ey = py - t * dy;
      if (ex * ex + ey * ey <= hx * hx) b.set(x, y, it.color);
    }
}

void disc(Band& b, const Item& it) {
  const double r = it.rad;
  for (int y = std::max(b.y0, it.cy - it.rad); y < std::min(b.y1, it.cy + it.rad); y++)
    for (int x = it.cx - it.rad; x < it.cx + it.rad; x++) {
      const double ex = x + 0.5 - it.cx, ey = y + 0.5 - it.cy;
      if (ex * ex + ey * ey <= r * r) b.set(x, y, it.color);
    }
}

void qr(Band& b, const Item& it) {
  b.rect(it.r.x, it.r.y, it.r.w, it.r.h, White);                         // quiet zone
  const int ox = it.r.x + it.qrQuiet, oy = it.r.y + it.qrQuiet;
  for (int my = 0; my < it.qr.n; my++) {
    const int y = oy + my * it.qrPx;
    if (y + it.qrPx <= b.y0 || y >= b.y1) continue;
    for (int mx = 0; mx < it.qr.n;) {                                      // runs of dark modules in one rectangle
      if (!it.qr.at(mx, my)) { mx++; continue; }
      int e = mx + 1;
      while (e < it.qr.n && it.qr.at(e, my)) e++;
      b.rect(ox + mx * it.qrPx, y, (e - mx) * it.qrPx, it.qrPx, Black);
      mx = e;
    }
  }
}

// Text with an optional clipped halo around each glyph.
void text(Band& b, const Item& it) {
  const Font& f = *it.font;
  const int baseline = it.r.y + f.ascent;
  const int rad = it.haloRad;
  for (int pass = rad > 0 ? 0 : 1; pass < 2; pass++) {
    int pen = it.r.x;
    const char* s = it.text.c_str();
    while (uint32_t cp = nextCodepoint(s)) {
      const Font* owner = nullptr;
      const GlyphRec* g = findGlyph(f, cp, &owner);
      if (!g) continue;
      if (g->w && g->h) {
        const int gx = pen + g->xo, gy = baseline - g->yo;
        const int rowBytes = (g->w + 7) / 8;
        for (int row = 0; row < g->h; row++) {
          const int y = gy + row;
          if (y + rad < b.y0 || y - rad >= b.y1) continue;
          const uint8_t* bits = owner->bits + g->off + row * rowBytes;
          for (int col = 0; col < g->w; col++) {
            if (!(bits[col >> 3] & (0x80 >> (col & 7)))) continue;
            if (pass == 1) { b.set(gx + col, y, it.color); continue; }
            for (int dy = -rad; dy <= rad; dy++)
              for (int dx = -rad; dx <= rad; dx++) {
                const int xx = gx + col + dx, yy = y + dy;
                if (xx >= it.clip.x && xx < it.clip.right() && yy >= it.clip.y && yy < it.clip.bottom()) b.set(xx, yy, Yellow);
              }
          }
        }
      }
      pen += g->adv;
    }
  }
}

}  // namespace

void rasterBand(const Scene& scene, int y0, int y1, uint8_t* out, Profile profile) {
  Band b{out, y0, y1};
  b.mono = profile == Profile::Mono;
  memset(out, White, static_cast<size_t>(kWidth) * (y1 - y0));
  for (const Item& it : scene.items) {
    const int bottom = it.kind == Kind::Text ? it.r.y + it.font->lineHeight() : it.r.bottom();   // a text item may declare a tighter ink box: raster by the line box
    if (bottom + it.haloRad <= y0 || it.r.y - it.haloRad >= y1) continue;
    switch (it.kind) {
      case Kind::Fill:
        if (it.pattern != FillPattern::Solid) b.amber(it.r.x, it.r.y, it.r.w, it.r.h, it.color, it.pattern);
        else b.rect(it.r.x, it.r.y, it.r.w, it.r.h, it.color);
        break;
      case Kind::Stroke:
        b.rect(it.r.x, it.r.y, it.r.w, it.thick, it.color);
        b.rect(it.r.x, it.r.bottom() - it.thick, it.r.w, it.thick, it.color);
        b.rect(it.r.x, it.r.y, it.thick, it.r.h, it.color);
        b.rect(it.r.right() - it.thick, it.r.y, it.thick, it.r.h, it.color);
        break;
      case Kind::Line: thickLine(b, it); break;
      case Kind::Disc: disc(b, it); break;
      case Kind::Text: text(b, it); break;
      case Kind::Qr: qr(b, it); break;
    }
  }
}

}  // namespace eink
