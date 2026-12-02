#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include <algorithm>
#include <type_traits>
#include "clock_model.h"
#include "eink/eink_ui.h"
#include "mc/lunar.h"
#include "mc/weather.h"
#include "platform/config.h"
#include "platform/i2c_util.h"
#include "platform/net.h"
#include "platform/platform.h"
#include "platform/portal.h"
#include "platform/rtc.h"
#include "rt/logic.h"
#include "rt/sht4x.h"
#include "rt_hw.h"

SET_LOOP_TASK_STACK_SIZE(24 * 1024);
using namespace plat;

namespace {

constexpr uint32_t kMagic = 0x4D455243;
struct RtcState {
  uint32_t magic;
  eink::Ledger ledger;
  net::WifiCache wifi;
  int64_t lastSync;
  int64_t regularAt;
  int64_t sleepTarget;
  uint8_t minuteActive;
  uint8_t geoTried;
  uint8_t indoorOk;
  int indoorTenthC;
  int16_t indoorRh;
  int64_t indoorEpoch;
  int64_t lastIndoorSampleEpoch;
  int drawnBattery;
  char drawnClock[12];
  char drawnPeriod[12];
};
static_assert(std::is_trivially_default_constructible<RtcState>::value, "RTC state must stay trivial");
RTC_DATA_ATTR RtcState g_rt;
Config g_cfg;
rt::KeyMachine g_keys;
mc::ScreenModel g_cachedWeather;
bool g_haveWeather = false;
bool g_settings = false;
bool g_needDraw = false;
bool g_needSync = false;
bool g_leaveSettings = false;
int g_settingsRow = 0;
uint32_t g_drawAt = 0;
uint32_t g_lastKey = 0;
void (*g_busyHook)() = nullptr;

int64_t nowEpoch() { return rtc::epoch(); }
mc::ScreenModel currentModel(int batteryOverride = -2);
mc::ScreenModel* g_previousWake = nullptr;
mc::ScreenModel previousModel() {
  if (g_previousWake) return *g_previousWake;
  mc::ScreenModel m = currentModel(g_rt.drawnBattery);
  m.clockText = g_rt.drawnClock;
  m.periodZh = g_rt.drawnPeriod;
  return m;
}
void rememberModel(const mc::ScreenModel& m) {
  g_rt.drawnBattery = m.batteryPct;
  snprintf(g_rt.drawnClock, sizeof g_rt.drawnClock, "%s", m.clockText.c_str());
  snprintf(g_rt.drawnPeriod, sizeof g_rt.drawnPeriod, "%s", m.periodZh.c_str());
}

void loadWeather() {
  Preferences p;
  if (!p.begin("cache", true)) return;
  const int64_t fetched = p.getLong64("wxepoch", 0);
  const std::string raw = p.getString("wxjson", "").c_str();
  p.end();
  const int64_t now = nowEpoch();
  if (raw.empty() || fetched <= 0 || now < fetched || now - fetched > 18 * 3600) return;
  mc::TzRule tz; mc::parseTz(g_cfg.tzPosix, tz);
  if (mc::parseOpenMeteo(raw, now, tz, g_cachedWeather)) { g_haveWeather = true; g_rt.lastSync = fetched; }
}

void readIndoor() {
  uint8_t cmd = rt::sht4x::kCmdMeasureHighPrecision, bytes[6] = {};
  rt::sht4x::Reading fresh;
  for (int attempt = 0; attempt < 3 && !fresh.ok; attempt++) {
    if (i2c::writeRead(rt::sht4x::kAddr, &cmd, 1, bytes, 6, rt::sht4x::kMeasureGapUs) == i2c::OK) fresh = rt::sht4x::decode(bytes, g_cfg.tempOffsetTenths);
    if (!fresh.ok) { rt::hw::i2cRecover(); delay(20); }
  }
  fresh.epoch = nowEpoch();
  if (fresh.epoch > 0) g_rt.lastIndoorSampleEpoch = fresh.epoch;
  rt::sht4x::Reading cached;
  cached.ok = g_rt.indoorOk; cached.tenthC = g_rt.indoorTenthC; cached.rhPct = g_rt.indoorRh; cached.epoch = g_rt.indoorEpoch;
  const rt::sht4x::Reading shown = rt::sht4x::lastGood(fresh, cached, fresh.epoch);
  if (fresh.ok) {
    g_rt.indoorOk = 1; g_rt.indoorTenthC = fresh.tenthC; g_rt.indoorRh = fresh.rhPct; g_rt.indoorEpoch = fresh.epoch;
  }
  g_cachedWeather.calm.indoorZh.clear();
  if (shown.ok) {
    char line[64]; snprintf(line, sizeof line, "室內 %d°C · 濕度 %d%%", rt::sht4x::wholeDegrees(shown.tenthC), shown.rhPct);
    g_cachedWeather.calm.indoorZh = line;
  }
}

mc::ScreenModel currentModel(int batteryOverride) {
  mc::ScreenModel m = g_haveWeather ? g_cachedWeather : mc::ScreenModel();
  m.calm.indoorZh = g_cachedWeather.calm.indoorZh;
  m.batteryPct = batteryOverride == -2 ? rt::batteryDisplayPct(rt::batteryPctFromMv(rt::hw::batteryMv())) : batteryOverride;
  const int64_t now = nowEpoch();
  m.clockKnown = now >= mc::kMinValidEpoch;
  if (m.clockKnown) {
    mc::TzRule tz; mc::parseTz(g_cfg.tzPosix, tz);
    const mc::LocalTime local = mc::toLocal(tz, now);
    m.periodZh = mc::periodWordOfHour(local.hour);
    m.clockText = mc::clock12(local);
    m.dateShort = mc::dateShortZh(local);
    m.weekdayZh = mc::weekdayZhOf(local);
    m.calm.lunarZh = mc::lunarZh(tz, now);
  }
  return m;
}

void busyHook() {
  if (g_busyHook) g_busyHook();
  delay(5);
}

bool syncWeather() {
  if (!g_cfg.wifiConfigured() || !g_cfg.weatherEnabled) return false;
  const net::JoinResult joined = net::connectList(g_cfg, g_rt.wifi);
  if (!joined.ok) { net::radioOff(); return false; }
  if (joined.idx > 0) { config::promoteNet(g_cfg.nets.nets[joined.idx].ssid); g_cfg = config::get(); }
  if (!rtc::sysClockValid() || !rtc::hwTimeValid()) {
    if (net::syncNtp(g_cfg.tzPosix, 6000)) rtc::set(time(nullptr), "NTP");
  }
  if (g_cfg.locationAuto && !g_rt.geoTried) {
    g_rt.geoTried = 1;
    net::HttpRequest req; req.url = "https://ipwho.is/"; req.timeoutMs = 5000;
    net::HttpResponse rsp; net::executeRequest(req, rsp);
    mc::GeoFix fix;
    if (rsp.status >= 200 && rsp.status < 300 && mc::parseIpWhois(rsp.body, fix)) {
      g_cfg.weatherLat = fix.lat; g_cfg.weatherLon = fix.lon; g_cfg.weatherName = fix.city;
      config::replace(g_cfg); config::save();
      logf("location", "approximate IP city: %s", fix.city.c_str());
    }
  }
  net::HttpRequest req; req.url = mc::openMeteoUrl(g_cfg.weatherLat, g_cfg.weatherLon);
  net::HttpResponse rsp; net::executeRequest(req, rsp);
  bool ok = false;
  if (rsp.status >= 200 && rsp.status < 300) {
    mc::TzRule tz; mc::parseTz(g_cfg.tzPosix, tz);
    mc::ScreenModel parsed = g_cachedWeather;
    const int64_t fetched = nowEpoch();
    if (mc::parseOpenMeteo(rsp.body, fetched, tz, parsed)) {
      g_cachedWeather = parsed; g_haveWeather = true; g_rt.lastSync = fetched; ok = true;
      Preferences p;
      if (p.begin("cache", false)) { p.putLong64("wxepoch", fetched); p.putString("wxjson", rsp.body.c_str()); p.end(); }
    }
  }
  net::radioOff();
  logf("weather", ok ? "updated directly from Open-Meteo" : "failed; keeping cached weather");
  return ok;
}

void showHome(bool force = false) {
  mc::ScreenModel model = currentModel();
  const mc::ScreenModel previous = previousModel();
  eink::UpdateOpts opts = eink::panelOpts();
  opts.nowEpoch = nowEpoch();
  opts.forceFull = force || !g_rt.ledger.valid;
  opts.dynamicOnly = false;
  const eink::DrawInfo info = eink::updateAfterDeepSleep(model, previous, g_rt.ledger, opts, true);
  logf("display", "%s: %s (%lu ms)", info.nothing ? "unchanged" : info.partial ? info.region : "full", info.why, (unsigned long)info.ms);
  if (!info.nothing) rememberModel(model);
}

void minuteWake() {
  mc::ScreenModel model = currentModel(g_rt.drawnBattery);
  const mc::ScreenModel previous = previousModel();
  eink::UpdateOpts opts = eink::panelOpts();
  opts.clockOnly = true; opts.nowEpoch = nowEpoch();
  const eink::DrawInfo info = eink::updateAfterDeepSleep(model, previous, g_rt.ledger, opts, true);
  if (!info.nothing) rememberModel(model);
  logf("display", "minute %s: %s (%lu ms)", model.clockText.c_str(), info.nothing ? "unchanged" : info.region, (unsigned long)info.ms);
}

void showSettings() {
  eink::ClockSettingsView view;
  view.selection = g_settingsRow; view.locationAuto = g_cfg.locationAuto; view.utcOffset = g_cfg.utcOffset;
  view.weatherEnabled = g_cfg.weatherEnabled; view.lat = g_cfg.weatherLat; view.lon = g_cfg.weatherLon; view.name = g_cfg.weatherName;
  if (eink::begin()) {
    eink::setBusyHook(busyHook);
    eink::renderClockSettings(view);
    eink::setBusyHook(nullptr);
  }
  g_rt.ledger.valid = 0;
}

void runPortal() {
  net::radioOff(); portal::prepare();
  eink::WifiSetupView view; view.ssid = portal::ssid(); view.pass = portal::password();
  if (eink::begin()) eink::renderWifiSetup(view);
  g_rt.ledger.valid = 0;
  if (portal::start("Wi-Fi setup")) while (portal::active()) { portal::service(); delay(5); }
  g_cfg = config::get();
  g_rt.geoTried = 0;
}

void closeSettings() { g_settings = false; g_leaveSettings = true; g_needDraw = true; g_drawAt = millis(); }

void keyEvent(rt::KeyEv event) {
  g_lastKey = millis();
  if (!g_settings && event == rt::KeyEv::GLong2) {
    g_settings = true; g_settingsRow = 0; g_needDraw = true; g_drawAt = millis(); return;
  }
  if (!g_settings && event == rt::KeyEv::GShort) { g_needSync = true; return; }
  if (!g_settings && event == rt::KeyEv::Both5) { runPortal(); g_needDraw = true; return; }
  if (!g_settings) return;
  if (event == rt::KeyEv::GLong2) { closeSettings(); return; }
  if (event == rt::KeyEv::K1Short || event == rt::KeyEv::K2Short) {
    g_settingsRow = (g_settingsRow + (event == rt::KeyEv::K1Short ? 1 : 3)) % 4;
  } else if (event == rt::KeyEv::GShort) {
    if (g_settingsRow == 3) { closeSettings(); return; }
    if (g_settingsRow == 0) { g_cfg.locationAuto = !g_cfg.locationAuto; g_rt.geoTried = 0; g_needSync = g_cfg.locationAuto && g_cfg.weatherEnabled; }
    else if (g_settingsRow == 1) { g_cfg.utcOffset = g_cfg.utcOffset >= 14 ? -12 : g_cfg.utcOffset + 1; g_cfg.tzPosix = "UTC" + std::to_string(-g_cfg.utcOffset); }
    else { g_cfg.weatherEnabled = !g_cfg.weatherEnabled; g_needSync = g_cfg.weatherEnabled; }
    config::replace(g_cfg); config::save(); net::applyTimezone(g_cfg.tzPosix.c_str());
  } else return;
  g_needDraw = true; g_drawAt = millis();
}

void pollKeys() {
  for (;;) {
    const rt::KeyEv event = g_keys.update(millis(), rt::hw::keyDown(0), rt::hw::keyDown(1), rt::hw::keyDown(2));
    if (event == rt::KeyEv::None) break;
    keyEvent(event);
  }
}

void interactionLoop(uint32_t idleMs) {
  const uint32_t started = millis();
  g_lastKey = started;
  while (millis() - started < 180000) {
    pollKeys();
    if (g_needSync) { g_needSync = false; syncWeather(); g_needDraw = true; g_drawAt = millis(); }
    if (g_needDraw && millis() >= g_drawAt + 350) {
      g_needDraw = false;
      if (g_leaveSettings) { g_leaveSettings = false; showHome(true); }
      else if (g_settings) showSettings();
      else showHome();
    }
    if (g_settings && millis() - g_lastKey >= 120000) closeSettings();
    if (!g_settings && !g_needDraw && !g_needSync && !g_keys.anyDown() && millis() - g_lastKey >= idleMs) break;
    rt::hw::idleWait(20, g_settings && !g_keys.anyDown());
  }
}

int localHour(int64_t epoch) {
  if (epoch <= 0) return 12;
  mc::TzRule tz; mc::parseTz(g_cfg.tzPosix, tz); return mc::toLocal(tz, epoch).hour;
}
int64_t nextRegular(int64_t now) {
  const int period = (localHour(now) >= 22 || localHour(now) < 7) ? 3600 : 1800;
  return (now / period + 1) * period;
}
void maybeReadIndoor(bool regularWake) {
  const int64_t now = nowEpoch();
  if (g_rt.lastIndoorSampleEpoch == 0) { readIndoor(); return; }
  if (!regularWake || now <= 0) return;
  const int hour = localHour(now);
  const int interval = (hour >= 22 || hour < 7) ? 6 * 3600 : 3600;
  if (now < g_rt.lastIndoorSampleEpoch || now - g_rt.lastIndoorSampleEpoch >= interval) readIndoor();
}
[[noreturn]] void sleepUntil(int64_t target, bool minute) {
  const int64_t now = nowEpoch();
  int64_t seconds = target - now;
  if (seconds < 1) seconds = 1;
  g_rt.minuteActive = minute ? 1 : 0;
  g_rt.sleepTarget = target;
  eink::powerDown(g_rt.ledger);
  Serial.printf("[sleep] %lld s to %s\n", (long long)seconds, minute ? "minute update" : "regular wake"); Serial.flush();
  rt::hw::deepSleep((uint64_t)seconds * 1000000ULL, rt::hw::keyMask() == 0);
}

[[noreturn]] void sleepNextMinute() {
  const int64_t now = nowEpoch();
  if (g_rt.regularAt - now <= 20) sleepUntil(g_rt.regularAt, false);
  const int64_t next = (now / 60 + 1) * 60;
  sleepUntil(next, true);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  rt::hw::init();
  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  const uint8_t wakeKeys = rt::hw::wakeKeyMask();
  const bool fresh = g_rt.magic != kMagic;
  if (fresh) { memset(&g_rt, 0, sizeof g_rt); g_rt.magic = kMagic; }
  config::begin(); g_cfg = config::get(); net::applyTimezone(g_cfg.tzPosix.c_str()); rtc::begin();
  Serial.printf("\nMeridian e-paper clock | wake %d | keys 0x%02x\n", (int)cause, rt::hw::keyMask());

  if (!fresh && g_rt.minuteActive && cause == ESP_SLEEP_WAKEUP_TIMER && wakeKeys == 0 && nowEpoch() < g_rt.regularAt - 20 && g_rt.ledger.valid) {
    minuteWake();
    sleepNextMinute();
  }
  g_rt.minuteActive = 0;
  g_rt.regularAt = nextRegular(nowEpoch());
  loadWeather();
  if (g_rt.ledger.valid) {
    if (!g_previousWake) g_previousWake = new mc::ScreenModel();
    *g_previousWake = currentModel(g_rt.drawnBattery);
    g_previousWake->clockText = g_rt.drawnClock;
    g_previousWake->periodZh = g_rt.drawnPeriod;
  }
  maybeReadIndoor(cause == ESP_SLEEP_WAKEUP_TIMER);

  bool portalRequested = g_cfg.nets.empty() && !g_cfg.noPortal;
  if ((rt::hw::keyMask() & 0b101) == 0b101) {
    const uint32_t start = millis(); portalRequested = true;
    while (millis() - start < 3000) if ((rt::hw::keyMask() & 0b101) != 0b101) { portalRequested = false; break; }
  }
  if (portalRequested) runPortal();

  const int64_t now = nowEpoch();
  if (g_cfg.weatherEnabled && (g_rt.lastSync == 0 || now < g_rt.lastSync || now - g_rt.lastSync >= 3500)) syncWeather();
  g_keys.begin(millis(), rt::hw::keyDown(0), rt::hw::keyDown(1), rt::hw::keyDown(2), wakeKeys & rt::hw::keyMask());
  g_busyHook = pollKeys;
  showHome(fresh || cause != ESP_SLEEP_WAKEUP_TIMER);
  if (cause != ESP_SLEEP_WAKEUP_TIMER || wakeKeys) interactionLoop(cause == ESP_SLEEP_WAKEUP_TIMER ? 4000 : 5000);
  g_busyHook = nullptr;
  g_rt.regularAt = nextRegular(nowEpoch());
  sleepNextMinute();
}

void loop() {}
