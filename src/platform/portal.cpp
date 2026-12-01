#include "portal.h"
#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <algorithm>
#include <vector>
#include "config.h"
#include "mc/portal_app.h"
#include "net.h"
#include "platform.h"

namespace plat {
namespace portal {

// The WPA2 password is generated for each session, lives only in RAM, and is shown on the e-paper.
// Stored Wi-Fi passwords are never returned to the page. Idle sessions close after 15 minutes.
static uint32_t kIdleTimeoutMs = 15UL * 60UL * 1000UL;
static const uint32_t kJoinTimeoutMs = 22000;       // one join attempt from the page (scan + auth + DHCP)
static const uint32_t kCloseAfterJoinMs = 7000;     // the page polls /api/status once more and shows "done" before the AP disappears

static DNSServer* g_dns = nullptr;
static WebServer* g_web = nullptr;
static bool g_active = false;
static bool g_restartOnJoin = true;
static Outcome g_outcome = Outcome::Idle;
static uint32_t g_lastActivity = 0;
static uint32_t g_closeAt = 0;
static uint32_t g_rebootAt = 0;
static bool g_added = false;
static IPAddress g_ip(192, 168, 4, 1);
static std::string g_pass;                           // this session's AP password (RAM only)
static uint32_t g_cpuBefore = 0;

// ---- join attempt
static mc::portal::JoinState g_joinState = mc::portal::JoinState::Idle;
static mc::portal::JoinFail g_joinWhy = mc::portal::JoinFail::None;
static std::string g_joinSsid, g_joinPass;
static bool g_joinKeepPass = false;
static uint32_t g_joinStartMs = 0;
static volatile uint8_t g_lastDiscReason = 0;
static volatile bool g_discSeen = false;
static std::vector<mc::portal::ScanEntry> g_scan;
static bool g_scanned = false;

void setIdleTimeoutMs(uint32_t ms) { kIdleTimeoutMs = ms; }
void setRestartOnJoin(bool r) { g_restartOnJoin = r; }
std::string ssid() { return std::string("Meridian-") + config::macSuffix(); }
std::string password() { return g_pass; }
bool active() { return g_active; }
Outcome outcome() { return g_outcome; }
bool addedNetwork() { return g_added; }

void prepare() { g_pass = config::randomApPassword(); }

static void onWifiEvent(arduino_event_id_t ev, arduino_event_info_t info) {
  if (ev == ARDUINO_EVENT_WIFI_AP_STACONNECTED) g_lastActivity = millis();   // a phone joined: counts as activity (an idle, already joined phone does not)
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) { g_lastDiscReason = info.wifi_sta_disconnected.reason; g_discSeen = true; }
}

static void doScan() {
  g_scan.clear();
  const int n = WiFi.scanNetworks(false, false, false, 150);
  for (int i = 0; i < n; i++) {
    const std::string name = WiFi.SSID(i).c_str();
    if (name.empty() || name.size() > 32 || name.rfind("Meridian-", 0) == 0) continue;
    bool dup = false;
    for (auto& e : g_scan) if (e.ssid == name) { dup = true; if (WiFi.RSSI(i) > e.rssi) e.rssi = WiFi.RSSI(i); }
    if (dup) continue;
    mc::portal::ScanEntry e;
    e.ssid = name;
    e.rssi = WiFi.RSSI(i);
    e.secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    g_scan.push_back(e);
  }
  WiFi.scanDelete();
  std::sort(g_scan.begin(), g_scan.end(), [](const mc::portal::ScanEntry& a, const mc::portal::ScanEntry& b) { return a.rssi > b.rssi; });
  if (g_scan.size() > 20) g_scan.resize(20);
  g_scanned = true;
}

namespace {
struct RealOps : mc::portal::Ops {
  std::vector<mc::portal::ScanEntry> scan(bool rescan) override {
    if (rescan || !g_scanned) doScan();
    return g_scan;
  }
  std::vector<std::string> saved() override {
    std::vector<std::string> v;
    for (const auto& n : config::get().nets.nets) v.push_back(n.ssid);
    return v;
  }
  bool beginJoin(const std::string& s, const std::string& p, bool keep, std::string& err) override {
    if (g_joinState == mc::portal::JoinState::Trying) { err = "already connecting"; return false; }
    g_joinSsid = s;
    g_joinPass = p;
    g_joinKeepPass = keep;
    g_joinState = mc::portal::JoinState::Trying;
    g_joinWhy = mc::portal::JoinFail::None;
    g_discSeen = false;
    g_lastDiscReason = 0;
    g_joinStartMs = millis();
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false);
    WiFi.begin(s.c_str(), p.empty() ? nullptr : p.c_str());
    logf("portal", "join attempt to \"%s\" (password %s)", s.c_str(), p.empty() ? "none/open" : "set");
    return true;
  }
  mc::portal::JoinStatus joinStatus() override {
    mc::portal::JoinStatus st;
    st.state = g_joinState;
    st.why = g_joinWhy;
    st.serverReady = true;
    return st;
  }
  bool forget(const std::string& s) override { return config::forgetNet(s); }
  bool setAdvanced(const std::string& key, const std::string& value, std::string& err) override {
    Config c = config::get();
    if (!config::setKey(c, key, value, err)) return false;
    config::replace(c);
    if (!config::save()) { err = "could not write flash (NVS)"; return false; }
    logf("portal", "setting saved: %s", key.c_str());
    return true;
  }
  mc::portal::Advanced advanced() override {
    const Config c = config::get();
    mc::portal::Advanced a;
    a.tz = c.tzPosix;
    a.ready = true;
    a.locationAuto = c.locationAuto;
    a.weatherEnabled = c.weatherEnabled;
    a.weatherLat = c.weatherLat;
    a.weatherLon = c.weatherLon;
    a.weatherName = c.weatherName;
    return a;
  }
  void activity() override { g_lastActivity = millis(); }
};
RealOps g_ops;
mc::portal::App* g_app = nullptr;
}  // namespace

static void handleAny() {
  mc::portal::Req r;
  r.method = g_web->method() == HTTP_POST ? "POST" : "GET";
  r.path = g_web->uri().c_str();
  r.host = g_web->hostHeader().c_str();
  for (int i = 0; i < g_web->args(); i++) r.args[g_web->argName(i).c_str()] = g_web->arg(i).c_str();
  const mc::portal::Resp resp = g_app->handle(r);
  g_web->sendHeader("Cache-Control", "no-store");
  if (!resp.location.empty()) g_web->sendHeader("Location", resp.location.c_str(), true);
  g_web->send(resp.status, resp.contentType.c_str(), resp.body.c_str());
}

bool start(const char* why) {
  if (g_active) return true;
  if (g_pass.empty()) prepare();
  logf("portal", "starting setup portal (%s)", why);
  net::pause(true);
  WiFi.persistent(false);
  static bool eventsRegistered = false;
  if (!eventsRegistered) { WiFi.onEvent(onWifiEvent); eventsRegistered = true; }
  WiFi.mode(WIFI_AP_STA);                                    // STA stays free for scans and for the join attempt of the page
  WiFi.softAPConfig(g_ip, g_ip, IPAddress(255, 255, 255, 0));
  const std::string name = ssid();
  const bool up = WiFi.softAP(name.c_str(), g_pass.c_str(), 1, 0, 2);
  if (!up) {
    logf("portal", "softAP failed");
    net::pause(false);
    return false;
  }
  if (!g_dns) g_dns = new DNSServer();
  g_dns->setErrorReplyCode(DNSReplyCode::NoError);
  g_dns->start(53, "*", g_ip);                                // every name resolves to us: the phone's captive-portal probe lands on the page
  if (!g_app) g_app = new mc::portal::App(g_ops);
  if (!g_web) {
    g_web = new WebServer(80);
    g_web->onNotFound(handleAny);                             // everything (also "/") goes through the pure handler
  }
  g_web->begin();
  g_joinState = mc::portal::JoinState::Idle;
  g_added = false;
  g_scanned = false;
  g_closeAt = 0;
  g_active = true;
  g_outcome = Outcome::Running;
  g_lastActivity = millis();
  doScan();                                                   // list ready before the phone asks (the AP is up meanwhile)
  g_lastActivity = millis();
  g_cpuBefore = getCpuFrequencyMhz();
  if (g_cpuBefore > 80) setCpuFrequencyMhz(80);               // the AP needs no speed; about 20-30 mA less for up to 15 minutes
  Serial.printf("[portal] setup network %s is up (password: on the screen only); page http://192.168.4.1/, closes after %lu min without activity\n", name.c_str(),
                (unsigned long)(kIdleTimeoutMs / 60000UL));
  return true;
}

void stop() {
  if (!g_active) return;
  g_web->stop();
  g_dns->stop();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  if (g_cpuBefore > 80) setCpuFrequencyMhz(g_cpuBefore);
  g_active = false;
  g_pass.clear();                                             // the password dies with the session
  g_scan.clear();
  net::pause(false);
  if (g_outcome == Outcome::Running) g_outcome = Outcome::Stopped;
  logf("portal", "setup portal closed");
}

static void pollJoin() {
  using mc::portal::JoinFail;
  using mc::portal::JoinState;
  if (g_joinState != JoinState::Trying) return;
  if (WiFi.status() == WL_CONNECTED) {
    config::addNet(g_joinSsid, g_joinPass, g_joinKeepPass);          // newest first; persisted at once
    g_added = true;
    g_joinState = JoinState::Ok;
    logf("portal", "joined \"%s\" and stored it (%d stored)", g_joinSsid.c_str(), config::get().nets.size());
    g_joinPass.assign(g_joinPass.size(), '\0');
    g_joinPass.clear();
    g_closeAt = millis() + kCloseAfterJoinMs;
    return;
  }
  const bool timedOut = millis() - g_joinStartMs > kJoinTimeoutMs;
  const uint8_t rs = g_lastDiscReason;
  const bool noAp = g_discSeen && rs == WIFI_REASON_NO_AP_FOUND;
  const bool auth = g_discSeen && (rs == WIFI_REASON_AUTH_FAIL || rs == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || rs == WIFI_REASON_HANDSHAKE_TIMEOUT ||
                                   rs == WIFI_REASON_AUTH_EXPIRE || rs == WIFI_REASON_MIC_FAILURE || rs == WIFI_REASON_ASSOC_EXPIRE);
  if (noAp || auth || timedOut) {
    g_joinWhy = auth ? JoinFail::WrongPassword : (noAp ? JoinFail::NotFound : JoinFail::Other);
    g_joinState = JoinState::Failed;
    WiFi.disconnect(false);
    logf("portal", "join failed (reason %u): %s", (unsigned)rs, auth ? "password" : noAp ? "not found" : "other");
  }
}

void service() {
  if (g_rebootAt && (int32_t)(millis() - g_rebootAt) >= 0) {
    logf("portal", "restarting");
    delay(100);
    ESP.restart();
  }
  if (!g_active) return;
  g_dns->processNextRequest();
  g_web->handleClient();
  pollJoin();
  if (g_closeAt && (int32_t)(millis() - g_closeAt) >= 0) {
    g_closeAt = 0;
    g_outcome = Outcome::Joined;
    stop();
    if (g_restartOnJoin) g_rebootAt = millis() + 300;
    return;
  }
  if (millis() - g_lastActivity > kIdleTimeoutMs) {
    logf("portal", "idle timeout");
    g_outcome = Outcome::IdleTimeout;
    stop();
  }
}

} // namespace portal
} // namespace plat
