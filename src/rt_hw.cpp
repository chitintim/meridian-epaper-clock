#include "rt_hw.h"
#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include "platform/hw_board.h"
#include "rt/logic.h"

namespace board {
static SemaphoreHandle_t g_i2c = nullptr;
bool i2cLock(uint32_t timeoutMs) {
  if (!g_i2c) g_i2c = xSemaphoreCreateMutex();
  return xSemaphoreTake(g_i2c, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}
void i2cUnlock() { if (g_i2c) xSemaphoreGive(g_i2c); }
} // namespace board

namespace rt {
namespace hw {

static const int kHeldPins[] = {PIN_LED, PIN_BUZZER, PIN_BAT_EN, PIN_SD_CS, PIN_SD_EN};

void init() {
  // pins latched for deep sleep must be released before they are used again
  gpio_deep_sleep_hold_dis();
  for (int p : kHeldPins) gpio_hold_dis((gpio_num_t)p);
  pinMode(PIN_KEY0, INPUT);   // external pull-ups on the board
  pinMode(PIN_KEY1, INPUT);
  pinMode(PIN_KEY2, INPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);                 // off
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_BAT_EN, OUTPUT);
  digitalWrite(PIN_BAT_EN, LOW);
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);               // card deselected
  pinMode(PIN_SD_EN, OUTPUT);
  digitalWrite(PIN_SD_EN, LOW);                // card power off (we never use the card)
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  Wire.setTimeOut(30);
}

void i2cRecover() {
  Wire.end();
  delay(5);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  Wire.setTimeOut(30);
}

bool keyDown(int key) {
  static const int pins[3] = {PIN_KEY0, PIN_KEY1, PIN_KEY2};
  return key >= 0 && key < 3 && digitalRead(pins[key]) == LOW;
}
uint8_t keyMask() { return (uint8_t)((keyDown(0) ? 1 : 0) | (keyDown(1) ? 2 : 0) | (keyDown(2) ? 4 : 0)); }

uint8_t wakeKeyMask() {
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return 0;
  uint64_t st = esp_sleep_get_ext1_wakeup_status();
  return (uint8_t)((((st >> PIN_KEY0) & 1) ? 1 : 0) | (((st >> PIN_KEY1) & 1) ? 2 : 0) | (((st >> PIN_KEY2) & 1) ? 4 : 0));
}

void led(bool on) { digitalWrite(PIN_LED, on ? LOW : HIGH); }

int batteryMv() {
  analogReadResolution(12);
  // analogSetPinAttenuation() on a pin that was never read logs "Pin is not configured as analog channel": the first analogRead() makes
  // the pin an ADC channel (its value is thrown away), then the attenuation can be set.
  (void)analogRead(PIN_BAT_ADC);
  analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
  digitalWrite(PIN_BAT_EN, HIGH);
  delay(10);
  int v[8];
  for (int i = 0; i < 8; i++) {
    v[i] = (int)analogReadMilliVolts(PIN_BAT_ADC);
    delay(2);
  }
  digitalWrite(PIN_BAT_EN, LOW);
  return batteryMvFromPinMv(medianOf(v, 8));
}

static int g_pirPin = 0;
void pirBegin(int gpio) {
  g_pirPin = gpio;
  if (gpio <= 0) return;
  if (gpio <= 21) rtc_gpio_deinit((gpio_num_t)gpio);          // it was an RTC pin during the deep sleep (ext0): back to a normal digital pin
  pinMode(gpio, INPUT_PULLDOWN);
}
bool pirHigh() { return g_pirPin > 0 && digitalRead(g_pirPin) == HIGH; }

void idleWait(uint32_t ms, bool allowLightSleep) {
  if (!allowLightSleep || ms < 15 || keyMask() != 0) { delay(ms < 1 ? 1 : ms); return; }
  static const int pins[3] = {PIN_KEY0, PIN_KEY1, PIN_KEY2};
  for (int p : pins) {
    if (gpio_wakeup_enable((gpio_num_t)p, GPIO_INTR_LOW_LEVEL) != ESP_OK) { delay(ms); return; }
  }
  const bool pirWake = g_pirPin > 0 && digitalRead(g_pirPin) == LOW;   // only while it is low: a high PIR would end every light sleep at once (the loop polls the pin itself)
  if (pirWake) gpio_wakeup_enable((gpio_num_t)g_pirPin, GPIO_INTR_HIGH_LEVEL);
  if (esp_sleep_enable_gpio_wakeup() != ESP_OK) { delay(ms); return; }
  esp_sleep_enable_timer_wakeup((uint64_t)ms * 1000ULL);
  Serial.flush();
  esp_light_sleep_start();
  for (int p : pins) gpio_wakeup_disable((gpio_num_t)p);
  if (pirWake) gpio_wakeup_disable((gpio_num_t)g_pirPin);
}

[[noreturn]] void deepSleep(uint64_t sleepUs, bool keysArmed, int pirGpio) {
  digitalWrite(PIN_LED, HIGH);
  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_BAT_EN, LOW);
  digitalWrite(PIN_SD_CS, HIGH);
  digitalWrite(PIN_SD_EN, LOW);
  for (int p : kHeldPins) gpio_hold_en((gpio_num_t)p);
  gpio_deep_sleep_hold_en();
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  if (sleepUs) esp_sleep_enable_timer_wakeup(sleepUs);
  if (keysArmed) {
    const uint64_t mask = (1ULL << PIN_KEY0) | (1ULL << PIN_KEY1) | (1ULL << PIN_KEY2);
    for (int p : {PIN_KEY0, PIN_KEY1, PIN_KEY2}) {   // keep the (external) pull-ups effective in deep sleep too
      rtc_gpio_pulldown_dis((gpio_num_t)p);
      rtc_gpio_pullup_en((gpio_num_t)p);
    }
    esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  }
  if (pirGpio > 0 && pirGpio <= 21) {                          // PIR (J2 IO2): ext0, active HIGH next to the keys' ext1 (ANY_LOW); its pull-down keeps an unplugged input low
    rtc_gpio_pullup_dis((gpio_num_t)pirGpio);
    rtc_gpio_pulldown_en((gpio_num_t)pirGpio);
    const esp_err_t e = esp_sleep_enable_ext0_wakeup((gpio_num_t)pirGpio, 1);
    Serial.printf("[rt] PIR wake on GPIO%d armed: %s\n", pirGpio, e == ESP_OK ? "ok" : esp_err_to_name(e));
  }
  Serial.flush();
  esp_deep_sleep_start();
  for (;;) {}
}

} // namespace hw
} // namespace rt
