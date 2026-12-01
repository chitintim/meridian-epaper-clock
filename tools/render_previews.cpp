#include <cstdio>
#include <string>
#include <vector>
#include "eink_layout.h"
#include "eink_raster.h"
#include "mc/lunar.h"
#include "mc/weather.h"

using namespace eink;

static bool writePpm(const std::string& path, const Scene& scene) {
  std::vector<uint8_t> pixels((size_t)kWidth * kHeight, White);
  for (int y = 0; y < kHeight; y += 40) rasterBand(scene, y, y + 40, pixels.data() + (size_t)y * kWidth, Profile::Mono);
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  fprintf(f, "P6\n%d %d\n255\n", kWidth, kHeight);
  for (uint8_t p : pixels) {
    const uint8_t value = p == White ? 245 : 20;
    fputc(value, f); fputc(value, f); fputc(value, f);
  }
  return fclose(f) == 0;
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "docs/images";
  mc::TzRule tz;
  if (!mc::parseTz("UTC-8", tz)) return 2;
  const int64_t now = mc::epochFromLocal(tz, 2026, 12, 1, 14, 23, 0);
  const char* weather = R"json({
    "utc_offset_seconds":28800,
    "current":{"weather_code":2,"temperature_2m":23.4,"is_day":1},
    "daily":{
      "time":["2026-12-01","2026-12-02","2026-12-03","2026-12-04"],
      "temperature_2m_max":[25.0,26.0,24.0,23.0],
      "temperature_2m_min":[20.0,20.0,19.0,18.0],
      "weathercode":[2,1,3,61]
    },
    "hourly":{"time":["2026-12-01T14:00"],"precipitation_probability":[5],"precipitation":[0]}
  })json";
  mc::ScreenModel home;
  if (!mc::parseOpenMeteo(weather, now, tz, home)) return 3;
  home.clockKnown = true;
  home.batteryPct = 83;
  home.periodZh = mc::periodWordOfHour(14);
  home.clockText = "2:23";
  home.dateShort = "12月1日";
  home.weekdayZh = "星期二";
  home.calm.lunarZh = mc::lunarZh(tz, now);
  home.calm.indoorZh = "室內 22°C · 濕度 55%";
  const Scene homeScene = buildScene(home);
  if (homeScene.overflow) {
    for (const std::string& note : homeScene.notes) fprintf(stderr, "layout: %s\n", note.c_str());
    for (const Item& item : homeScene.items) if (item.boxW && item.r.w > item.boxW) fprintf(stderr, "%s width %d > %d: %s\n", item.tag, item.r.w, item.boxW, item.text.c_str());
    fprintf(stderr, "home layout overflow\n");
    return 4;
  }
  if (!writePpm(dir + "/home.ppm", homeScene)) return 4;

  ClockSettingsView settings;
  settings.selection = 1;
  settings.locationAuto = true;
  settings.utcOffset = 8;
  settings.weatherEnabled = true;
  if (!writePpm(dir + "/settings.ppm", buildClockSettingsScene(settings))) return 5;

  WifiSetupView setup;
  setup.ssid = "Meridian-DEMO";
  setup.pass = "DEMO-SETUP";
  if (!writePpm(dir + "/wifi-setup.ppm", buildWifiSetupScene(setup))) return 6;

  Ledger ledger{};
  UpdateOpts full;
  full.nowEpoch = now;
  UpdatePlan first = planUpdate(ledger, partHashes(homeScene), full);
  if (first.partial) return 7;
  ledgerAfter(ledger, first, partHashes(homeScene), now);
  mc::ScreenModel later = home;
  later.clockText = "2:24";
  UpdateOpts minute;
  minute.clockOnly = true;
  minute.needRetained = false;
  minute.nowEpoch = now + 60;
  UpdatePlan clock = planUpdate(ledger, partHashes(buildScene(later)), minute);
  if (!clock.partial || clock.region != std::string("clock")) return 8;
  later.weather.nowC = 24;
  UpdateOpts dynamic;
  dynamic.dynamicOnly = true;
  dynamic.needRetained = false;
  dynamic.nowEpoch = now + 60;
  UpdatePlan regions = planUpdate(ledger, partHashes(buildScene(later)), dynamic);
  if (!regions.partial || !regions.two || regions.region != std::string("dynamic")) return 9;
  printf("Rendered home, settings, and Wi-Fi setup. Clock and two-region update plans verified.\n");
  return 0;
}
