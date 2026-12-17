#include <cstdio>
#include "pixmap.hpp"

namespace gfx {

static uint32_t crcTable[256];
static void initCrc() {
  static bool done = false;
  if (done) return;
  for (uint32_t n = 0; n < 256; n++) {
    uint32_t c = n;
    for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crcTable[n] = c;
  }
  done = true;
}
static uint32_t crc(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu) {
  for (size_t i = 0; i < n; i++) c = crcTable[(c ^ d[i]) & 255] ^ (c >> 8);
  return c;
}
static void put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 3; i >= 0; i--) v.push_back((x >> (i * 8)) & 255); }

static void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> b;
  put32(b, (uint32_t)data.size());
  size_t crcStart = b.size();
  for (int i = 0; i < 4; i++) b.push_back((uint8_t)type[i]);
  b.insert(b.end(), data.begin(), data.end());
  uint32_t c = crc(b.data() + crcStart, b.size() - crcStart) ^ 0xFFFFFFFFu;
  put32(b, c);
  std::fwrite(b.data(), 1, b.size(), f);
}

// Minimal PNG writer using stored (uncompressed) deflate blocks — no zlib needed.
bool savePNG(const Pixmap& pm, const std::string& path) {
  initCrc();
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  std::fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ihdr;
  put32(ihdr, pm.w); put32(ihdr, pm.h);
  ihdr.push_back(8); ihdr.push_back(6); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
  chunk(f, "IHDR", ihdr);
  std::vector<uint8_t> raw;
  raw.reserve((size_t)(pm.w * 4 + 1) * pm.h);
  for (int y = 0; y < pm.h; y++) {
    raw.push_back(0);
    const uint32_t* r = pm.row(y);
    for (int x = 0; x < pm.w; x++) {
      uint32_t p = r[x];
      uint32_t a = p >> 24, rr = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
      if (a != 0 && a != 255) { rr = std::min(255u, rr * 255 / a); g = std::min(255u, g * 255 / a); b = std::min(255u, b * 255 / a); }
      raw.push_back((uint8_t)rr); raw.push_back((uint8_t)g); raw.push_back((uint8_t)b); raw.push_back((uint8_t)a);
    }
  }
  std::vector<uint8_t> z;
  z.push_back(0x78); z.push_back(0x01);
  size_t pos = 0;
  while (pos < raw.size()) {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    z.push_back(pos + n >= raw.size() ? 1 : 0);
    z.push_back(n & 255); z.push_back(n >> 8); z.push_back((~n) & 255); z.push_back(((~n) >> 8) & 255);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
  }
  uint32_t s1 = 1, s2 = 0;
  for (uint8_t b : raw) { s1 = (s1 + b) % 65521; s2 = (s2 + s1) % 65521; }
  put32(z, (s2 << 16) | s1);
  chunk(f, "IDAT", z);
  chunk(f, "IEND", {});
  std::fclose(f);
  return true;
}

}  // namespace gfx
