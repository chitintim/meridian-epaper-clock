#pragma once
#include <stdint.h>
#include <string>
#include "mc/wifi_qr.h"
#include "mc/wifi_setup.h"

namespace plat {

struct Config {
  mc::wifi::NetList nets;
  std::string wifiSsid, wifiPass;
  bool wifiPassStaged = false;
  bool noPortal = false;
  std::string rtcDrv = "pcf8563";
  std::string tzPosix = "UTC-8";
  int8_t utcOffset = 8;
  bool weatherEnabled = true;
  bool locationAuto = false;
  double weatherLat = 22.3193, weatherLon = 114.1694;
  std::string weatherName = "香港";
  int16_t tempOffsetTenths = 0;

  const std::string& primarySsid() const { static const std::string none; return nets.empty() ? none : nets.nets[0].ssid; }
  const std::string& primaryPass() const { static const std::string none; return nets.empty() ? none : nets.nets[0].pass; }
  bool wifiConfigured() const { return !nets.empty(); }
};

namespace config {
void begin();
Config get();
void replace(const Config& c);
bool save();
bool setKey(Config& c, const std::string& key, const std::string& value, std::string& err);
std::string macSuffix();
std::string randomApPassword();
bool addNet(const std::string& ssid, const std::string& pass, bool keepOldPassIfEmpty = false);
bool forgetNet(const std::string& ssid);
bool promoteNet(const std::string& ssid);
}  // namespace config
}  // namespace plat
