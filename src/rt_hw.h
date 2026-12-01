// reTerminal E1001 board support.
#pragma once
#include <stdint.h>

namespace rt {
namespace hw {

// Pins (Seeed wiki, docs/RETERMINAL_FACTS.md)
constexpr int PIN_KEY0 = 3;      // right, green
constexpr int PIN_KEY1 = 4;      // middle
constexpr int PIN_KEY2 = 5;      // left / refresh
constexpr int PIN_BUZZER = 45;
constexpr int PIN_LED = 6;       // green user LED, LOW = on
constexpr int PIN_BAT_ADC = 1;   // battery through a 1/2 divider
constexpr int PIN_BAT_EN = 21;   // HIGH while measuring
constexpr int PIN_SD_CS = 14;    // microSD: keep deasserted so it cannot hold the shared SPI bus / e-paper BUSY
constexpr int PIN_SD_EN = 16;
constexpr int PIN_I2C_SDA = 19, PIN_I2C_SCL = 20;

void init();                       // releases sleep pin holds, sets pin modes, Wire.begin(19, 20, 400 kHz), parks the SD card
void i2cRecover();                 // end and reinitialise Wire after a NACK / short read, before a retry
bool keyDown(int key);             // key 0..2, true = pressed (active low)
uint8_t keyMask();                 // bit i = key i pressed
uint8_t wakeKeyMask();             // after an ext1 wake: bit i = key i caused it (0 for timer / power-on)
void led(bool on);
int batteryMv();                   // battery voltage in mV (enable pin, 10 ms settle, median of 8, x2 for the divider)

// Wait up to `ms` milliseconds with the CPU asleep (light sleep, any key press wakes it at once; ASSUMED ~2 mA against ~40 mA awake, to be measured). Falls back to
// delay() while a key is down (a held key would wake it again at once) or when a wake source cannot be armed.
// Wi-Fi and Bluetooth must be off. Serial input does not wake it, so the console window uses delay().
void idleWait(uint32_t ms, bool allowLightSleep);

// Arm the wakes and enter deep sleep. keysArmed=false is used when a key is stuck low (otherwise it would wake at once).
// pirGpio > 0: also arm the PIR wake (ext0, active HIGH, RTC GPIO only: IO2). The caller decides when (night, pin low, not within 2 minutes of the last motion: rt/pir.h).
[[noreturn]] void deepSleep(uint64_t sleepUs, bool keysArmed, int pirGpio = 0);

// PIR motion input (J2 header, 6 Oct; default off). pirBegin() makes the pin an input with a pull-down (a floating / unplugged input must read low) and releases the RTC function it had
// during a deep sleep; light sleep (idleWait) also wakes on it while it is low.
void pirBegin(int gpio);
bool pirHigh();                    // the configured pin reads high (false when none is configured)

} // namespace hw
} // namespace rt
