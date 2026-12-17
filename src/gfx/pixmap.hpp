#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "geom.hpp"

namespace gfx {

// 8-bit premultiplied ARGB, packed as 0xAARRGGBB (little endian memory order: B,G,R,A).
// This is exactly wl_shm ARGB8888 and a Windows 32-bit DIB.
struct Pixmap {
  int w = 0, h = 0;
  std::vector<uint32_t> px;
  Pixmap() = default;
  Pixmap(int w_, int h_) : w(w_), h(h_), px((size_t)w_ * h_, 0) {}
  uint32_t* row(int y) { return px.data() + (size_t)y * w; }
  const uint32_t* row(int y) const { return px.data() + (size_t)y * w; }
  void clear(uint32_t c = 0) { std::fill(px.begin(), px.end(), c); }
};

struct Color4f {
  float r = 0, g = 0, b = 0, a = 1;
  static Color4f hex(uint32_t rgb, float a = 1.f) {
    return {((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a};
  }
};

inline uint32_t packPremul(const Color4f& c) {
  auto q = [](float v) { return (uint32_t)(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
  uint32_t a = q(c.a);
  uint32_t r = q(c.r * c.a), g = q(c.g * c.a), b = q(c.b * c.a);
  return (a << 24) | (r << 16) | (g << 8) | b;
}

bool savePNG(const Pixmap& pm, const std::string& path);

}  // namespace gfx
