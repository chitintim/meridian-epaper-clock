#include "eink_font.h"

namespace eink {

uint32_t nextCodepoint(const char*& s) {
  const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
  if (!*p) return 0;
  uint32_t cp;
  int n;
  if (*p < 0x80) { cp = *p; n = 1; }
  else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; n = 2; }
  else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; n = 3; }
  else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; n = 4; }
  else { s += 1; return 0xFFFD; }
  for (int i = 1; i < n; i++) {
    if ((p[i] & 0xC0) != 0x80) { s += i; return 0xFFFD; }
    cp = (cp << 6) | (p[i] & 0x3F);
  }
  s += n;
  return cp;
}

const GlyphRec* findGlyph(const Font& f, uint32_t cp, const Font** owner) {
  for (const Font* cur = &f; cur; cur = cur->fallback) {
    int lo = 0, hi = cur->count - 1;
    while (lo <= hi) {
      const int mid = (lo + hi) / 2;
      if (cur->cps[mid] == cp) {
        if (owner) *owner = cur;
        return &cur->glyphs[mid];
      }
      if (cur->cps[mid] < cp) lo = mid + 1; else hi = mid - 1;
    }
  }
  return nullptr;
}

bool hasGlyph(const Font& f, uint32_t cp) { return findGlyph(f, cp) != nullptr; }

int advanceOf(const Font& f, uint32_t cp) {
  const GlyphRec* g = findGlyph(f, cp);
  return g ? g->adv : 0;
}

int textWidth(const Font& f, const std::string& utf8) {
  int w = 0;
  const char* s = utf8.c_str();
  while (uint32_t cp = nextCodepoint(s)) w += advanceOf(f, cp);
  return w;
}

uint32_t firstMissing(const Font& f, const std::string& utf8) {
  const char* s = utf8.c_str();
  while (uint32_t cp = nextCodepoint(s))
    if (cp != '\n' && !hasGlyph(f, cp)) return cp;
  return 0;
}

}  // namespace eink
