// The setup portal as a pure request handler (no Arduino, host-tested): routes, validation, JSON and the iPhone-friendly page.
// src/platform/portal.cpp feeds it from the WebServer and implements PortalOps with the real radio / NVS.
#pragma once
#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace mc {
namespace portal {

struct Req {
  std::string method;                          // "GET" / "POST"
  std::string path;                            // without query
  std::string host;                            // Host header (may be empty)
  std::map<std::string, std::string> args;     // query + form fields
};
struct Resp {
  int status = 200;
  std::string contentType = "text/html; charset=utf-8";
  std::string body;
  std::string location;                        // set with 302
};

struct ScanEntry { std::string ssid; int rssi = 0; bool secure = true; };
enum class JoinState : uint8_t { Idle, Trying, Ok, Failed };
enum class JoinFail : uint8_t { None, WrongPassword, NotFound, Other };
struct JoinStatus { JoinState state = JoinState::Idle; JoinFail why = JoinFail::None; bool serverReady = true; };
struct Advanced {
  std::string tz, weatherName;
  bool ready = true;
  bool locationAuto = false;
  int utcOffset = 8;
  bool weatherEnabled = true;
  double weatherLat = 22.32, weatherLon = 114.17;
};

struct Ops {
  virtual ~Ops() {}
  virtual std::vector<ScanEntry> scan(bool rescan) = 0;               // cached list unless rescan (rescan blocks 2-3 s)
  virtual std::vector<std::string> saved() = 0;                       // stored SSIDs, newest first (names only)
  virtual bool beginJoin(const std::string& ssid, const std::string& pass, bool keepOldPass, std::string& err) = 0;
  virtual JoinStatus joinStatus() = 0;
  virtual bool forget(const std::string& ssid) = 0;
  virtual bool setAdvanced(const std::string& key, const std::string& value, std::string& err) = 0;   // validated platform configuration keys
  virtual Advanced advanced() = 0;
  virtual void activity() = 0;                                        // every real request: restarts the idle timeout
};

extern const char* const kApIp;       // "192.168.4.1"

class App {
 public:
  explicit App(Ops& ops) : ops_(ops) {}
  Resp handle(const Req& r);

 private:
  Ops& ops_;
};

// helpers (tested)
std::string jsonEscape(const std::string& s);
bool isProbePath(const std::string& path);           // captive-portal probes of iOS / Android / Windows / Firefox
std::string pageHtml();                               // the one HTML page (inline CSS + JS, no external resources)
const char* joinMessageZh(JoinState s, JoinFail f, bool serverReady);
const char* joinMessageEn(JoinState s, JoinFail f, bool serverReady);
bool validSsid(const std::string& s, std::string& err);
bool validPass(const std::string& s, std::string& err);

} // namespace portal
} // namespace mc
