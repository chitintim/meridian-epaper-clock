#include "mc/timeutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mc {

int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}
int64_t utcFromCivil(int y, int m, int d, int h, int mi, int s) { return daysFromCivil(y, m, d) * 86400 + h * 3600 + mi * 60 + s; }

bool parseTz(const std::string& s, TzRule& out) {
  out = TzRule();
  if (s == "HKT-8") { out.valid = true; out.stdOff = 8 * 3600; return true; }
  if (s.rfind("UTC", 0) != 0) return false;
  const char* p = s.c_str() + 3;
  char* end = nullptr;
  const long posixHours = strtol(p, &end, 10);
  if (end == p || *end || posixHours < -14 || posixHours > 12) return false;
  out.valid = true; out.stdOff = -(int)posixHours * 3600; return true;
}
LocalTime toLocal(const TzRule& tz, int64_t epoch) {
  const int offset = tz.valid ? tz.stdOff : 0;
  int64_t value = epoch + offset;
  int64_t days = value / 86400, rem = value % 86400;
  if (rem < 0) { rem += 86400; days--; }
  LocalTime t; t.offsetSec = offset;
  t.hour = rem / 3600; t.minute = (rem % 3600) / 60; t.second = rem % 60;
  t.wday = (int)(((days % 7) + 11) % 7);
  int64_t z = days + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int y = (int)yoe + (int)era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  t.day = (int)(doy - (153 * mp + 2) / 5 + 1);
  t.month = (int)(mp < 10 ? mp + 3 : mp - 9);
  t.year = y + (t.month <= 2);
  return t;
}
int64_t epochFromLocal(const TzRule& tz, int y, int mo, int d, int h, int mi, int s) { return utcFromCivil(y, mo, d, h, mi, s) - (tz.valid ? tz.stdOff : 0); }
const char* periodWordOfHour(int hour) {
  static const char* words[] = {"凌晨", "早上", "中午", "下午", "晚上"};
  return words[hour < 6 ? 0 : hour < 12 ? 1 : hour < 14 ? 2 : hour < 18 ? 3 : 4];
}
std::string clock12(const LocalTime& t) {
  char b[16]; snprintf(b, sizeof b, "%d:%02d", t.hour % 12 ? t.hour % 12 : 12, t.minute); return b;
}
const char* weekdayZhOf(const LocalTime& t) {
  static const char* days[] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
  return days[((t.wday % 7) + 7) % 7];
}
std::string dateShortZh(const LocalTime& t) {
  char b[32]; snprintf(b, sizeof b, "%d月%d日", t.month, t.day); return b;
}
std::string civilWeekdayShortZh(int64_t days) {
  static const char* daysZh = "日一二三四五六";
  const int wday = (int)(((days % 7) + 11) % 7);
  return std::string(daysZh + wday * 3, 3);
}
bool parseDayKey(const std::string& key, int64_t& days) {
  int y, m, d; char tail;
  if (sscanf(key.c_str(), "%d-%d-%d%c", &y, &m, &d, &tail) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  days = daysFromCivil(y, m, d); return true;
}

}  // namespace mc
