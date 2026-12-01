#include "mc/weather.h"
#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>

namespace mc {
namespace {

bool number(JsonVariantConst v, double& out) {
  if (!v.is<float>()) return false;
  out = v.as<double>(); return isfinite(out);
}
int roundC(double x) { const int r = (int)(x >= 0 ? x + 0.5 : x - 0.5); return r == 0 ? 0 : r; }
void condition(int code, const char*& zh, const char*& icon) {
  if (code == 0 || code == 1) { zh = "晴"; icon = "sun"; }
  else if (code == 2) { zh = "多雲"; icon = "partly"; }
  else if (code == 3) { zh = "陰"; icon = "cloud"; }
  else if (code == 45 || code == 48) { zh = "霧"; icon = "fog"; }
  else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) { zh = "雨"; icon = "rain"; }
  else if ((code >= 71 && code <= 77) || code == 85 || code == 86) { zh = "雪"; icon = "snow"; }
  else if (code >= 95 && code <= 99) { zh = "雷雨"; icon = "storm"; }
  else { zh = "陰"; icon = "cloud"; }
}
bool dailyNumber(JsonVariantConst daily, const char* key, int index, double& out) { return number(daily[key][index], out); }
bool hourEpoch(const char* text, int utcOffsetSec, int64_t& epoch, int& hour) {
  if (!text || strlen(text) != 16 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':') return false;
  int y, mo, d, h, mi;
  if (sscanf(text, "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi) != 5 || h < 0 || h > 23 || mi < 0 || mi > 59) return false;
  epoch = utcFromCivil(y, mo, d, h, mi, 0) - utcOffsetSec; hour = h; return true;
}

}  // namespace

bool parseIpWhois(const std::string& json, GeoFix& out) {
  if (json.empty() || json.size() > 8192) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, DeserializationOption::NestingLimit(4)) || !doc.is<JsonObject>()) return false;
  if (!doc["success"].is<bool>() || !doc["success"].as<bool>()) return false;
  GeoFix fix;
  if (!number(doc["latitude"], fix.lat) || !number(doc["longitude"], fix.lon) || fix.lat < -90 || fix.lat > 90 || fix.lon < -180 || fix.lon > 180) return false;
  if (doc["city"].is<const char*>()) fix.city = doc["city"].as<const char*>();
  if (fix.city.empty() || fix.city.size() > 24) fix.city = "Automatic";
  out = fix; return true;
}

std::string openMeteoUrl(double lat, double lon) {
  char b[768];
  snprintf(b, sizeof b, "https://api.open-meteo.com/v1/forecast?latitude=%.5f&longitude=%.5f&current=weather_code,temperature_2m,is_day&daily=temperature_2m_max,temperature_2m_min,weathercode&hourly=precipitation_probability,precipitation&timezone=auto&forecast_days=4", lat, lon);
  return b;
}

bool parseOpenMeteo(const std::string& json, int64_t fetchedEpoch, const TzRule& homeTz, ScreenModel& out) {
  if (json.empty() || json.size() > 24 * 1024 || fetchedEpoch <= 0) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, DeserializationOption::NestingLimit(7)) || !doc.is<JsonObject>()) return false;
  JsonVariantConst daily = doc["daily"];
  double hi, lo, dailyCode;
  if (!dailyNumber(daily, "temperature_2m_max", 0, hi) || !dailyNumber(daily, "temperature_2m_min", 0, lo) || !dailyNumber(daily, "weathercode", 0, dailyCode)) return false;
  double currentCode;
  const bool hasCurrent = number(doc["current"]["weather_code"], currentCode);
  const char* zh; const char* icon;
  condition((int)(hasCurrent ? currentCode : dailyCode), zh, icon);
  out.weather = WeatherView();
  out.weather.show = true; out.weather.condZh = zh; out.weather.icon = icon;
  out.weather.highC = roundC(hi); out.weather.lowC = roundC(lo);
  double temp;
  if (number(doc["current"]["temperature_2m"], temp)) { out.weather.hasNow = true; out.weather.nowC = roundC(temp); }
  out.calm.forecast.clear();
  for (int i = 1; i <= 3; i++) {
    double fhi, flo, fcode;
    if (!dailyNumber(daily, "temperature_2m_max", i, fhi) || !dailyNumber(daily, "temperature_2m_min", i, flo) || !dailyNumber(daily, "weathercode", i, fcode)) continue;
    JsonVariantConst dateValue = daily["time"][i];
    int64_t day;
    if (!dateValue.is<const char*>() || !parseDayKey(dateValue.as<const char*>(), day)) continue;
    ForecastView f; f.weekday = civilWeekdayShortZh(day); condition((int)fcode, zh, icon); f.icon = icon;
    char temps[32]; snprintf(temps, sizeof temps, "%d/%d°", roundC(fhi), roundC(flo)); f.temps = temps;
    out.calm.forecast.push_back(f);
  }
  out.calm.rainZh.clear();
  const int64_t hourStart = fetchedEpoch / 3600 * 3600;
  JsonVariantConst hourly = doc["hourly"];
  const int weatherUtcOffset = doc["utc_offset_seconds"].is<int>() ? doc["utc_offset_seconds"].as<int>() : homeTz.stdOff;
  JsonArrayConst times = hourly["time"].as<JsonArrayConst>();
  int index = 0;
  for (JsonVariantConst tv : times) {
    const int i = index++;
    int64_t at; int hour;
    if (!tv.is<const char*>() || !hourEpoch(tv.as<const char*>(), weatherUtcOffset, at, hour)) continue;
    if (at < hourStart || at >= fetchedEpoch + 4 * 3600) continue;
    double probability = 0, mm = 0;
    const bool hasProbability = number(hourly["precipitation_probability"][i], probability);
    const bool hasMm = number(hourly["precipitation"][i], mm);
    if ((hasProbability && probability >= 50) || (hasMm && mm >= 0.2)) { out.calm.rainZh = "有雨"; break; }
  }
  return true;
}

}  // namespace mc
