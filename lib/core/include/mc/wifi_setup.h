// Pure logic of the Wi-Fi side of the bedside unit (no Arduino, host-tested): the stored network list (max 5, most recently good first),
// the bounded attempt plan of one wake, the rule that decides when the unit opens its setup access point, the WIFI: QR payload and the
// random setup-AP password. The platform code (src/platform) only supplies radio, NVS and time.
#pragma once
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>

namespace mc {
namespace wifi {

constexpr int kMaxNets = 5;

struct Net {
  std::string ssid;
  std::string pass;   // empty = open network
};

struct NetList {
  std::vector<Net> nets;   // [0] = the network that connected last (or was added last)

  bool empty() const { return nets.empty(); }
  int size() const { return (int)nets.size(); }
  int find(const std::string& ssid) const;                  // index or -1 (exact, case-sensitive: SSIDs are)
  // Add a network or replace the entry with the same SSID; it becomes [0]. The 6th network pushes the oldest one out.
  // keepOldPassIfEmpty: an existing entry keeps its password when `pass` is empty (the portal's "blank = keep").
  void upsert(const std::string& ssid, const std::string& pass, bool keepOldPassIfEmpty = false);
  bool promote(int idx);                                    // move to the front; false when idx is out of range or already 0
  bool forget(const std::string& ssid);
  bool forgetIndex(int idx);
};

// NVS blob. Parsing is tolerant: garbage -> false and an empty list.
std::string serialize(const NetList& l);
bool parse(const std::string& blob, NetList& out);
// Existing single ssid/pass keys become a one-entry list when no list is stored yet. Returns the list to use.
NetList migrate(const std::string& blob, const std::string& legacySsid, const std::string& legacyPass);

// ---- persistence (NVS in the firmware, a map in the tests) ------------------------------------------------------------------------------
struct StrStore {
  virtual ~StrStore() {}
  virtual std::string get(const char* key) = 0;                 // "" when absent
  virtual bool set(const char* key, const std::string& v) = 0;  // durable before returning
  virtual void remove(const char* key) = 0;
};
// Boot-time load. Reads "nets"; when it is missing or unreadable, builds the list from the legacy "ssid"/"pass" keys AND WRITES IT BACK AT ONCE
// (then removes the legacy keys), so the migration happens exactly once and the list never lives only in RAM. *migrated tells if it wrote.
NetList loadNets(StrStore& st, bool* migrated = nullptr);
bool saveNets(StrStore& st, const NetList& l);                  // writes "nets", then (only if that worked) removes the legacy keys

// ---- one wake: which networks, in which order, for how long -------------------------------------------------------------------------
struct PlanLimits {
  uint32_t firstMs = 8000;       // the last-good network (cached BSSID/channel first, then a scan inside that time)
  uint32_t scanMs = 3000;        // charged once for the scan that tells which of the others are in range
  uint32_t perNetMs = 6000;      // each further network that is in range
  uint32_t totalMs = 24000;      // hard cap of the whole attempt (battery)
  uint32_t minUsefulMs = 2500;   // do not start an attempt with less than this left
};
struct Attempt { int idx; uint32_t timeoutMs; };
// Attempts for the networks AFTER the first one (indices 1..count-1), given who is visible in the scan (`visible` has `count` entries;
// nullptr = scan unavailable: try all) and how much of the budget the first network and the scan already used.
std::vector<Attempt> planRest(int count, const bool* visible, uint32_t usedMs, const PlanLimits& lim = PlanLimits());

// ---- when does the unit open its setup access point -----------------------------------------------------------------------------------
enum class SetupWhy : uint8_t { None, Forced, FirstBoot, NoNetworks, AllFailed };
struct SetupInputs {
  int netCount = 0;
  uint8_t failStreak = 0;        // consecutive wakes in which no stored network could be joined (also counts wakes with no network stored)
  uint8_t backoffLevel = 0;      // grows by one each time a setup session ends without a new network; reset by any successful join
  bool forced = false;           // KEY0 + KEY2 gesture or the serial `setup` command
  bool powerOn = false;          // power-on / reset (not a timer or key wake from deep sleep)
  bool noPortal = false;         // config switch: never auto-start
  int batteryPct = -1;           // -1 unknown
};
// Consecutive failed attempts needed before the next automatic setup session: 3 (the first three wakes, about 15 min), then 12, 36, 96 -
// attempts back off to every other wake once offline (P2), so that is roughly 2 h, 6 h and 16 h by day. Keeps a long router outage from
// draining the battery with 15-minute access-point sessions.
uint8_t requiredFails(uint8_t backoffLevel);
SetupWhy decideSetup(const SetupInputs& in);

// The two counters of decideSetup(); the firmware keeps them in RTC memory (they survive deep sleep).
struct SetupTracker {
  uint8_t failStreak = 0;
  uint8_t backoffLevel = 0;
  void onJoined() { failStreak = 0; backoffLevel = 0; }                              // any stored network connected
  void onWakeWithoutWifi() { if (failStreak < 255) failStreak++; }                   // a wake in which no network could be joined (or none is stored)
  void onSessionEnded(bool gotNetwork) {                                              // the setup access point closed
    failStreak = 0;
    if (gotNetwork) backoffLevel = 0; else if (backoffLevel < 3) backoffLevel++;
  }
};
const char* setupWhyText(SetupWhy w);

} // namespace wifi
} // namespace mc
