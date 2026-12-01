#include "net.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>
#include "platform.h"

namespace plat {
namespace net {

void applyTimezone(const char* posix) { if (posix && *posix) { setenv("TZ", posix, 1); tzset(); } }
bool connected() { return WiFi.status() == WL_CONNECTED; }
void pause(bool) {}

class CapSink : public Stream {
 public:
  CapSink(std::string& out, size_t cap) : out_(out), cap_(cap) {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* b, size_t n) override {
    if (out_.size() + n > cap_) { over_ = true; return 0; }
    out_.append((const char*)b, n); return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  bool over() const { return over_; }
 private:
  std::string& out_; size_t cap_; bool over_ = false;
};

void executeRequest(const HttpRequest& req, HttpResponse& rsp) {
  rsp = HttpResponse();
  if (!connected()) return;
  NetworkClientSecure secure;
  NetworkClient plain;
  HTTPClient http;
  http.setReuse(false);
  http.setUserAgent("Meridian-Epaper-Clock/1");
  http.setConnectTimeout(req.timeoutMs);
  http.setTimeout(req.timeoutMs);
  const bool https = req.url.rfind("https://", 0) == 0;
  if (https) secure.useBuiltinCACertBundle();
  if (!(https ? http.begin(secure, req.url.c_str()) : http.begin(plain, req.url.c_str()))) return;
  http.addHeader("Accept", "application/json");
  const uint32_t start = millis();
  int code = http.sendRequest(req.method.c_str());
  if (code > 0) {
    CapSink sink(rsp.body, 24 * 1024);
    if (http.getSize() != 0 && (http.writeToStream(&sink) < 0 || sink.over())) { code = 0; rsp.body.clear(); }
    rsp.status = code;
  }
  http.end();
  logf("http", "%s %s -> %d (%lu ms, %u B)", req.method.c_str(), urlForLog(req.url).c_str(), rsp.status,
       (unsigned long)(millis() - start), (unsigned)rsp.body.size());
}

static bool waitConnected(uint32_t ms) {
  const uint32_t start = millis();
  while (millis() - start < ms) { if (connected()) return true; delay(25); }
  return connected();
}
static uint32_t ssidHash(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) { h ^= c; h *= 16777619u; }
  return h ? h : 1;
}
static bool joinOne(const mc::wifi::Net& n, WifiCache* cache, uint32_t timeoutMs) {
  const char* pass = n.pass.empty() ? nullptr : n.pass.c_str();
  const uint32_t start = millis();
  bool ok = false;
  if (cache && cache->valid && cache->ssidHash == ssidHash(n.ssid)) {
    WiFi.begin(n.ssid.c_str(), pass, cache->channel, cache->bssid, true);
    ok = waitConnected(std::min<uint32_t>(timeoutMs, 3000));
    if (!ok) WiFi.disconnect(false);
  }
  if (!ok && millis() - start < timeoutMs) {
    WiFi.begin(n.ssid.c_str(), pass);
    ok = waitConnected(timeoutMs - (millis() - start));
  }
  if (!ok) WiFi.disconnect(false);
  return ok;
}

JoinResult connectList(const Config& c, WifiCache& cache) {
  JoinResult result;
  if (!c.wifiConfigured()) return result;
  WiFi.persistent(false); WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(false);
  char host[24]; snprintf(host, sizeof host, "meridian-%s", config::macSuffix().c_str()); WiFi.setHostname(host);
  const uint32_t start = millis();
  for (int i = 0; i < c.nets.size() && i < 2; i++) {
    result.tried++;
    if (joinOne(c.nets.nets[i], i == 0 ? &cache : nullptr, i == 0 ? 8000 : 6000)) {
      uint8_t* bssid = WiFi.BSSID();
      if (bssid) { memcpy(cache.bssid, bssid, 6); cache.channel = WiFi.channel(); cache.valid = true; cache.ssidHash = ssidHash(c.nets.nets[i].ssid); }
      result.ok = true; result.idx = i; result.ms = millis() - start;
      logf("wifi", "connected to \"%s\" in %lu ms", c.nets.nets[i].ssid.c_str(), (unsigned long)result.ms);
      return result;
    }
  }
  result.ms = millis() - start;
  logf("wifi", "no stored network joined (%d tried)", result.tried);
  return result;
}

void radioOff() {
  if (WiFi.getMode() == WIFI_MODE_NULL) return;
  WiFi.disconnect(true, false); WiFi.mode(WIFI_OFF);
}

static volatile bool g_sntpDone = false;
static void onSntpDone(struct timeval*) { g_sntpDone = true; }
bool syncNtp(const std::string& tz, uint32_t timeoutMs) {
  g_sntpDone = false;
  sntp_set_time_sync_notification_cb(onSntpDone);
  configTzTime(tz.c_str(), "pool.ntp.org", "time.cloudflare.com");
  const uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    if (g_sntpDone && (int64_t)time(nullptr) >= kMinValidEpoch) return true;
    delay(50);
  }
  return false;
}

}  // namespace net
}  // namespace plat
