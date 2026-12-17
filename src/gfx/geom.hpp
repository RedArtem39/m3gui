#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gfx {

struct Pt { float x = 0, y = 0; };
inline Pt operator+(Pt a, Pt b) { return {a.x + b.x, a.y + b.y}; }
inline Pt operator-(Pt a, Pt b) { return {a.x - b.x, a.y - b.y}; }
inline Pt operator*(Pt a, float s) { return {a.x * s, a.y * s}; }
inline float dot(Pt a, Pt b) { return a.x * b.x + a.y * b.y; }
inline float cross(Pt a, Pt b) { return a.x * b.y - a.y * b.x; }
inline float len(Pt a) { return std::sqrt(a.x * a.x + a.y * a.y); }

struct RectF {
  float x = 0, y = 0, w = 0, h = 0;
  float r() const { return x + w; }
  float b() const { return y + h; }
};

struct IRect {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  bool empty() const { return x1 <= x0 || y1 <= y0; }
  int w() const { return x1 - x0; }
  int h() const { return y1 - y0; }
  IRect intersect(const IRect& o) const {
    return {std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1)};
  }
};

// x' = a*x + c*y + e ; y' = b*x + d*y + f
struct Matrix {
  float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  static Matrix translate(float x, float y) { Matrix m; m.e = x; m.f = y; return m; }
  static Matrix scale(float sx, float sy) { Matrix m; m.a = sx; m.d = sy; return m; }
  static Matrix rotate(float rad) {
    Matrix m; float s = std::sin(rad), c = std::cos(rad);
    m.a = c; m.b = s; m.c = -s; m.d = c; return m;
  }
  // this * o : apply o first, then this
  Matrix operator*(const Matrix& o) const {
    return {a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d, b * o.c + d * o.d,
            a * o.e + c * o.f + e, b * o.e + d * o.f + f};
  }
  Pt map(Pt p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
  bool isIdentity() const { return a == 1 && b == 0 && c == 0 && d == 1 && e == 0 && f == 0; }
  bool isScaleTranslate() const { return b == 0 && c == 0; }
  float det() const { return a * d - b * c; }
  float meanScale() const { return std::sqrt(std::fabs(det())); }
  bool invert(Matrix& out) const {
    float dt = det();
    if (std::fabs(dt) < 1e-12f) return false;
    float id = 1.f / dt;
    out = {d * id, -b * id, -c * id, a * id, (c * f - d * e) * id, (b * e - a * f) * id};
    return true;
  }
};

struct Radii { float tl = 0, tr = 0, br = 0, bl = 0; static Radii all(float r) { return {r, r, r, r}; } };

enum class Verb : uint8_t { Move, Line, Quad, Cubic, Close };

struct Polyline { std::vector<Pt> pts; bool closed = false; };

class Path {
 public:
  std::vector<Verb> verbs;
  std::vector<Pt> pts;

  Path& moveTo(float x, float y) { verbs.push_back(Verb::Move); pts.push_back({x, y}); return *this; }
  Path& lineTo(float x, float y) { ensureStart(x, y); verbs.push_back(Verb::Line); pts.push_back({x, y}); return *this; }
  Path& quadTo(float cx, float cy, float x, float y) {
    ensureStart(cx, cy); verbs.push_back(Verb::Quad); pts.push_back({cx, cy}); pts.push_back({x, y}); return *this;
  }
  Path& cubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y) {
    ensureStart(c1x, c1y); verbs.push_back(Verb::Cubic);
    pts.push_back({c1x, c1y}); pts.push_back({c2x, c2y}); pts.push_back({x, y}); return *this;
  }
  Path& close() { if (!verbs.empty() && verbs.back() != Verb::Close) verbs.push_back(Verb::Close); return *this; }
  bool empty() const { return verbs.empty(); }
  void reset() { verbs.clear(); pts.clear(); }

  Path& addRect(const RectF& r);
  Path& addRRect(const RectF& r, const Radii& rad);
  Path& addOval(const RectF& r);
  Path& addCircle(float cx, float cy, float rad) { return addOval({cx - rad, cy - rad, rad * 2, rad * 2}); }
  // arc around (cx,cy) radius r from angle a0 sweeping `sweep` radians (clockwise on screen); starts with lineTo if connect
  Path& arc(float cx, float cy, float r, float a0, float sweep, bool connect = false);

  Path transformed(const Matrix& m) const;
  bool bounds(RectF& out) const;

 private:
  void ensureStart(float x, float y) { if (verbs.empty() || verbs.back() == Verb::Close) { Pt s = lastStart(); (void)x; (void)y; verbs.push_back(Verb::Move); pts.push_back(s); } }
  Pt lastStart() const;
};

// Flatten into polylines in the space given by m (device space for rasterizing)
std::vector<Polyline> flatten(const Path& p, const Matrix& m, float tolerance = 0.08f);

}  // namespace gfx
