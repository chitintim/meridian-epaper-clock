// Tiny 1-bit bitmap font format shared by firmware and the host renderer.
#pragma once
#include <stdint.h>
#include <string>

namespace eink {

struct GlyphRec {
  uint32_t off;    // byte offset into Font::bits
  uint16_t w, h;   // bitmap size in pixels (rows are byte-aligned, MSB first, 1 = ink)
  int16_t xo;      // pen x -> left edge of the bitmap
  int16_t yo;      // baseline -> TOP edge of the bitmap, positive = above the baseline
  uint16_t adv;    // pen advance in pixels
};

struct Font {
  const char* name;
  int size;                // nominal pixel size
  int ascent, descent;     // line box: baseline is `ascent` px below the top; lineHeight = ascent + descent
  int count;
  const uint32_t* cps;     // sorted code points
  const GlyphRec* glyphs;  // parallel to cps
  const uint8_t* bits;
  const Font* fallback;    // looked up for code points this font lacks (may be null)
  int lineHeight() const { return ascent + descent; }
};

// Decodes the next UTF-8 code point; advances `s`. Returns 0 at the end of the string. Invalid bytes become U+FFFD.
uint32_t nextCodepoint(const char*& s);
// Finds a glyph (following the fallback chain); *owner receives the font that holds it. nullptr when missing everywhere.
const GlyphRec* findGlyph(const Font& f, uint32_t cp, const Font** owner = nullptr);
bool hasGlyph(const Font& f, uint32_t cp);
int advanceOf(const Font& f, uint32_t cp);                  // 0 when missing
int textWidth(const Font& f, const std::string& utf8);       // sum of advances
// First code point of `utf8` that no font in the chain can draw, or 0.
uint32_t firstMissing(const Font& f, const std::string& utf8);

}  // namespace eink
