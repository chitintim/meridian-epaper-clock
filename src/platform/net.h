#pragma once
#include <stdint.h>
#include <string>
#include "config.h"

namespace plat {
namespace net {

struct HttpRequest {
  std::string method = "GET", url;
  uint32_t timeoutMs = 8000;
};
struct HttpResponse {
  int status = 0;
  std::string body;
};
struct WifiCache {
  uint8_t bssid[6];
  uint8_t channel;
  bool valid;
  uint32_t ssidHash;
};
struct JoinResult { bool ok = false; int idx = -1; int tried = 0; uint32_t ms = 0; };

void pause(bool paused);
bool connected();
void applyTimezone(const char* posix);
JoinResult connectList(const Config& c, WifiCache& cache);
void radioOff();
bool syncNtp(const std::string& tzPosix, uint32_t timeoutMs);
void executeRequest(const HttpRequest& req, HttpResponse& rsp);

}  // namespace net
}  // namespace plat
