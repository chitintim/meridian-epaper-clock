#include "eink_qr.h"
extern "C" {
#include "qrcodegen.h"
}

namespace eink {

bool makeQr(const std::string& text, QrEcc ecc, int maxVersion, QrCode& out) {
  out = QrCode();
  if (maxVersion < 1 || maxVersion > 10 || text.empty() || text.size() > 200) return false;
  static uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  const qrcodegen_Ecc e = ecc == QrEcc::Low ? qrcodegen_Ecc_LOW : ecc == QrEcc::Medium ? qrcodegen_Ecc_MEDIUM : qrcodegen_Ecc_QUARTILE;
  if (!qrcodegen_encodeText(text.c_str(), temp, qr, e, qrcodegen_VERSION_MIN, maxVersion, qrcodegen_Mask_AUTO, false)) return false;
  out.n = qrcodegen_getSize(qr);
  out.version = (out.n - 17) / 4;
  out.dark.assign((size_t)out.n * out.n, 0);
  for (int y = 0; y < out.n; y++)
    for (int x = 0; x < out.n; x++) out.dark[(size_t)y * out.n + x] = qrcodegen_getModule(qr, x, y) ? 1 : 0;
  return true;
}

}  // namespace eink
