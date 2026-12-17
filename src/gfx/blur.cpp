#include "blur.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace gfx {

namespace {

void boxSizes(float sigma, int out[3]) {
  const int n = 3;
  float wi = std::sqrt(12.f * sigma * sigma / n + 1.f);
  int wl = (int)std::floor(wi);
  if (wl % 2 == 0) wl--;
  int wu = wl + 2;
  float mi = (12.f * sigma * sigma - n * wl * wl - 4.f * n * wl - 3.f * n) / (-4.f * wl - 4.f);
  int m = (int)std::lround(mi);
  for (int i = 0; i < n; i++) out[i] = i < m ? wl : wu;
}

template <int C>
void boxH(const uint8_t* src, uint8_t* dst, int w, int h, int r) {
  const int size = 2 * r + 1;
  const uint32_t inv = (uint32_t)((65536 + size / 2) / size);
  for (int y = 0; y < h; y++) {
    const uint8_t* s = src + (size_t)y * w * C;
    uint8_t* d = dst + (size_t)y * w * C;
    int sum[C];
    for (int c = 0; c < C; c++) sum[c] = 0;
    for (int x = 0; x <= r && x < w; x++) for (int c = 0; c < C; c++) sum[c] += s[x * C + c];
    for (int x = 0; x < w; x++) {
      for (int c = 0; c < C; c++) d[x * C + c] = (uint8_t)(((uint32_t)sum[c] * inv + 32768u) >> 16);
      int add = x + r + 1, sub = x - r;
      if (add < w) for (int c = 0; c < C; c++) sum[c] += s[add * C + c];
      if (sub >= 0) for (int c = 0; c < C; c++) sum[c] -= s[sub * C + c];
    }
  }
}

template <int C>
void boxV(const uint8_t* src, uint8_t* dst, int w, int h, int r) {
  const int size = 2 * r + 1;
  const uint32_t inv = (uint32_t)((65536 + size / 2) / size);
  std::vector<int> sum((size_t)w * C, 0);
  for (int y = 0; y <= r && y < h; y++) {
    const uint8_t* s = src + (size_t)y * w * C;
    for (int i = 0; i < w * C; i++) sum[i] += s[i];
  }
  for (int y = 0; y < h; y++) {
    uint8_t* d = dst + (size_t)y * w * C;
    for (int i = 0; i < w * C; i++) d[i] = (uint8_t)(((uint32_t)sum[i] * inv + 32768u) >> 16);
    int add = y + r + 1, sub = y - r;
    if (add < h) { const uint8_t* s = src + (size_t)add * w * C; for (int i = 0; i < w * C; i++) sum[i] += s[i]; }
    if (sub >= 0) { const uint8_t* s = src + (size_t)sub * w * C; for (int i = 0; i < w * C; i++) sum[i] -= s[i]; }
  }
}

template <int C>
void blurImpl(uint8_t* data, int w, int h, float sigma) {
  if (sigma < 0.3f || w <= 0 || h <= 0) return;
  int sizes[3];
  boxSizes(sigma, sizes);
  std::vector<uint8_t> tmp((size_t)w * h * C);
  for (int i = 0; i < 3; i++) {
    int r = (sizes[i] - 1) / 2;
    if (r <= 0) continue;
    boxH<C>(data, tmp.data(), w, h, r);
    boxV<C>(tmp.data(), data, w, h, r);
  }
}

}  // namespace

void blurA8(uint8_t* data, int w, int h, float sigma) { blurImpl<1>(data, w, h, sigma); }
void blurPremul(uint32_t* px, int w, int h, float sigma) { blurImpl<4>(reinterpret_cast<uint8_t*>(px), w, h, sigma); }

}  // namespace gfx
