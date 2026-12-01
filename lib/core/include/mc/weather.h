#pragma once
#include <stdint.h>
#include <string>
#include "clock_model.h"
#include "mc/timeutil.h"

namespace mc {

struct GeoFix {
  double lat = 0, lon = 0;
  std::string city;
};
bool parseIpWhois(const std::string& json, GeoFix& out);
std::string openMeteoUrl(double lat, double lon);
bool parseOpenMeteo(const std::string& json, int64_t fetchedEpoch, const TzRule& homeTz, ScreenModel& out);

}  // namespace mc
