#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace m3 {

constexpr float INF = std::numeric_limits<float>::infinity();
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

struct Vec2 { float x = 0, y = 0; };

struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  float right() const { return x + w; }
  float bottom() const { return y + h; }
  Vec2 center() const { return {x + w / 2, y + h / 2}; }
  bool contains(Vec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
  Rect inset(float l, float t, float r, float b) const { return {x + l, y + t, std::max(0.f, w - l - r), std::max(0.f, h - t - b)}; }
};

struct Insets {
  float l = 0, t = 0, r = 0, b = 0;
  static Insets all(float v) { return {v, v, v, v}; }
  static Insets sym(float h, float v) { return {h, v, h, v}; }
  float horiz() const { return l + r; }
  float vert() const { return t + b; }
};

struct Corners {
  float tl = 0, tr = 0, br = 0, bl = 0;
  static Corners all(float v) { return {v, v, v, v}; }
  Corners clamped(float w, float h) const {
    float m = std::min(w, h) / 2;
    return {clampf(tl, 0, m), clampf(tr, 0, m), clampf(br, 0, m), clampf(bl, 0, m)};
  }
};

struct Color {
  float r = 0, g = 0, b = 0, a = 0;
  static Color hex(uint32_t rgb, float a = 1.f) {
    return {((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a};
  }
  Color alpha(float na) const { return {r, g, b, na}; }
  Color withMul(float m) const { return {r, g, b, a * m}; }
};
inline Color lerp(Color x, Color y, float t) {
  return {lerpf(x.r, y.r, t), lerpf(x.g, y.g, t), lerpf(x.b, y.b, t), lerpf(x.a, y.a, t)};
}
// composite `top` over opaque-ish `base` (straight alpha result)
inline Color over(Color base, Color top) {
  float a = top.a + base.a * (1 - top.a);
  if (a <= 0) return {0, 0, 0, 0};
  auto c = [&](float t, float b) { return (t * top.a + b * base.a * (1 - top.a)) / a; };
  return {c(top.r, base.r), c(top.g, base.g), c(top.b, base.b), a};
}
constexpr Color TRANSPARENT{0, 0, 0, 0};

struct Constraints {
  float minW = 0, maxW = INF, minH = 0, maxH = INF;
  static Constraints tight(float w, float h) { return {w, w, h, h}; }
  static Constraints loose(float w, float h) { return {0, w, 0, h}; }
  Vec2 constrain(Vec2 s) const { return {clampf(s.x, minW, maxW), clampf(s.y, minH, maxH)}; }
  Constraints deflate(float dw, float dh) const {
    return {std::max(0.f, minW - dw), std::max(0.f, maxW - dw), std::max(0.f, minH - dh), std::max(0.f, maxH - dh)};
  }
  Constraints loosen() const { return {0, maxW, 0, maxH}; }
};

struct ColorScheme {
#include "../m3/scheme_fields.inc"
};

}  // namespace m3
