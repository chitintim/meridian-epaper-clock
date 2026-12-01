#pragma once
#include <Arduino.h>
#include <Wire.h>
#define BOARD_NAME "Seeed reTerminal E1001"
namespace board {
bool i2cLock(uint32_t timeoutMs = 50);
void i2cUnlock();
}  // namespace board
