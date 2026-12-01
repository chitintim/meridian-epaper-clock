#pragma once
#include <stdint.h>
#include <string>

namespace mc {

constexpr int64_t kMinValidEpoch = 1790812800;
struct TzRule { bool valid = false; int stdOff = 0; };
struct LocalTime {
  int year = 1970, month = 1, day = 1, hour = 0, minute = 0, second = 0;
  int wday = 4;
  int offsetSec = 0;
};
bool parseTz(const std::string& s, TzRule& out);
LocalTime toLocal(const TzRule& tz, int64_t epoch);
int64_t daysFromCivil(int y, int m, int d);
int64_t utcFromCivil(int y, int m, int d, int h, int mi, int s);
int64_t epochFromLocal(const TzRule& tz, int y, int mo, int d, int h, int mi, int s);
const char* periodWordOfHour(int hour);
std::string clock12(const LocalTime& t);
std::string dateShortZh(const LocalTime& t);
const char* weekdayZhOf(const LocalTime& t);
std::string civilWeekdayShortZh(int64_t daysSinceEpoch);
bool parseDayKey(const std::string& key, int64_t& daysSinceEpoch);

}  // namespace mc
