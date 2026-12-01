#pragma once
#include <stdint.h>
#include <string>
#include <type_traits>
#include <vector>
#include "clock_model.h"
#include "eink_font.h"
#include "eink_palette.h"
#include "eink_qr.h"

namespace eink {

constexpr int kWidth = 800, kHeight = 480;
constexpr int kMargin = 16;
constexpr int kClockTop = 56, kPeriodTop = 96, kRuleCalm = 214;
constexpr int kDateY = 226;
constexpr int kWxY = 300, kWxTempsY = 446, kForecastX = 488;
constexpr int kFcDayY = 302, kFcIconY = 344, kFcTempY = 446;

enum class Kind : uint8_t { Fill, Stroke, Text, Line, Disc, Qr };
enum class Role : uint8_t { Container, Content, Deco };

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
  bool intersects(const Rect& o) const { return x < o.right() && o.x < right() && y < o.bottom() && o.y < bottom(); }
  bool contains(const Rect& o) const { return o.x >= x && o.y >= y && o.right() <= right() && o.bottom() <= bottom(); }
};

struct Item {
  Kind kind = Kind::Fill;
  Role role = Role::Content;
  Color color = Black;
  Rect r;
  int thick = 0;
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  int cx = 0, cy = 0, rad = 0;
  const Font* font = nullptr;
  std::string text;
  int boxW = 0;
  int qrPx = 0, qrQuiet = 0;
  QrCode qr;
  int container = -1;
  const char* tag = "";
  FillPattern pattern = FillPattern::Solid;
  int haloRad = 0;
  Rect clip;
};

struct Scene {
  std::vector<Item> items;
  bool overflow = false;
  std::vector<std::string> notes;
};

Scene buildScene(const mc::ScreenModel& m);

struct WifiSetupView {
  std::string ssid, pass;
  std::string url = "http://192.168.4.1/";
};
constexpr int kSetupQrMaxVersion = 6;
Scene buildWifiSetupScene(const WifiSetupView& v);

struct ClockSettingsView {
  int selection = 0;
  bool locationAuto = false;
  int utcOffset = 8;
  bool weatherEnabled = true;
  double lat = 22.32, lon = 114.17;
  std::string name = "Hong Kong";
};
Scene buildClockSettingsScene(const ClockSettingsView& v);

constexpr Rect kRegionClock = {168, 48, 632, 168};
constexpr Rect kRegionPeriodClock = {16, 48, 784, 168};
constexpr Rect kRegionDynamicTop = {0, 0, kWidth, 48};
constexpr Rect kRegionDynamicBottom = {0, 224, kWidth, 256};
constexpr int kMonoFullEverySec = 30 * 60;
constexpr int kMonoMaxPartials = 30;
constexpr int kLongSleepSec = 45 * 60;

struct PartHashes {
  uint32_t clock, period, rest;
  bool operator==(const PartHashes& o) const { return clock == o.clock && period == o.period && rest == o.rest; }
};
PartHashes partHashes(const Scene& s);

struct Ledger {
  uint8_t valid;
  uint8_t retained;
  PartHashes on;
  int64_t lastFullEpoch, lastDrawEpoch;
  uint16_t partialsSinceFull;
};
static_assert(std::is_trivially_default_constructible<Ledger>::value && std::is_trivially_copyable<Ledger>::value, "RTC ledger must stay trivial");

enum PartBit : uint8_t { kPartClock = 1, kPartPeriod = 2, kPartRest = 4 };
struct UpdateOpts {
  bool partialEnabled = true;
  int fullEverySec = kMonoFullEverySec;
  int maxPartials = kMonoMaxPartials;
  bool needRetained = true;
  bool clockOnly = false;
  bool dynamicOnly = false;
  bool forceFull = false;
  int64_t nowEpoch = 0;
};
struct UpdatePlan {
  bool partial = false, nothing = false, two = false;
  Rect win, win2;
  uint8_t parts = 0;
  const char* region = "full";
  const char* why = "";
};
UpdatePlan planUpdate(const Ledger& led, const PartHashes& now, const UpdateOpts& o);
void ledgerAfter(Ledger& led, const UpdatePlan& plan, const PartHashes& now, int64_t nowEpoch, bool retained = false);
std::vector<std::string> wrapText(const Font& f, const std::string& text, int maxW);

}  // namespace eink
