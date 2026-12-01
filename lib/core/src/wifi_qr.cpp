#include "mc/wifi_qr.h"
#include <ctype.h>
#include <string.h>

namespace mc {
namespace wifi {

std::string qrEscape(const std::string& v) {
  std::string o;
  for (char c : v) {
    if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') o += '\\';
    o += c;
  }
  return o;
}

static bool allHex(const std::string& s) {
  if (s.empty()) return false;
  for (unsigned char c : s) if (!isxdigit(c)) return false;
  return true;
}
static std::string qrField(const std::string& v) { return allHex(v) ? "\"" + qrEscape(v) + "\"" : qrEscape(v); }

std::string qrPayload(const std::string& ssid, const std::string& pass) {
  std::string o = "WIFI:T:";
  o += pass.empty() ? "nopass" : "WPA";
  o += ";S:" + qrField(ssid) + ";";
  if (!pass.empty()) o += "P:" + qrField(pass) + ";";
  o += ";";
  return o;
}

std::string appQrText(const std::string& url) {
  std::string u = url;
  while (!u.empty() && (u.back() == ' ' || u.back() == '\n' || u.back() == '\r')) u.pop_back();
  size_t a = 0;
  while (a < u.size() && u[a] == ' ') a++;
  u = u.substr(a);
  const size_t se = u.find("://");
  if (se == std::string::npos) return u;
  const size_t hostEnd = u.find_first_of("/?#", se + 3);
  const bool bare = hostEnd == std::string::npos || (u[hostEnd] == '/' && hostEnd + 1 == u.size());
  if (!bare) return u;
  std::string base = hostEnd == std::string::npos ? u : u.substr(0, hostEnd);
  for (char& c : base) c = (char)toupper((unsigned char)c);
  return base;
}

std::string makeApPassword(const std::function<uint32_t()>& rnd, int len) {
  static const char alpha[] = "abcdefghjkmnpqrstuvwxyz23456789";   // 31 symbols
  for (;;) {
    std::string p;
    bool nonHex = false;
    for (int i = 0; i < len; i++) {
      const char c = alpha[rnd() % (sizeof(alpha) - 1)];
      p += c;
      if (!isxdigit((unsigned char)c)) nonHex = true;
    }
    if (nonHex) return p;
  }
}

} // namespace wifi
} // namespace mc
