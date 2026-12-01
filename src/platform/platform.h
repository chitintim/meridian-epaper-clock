#pragma once
#include <Arduino.h>
#include <stdarg.h>
#include <stdint.h>
#include <string>

namespace plat {
constexpr int64_t kMinValidEpoch = 1790812800LL;
void logf(const char* tag, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
std::string maskSecret(const std::string& s);
std::string urlForLog(const std::string& url);
const char* resetReasonStr();
}  // namespace plat
