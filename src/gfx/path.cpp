#include <cmath>
#include <algorithm>
#include "geom.hpp"

namespace gfx {

Pt Path::lastStart() const {
  // start point of the most recent contour (used after Close without a new Move)
  size_t pi = 0; Pt start{0, 0};
  for (Verb v : verbs) {
    switch (v) {
      case Verb::Move: start = pts[pi]; pi += 1; break;
      case Verb::Line: pi += 1; break;
      case Verb::Quad: pi += 2; break;
      case Verb::Cubic: pi += 3; break;
      case Verb::Close: break;
    }
  }
  return start;
}

Path& Path::addRect(const RectF& r) {
  moveTo(r.x, r.y); lineTo(r.r(), r.y); lineTo(r.r(), r.b()); lineTo(r.x, r.b()); return close();
}

Path& Path::addRRect(const RectF& r, const Radii& in) {
  float m = std::min(r.w, r.h) / 2;
  Radii q{std::clamp(in.tl, 0.f, m), std::clamp(in.tr, 0.f, m), std::clamp(in.br, 0.f, m), std::clamp(in.bl, 0.f, m)};
  const float k = 0.5522847498f;
  moveTo(r.x + q.tl, r.y);
  lineTo(r.r() - q.tr, r.y);
  if (q.tr > 0) cubicTo(r.r() - q.tr + q.tr * k, r.y, r.r(), r.y + q.tr - q.tr * k, r.r(), r.y + q.tr);
  lineTo(r.r(), r.b() - q.br);
  if (q.br > 0) cubicTo(r.r(), r.b() - q.br + q.br * k, r.r() - q.br + q.br * k, r.b(), r.r() - q.br, r.b());
  lineTo(r.x + q.bl, r.b());
  if (q.bl > 0) cubicTo(r.x + q.bl - q.bl * k, r.b(), r.x, r.b() - q.bl + q.bl * k, r.x, r.b() - q.bl);
  lineTo(r.x, r.y + q.tl);
  if (q.tl > 0) cubicTo(r.x, r.y + q.tl - q.tl * k, r.x + q.tl - q.tl * k, r.y, r.x + q.tl, r.y);
  return close();
}

Path& Path::addOval(const RectF& r) {
  float cx = r.x + r.w / 2, cy = r.y + r.h / 2, rx = r.w / 2, ry = r.h / 2;
  const float k = 0.5522847498f;
  moveTo(cx + rx, cy);
  cubicTo(cx + rx, cy + ry * k, cx + rx * k, cy + ry, cx, cy + ry);
  cubicTo(cx - rx * k, cy + ry, cx - rx, cy + ry * k, cx - rx, cy);
  cubicTo(cx - rx, cy - ry * k, cx - rx * k, cy - ry, cx, cy - ry);
  cubicTo(cx + rx * k, cy - ry, cx + rx, cy - ry * k, cx + rx, cy);
  return close();
}

Path& Path::arc(float cx, float cy, float r, float a0, float sweep, bool connect) {
  // degenerate input must not turn into an unbounded number of segments
  if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(r) || !std::isfinite(a0) || !std::isfinite(sweep)) return *this;
  constexpr float kTurn = 6.28318530718f;
  sweep = std::clamp(sweep, -kTurn, kTurn);
  r = std::clamp(r, 0.f, 1e6f);
  a0 = std::fmod(a0, kTurn);
  int n = std::max(1, (int)std::ceil(std::fabs(sweep) / (3.14159265f / 2)));
  float da = sweep / n;
  float k = 4.f / 3.f * std::tan(da / 4);
  float a = a0;
  Pt p0{cx + r * std::cos(a), cy + r * std::sin(a)};
  if (connect) lineTo(p0.x, p0.y); else moveTo(p0.x, p0.y);
  for (int i = 0; i < n; i++) {
    float b = a + da;
    Pt p3{cx + r * std::cos(b), cy + r * std::sin(b)};
    Pt c1{p0.x - k * r * std::sin(a), p0.y + k * r * std::cos(a)};
    Pt c2{p3.x + k * r * std::sin(b), p3.y - k * r * std::cos(b)};
    cubicTo(c1.x, c1.y, c2.x, c2.y, p3.x, p3.y);
    p0 = p3; a = b;
  }
  return *this;
}

Path Path::transformed(const Matrix& m) const {
  Path o; o.verbs = verbs; o.pts.reserve(pts.size());
  for (Pt p : pts) o.pts.push_back(m.map(p));
  return o;
}

bool Path::bounds(RectF& out) const {
  if (pts.empty()) return false;
  float x0 = pts[0].x, y0 = pts[0].y, x1 = x0, y1 = y0;
  for (Pt p : pts) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
  out = {x0, y0, x1 - x0, y1 - y0};
  return true;
}

std::vector<Polyline> flatten(const Path& path, const Matrix& m, float tol) {
  std::vector<Polyline> out;
  Polyline cur;
  size_t pi = 0;
  Pt last{0, 0}, start{0, 0};
  auto flush = [&](bool closed) {
    if (cur.pts.size() >= 1) { cur.closed = closed; out.push_back(std::move(cur)); }
    cur = Polyline{};
  };
  for (Verb v : path.verbs) {
    switch (v) {
      case Verb::Move:
        flush(false);
        last = start = m.map(path.pts[pi++]);
        cur.pts.push_back(last);
        break;
      case Verb::Line:
        last = m.map(path.pts[pi++]);
        cur.pts.push_back(last);
        break;
      case Verb::Quad: {
        Pt c = m.map(path.pts[pi]), e = m.map(path.pts[pi + 1]); pi += 2;
        Pt d = last - c * 2.f + e;
        int n = std::clamp((int)std::ceil(std::sqrt(0.25f * len(d) / tol)), 1, 200);
        for (int i = 1; i <= n; i++) {
          float t = (float)i / n, u = 1 - t;
          cur.pts.push_back(last * (u * u) + c * (2 * u * t) + e * (t * t));
        }
        last = e;
        break;
      }
      case Verb::Cubic: {
        Pt c1 = m.map(path.pts[pi]), c2 = m.map(path.pts[pi + 1]), e = m.map(path.pts[pi + 2]); pi += 3;
        float dd = std::max(len(last - c1 * 2.f + c2), len(c1 - c2 * 2.f + e));
        int n = std::clamp((int)std::ceil(std::sqrt(0.75f * dd / tol)), 1, 200);
        for (int i = 1; i <= n; i++) {
          float t = (float)i / n, u = 1 - t;
          cur.pts.push_back(last * (u * u * u) + c1 * (3 * u * u * t) + c2 * (3 * u * t * t) + e * (t * t * t));
        }
        last = e;
        break;
      }
      case Verb::Close:
        flush(true);
        last = start;
        break;
    }
  }
  flush(false);
  return out;
}

}  // namespace gfx
