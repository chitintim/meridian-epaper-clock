#pragma once
#include <stdint.h>
#include <string>
#include <vector>

namespace mc {

struct ForecastView {
  std::string weekday, icon, temps;
};

struct WeatherView {
  bool show = false;
  bool hasNow = false;
  int nowC = 0;
  int highC = 0, lowC = 0;
  std::string condZh, icon;
};

struct CalmHome {
  std::string lunarZh, indoorZh, rainZh;
  std::vector<ForecastView> forecast;
};

struct ScreenModel {
  bool clockKnown = false;
  int batteryPct = -1;
  bool batteryCharging = false;
  std::string periodZh, clockText, dateShort, weekdayZh;
  WeatherView weather;
  CalmHome calm;
};

}  // namespace mc
