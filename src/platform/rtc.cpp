#include "rtc.h"
#include <Arduino.h>
#include <sys/time.h>
#include <time.h>
#include "config.h"
#include "i2c_util.h"
#include "platform.h"

// Register maps (datasheets):
//  PCF8523  0x00 Control_1 [CAP_SEL T STOP SR 12_24 SIE AIE CIE]; 0x02 Control_3 [PM2..PM0 - BSF BLF BSIE BLIE] (PM=000 standard
//           battery switch-over + low-battery detect; power-on default PM=111 = switch-over DISABLED); 0x03..0x09 sec[OS|BCD] min hour
//           day weekday(0-6) month year(00-99); 0x0F Tmr_CLKOUT_ctrl (default 0x38).
//  PCF8563  0x00 Control_status_1 [TEST1 - STOP - TESTC - - -]; 0x01 Control_status_2; 0x02 VL_seconds [VL|BCD]; 0x03 min; 0x04 hour;
//           0x05 day; 0x06 weekday(0-6); 0x07 century_month [C|--|month]; 0x08 year. (BM8563 is the same chip family/map.)
//  DS3231   0x00..0x06 sec min hour(bit6 = 12h) day-of-week(1-7) date month[century|month] year; 0x0E control [EOSC ...];
//           0x0F status [OSF - - - EN32kHz BSY A2F A1F]; 0x11/0x12 temperature.
namespace plat {
namespace rtc {

// ---------------- pure helpers (Howard Hinnant civil-date algorithms)
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}
int64_t toEpoch(int y, int mo, int d, int h, int mi, int s) {
  return daysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400LL + h * 3600 + mi * 60 + s;
}
void fromEpoch(int64_t e, int& y, int& mo, int& d, int& h, int& mi, int& s, int& wday) {
  int64_t days = e / 86400;
  int64_t rem = e % 86400;
  if (rem < 0) { rem += 86400; days--; }
  h = (int)(rem / 3600);
  mi = (int)((rem % 3600) / 60);
  s = (int)(rem % 60);
  wday = (int)(((days % 7) + 11) % 7);  // 1970-01-01 was a Thursday (4); 0 = Sunday
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned doe = (unsigned)(days - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = (int)(yoe + era * 400);
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  mo = (int)(mp < 10 ? mp + 3 : mp - 9);
  y += (mo <= 2);
}

static inline uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static inline uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
static inline bool bcdOk(uint8_t v) { return (v & 0x0F) <= 9 && (v >> 4) <= 9; }

static bool plausible(int y, int mo, int d, int h, int mi, int s, int64_t& e) {
  if (s > 59 || mi > 59 || h > 23 || d < 1 || d > 31 || mo < 1 || mo > 12) { e = 0; return false; }
  e = toEpoch(y, mo, d, h, mi, s);
  return true;
}

// ---------------- chips
namespace {

using i2c::OK;

// Boot-time ACK with a few retries: the first transaction right after Wire.begin() / a power-up can fail while the bus settles.
bool ackRetry(uint8_t addr) {
  for (int i = 0; i < 4; i++) {
    if (i2c::probe(addr)) return true;
    delay(5);
  }
  return false;
}

class Pcf8523 : public IRtc {
 public:
  const char* name() const override { return "PCF8523"; }
  uint8_t addr() const override { return 0x68; }
  bool probe() override { return i2c::probe(0x68); }
  bool configure() override {
    uint8_t c1 = 0;
    if (i2c::readReg(0x68, 0x00, &c1, 1) != OK) return false;
    uint8_t n1 = (uint8_t)(c1 & ~((1 << 5) | (1 << 3)));  // clear STOP, 24 h mode; keep CAP_SEL
    if (n1 != c1) i2c::writeReg(0x68, 0x00, &n1, 1);
    uint8_t c3 = 0x00;  // PM=000: switch to the coin cell when VDD fails + low-battery detection; flags/interrupts cleared
    return i2c::writeReg(0x68, 0x02, &c3, 1) == OK;
  }
  bool read(int64_t& e, bool& valid, bool& batLow) override {
    uint8_t c3 = 0, r[7];
    if (i2c::readReg(0x68, 0x02, &c3, 1) != OK || i2c::readReg(0x68, 0x03, r, 7) != OK) return false;
    batLow = (c3 & 0x04) != 0;
    bool os = (r[0] & 0x80) != 0;
    bool p = plausible(2000 + bcd2bin(r[6]), bcd2bin(r[5] & 0x1F), bcd2bin(r[3] & 0x3F), bcd2bin(r[2] & 0x3F), bcd2bin(r[1] & 0x7F),
                       bcd2bin(r[0] & 0x7F), e);
    valid = !os && p && e >= kMinValidEpoch;
    return true;
  }
  bool write(int64_t e) override {
    int y, mo, d, h, mi, s, wd;
    fromEpoch(e, y, mo, d, h, mi, s, wd);
    uint8_t r[7] = {bin2bcd((uint8_t)s), bin2bcd((uint8_t)mi), bin2bcd((uint8_t)h), bin2bcd((uint8_t)d), (uint8_t)wd, bin2bcd((uint8_t)mo),
                    bin2bcd((uint8_t)(y - 2000))};
    return i2c::writeReg(0x68, 0x03, r, 7) == OK;  // seconds written with OS=0 clears the oscillator-stop flag
  }
};

class Pcf8563 : public IRtc {  // also BM8563 and compatibles
 public:
  const char* name() const override { return "PCF8563"; }
  uint8_t addr() const override { return 0x51; }
  bool probe() override {
    return ackRetry(0x51);
  }
  bool configure() override {
    uint8_t z[2] = {0x00, 0x00};  // Control_status_1 (STOP=0, normal mode), Control_status_2 (no timer/alarm interrupts, flags cleared)
    return i2c::writeReg(0x51, 0x00, z, 2) == OK;
  }
  bool read(int64_t& e, bool& valid, bool& batLow) override {
    uint8_t r[7];
    if (i2c::readReg(0x51, 0x02, r, 7) != OK) return false;
    bool vl = (r[0] & 0x80) != 0;
    batLow = vl;  // VL = supply dipped below the retention threshold since the time was last written (battery missing/flat)
    int year = 2000 + bcd2bin(r[6]) + ((r[5] & 0x80) ? -100 : 0);
    bool p = bcdOk(r[0] & 0x7F) && bcdOk(r[1] & 0x7F) &&
             plausible(year, bcd2bin(r[5] & 0x1F), bcd2bin(r[3] & 0x3F), bcd2bin(r[2] & 0x3F), bcd2bin(r[1] & 0x7F), bcd2bin(r[0] & 0x7F), e);
    valid = !vl && p && e >= kMinValidEpoch;
    return true;
  }
  bool write(int64_t e) override {
    int y, mo, d, h, mi, s, wd;
    fromEpoch(e, y, mo, d, h, mi, s, wd);
    uint8_t r[7] = {bin2bcd((uint8_t)s), bin2bcd((uint8_t)mi), bin2bcd((uint8_t)h), bin2bcd((uint8_t)d), (uint8_t)wd, bin2bcd((uint8_t)mo),
                    bin2bcd((uint8_t)(y - 2000))};
    return i2c::writeReg(0x51, 0x02, r, 7) == OK;  // VL=0 in seconds, century bit 0 (20xx)
  }
};

class Ds3231 : public IRtc {
 public:
  const char* name() const override { return "DS3231"; }
  uint8_t addr() const override { return 0x68; }
  bool probe() override { return i2c::probe(0x68) && looksLikeDs3231(); }
  // PCF8523 and DS3231 share 0x68. DS3231: status 0x0F bits 6..4 always read 0, temperature LSB 0x12 has bits 5..0 = 0 and MSB 0x11
  // is a plausible 0..80 degC. PCF8523: 0x0F is Tmr_CLKOUT_ctrl (power-on 0x38 -> bits 5..3 set).
  static bool looksLikeDs3231() {
    uint8_t r[5];
    if (i2c::readReg(0x68, 0x0E, r, 5) != OK) return false;
    return (r[1] & 0x70) == 0 && (r[4] & 0x3F) == 0 && r[3] <= 80;
  }
  bool configure() override {
    uint8_t c = 0;
    if (i2c::readReg(0x68, 0x0E, &c, 1) != OK) return false;
    uint8_t n = (uint8_t)(c & ~0x80);  // EOSC=0: oscillator keeps running on the battery
    return n == c || i2c::writeReg(0x68, 0x0E, &n, 1) == OK;
  }
  bool read(int64_t& e, bool& valid, bool& batLow) override {
    uint8_t r[7], st = 0;
    if (i2c::readReg(0x68, 0x00, r, 7) != OK || i2c::readReg(0x68, 0x0F, &st, 1) != OK) return false;
    batLow = false;
    int h;
    if (r[2] & 0x40) {  // 12 h mode
      h = bcd2bin(r[2] & 0x1F) % 12 + ((r[2] & 0x20) ? 12 : 0);
    } else {
      h = bcd2bin(r[2] & 0x3F);
    }
    bool p = plausible(2000 + bcd2bin(r[6]), bcd2bin(r[5] & 0x1F), bcd2bin(r[4] & 0x3F), h, bcd2bin(r[1] & 0x7F), bcd2bin(r[0] & 0x7F), e);
    valid = !(st & 0x80) && p && e >= kMinValidEpoch;
    return true;
  }
  bool write(int64_t e) override {
    int y, mo, d, h, mi, s, wd;
    fromEpoch(e, y, mo, d, h, mi, s, wd);
    uint8_t r[7] = {bin2bcd((uint8_t)s), bin2bcd((uint8_t)mi), bin2bcd((uint8_t)h), (uint8_t)(wd + 1), bin2bcd((uint8_t)d), bin2bcd((uint8_t)mo),
                    bin2bcd((uint8_t)(y - 2000))};
    if (i2c::writeReg(0x68, 0x00, r, 7) != OK) return false;
    uint8_t st = 0;
    if (i2c::readReg(0x68, 0x0F, &st, 1) == OK && (st & 0x80)) {
      st &= (uint8_t)~0x80;  // clear the oscillator-stop flag
      i2c::writeReg(0x68, 0x0F, &st, 1);
    }
    return true;
  }
};

} // namespace

// ---------------- state
static IRtc* g_chips[2] = {nullptr, nullptr};
static int g_n = 0;
static int g_active = -1;
static bool g_present = false;      // at least one chip found at boot
static bool g_hwValid = false;      // last read of the active chip: valid time
static bool g_batLow = false;
static int64_t g_hwEpoch = 0;       // epoch at g_hwReadMs
static uint32_t g_hwReadMs = 0;     // millis() of the last successful read
static uint32_t g_lastPollMs = 0;
static uint32_t g_failCount = 0;

bool sysClockValid() { return (int64_t)time(nullptr) >= kMinValidEpoch; }

static void setSystemClock(int64_t e) {
  struct timeval tv;
  tv.tv_sec = (time_t)e;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
}

static void addChip(IRtc* c) {
  if (g_n < 2) g_chips[g_n++] = c; else delete c;
}

// Raw look at the two addresses we care about (no secrets): ACK plus the first registers. Used by `rtc probe` and logged when detection fails,
// so the next boot log says WHY (no ACK / ACK but rejected / read error).
std::string probeReport() {
  std::string out;
  char b[160];
  const uint8_t addrs[2] = {0x51, 0x68};
  for (uint8_t a : addrs) {
    const bool ack = i2c::probe(a, 100);
    if (!ack) { snprintf(b, sizeof b, "0x%02X: no ACK; ", a); out += b; continue; }
    uint8_t r[4] = {0, 0, 0, 0};
    const i2c::Result rr = i2c::readReg(a, 0x00, r, 4);
    snprintf(b, sizeof b, "0x%02X: ACK, regs 00..03 %s %02X %02X %02X %02X; ", a, rr == i2c::OK ? "=" : "READ FAILED", r[0], r[1], r[2], r[3]);
    out += b;
  }
  return out;
}

bool begin() {
  for (int i = 0; i < g_n; i++) { delete g_chips[i]; g_chips[i] = nullptr; }   // idempotent: `rtc probe` runs the detection again
  g_n = 0;
  g_active = -1;
  g_present = false;
  g_hwValid = false;
  std::string mode = config::get().rtcDrv;
  bool all = mode == "auto";
  if (all) { mode = "pcf8563"; all = false; }
  // 1) 0x68 family (external breakout): PCF8523 vs DS3231
  if (all || mode == "pcf8523" || mode == "ds3231") {
    if (mode == "ds3231") {
      Ds3231* d = new Ds3231();
      if (i2c::probe(0x68)) addChip(d); else delete d;
    } else if (mode == "pcf8523") {
      Pcf8523* p = new Pcf8523();
      if (p->probe()) addChip(p); else delete p;
    } else if (i2c::probe(0x68)) {
      Ds3231* d = new Ds3231();
      if (d->probe()) addChip(d);
      else { delete d; addChip(new Pcf8523()); }
    }
  }
  // 2) 0x51: PCF8563 / BM8563 (onboard on the reTerminal E1002 and the CrowPanel Advance V1.5, or an external module)
  if (all || mode == "pcf8563") {
    Pcf8563* p = new Pcf8563();
    if (p->probe()) addChip(p); else delete p;
  }
  g_present = g_n > 0;
  if (!g_present) {
    logf("rtc", "no RTC chip found (rtc_drv=%s): using ESP32 system clock set from NTP/server time. Probe: %s", mode.c_str(), probeReport().c_str());
    return false;
  }
  // configure every chip, then pick the active one: prefer a chip whose time is valid; tie -> first found (0x68 external).
  int bestValid = -1;
  int64_t bestEpoch = 0;
  for (int i = 0; i < g_n; i++) {
    bool ok = g_chips[i]->configure();
    int64_t e = 0;
    bool valid = false, bl = false;
    bool rd = g_chips[i]->read(e, valid, bl);
    logf("rtc", "raw: %s", probeReport().c_str());
    logf("rtc", "found %s at 0x%02X: configure %s, read %s, time %s%s", g_chips[i]->name(), g_chips[i]->addr(), ok ? "ok" : "FAILED",
         rd ? "ok" : "FAILED", valid ? "valid" : "NOT valid (never set / oscillator stopped / battery)", bl ? ", battery LOW" : "");
    if (rd && valid && bestValid < 0) { bestValid = i; bestEpoch = e; }
  }
  g_active = bestValid >= 0 ? bestValid : 0;
  int64_t e = 0;
  bool valid = false, bl = false;
  if (g_chips[g_active]->read(e, valid, bl)) {
    g_hwValid = valid;
    g_batLow = bl;
    g_hwEpoch = e;
    g_hwReadMs = millis();
    g_lastPollMs = g_hwReadMs;
    if (valid) {
      setSystemClock(e);
      int y, mo, d, h, mi, sec, wd;
      fromEpoch(e, y, mo, d, h, mi, sec, wd);
      logf("rtc", "using %s: %04d-%02d-%02d %02d:%02d:%02d UTC%s", g_chips[g_active]->name(), y, mo, d, h, mi, sec, bl ? " (battery LOW)" : "");
    } else {
      logf("rtc", "using %s but its time is not valid yet: waiting for NTP or server time", g_chips[g_active]->name());
    }
  }
  (void)bestEpoch;
  return true;
}

bool present() { return g_present; }
bool hwTimeValid() { return g_present && g_hwValid; }
bool batteryLow() { return g_batLow; }

static int64_t compute(uint32_t now) {
  if (g_present && g_hwValid) {
    uint32_t age = now - g_hwReadMs;
    if (age < 10000) return g_hwEpoch + age / 1000;  // fresh
    // chip silent for >10 s: prefer the system clock if it is set, else extrapolate from the last good read
    if (sysClockValid()) return (int64_t)time(nullptr);
    return g_hwEpoch + age / 1000;
  }
  if (sysClockValid()) return (int64_t)time(nullptr);
  return 0;
}

int64_t epoch() {
  uint32_t now = millis();
  if (g_present && (now - g_lastPollMs >= 250)) {
    g_lastPollMs = now;
    int64_t e = 0;
    bool valid = false, bl = false;
    if (g_chips[g_active]->read(e, valid, bl)) {
      g_failCount = 0;
      g_hwValid = valid;
      g_batLow = bl;
      if (valid) {
        g_hwEpoch = e;
        g_hwReadMs = now;
      }
    } else if (++g_failCount == 20) {
      logf("rtc", "20 consecutive RTC read failures (I2C trouble?)");
    }
  }
  return compute(now);
}

bool set(int64_t e, const char* why) {
  if (e < kMinValidEpoch) {
    logf("rtc", "refusing to set implausible time %lld (%s)", (long long)e, why);
    return false;
  }
  setSystemClock(e);
  bool activeOk = false;
  for (int i = 0; i < g_n; i++) {  // mirror to every detected chip so both stay valid
    bool ok = g_chips[i]->write(e);
    if (i == g_active) activeOk = ok;
  }
  if (activeOk) {
    g_hwValid = true;
    g_hwEpoch = e;
    g_hwReadMs = millis();
    g_lastPollMs = g_hwReadMs;
  }
  logf("rtc", "time set from %s: epoch %lld%s", why, (long long)e,
       g_present ? (activeOk ? " (RTC chip written)" : " (RTC chip WRITE FAILED)") : " (system clock only)");
  return g_present ? activeOk : true;
}

std::string describe() {
  char b[200];
  int64_t e = compute(millis());  // no I2C here: describe() may run on another task than epoch()
  if (!g_present) {
    snprintf(b, sizeof(b), "no RTC chip; system clock %s, epoch %lld", sysClockValid() ? "valid" : "NOT set", (long long)e);
  } else {
    snprintf(b, sizeof(b), "%s@0x%02X %s%s%s, epoch %lld", g_chips[g_active]->name(), g_chips[g_active]->addr(), g_hwValid ? "valid" : "INVALID (flag / unset)",
             g_batLow ? ", battery LOW" : "", g_n > 1 ? " (second chip mirrored)" : "", (long long)e);
  }
  return b;
}

} // namespace rtc
} // namespace plat
