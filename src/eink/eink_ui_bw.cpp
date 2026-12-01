// GxEPD2 driver glue for the 800 x 480 GDEY075T7 / UC8179 monochrome panel.
// Deep-sleep regional updates rewrite both complete frame buffers before refreshing a window.
#if defined(BOARD_RETERMINAL_E1001)
#include "eink_ui.h"
#include <Arduino.h>
#include <SPI.h>
#include <algorithm>
#include <GxEPD2_BW.h>
#include "eink_raster.h"

namespace eink {
namespace {

constexpr uint8_t kPinSck = 7, kPinMosi = 9, kPinCs = 10, kPinDc = 11, kPinRes = 12, kPinBusy = 13;
constexpr uint8_t kPinSdCs = 14, kPinSdEn = 16;

using Panel = GxEPD2_750_GDEY075T7;
GxEPD2_BW<Panel, Panel::HEIGHT> g_display(Panel(kPinCs, kPinDc, kPinRes, kPinBusy));
SPIClass g_spi(HSPI);
bool g_ready = false;        // pins + SPI set up
bool g_awake = false;        // the controller is initialised and powered (its previous image is kept)
void (*g_hook)() = nullptr;
void busyCallback(const void*) {
  if (g_hook) g_hook();
  delay(5);
}
uint8_t g_band[kWidth * 40];                             // palette indices of 40 rows (Black / White only in the mono profile)

}  // namespace

void setBusyHook(void (*hook)()) {
  g_hook = hook;
  g_display.epd2.setBusyCallback(hook ? busyCallback : nullptr);
}

bool begin() {
  if (g_ready) return true;
  pinMode(kPinSdCs, OUTPUT);  digitalWrite(kPinSdCs, HIGH);   // microSD deselected and unpowered: it must not hold the shared bus
  pinMode(kPinSdEn, OUTPUT);  digitalWrite(kPinSdEn, LOW);
  for (uint8_t p : {kPinCs, kPinDc, kPinRes}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }
  pinMode(kPinBusy, INPUT);
  g_spi.begin(kPinSck, -1, kPinMosi, -1);
  g_display.epd2.selectSPI(g_spi, SPISettings(2000000, MSBFIRST, SPI_MODE0));
  g_display.init(0);
  g_display.setRotation(0);
  g_display.hibernate();
  g_awake = false;
  g_ready = true;
  return true;
}

static void wake() {
  if (!g_ready) begin();
  if (g_awake) return;
  g_display.init(0);                                     // hibernate() leaves the controller in deep sleep: reset it (the first refresh after that is a full one)
  g_display.setRotation(0);
  g_awake = true;
}

static void drawRows(const Scene& scene, int yFrom, int yTo, int xFrom, int xTo) {
  for (int y0 = yFrom; y0 < yTo; y0 += 40) {
    const int y1 = std::min(y0 + 40, yTo);
    rasterBand(scene, y0, y1, g_band, Profile::Mono);
    for (int y = y0; y < y1; y++) {
      const uint8_t* row = g_band + (y - y0) * kWidth;
      for (int x = xFrom; x < xTo;) {
        const uint8_t c = row[x];
        int e = x + 1;
        while (e < xTo && row[e] == c) e++;
        if (c == Black) g_display.drawFastHLine(x, y, e - x, GxEPD_BLACK);   // the page starts white
        x = e;
      }
    }
  }
}

static void finish(uint32_t flags) {
  if (!(flags & kRenderKeepPowered)) { g_display.hibernate(); g_awake = false; }
}

static void pushFull(const Scene& scene, uint32_t flags) {
  wake();
  const uint32_t t0 = millis();
  g_display.setFullWindow();
  g_display.firstPage();
  do { drawRows(scene, 0, kHeight, 0, kWidth); } while (g_display.nextPage());
  finish(flags);
  if (!(flags & kRenderQuietLog)) Serial.printf("[eink] refresh done in %lu ms (mono full)\n", static_cast<unsigned long>(millis() - t0));
}

static void pushPartial(const Scene& scene, const Rect& win, uint32_t flags) {
  wake();
  g_display.setPartialWindow(win.x, win.y, win.w, win.h);
  g_display.firstPage();
  do { drawRows(scene, win.y, win.y + win.h, win.x, win.x + win.w); } while (g_display.nextPage());
  finish(flags);
}

void render(const mc::ScreenModel& m, uint32_t flags) { pushFull(buildScene(m), flags); }
void renderWifiSetup(const WifiSetupView& v, uint32_t flags) { pushFull(buildWifiSetupScene(v), flags); }
void renderClockSettings(const ClockSettingsView& v, uint32_t flags) { pushFull(buildClockSettingsScene(v), flags); }

DrawInfo update(const mc::ScreenModel& m, Ledger& ledger, const UpdateOpts& opts, uint32_t flags) {
  DrawInfo di;
  const Scene scene = buildScene(m);
  const PartHashes now = partHashes(scene);
  UpdateOpts o = opts;
  o.needRetained = true;                                 // a window needs the controller's previous image
  const UpdatePlan plan = planUpdate(ledger, now, o);
  di.partial = plan.partial; di.nothing = plan.nothing; di.region = plan.region; di.why = plan.why; di.win = plan.win;
  const uint32_t t0 = millis();
  if (plan.nothing) return di;
  if (plan.partial) {
    pushPartial(scene, plan.win, kRenderQuietLog | (plan.two ? kRenderKeepPowered : flags));
    if (plan.two) pushPartial(scene, plan.win2, kRenderQuietLog | flags);
  }
  else pushFull(scene, kRenderQuietLog | flags);
  di.ms = millis() - t0;
  ledgerAfter(ledger, plan, now, opts.nowEpoch, (flags & kRenderKeepPowered) != 0);
  return di;
}

// The WHOLE panel image as the controller's 1-bit data: 1 = white, 0 = black, rows of kWidth / 8 bytes.
// 25 Nov: the deep-sleep update must write the FULL old and new images, not just the window. The controller
// is reset by init() and its RAM outside the written window is noise; UC8179 then drives the whole panel
// from that RAM on refresh, so every pixel outside the window must hold exactly what is on the glass.
static void packFullImage(const Scene& scene, uint8_t* out) {
  const int wb = kWidth / 8;
  for (int y0 = 0; y0 < kHeight; y0 += 40) {
    const int y1 = std::min(y0 + 40, kHeight);
    rasterBand(scene, y0, y1, g_band, Profile::Mono);
    for (int y = y0; y < y1; y++) {
      const uint8_t* row = g_band + (y - y0) * kWidth;
      uint8_t* o = out + (size_t)y * wb;
      for (int bx = 0; bx < wb; bx++) {
        uint8_t v = 0;
        for (int k = 0; k < 8; k++) v = (uint8_t)((v << 1) | (row[bx * 8 + k] == Black ? 0 : 1));
        o[bx] = v;
      }
    }
  }
}

DrawInfo updateAfterDeepSleep(const mc::ScreenModel& m, const mc::ScreenModel& previous, Ledger& ledger, const UpdateOpts& opts, bool rebase, DeepTimes* times) {
  DrawInfo di;
  DeepTimes tt;
  const uint32_t t0 = millis();
  const Scene scene = buildScene(m);
  const PartHashes now = partHashes(scene);
  UpdateOpts o = opts;
  o.needRetained = false;                                // the old image is written below: nothing has to survive the sleep
  const UpdatePlan plan = planUpdate(ledger, now, o);
  di.partial = plan.partial; di.nothing = plan.nothing; di.region = plan.region; di.why = plan.why; di.win = plan.win;
  if (plan.nothing) return di;
  if (!plan.partial) {                                    // not a window after all: a normal full refresh (also hibernates)
    pushFull(scene, kRenderQuietLog);
    di.ms = millis() - t0;
    ledgerAfter(ledger, plan, now, opts.nowEpoch, false);
    if (times) *times = tt;
    return di;
  }
  const Rect w = plan.win;
  const size_t bytes = (size_t)(kWidth / 8) * kHeight;      // 48 KB, the whole panel image, written to both RAM buffers below
  uint8_t* buf = (uint8_t*)ps_malloc(bytes);
  if (!buf) buf = (uint8_t*)malloc(bytes);
  if (!buf) {                                               // no memory for the image buffer: a full refresh is the safe answer
    pushFull(scene, kRenderQuietLog);
    di.partial = false; di.region = "full"; di.why = "no memory for the image buffer";
    di.ms = millis() - t0;
    UpdatePlan fp; ledgerAfter(ledger, fp, now, opts.nowEpoch, false);
    return di;
  }
  const uint32_t t1 = millis();
  tt.rasterMs = t1 - t0;
  if (!g_ready) {                                         // pins + SPI only: the controller is reset by init() below
    pinMode(kPinSdCs, OUTPUT);  digitalWrite(kPinSdCs, HIGH);
    pinMode(kPinSdEn, OUTPUT);  digitalWrite(kPinSdEn, LOW);
    for (uint8_t p : {kPinCs, kPinDc, kPinRes}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }
    pinMode(kPinBusy, INPUT);
    g_spi.begin(kPinSck, -1, kPinMosi, -1);
    g_display.epd2.selectSPI(g_spi, SPISettings(2000000, MSBFIRST, SPI_MODE0));
    g_ready = true;
  }
  g_display.init(0, false, 10, false);                    // hardware reset, NO initial full-screen write / full first refresh (`initial` false)
  g_display.setRotation(0);
  g_awake = true;
  const uint32_t t2 = millis();
  tt.initMs = t2 - t1;
  if (rebase) {
    packFullImage(buildScene(previous), buf);
    g_display.epd2.writeImageToPrevious(buf, 0, 0, kWidth, kHeight, false, false, false);   // 0x10: exactly what is on the glass
  }
  packFullImage(scene, buf);
  g_display.epd2.writeImage(buf, 0, 0, kWidth, kHeight, false, false, false);               // 0x13: what it shows after the refresh
  const uint32_t t3 = millis();
  tt.writeMs = t3 - t2;
  g_display.epd2.refresh(w.x, w.y, w.w, w.h);
  if (plan.two) g_display.epd2.refresh(plan.win2.x, plan.win2.y, plan.win2.w, plan.win2.h);
  const uint32_t t4 = millis();
  tt.refreshMs = t4 - t3;
  g_display.hibernate();
  g_awake = false;
  tt.sleepMs = millis() - t4;
  free(buf);
  di.ms = millis() - t0;
  ledgerAfter(ledger, plan, now, opts.nowEpoch, false);
  if (times) *times = tt;
  return di;
}

void powerDown(Ledger& ledger) {
  if (g_ready && g_awake) { g_display.hibernate(); g_awake = false; }
  ledger.retained = 0;
}

}  // namespace eink
#endif  // BOARD_RETERMINAL_E1001
