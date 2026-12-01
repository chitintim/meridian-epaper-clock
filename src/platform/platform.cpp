#include "platform.h"
#include <esp_system.h>

namespace plat {

void logf(const char* tag, const char* fmt, ...) {
  char buf[256];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
  Serial.printf("[%lu][%s] %s\n", (unsigned long)millis(), tag, buf);
}
std::string maskSecret(const std::string& s) {
  if (s.empty()) return "(unset)";
  char b[40]; snprintf(b, sizeof b, "**** (%u chars)", (unsigned)s.size()); return b;
}
std::string urlForLog(const std::string& url) {
  std::string u = url;
  const size_t q = u.find_first_of("?#"); if (q != std::string::npos) u.erase(q);
  const size_t scheme = u.find("://");
  if (scheme != std::string::npos) {
    const size_t at = u.find('@', scheme + 3), slash = u.find('/', scheme + 3);
    if (at != std::string::npos && (slash == std::string::npos || at < slash)) u.erase(scheme + 3, at - scheme - 2);
  }
  return u;
}
const char* resetReasonStr() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "external pin";
    case ESP_RST_SW: return "software reset";
    case ESP_RST_PANIC: return "panic/exception";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
  }
}

}  // namespace plat
