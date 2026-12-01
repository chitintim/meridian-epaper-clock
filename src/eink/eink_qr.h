// QR code matrix for the e-ink renderer (Nayuki qrcodegen, C, MIT; lib/qrcode). Pure C++17, host-testable.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

namespace eink {

struct QrCode {
  int n = 0;                       // modules per side (21 + 4 * (version - 1))
  int version = 0;
  std::vector<uint8_t> dark;       // n * n, 1 = dark
  bool at(int x, int y) const { return x >= 0 && y >= 0 && x < n && y < n && dark[y * n + x]; }
};

enum class QrEcc : uint8_t { Low, Medium, Quartile };

// Encodes `text` (the library picks numeric / alphanumeric / byte segments) at the smallest version <= maxVersion. false = does not fit.
bool makeQr(const std::string& text, QrEcc ecc, int maxVersion, QrCode& out);

}  // namespace eink
