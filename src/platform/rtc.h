// Battery-backed clock behind a driver interface (IRtc): PCF8523 (0x68), DS3231 (0x68), PCF8563/BM8563 (0x51, onboard on the
// CrowPanel Advance V1.5). Chips store UTC. The ESP32 system clock is the fallback when no chip is present/valid.
// All Wire access holds board::i2cLock().
#pragma once
#include <stdint.h>
#include <string>

namespace plat {
namespace rtc {

// One RTC chip. Epochs are UTC unix seconds. read(): false = I2C failure; otherwise epoch/valid are filled
// (valid=false when the chip says the time is not trustworthy: oscillator-stop / voltage-low flag, or implausible fields).
struct IRtc {
  virtual ~IRtc() {}
  virtual const char* name() const = 0;
  virtual uint8_t addr() const = 0;
  virtual bool probe() = 0;       // positive identification (not just an ACK)
  virtual bool configure() = 0;   // boot-time setup (24 h mode, start oscillator, enable battery switch-over ...)
  virtual bool read(int64_t& epoch, bool& valid, bool& batLow) = 0;
  virtual bool write(int64_t epoch) = 0;   // sets the time and clears the invalid flag
};

bool begin();                       // detect (config rtc_drv: auto|pcf8523|pcf8563|ds3231) + configure; sets the system clock from a valid chip. Returns chip present.
std::string probeReport();          // one line: ACK + first registers at 0x51 / 0x68 (diagnostics, no secrets)
bool present();                     // ACK seen at 0x68 (at boot or on a later read)
bool hwTimeValid();                 // chip present, oscillator-stop flag clear, last read plausible
int64_t epoch();                    // UTC unix seconds, or 0 if no trustworthy time (< 2026-10-01). Cheap; call from the tick loop.
bool set(int64_t epoch, const char* why);   // write chip (if present) and system clock; refuses epochs < 2026-10-01
bool batteryLow();                  // PCF8523 BLF flag as of the last read
std::string describe();             // one line for `status`
bool sysClockValid();               // ESP32 system clock holds a plausible time (set by SNTP, RTC or server)

// pure helpers (host-testable)
int64_t daysFromCivil(int y, unsigned m, unsigned d);
int64_t toEpoch(int y, int mo, int d, int h, int mi, int s);
void fromEpoch(int64_t e, int& y, int& mo, int& d, int& h, int& mi, int& s, int& wday);

} // namespace rtc

inline int64_t rtcEpoch() { return rtc::epoch(); }   // the name used in the platform spec
} // namespace plat
