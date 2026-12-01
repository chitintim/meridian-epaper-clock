// QR payloads and the setup-AP password (pure, no dependencies; host-tested).
#pragma once
#include <stdint.h>
#include <functional>
#include <string>

namespace mc {
namespace wifi {

// ---- setup QR / password -------------------------------------------------------------------------------------------------------------
// WIFI:T:WPA;S:<ssid>;P:<pass>;;  with \ ; , : " escaped by a backslash; a value made only of hex digits is wrapped in double quotes
// (ZXing/Android convention) so a scanner does not take it for a hex key. An empty password gives T:nopass.
std::string qrEscape(const std::string& v);
std::string qrPayload(const std::string& ssid, const std::string& pass);
// Text for the "open the web app" QR. scheme://host without a path is upper-cased (QR alphanumeric mode: 25x25 instead of 29x29 modules);
// case-insensitive for scheme and host, so every phone opens the same page. A URL with a path / query is kept exactly.
std::string appQrText(const std::string& url);

// 10 characters from a 31-letter alphabet without look-alikes (no 0 O 1 l I), at least one letter that is not a hex digit.
std::string makeApPassword(const std::function<uint32_t()>& rnd, int len = 10);

} // namespace wifi
} // namespace mc
