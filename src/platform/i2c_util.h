// Tiny helpers over Wire with a shared transaction lock.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace plat {
namespace i2c {

enum Result : uint8_t { OK = 0, BUSY = 1 /* bus lock not obtained: skip, not a device error */, FAIL = 2 /* NACK / short read */ };

bool probe(uint8_t addr, uint32_t lockMs = 50);                                   // address ACKs
Result write(uint8_t addr, const uint8_t* data, size_t n, uint32_t lockMs = 20);   // one write transaction (data[0] is usually a register)
// write `wn` bytes (register selector) with STOP, optional gap, then read `rn` bytes.
Result writeRead(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn, uint32_t gapUs = 0, uint32_t lockMs = 20);
// register helpers (1-byte register address)
Result readReg(uint8_t addr, uint8_t reg, uint8_t* r, size_t rn);
Result writeReg(uint8_t addr, uint8_t reg, const uint8_t* d, size_t n);

} // namespace i2c
} // namespace plat
