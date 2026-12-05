#include "mc/wifi_setup.h"
#include <ArduinoJson.h>
#include <ctype.h>
#include <string.h>
#include <algorithm>

namespace mc {
namespace wifi {

int NetList::find(const std::string& ssid) const {
  for (size_t i = 0; i < nets.size(); i++) if (nets[i].ssid == ssid) return (int)i;
  return -1;
}

void NetList::upsert(const std::string& ssid, const std::string& pass, bool keepOldPassIfEmpty) {
  if (ssid.empty()) return;
  std::string pw = pass;
  const int i = find(ssid);
  if (i >= 0) {
    if (pw.empty() && keepOldPassIfEmpty) pw = nets[i].pass;
    nets.erase(nets.begin() + i);
  }
  nets.insert(nets.begin(), Net{ssid, pw});
  if ((int)nets.size() > kMaxNets) nets.resize(kMaxNets);
}

bool NetList::promote(int idx) {
  if (idx <= 0 || idx >= (int)nets.size()) return false;
  Net n = nets[idx];
  nets.erase(nets.begin() + idx);
  nets.insert(nets.begin(), n);
  return true;
}

bool NetList::forget(const std::string& ssid) { return forgetIndex(find(ssid)); }
bool NetList::forgetIndex(int idx) {
  if (idx < 0 || idx >= (int)nets.size()) return false;
  nets.erase(nets.begin() + idx);
  return true;
}

std::string serialize(const NetList& l) {
  JsonDocument d;
  d["v"] = 1;
  JsonArray a = d["n"].to<JsonArray>();
  for (const Net& n : l.nets) {
    JsonArray e = a.add<JsonArray>();
    e.add(n.ssid);
    e.add(n.pass);
  }
  std::string out;
  serializeJson(d, out);
  return out;
}

bool parse(const std::string& blob, NetList& out) {
  out.nets.clear();
  if (blob.empty()) return false;
  JsonDocument d;
  if (deserializeJson(d, blob)) return false;
  JsonArrayConst a = d["n"].as<JsonArrayConst>();
  if (a.isNull()) return false;
  for (JsonArrayConst e : a) {
    const char* s = e[0] | "";
    const char* p = e[1] | "";
    if (!*s || strlen(s) > 32) continue;
    if ((int)out.nets.size() >= kMaxNets) break;
    if (out.find(s) >= 0) continue;
    out.nets.push_back(Net{s, p});
  }
  return true;
}

NetList migrate(const std::string& blob, const std::string& legacySsid, const std::string& legacyPass) {
  NetList l;
  if (parse(blob, l)) return l;
  l.nets.clear();
  if (!legacySsid.empty()) l.nets.push_back(Net{legacySsid, legacyPass});
  return l;
}

bool saveNets(StrStore& st, const NetList& l) {
  if (!st.set("nets", serialize(l))) return false;
  st.remove("ssid");
  st.remove("pass");
  return true;
}

NetList loadNets(StrStore& st, bool* migrated) {
  if (migrated) *migrated = false;
  NetList l;
  if (parse(st.get("nets"), l)) return l;                        // an empty but valid list is a real answer (everything forgotten)
  l = migrate("", st.get("ssid"), st.get("pass"));
  if (!l.empty()) {
    if (saveNets(st, l) && migrated) *migrated = true;
  }
  return l;
}

std::vector<Attempt> planRest(int count, const bool* visible, uint32_t usedMs, const PlanLimits& lim) {
  std::vector<Attempt> out;
  uint32_t used = usedMs;
  for (int i = 1; i < count; i++) {
    if (visible && !visible[i]) continue;
    if (used >= lim.totalMs) break;
    const uint32_t left = lim.totalMs - used;
    if (left < lim.minUsefulMs) break;
    const uint32_t t = std::min(lim.perNetMs, left);
    out.push_back(Attempt{i, t});
    used += t;
  }
  return out;
}

uint8_t requiredFails(uint8_t level) {
  static const uint8_t k[] = {12, 96, 192, 255};
  return k[level > 3 ? 3 : level];
}

SetupWhy decideSetup(const SetupInputs& in) {
  if (in.forced) return SetupWhy::Forced;
  if (in.noPortal) return SetupWhy::None;
  if (in.batteryPct >= 0 && in.batteryPct < 15) return SetupWhy::None;       // do not spend the last charge on an access point
  if (in.netCount == 0 && in.powerOn) return SetupWhy::FirstBoot;
  if (in.failStreak >= requiredFails(in.backoffLevel)) return in.netCount == 0 ? SetupWhy::NoNetworks : SetupWhy::AllFailed;
  return SetupWhy::None;
}

const char* setupWhyText(SetupWhy w) {
  switch (w) {
    case SetupWhy::Forced: return "requested (keys / serial)";
    case SetupWhy::FirstBoot: return "first power-on, no Wi-Fi stored";
    case SetupWhy::NoNetworks: return "no Wi-Fi stored";
    case SetupWhy::AllFailed: return "no stored Wi-Fi could be joined";
    default: return "none";
  }
}

} // namespace wifi
} // namespace mc
