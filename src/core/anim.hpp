#pragma once
#include <cmath>
#include "types.hpp"

namespace m3 {

// Spring parameters, identical semantics to Compose spring(dampingRatio, stiffness), mass = 1.
struct SpringSpec {
  float damping = 1.f, stiffness = 1600.f;
};

// Material 3 Expressive motion scheme (ExpressiveMotionTokens).
namespace motion {
constexpr SpringSpec defaultSpatial{0.8f, 380.f};
constexpr SpringSpec fastSpatial{0.6f, 800.f};
constexpr SpringSpec slowSpatial{0.8f, 200.f};
constexpr SpringSpec defaultEffects{1.0f, 1600.f};
constexpr SpringSpec fastEffects{1.0f, 3800.f};
constexpr SpringSpec slowEffects{1.0f, 800.f};
}  // namespace motion

struct Spring {
  float value = 0, vel = 0, target = 0;
  SpringSpec spec = motion::defaultEffects;
  float threshold = 0.002f;  // visibility threshold in value units

  Spring() = default;
  explicit Spring(float v, SpringSpec s = motion::defaultEffects, float thr = 0.002f)
      : value(v), target(v), spec(s), threshold(thr) {}
  void snap(float v) { value = target = v; vel = 0; }
  void to(float t) { target = t; }
  bool settled() const { return std::fabs(value - target) <= threshold && std::fabs(vel) <= threshold * 50; }
  // returns true while still moving
  bool step(float dt) {
    if (settled()) { value = target; vel = 0; return false; }
    const float k = spec.stiffness, c = 2.f * spec.damping * std::sqrt(k);
    dt = std::min(dt, 0.05f);
    const float h = 1.f / 480.f;
    float left = dt;
    while (left > 1e-6f) {
      float s = std::min(h, left);
      float a = -k * (value - target) - c * vel;
      vel += a * s;
      value += vel * s;
      left -= s;
    }
    if (settled()) { value = target; vel = 0; return false; }
    return true;
  }
};

// Color driven by a single 0..1 spring blending between two endpoints would lose overshoot hue;
// instead each channel follows its own spring.
struct AnimColor {
  Spring r, g, b, a;
  AnimColor() = default;
  AnimColor(Color c, SpringSpec s) {
    r = Spring(c.r, s, 0.002f); g = Spring(c.g, s, 0.002f); b = Spring(c.b, s, 0.002f); a = Spring(c.a, s, 0.002f);
  }
  void snap(Color c) { r.snap(c.r); g.snap(c.g); b.snap(c.b); a.snap(c.a); }
  void to(Color c) { r.to(c.r); g.to(c.g); b.to(c.b); a.to(c.a); }
  bool step(float dt) {
    bool m = r.step(dt);
    m |= g.step(dt); m |= b.step(dt); m |= a.step(dt);
    return m;
  }
  Color get() const {
    return {clampf(r.value, 0, 1), clampf(g.value, 0, 1), clampf(b.value, 0, 1), clampf(a.value, 0, 1)};
  }
};

}  // namespace m3
