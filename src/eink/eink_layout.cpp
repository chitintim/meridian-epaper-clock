#include "eink_layout.h"
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include "fonts/eink_fonts.h"
#include "mc/wifi_qr.h"

namespace eink {
namespace {

struct B {
  Scene s;
  int add(const Item& it) { s.items.push_back(it); return (int)s.items.size() - 1; }
  int fill(Rect r, Color c, Role role, const char* tag, int container = -1) {
    Item it; it.kind = Kind::Fill; it.role = role; it.color = c; it.r = r; it.tag = tag; it.container = container; return add(it);
  }
  int stroke(Rect r, int thick, Color c, Role role, const char* tag, int container = -1) {
    Item it; it.kind = Kind::Stroke; it.role = role; it.color = c; it.r = r; it.thick = thick; it.tag = tag; it.container = container; return add(it);
  }
  int text(const Font& f, const std::string& t, int x, int y, Color c, const char* tag, int boxW = 0, int container = -1, int inkH = 0) {
    Item it; it.kind = Kind::Text; it.role = Role::Content; it.color = c; it.font = &f; it.text = t; it.tag = tag;
    it.r = {x, y, textWidth(f, t), inkH > 0 ? inkH : f.lineHeight()}; it.boxW = boxW; it.container = container; return add(it);
  }
  int line(int x0, int y0, int x1, int y1, int thick, Color c, const char* tag, int container = -1) {
    Item it; it.kind = Kind::Line; it.role = Role::Deco; it.color = c; it.thick = thick; it.tag = tag; it.container = container;
    it.x0 = x0; it.y0 = y0; it.x1 = x1; it.y1 = y1;
    const int h = (thick + 1) / 2;
    it.r = {std::min(x0, x1) - h, std::min(y0, y1) - h, std::abs(x1 - x0) + 2 * h, std::abs(y1 - y0) + 2 * h}; return add(it);
  }
  int disc(int cx, int cy, int rad, Color c, Role role, const char* tag, int container = -1) {
    Item it; it.kind = Kind::Disc; it.role = role; it.color = c; it.cx = cx; it.cy = cy; it.rad = rad; it.tag = tag; it.container = container;
    it.r = {cx - rad, cy - rad, 2 * rad, 2 * rad}; return add(it);
  }
  int qr(const QrCode& q, int px, int quiet, int x, int y, const char* tag) {
    Item it; it.kind = Kind::Qr; it.role = Role::Content; it.color = Black; it.tag = tag; it.qr = q; it.qrPx = px; it.qrQuiet = quiet;
    const int side = q.n * px + 2 * quiet; it.r = {x, y, side, side}; return add(it);
  }
};

const Font& fit(const std::string& t, int maxW, const Font& pref, const Font& alt) { return textWidth(pref, t) <= maxW ? pref : alt; }
int oneLine(B& b, const std::string& t, int x, int top, int maxW, const Font& pref, const Font& alt, Color c, const char* tag, int container = -1) {
  const Font& f = fit(t, maxW, pref, alt);
  if (textWidth(f, t) > maxW) b.s.overflow = true;
  return b.text(f, t, x, top, c, tag, maxW, container);
}

void timeBand(B& b, const mc::ScreenModel& m) {
  if (m.clockKnown) {
    b.text(font_period, m.periodZh, kMargin, kPeriodTop, Black, "period", 148, -1, font_period.ascent + 4);
    const int cw = textWidth(font_clock, m.clockText);
    b.text(font_clock, m.clockText, 176 + (kWidth - 176 - cw) / 2, kClockTop, Black, "clock", cw + 2);
  } else {
    b.text(font_period, "時間未知", kMargin, kPeriodTop, Black, "clock.unknown", 600, -1, font_period.ascent + 4);
  }
  b.fill({0, kRuleCalm, kWidth, 2}, Black, Role::Deco, "rule.t");
}

void dateRow(B& b, const mc::ScreenModel& m) {
  if (!m.clockKnown) return;
  const int dw = textWidth(font_big, m.dateShort);
  b.text(font_big, m.dateShort, kMargin, kDateY, Black, "date", dw + 2);
  const int wx = kMargin + dw + 28;
  const int ww = textWidth(font_big, m.weekdayZh);
  b.text(font_big, m.weekdayZh, wx, kDateY, Black, "weekday", ww + 2);
  const std::string& lunar = m.calm.lunarZh;
  if (!lunar.empty()) {
    const std::string shown = "農" + lunar.substr(strlen("農曆"));
    const int lw = textWidth(font_big, shown);
    int lx = wx + ww + 36;
    if (lx + lw > 792) lx = 792 - lw;
    const bool mark = lunar.size() >= 6 && (lunar.compare(lunar.size() - 6, 6, "初一") == 0 || lunar.compare(lunar.size() - 6, 6, "十五") == 0);
    int box = -1;
    if (mark) box = b.stroke({lx - 6, kDateY - 2, lw + 12, 68}, 2, Black, Role::Container, "lunar.mark");
    b.text(font_big, shown, lx, kDateY, Black, "lunar", lw + 2, box);
  }
  b.fill({0, kDateY + 70, kWidth, 2}, Black, Role::Deco, "rule.d");
}

void batteryIcon(B& b, const mc::ScreenModel& m) {
  if (m.batteryPct < 0) return;
  const int x = kMargin, y = 13, w = 26, h = 14;
  const int frame = b.stroke({x, y, w, h}, 2, Black, Role::Container, "battery.body");
  b.fill({x + w, y + 4, 3, 6}, Black, Role::Content, "battery.nub");
  if (m.batteryPct >= 15) b.fill({x + 3, y + 3, std::max(2, (w - 6) * std::min(100, m.batteryPct) / 100), h - 6}, Black, Role::Deco, "battery.level", frame);
  char pc[16]; snprintf(pc, sizeof pc, "%d%%", std::min(100, m.batteryPct));
  b.text(font_tiny, pc, x + 39, 13 + (14 - font_tiny.lineHeight()) / 2 + 1, Black, "battery.pct", textWidth(font_tiny, pc) + 2);
}

struct Ic {
  B& b; int x, y, size;
  int X(int v) const { return x + v * size / 48; }
  int Y(int v) const { return y + v * size / 48; }
  int R(int v) const { return std::max(1, v * size / 48); }
};
void cloudIcon(const Ic& c, int cx, int cy) {
  c.b.disc(c.X(cx - 10), c.Y(cy + 2), c.R(9), Black, Role::Deco, "wx.cloud");
  c.b.disc(c.X(cx + 2), c.Y(cy - 5), c.R(12), Black, Role::Deco, "wx.cloud");
  c.b.disc(c.X(cx + 13), c.Y(cy + 3), c.R(8), Black, Role::Deco, "wx.cloud");
  c.b.fill({c.X(cx - 19), c.Y(cy + 3), c.R(40), c.R(8)}, Black, Role::Deco, "wx.cloud");
}
void sunIcon(const Ic& c, int cx, int cy, int r) {
  c.b.disc(c.X(cx), c.Y(cy), c.R(r), Black, Role::Deco, "wx.sun");
  static const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1}, dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
  for (int i = 0; i < 8; i++) {
    const int a = r + 5, d = r + 10;
    const int ax = (i % 2) ? a * 7 / 10 : a, dr = (i % 2) ? d * 7 / 10 : d;
    c.b.line(c.X(cx + dx[i] * ax), c.Y(cy + dy[i] * ax), c.X(cx + dx[i] * dr), c.Y(cy + dy[i] * dr), c.R(3), Black, "wx.ray");
  }
}
void weatherIcon(B& b, const std::string& icon, int x, int y, int size) {
  const Ic c{b, x, y, size};
  if (icon == "sun") sunIcon(c, 24, 24, 10);
  else if (icon == "partly") { sunIcon(c, 15, 15, 7); cloudIcon(c, 29, 31); }
  else if (icon == "cloud") cloudIcon(c, 24, 24);
  else if (icon == "fog") {
    b.line(c.X(6), c.Y(14), c.X(42), c.Y(14), c.R(4), Black, "wx.fog");
    b.line(c.X(2), c.Y(24), c.X(38), c.Y(24), c.R(4), Black, "wx.fog");
    b.line(c.X(10), c.Y(34), c.X(46), c.Y(34), c.R(4), Black, "wx.fog");
  } else if (icon == "rain") {
    cloudIcon(c, 24, 18);
    for (int i = 0; i < 3; i++) b.line(c.X(12 + 11 * i), c.Y(34), c.X(8 + 11 * i), c.Y(44), c.R(3), Black, "wx.drop");
  } else if (icon == "snow") {
    cloudIcon(c, 24, 18);
    for (int i = 0; i < 3; i++) b.disc(c.X(11 + 12 * i), c.Y(40), c.R(3), Black, Role::Deco, "wx.flake");
  } else if (icon == "storm") {
    cloudIcon(c, 24, 18);
    b.line(c.X(26), c.Y(31), c.X(19), c.Y(40), c.R(4), Black, "wx.bolt");
    b.line(c.X(19), c.Y(40), c.X(28), c.Y(40), c.R(4), Black, "wx.bolt");
    b.line(c.X(28), c.Y(40), c.X(21), c.Y(48), c.R(4), Black, "wx.bolt");
  } else cloudIcon(c, 24, 24);
}

void weather(B& b, const mc::ScreenModel& m) {
  if (!m.weather.show) return;
  weatherIcon(b, m.weather.icon, 16, kWxY + 20, 104);
  b.text(font_big, m.weather.condZh, 136, kWxY, Black, "wx.cond", 180);
  if (m.weather.hasNow) {
    char now[32]; snprintf(now, sizeof now, "現在 %d°C", m.weather.nowC);
    b.text(font_period, now, 136, kWxY + 62, Black, "wx.now", 336, -1, font_period.ascent + 4);
  }
  char temps[40]; snprintf(temps, sizeof temps, "高 %d° / 低 %d°", m.weather.highC, m.weather.lowC);
  b.text(font_small, temps, 136, kWxTempsY, Black, "wx.temps", 330);
  if (!m.calm.rainZh.empty()) b.text(font_small, "有雨", 370, kWxTempsY, Black, "wx.rain", 90);
  const int n = (int)std::min<size_t>(3, m.calm.forecast.size());
  const int colW = (784 - kForecastX) / 3;
  for (int i = 0; i < n; i++) {
    const mc::ForecastView& d = m.calm.forecast[i];
    const int cx = kForecastX + colW * i + colW / 2;
    const int dw = textWidth(font_small, d.weekday);
    b.text(font_small, d.weekday, cx - dw / 2, kFcDayY, Black, "fc.day", dw + 2);
    weatherIcon(b, d.icon, cx - 36, kFcIconY, 72);
    const int tw = textWidth(font_small, d.temps);
    if (tw > colW - 4) b.s.overflow = true;
    b.text(font_small, d.temps, cx - tw / 2, kFcTempY, Black, "fc.temps", tw + 2);
  }
}

uint32_t fnvMix(uint32_t h, uint32_t v) { for (int i = 0; i < 4; i++) { h ^= (v >> (8 * i)) & 0xFF; h *= 16777619u; } return h; }
uint32_t hashItem(uint32_t h, const Item& it) {
  h = fnvMix(h, (uint32_t)it.kind); h = fnvMix(h, (uint32_t)it.color);
  h = fnvMix(h, (uint32_t)it.r.x); h = fnvMix(h, (uint32_t)it.r.y); h = fnvMix(h, (uint32_t)it.r.w); h = fnvMix(h, (uint32_t)it.r.h);
  h = fnvMix(h, (uint32_t)it.thick); h = fnvMix(h, (uint32_t)(it.font ? it.font->size : 0));
  for (unsigned char c : it.text) { h ^= c; h *= 16777619u; }
  return h;
}

}  // namespace

std::vector<std::string> wrapText(const Font& f, const std::string& text, int maxW) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    while (textWidth(f, line) > maxW && !line.empty()) {
      size_t split = line.size();
      while (split > 1 && (line[split - 1] & 0xC0) == 0x80) split--;
      size_t cut = split - 1;
      while (cut > 1 && textWidth(f, line.substr(0, cut)) > maxW) {
        cut--;
        while (cut > 1 && (line[cut] & 0xC0) == 0x80) cut--;
      }
      lines.push_back(line.substr(0, cut)); line.erase(0, cut);
    }
    lines.push_back(line);
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return lines;
}

Scene buildScene(const mc::ScreenModel& m) {
  B b;
  batteryIcon(b, m);
  if (!m.calm.indoorZh.empty()) {
    const int w = textWidth(font_small, m.calm.indoorZh);
    b.text(font_small, m.calm.indoorZh, 784 - w, 4, Black, "indoor", w + 2);
  }
  timeBand(b, m);
  dateRow(b, m);
  weather(b, m);
  return b.s;
}

Scene buildClockSettingsScene(const ClockSettingsView& v) {
  B b;
  b.text(font_period, "SETTINGS", 24, 4, Black, "settings.title", 500);
  b.text(font_small, "Clock / weather", 544, 34, Black, "settings.subtitle", 232);
  const char* labels[] = {"Location", "UTC offset", "Weather", "Done"};
  for (int i = 0; i < 4; i++) {
    const int y = 86 + i * 84;
    const bool selected = v.selection == i;
    const int container = selected ? b.fill({16, y - 6, 768, 72}, Black, Role::Container, "settings.selected") : -1;
    const Color ink = selected ? White : Black;
    b.text(font_line, labels[i], 36, y + 8, ink, "settings.label", 250, container);
    if (i == 0) {
      const std::string value = v.locationAuto ? "Wi-Fi auto" : "Fixed: " + v.name;
      oneLine(b, value, 310, y + 8, 450, font_line, font_small, ink, "settings.location", container);
    } else if (i == 1) {
      char utc[32]; snprintf(utc, sizeof utc, "UTC %+d hours", v.utcOffset);
      b.text(font_line, utc, 310, y + 8, ink, "settings.utc", 440, container);
    } else if (i == 2) b.text(font_line, v.weatherEnabled ? "ON" : "OFF", 310, y + 8, ink, "settings.weather", 200, container);
    else b.text(font_line, "Return to clock", 310, y + 8, ink, "settings.done", 440, container);
  }
  b.fill({16, 420, 768, 2}, Black, Role::Deco, "settings.rule");
  b.text(font_small, "White: select   Green: change   Hold green: exit", 24, 438, Black, "settings.help", 750);
  return b.s;
}

Scene buildWifiSetupScene(const WifiSetupView& v) {
  B b;
  b.text(font_line, "Wi-Fi setup", kMargin, 12, Black, "wsetup.title", 560);
  QrCode join, page;
  if (!makeQr(mc::wifi::qrPayload(v.ssid, v.pass), QrEcc::Medium, kSetupQrMaxVersion, join) || !makeQr(v.url, QrEcc::Medium, kSetupQrMaxVersion, page)) b.s.overflow = true;
  const QrCode* codes[] = {&join, &page};
  const char* captions[] = {"1  Join this Wi-Fi", "2  Open setup page"};
  for (int i = 0; i < 2; i++) {
    const QrCode& q = *codes[i];
    if (!q.n) continue;
    const int px = std::max(4, std::min(7, 176 / q.n)), side = q.n * px + 8 * px;
    b.qr(q, px, 4 * px, 200 + i * 400 - side / 2, 60, i ? "qr.page" : "qr.join");
    b.text(font_small, captions[i], 100 + i * 400, 292, Black, "wsetup.cap", 230);
  }
  b.fill({16, 350, 768, 2}, Black, Role::Deco, "wsetup.rule");
  oneLine(b, "Network: " + v.ssid + "   Password: " + v.pass, 16, 370, 768, font_small, font_small, Black, "wsetup.creds");
  b.text(font_small, "Or open http://192.168.4.1/ after joining.", 16, 420, Black, "wsetup.en", 768);
  return b.s;
}

PartHashes partHashes(const Scene& s) {
  PartHashes p{2166136261u, 2166136261u, 2166136261u};
  for (const Item& it : s.items) {
    if (!strcmp(it.tag, "clock")) p.clock = hashItem(p.clock, it);
    else if (!strcmp(it.tag, "period")) p.period = hashItem(p.period, it);
    else p.rest = hashItem(p.rest, it);
  }
  return p;
}

UpdatePlan planUpdate(const Ledger& led, const PartHashes& now, const UpdateOpts& o) {
  UpdatePlan full;
  if (o.forceFull) { full.why = "full refresh requested"; return full; }
  if (!o.partialEnabled || !led.valid || (o.needRetained && !led.retained)) {
    full.why = "full refresh required by panel policy"; return full;
  }
  uint8_t mask = 0;
  if (now.clock != led.on.clock) mask |= kPartClock;
  if (now.period != led.on.period) mask |= kPartPeriod;
  UpdatePlan p;
  if (o.clockOnly) {
    if (!mask) { p.nothing = true; p.region = "clock"; p.why = "clock unchanged"; return p; }
    p.partial = true; p.parts = mask; p.win = mask & kPartPeriod ? kRegionPeriodClock : kRegionClock;
    p.region = mask & kPartPeriod ? "period+clock" : "clock"; p.why = "minute clock; cleanup deferred to a regular wake"; return p;
  }
  if (led.lastFullEpoch <= 0 || o.nowEpoch <= 0 || o.nowEpoch < led.lastFullEpoch || o.nowEpoch - led.lastFullEpoch >= o.fullEverySec ||
      (o.maxPartials > 0 && led.partialsSinceFull >= o.maxPartials) || led.lastDrawEpoch <= 0 || o.nowEpoch < led.lastDrawEpoch ||
      o.nowEpoch - led.lastDrawEpoch > kLongSleepSec) {
    full.why = "full refresh required by panel policy"; return full;
  }
  const bool rest = now.rest != led.on.rest;
  if (rest && o.dynamicOnly) {
    p.partial = true; p.two = true; p.parts = kPartRest; p.win = kRegionDynamicTop; p.win2 = kRegionDynamicBottom;
    p.region = "dynamic"; p.why = "weather or sensor content changed"; return p;
  }
  if (rest) { full.why = "non-clock content changed"; return full; }
  if (!mask) { p.nothing = true; p.region = "none"; p.why = "unchanged"; return p; }
  p.partial = true; p.parts = mask; p.win = mask & kPartPeriod ? kRegionPeriodClock : kRegionClock;
  p.region = mask & kPartPeriod ? "period+clock" : "clock"; p.why = "clock content changed"; return p;
}

void ledgerAfter(Ledger& led, const UpdatePlan& plan, const PartHashes& now, int64_t nowEpoch, bool retained) {
  if (plan.nothing) return;
  led.retained = retained ? 1 : 0;
  if (!plan.partial) {
    led.valid = 1; led.on = now; led.lastFullEpoch = nowEpoch > 0 ? nowEpoch : 1; led.lastDrawEpoch = led.lastFullEpoch; led.partialsSinceFull = 0; return;
  }
  if (plan.parts & kPartClock) led.on.clock = now.clock;
  if (plan.parts & kPartPeriod) led.on.period = now.period;
  if (plan.parts & kPartRest) led.on.rest = now.rest;
  led.lastDrawEpoch = nowEpoch > 0 ? nowEpoch : led.lastDrawEpoch;
  if (led.partialsSinceFull < 65535) led.partialsSinceFull++;
}

}  // namespace eink
