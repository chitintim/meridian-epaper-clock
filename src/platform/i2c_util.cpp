#include "i2c_util.h"
#include <Arduino.h>
#include <Wire.h>
#include "hw_board.h"

namespace plat {
namespace i2c {

bool probe(uint8_t addr, uint32_t lockMs) {
  if (!board::i2cLock(lockMs)) return false;
  Wire.beginTransmission(addr);
  bool ok = (Wire.endTransmission(true) == 0);
  board::i2cUnlock();
  return ok;
}

Result write(uint8_t addr, const uint8_t* data, size_t n, uint32_t lockMs) {
  if (!board::i2cLock(lockMs)) return BUSY;
  Wire.beginTransmission(addr);
  for (size_t i = 0; i < n; i++) Wire.write(data[i]);
  bool ok = (Wire.endTransmission(true) == 0);
  board::i2cUnlock();
  return ok ? OK : FAIL;
}

Result writeRead(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, uint32_t gapUs, uint32_t lockMs) {
  if (!board::i2cLock(lockMs)) return BUSY;
  Result res = FAIL;
  Wire.beginTransmission(addr);
  for (size_t i = 0; i < wn; i++) Wire.write(w[i]);
  if (Wire.endTransmission(true) == 0) {
    if (gapUs) delayMicroseconds(gapUs);
    if (Wire.requestFrom((int)addr, (int)rn) == (int)rn) {
      for (size_t i = 0; i < rn; i++) r[i] = (uint8_t)Wire.read();
      res = OK;
    }
  }
  while (Wire.available()) Wire.read();
  board::i2cUnlock();
  return res;
}

Result readReg(uint8_t addr, uint8_t reg, uint8_t* r, size_t rn) { return writeRead(addr, &reg, 1, r, rn); }

Result writeReg(uint8_t addr, uint8_t reg, const uint8_t* d, size_t n) {
  uint8_t buf[16];
  if (n > sizeof(buf) - 1) return FAIL;
  buf[0] = reg;
  for (size_t i = 0; i < n; i++) buf[1 + i] = d[i];
  return write(addr, buf, n + 1);
}

} // namespace i2c
} // namespace plat
