#include "config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <math.h>
#include <stdlib.h>

namespace plat {
namespace config {

static const char* kNs = "cfg";
static Config g_cfg;
static SemaphoreHandle_t g_mtx;
static void lock() { if (g_mtx) xSemaphoreTake(g_mtx, portMAX_DELAY); }
static void unlock() { if (g_mtx) xSemaphoreGive(g_mtx); }

struct NvsStr : mc::wifi::StrStore {
  Preferences p;
  bool ok = false;
  NvsStr() { ok = p.begin(kNs, false); }
  ~NvsStr() { if (ok) p.end(); }
  std::string get(const char* k) override { return ok && p.isKey(k) ? std::string(p.getString(k, "").c_str()) : std::string(); }
  bool set(const char* k, const std::string& v) override { return ok && p.putString(k, v.c_str()) > 0; }
  void remove(const char* k) override { if (ok) p.remove(k); }
};

std::string macSuffix() {
  uint8_t mac[6] = {}; esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char b[8]; snprintf(b, sizeof b, "%02X%02X", mac[4], mac[5]); return b;
}
std::string randomApPassword() { return mc::wifi::makeApPassword([]() { return (uint32_t)esp_random(); }, 10); }

void begin() {
  if (!g_mtx) g_mtx = xSemaphoreCreateMutex();
  Config c;
  Preferences p;
  if (p.begin(kNs, true)) {
    c.noPortal = p.getBool("noportal", false);
    c.rtcDrv = p.getString("rtcdrv", c.rtcDrv.c_str()).c_str();
    c.tzPosix = p.getString("tz", c.tzPosix.c_str()).c_str();
    c.utcOffset = p.getChar("utcoh", 8);
    c.weatherEnabled = p.getBool("wxon", true);
    c.locationAuto = p.getBool("wxauto", false);
    c.weatherLat = p.getDouble("wxlat", c.weatherLat);
    c.weatherLon = p.getDouble("wxlon", c.weatherLon);
    c.weatherName = p.getString("wxname", c.weatherName.c_str()).c_str();
    c.tempOffsetTenths = p.getShort("tofs", 0);
    p.end();
  }
  if (c.utcOffset < -12 || c.utcOffset > 14) c.utcOffset = 8;
  if (!isfinite(c.weatherLat) || c.weatherLat < -90 || c.weatherLat > 90) c.weatherLat = 22.3193;
  if (!isfinite(c.weatherLon) || c.weatherLon < -180 || c.weatherLon > 180) c.weatherLon = 114.1694;
  if (c.weatherName.empty() || c.weatherName.size() > 24) c.weatherName = "香港";
  NvsStr store; bool migrated = false; c.nets = mc::wifi::loadNets(store, &migrated);
  replace(c);
}
Config get() { lock(); Config c = g_cfg; unlock(); return c; }
void replace(const Config& c) { lock(); g_cfg = c; unlock(); }

bool save() {
  lock();
  if (!g_cfg.wifiSsid.empty()) {
    g_cfg.nets.upsert(g_cfg.wifiSsid, g_cfg.wifiPass, !g_cfg.wifiPassStaged);
    g_cfg.wifiSsid.clear(); g_cfg.wifiPass.clear(); g_cfg.wifiPassStaged = false;
  }
  const Config c = g_cfg;
  unlock();
  NvsStr nets; const bool ok = nets.ok && mc::wifi::saveNets(nets, c.nets);
  Preferences p; if (!p.begin(kNs, false)) return false;
  p.putBool("noportal", c.noPortal); p.putString("rtcdrv", c.rtcDrv.c_str()); p.putString("tz", c.tzPosix.c_str());
  p.putChar("utcoh", c.utcOffset); p.putBool("wxon", c.weatherEnabled); p.putBool("wxauto", c.locationAuto);
  p.putDouble("wxlat", c.weatherLat); p.putDouble("wxlon", c.weatherLon); p.putString("wxname", c.weatherName.c_str()); p.putShort("tofs", c.tempOffsetTenths);
  p.end(); return ok;
}

static bool persistNets(const Config& c) { NvsStr s; return s.ok && mc::wifi::saveNets(s, c.nets); }
bool addNet(const std::string& ssid, const std::string& pass, bool keep) { lock(); g_cfg.nets.upsert(ssid, pass, keep); Config c = g_cfg; unlock(); return persistNets(c); }
bool forgetNet(const std::string& ssid) { lock(); bool had = g_cfg.nets.forget(ssid); Config c = g_cfg; unlock(); return had && persistNets(c); }
bool promoteNet(const std::string& ssid) { lock(); bool moved = g_cfg.nets.promote(g_cfg.nets.find(ssid)); Config c = g_cfg; unlock(); return !moved || persistNets(c); }

static std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}
static bool number(const std::string& v, double lo, double hi, double& out, std::string& err) {
  char* end = nullptr; const double d = strtod(v.c_str(), &end);
  if (v.empty() || end == v.c_str() || *end || !isfinite(d) || d < lo || d > hi) { err = "number outside the valid range"; return false; }
  out = d; return true;
}

bool setKey(Config& c, const std::string& key, const std::string& raw, std::string& err) {
  const std::string v = trim(raw);
  if (key == "ssid") {
    if (v.empty() || v.size() > 32) { err = "SSID must be 1..32 bytes"; return false; }
    c.wifiSsid = v;
  } else if (key == "pass") {
    if (!v.empty() && (v.size() < 8 || v.size() > 63)) { err = "Wi-Fi password must be 8..63 characters"; return false; }
    c.wifiPass = v; c.wifiPassStaged = true;
  } else if (key == "weather") {
    if (v == "on" || v == "direct" || v == "1") c.weatherEnabled = true;
    else if (v == "off" || v == "0") c.weatherEnabled = false;
    else { err = "weather must be on or off"; return false; }
  } else if (key == "location") {
    if (v == "auto") c.locationAuto = true;
    else if (v == "fixed" || v == "manual") c.locationAuto = false;
    else { err = "location must be auto or fixed"; return false; }
  } else if (key == "city") {
    c.locationAuto = false;
    if (v == "hongkong") { c.weatherLat = 22.3193; c.weatherLon = 114.1694; c.weatherName = "香港"; }
    else if (v == "tokyo") { c.weatherLat = 35.6762; c.weatherLon = 139.6503; c.weatherName = "Tokyo"; }
    else if (v == "singapore") { c.weatherLat = 1.3521; c.weatherLon = 103.8198; c.weatherName = "Singapore"; }
    else if (v == "london") { c.weatherLat = 51.5074; c.weatherLon = -0.1278; c.weatherName = "London"; }
    else if (v == "newyork") { c.weatherLat = 40.7128; c.weatherLon = -74.0060; c.weatherName = "New York"; }
    else if (v == "losangeles") { c.weatherLat = 34.0522; c.weatherLon = -118.2437; c.weatherName = "Los Angeles"; }
    else if (v == "sydney") { c.weatherLat = -33.8688; c.weatherLon = 151.2093; c.weatherName = "Sydney"; }
    else { err = "choose a listed city"; return false; }
  } else if (key == "wxlat" || key == "wxlon") {
    double d; if (!number(v, key == "wxlat" ? -90 : -180, key == "wxlat" ? 90 : 180, d, err)) return false;
    if (key == "wxlat") c.weatherLat = d; else c.weatherLon = d;
    c.locationAuto = false;
  } else if (key == "wxname") {
    if (v.empty() || v.size() > 24) { err = "name must be 1..24 UTF-8 bytes"; return false; }
    c.weatherName = v;
  } else if (key == "utcoffset") {
    double d; if (!number(v, -12, 14, d, err) || d != floor(d)) { if (err.empty()) err = "UTC offset must be a whole hour"; return false; }
    c.utcOffset = (int8_t)d; c.tzPosix = "UTC" + std::to_string(-(int)d);
  } else if (key == "tz") {
    if (v.empty() || v.size() > 63) { err = "invalid POSIX time zone"; return false; }
    c.tzPosix = v;
  } else if (key == "tempoffset") {
    double d; if (!number(v, -10, 10, d, err)) return false;
    c.tempOffsetTenths = (int16_t)(d >= 0 ? d * 10 + 0.5 : d * 10 - 0.5);
  } else if (key == "rtc_drv") {
    if (v != "auto" && v != "pcf8563" && v != "pcf8523" && v != "ds3231") { err = "unknown RTC driver"; return false; }
    c.rtcDrv = v;
  } else if (key == "noportal") {
    c.noPortal = v == "1" || v == "on" || v == "true";
  } else { err = "unknown setting '" + key + "'"; return false; }
  return true;
}

}  // namespace config
}  // namespace plat
