#pragma once
#include <stdint.h>
#include <string>

namespace plat {
namespace portal {

enum class Outcome : uint8_t { Idle, Running, Joined, IdleTimeout, Stopped };
void prepare();
bool start(const char* why);
void stop();
void service();
bool active();
Outcome outcome();
bool addedNetwork();
void setIdleTimeoutMs(uint32_t ms);
void setRestartOnJoin(bool restart);
std::string ssid();
std::string password();

}  // namespace portal
}  // namespace plat
