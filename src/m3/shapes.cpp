#include "shapes.hpp"
#include <algorithm>
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace m3 {
namespace {

constexpr float PI = 3.14159265358979f;
constexpr float kEps = 1e-4f;

struct P { float x = 0, y = 0; };
P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
P operator*(P a, float k) { return {a.x * k, a.y * k}; }
float dot(P a, P b) { return a.x * b.x + a.y * b.y; }
float len(P a) { return std::sqrt(a.x * a.x + a.y * a.y); }
P dir(P a) { float l = len(a); return l > 0 ? a * (1 / l) : P{0, 0}; }
P rot90(P a) { return {-a.y, a.x}; }

struct Cubic { P a0, c0, c1, a1; };
Cubic line(P a, P b) { return {a, a + (b - a) * (1.f / 3), a + (b - a) * (2.f / 3), b}; }
Cubic arc(P c, P from, P to) {
  P d0 = dir(from - c), d1 = dir(to - c);
  P t0 = rot90(d0), t1 = rot90(d1);
  bool cw = dot(t0, to - c) >= 0;
  float cs = dot(d0, d1);
  if (cs > 0.999f) return line(from, to);
  float k = len(from - c) * 4.f / 3 * (std::sqrt(2 * (1 - cs)) - std::sqrt(1 - cs * cs)) / (1 - cs) * (cw ? 1 : -1);
  return {from, from + t0 * k, to - t1 * k, to};
}

struct Rnd { float r = 0, smooth = 0; };
struct Vtx { float x, y; Rnd r; };

struct Corner {
  P p0, p1, p2, d1, d2;
  Rnd rnd;
  float roundCut = 0;
  Corner(P a, P b, P c, Rnd r) : p0(a), p1(b), p2(c), d1(dir(a - b)), d2(dir(c - b)), rnd(r) {
    float cs = dot(d1, d2), sn = std::sqrt(std::max(0.f, 1 - cs * cs));
    roundCut = sn > 1e-3f ? rnd.r * (cs + 1) / sn : 0;
  }
  float cut() const { return (1 + rnd.smooth) * roundCut; }
  float smoothingFor(float allowed) const {
    if (allowed > cut()) return rnd.smooth;
    if (allowed > roundCut) return rnd.smooth * (allowed - roundCut) / (cut() - roundCut);
    return 0;
  }
  // the curve that eases from a straight side into the circular part of the corner
  Cubic flank(float actualCut, float smoothing, P sideStart, P near, P far, P center, float actualR) const {
    P side = dir(sideStart - p1);
    P curveStart = p1 + side * (actualCut * (1 + smoothing));
    P mid = (near + far) * 0.5f;
    P q = near + (mid - near) * smoothing;
    P curveEnd = center + dir(q - center) * actualR;
    P tangent = rot90(curveEnd - center);
    P anchorEnd = near;
    P rd = rot90(tangent);
    float den = dot(side, rd), num = dot(curveEnd - sideStart, rd);
    if (std::fabs(den) >= kEps && std::fabs(den) >= kEps * std::fabs(num)) anchorEnd = sideStart + side * (num / den);
    P anchorStart = (curveStart + anchorEnd * 2) * (1.f / 3);
    return {curveStart, anchorStart, anchorEnd, curveEnd};
  }
  std::vector<Cubic> cubics(float allowed0, float allowed1) const {
    float allowed = std::min(allowed0, allowed1);
    if (roundCut < kEps || allowed < kEps || rnd.r < kEps) return {line(p1, p1)};
    float actual = std::min(allowed, roundCut);
    float s0 = smoothingFor(allowed0), s1 = smoothingFor(allowed1);
    float actualR = rnd.r * actual / roundCut;
    P center = p1 + dir((d1 + d2) * 0.5f) * std::sqrt(actualR * actualR + actual * actual);
    P i0 = p1 + d1 * actual, i2 = p1 + d2 * actual;
    Cubic f0 = flank(actual, s0, p0, i0, i2, center, actualR);
    Cubic f2 = flank(actual, s1, p2, i2, i0, center, actualR);
    f2 = {f2.a1, f2.c1, f2.c0, f2.a0};
    return {f0, arc(center, f0.a1, f2.a0), f2};
  }
};

using Outline = std::vector<Cubic>;
struct Feature { bool corner, convex; Outline c; };
struct Poly { std::vector<Feature> f; P center; };

Poly polygon(const std::vector<Vtx>& v, P center = {0, 0}) {
  size_t n = v.size();
  std::vector<Corner> cs;
  cs.reserve(n);
  for (size_t i = 0; i < n; i++) {
    const Vtx &a = v[(i + n - 1) % n], &b = v[i], &c = v[(i + 1) % n];
    cs.emplace_back(P{a.x, a.y}, P{b.x, b.y}, P{c.x, c.y}, b.r);
  }
  // two corners share each side: scale their cuts down when they do not fit
  std::vector<std::pair<float, float>> ratio(n);
  for (size_t i = 0; i < n; i++) {
    float wantRound = cs[i].roundCut + cs[(i + 1) % n].roundCut, want = cs[i].cut() + cs[(i + 1) % n].cut();
    float side = len(P{v[i].x - v[(i + 1) % n].x, v[i].y - v[(i + 1) % n].y});
    if (wantRound > side) ratio[i] = {side / wantRound, 0.f};
    else if (want > side) ratio[i] = {1.f, (side - wantRound) / (want - wantRound)};
    else ratio[i] = {1.f, 1.f};
  }
  std::vector<std::vector<Cubic>> corners(n);
  for (size_t i = 0; i < n; i++) {
    float allowed[2];
    for (int d = 0; d < 2; d++) {
      auto [rr, sr] = ratio[(i + n - 1 + d) % n];
      allowed[d] = cs[i].roundCut * rr + (cs[i].cut() - cs[i].roundCut) * sr;
    }
    corners[i] = cs[i].cubics(allowed[0], allowed[1]);
  }
  Poly out;
  out.center = center;
  for (size_t i = 0; i < n; i++) {
    const Vtx &pv = v[(i + n - 1) % n], &cur = v[i], &nx = v[(i + 1) % n];
    bool convex = (cur.x - pv.x) * (nx.y - cur.y) - (cur.y - pv.y) * (nx.x - cur.x) > 0;
    out.f.push_back({true, convex, corners[i]});
    out.f.push_back({false, false, {line(corners[i].back().a1, corners[(i + 1) % n].front().a0)}});
  }
  return out;
}

// ---- the recipes of MaterialShapes.kt
std::vector<Vtx> regular(int n, float radius, Rnd r) {
  std::vector<Vtx> v;
  for (int i = 0; i < n; i++) { float a = PI / n * 2 * i; v.push_back({radius * std::cos(a), radius * std::sin(a), r}); }
  return v;
}
std::vector<Vtx> circle(int n) { return regular(n, 1 / std::cos(PI / n), {1.f}); }
std::vector<Vtx> rectangle(float w, float h, Rnd a, Rnd b, Rnd c, Rnd d) {
  float x = w / 2, y = h / 2;
  return {{x, y, a}, {-x, y, b}, {-x, -y, c}, {x, -y, d}};
}
std::vector<Vtx> star(int n, float inner, Rnd r) {
  std::vector<Vtx> v;
  for (int i = 0; i < n; i++) {
    float a = PI / n * 2 * i, b = PI / n * (2 * i + 1);
    v.push_back({std::cos(a), std::sin(a), r});
    v.push_back({inner * std::cos(b), inner * std::sin(b), r});
  }
  return v;
}
// `pts` repeated around (0.5, 0.5); mirroring reflects every other sector
std::vector<Vtx> custom(const std::vector<Vtx>& pts, int reps, bool mirror = false) {
  std::vector<Vtx> out;
  const float cx = 0.5f, cy = 0.5f;
  int np = (int)pts.size();
  if (mirror) {
    std::vector<float> ang, dist;
    for (auto& p : pts) { ang.push_back(std::atan2(p.y - cy, p.x - cx) * 180 / PI); dist.push_back(len({p.x - cx, p.y - cy})); }
    int actual = reps * 2;
    float sector = 360.f / actual;
    for (int it = 0; it < actual; it++)
      for (int k = 0; k < np; k++) {
        int i = it % 2 == 0 ? k : np - 1 - k;
        if (i > 0 || it % 2 == 0) {
          float a = (sector * it + (it % 2 == 0 ? ang[i] : sector - ang[i] + 2 * ang[0])) / 360 * 2 * PI;
          out.push_back({std::cos(a) * dist[i] + cx, std::sin(a) * dist[i] + cy, pts[i].r});
        }
      }
  } else {
    for (int i = 0; i < np * reps; i++) {
      float a = (i / np) * 360.f / reps / 360 * 2 * PI, c = std::cos(a), s = std::sin(a);
      float x = pts[i % np].x - cx, y = pts[i % np].y - cy;
      out.push_back({x * c - y * s + cx, x * s + y * c + cy, pts[i % np].r});
    }
  }
  return out;
}

Poly polygonC(const std::vector<Vtx>& v) { return polygon(v, {0.5f, 0.5f}); }

template <class F> void eachPoint(Poly& o, F f) {
  for (auto& ft : o.f)
    for (auto& q : ft.c) { f(q.a0); f(q.c0); f(q.c1); f(q.a1); }
  f(o.center);
}

Poly transformed(Poly o, float sx, float sy, float degrees) {
  float a = degrees * PI / 180, c = std::cos(a), s = std::sin(a);
  auto f = [&](P& p) { float x = p.x * sx, y = p.y * sy; p = {x * c - y * s, x * s + y * c}; };
  eachPoint(o, f);
  return o;
}

Poly build(MaterialShape s) {
  const Rnd r15{.15f}, r20{.2f}, r30{.3f}, r50{.5f}, r100{1.f};
  switch (s) {
    case MaterialShape::Circle: return polygon(circle(10));
    case MaterialShape::Square: return polygon(rectangle(1, 1, r30, r30, r30, r30));
    case MaterialShape::Slanted: return polygonC(custom({{0.926f, 0.970f, {0.189f, 0.811f}}, {-0.021f, 0.967f, {0.187f, 0.057f}}}, 2));
    case MaterialShape::Arch: { auto v = regular(4, 1, r20); v[0].r = v[1].r = r100; return transformed(polygon(v), 1, 1, -135); }
    case MaterialShape::Fan: return polygonC(custom({{1.004f, 1.000f, {0.148f, 0.417f}}, {0.000f, 1.000f, {0.151f}}, {0.000f, -0.003f, {0.148f}}, {0.978f, 0.020f, {0.803f}}}, 1));
    case MaterialShape::Arrow: return polygonC(custom({{0.500f, 0.892f, {0.313f}}, {-0.216f, 1.050f, {0.207f}}, {0.499f, -0.160f, {0.215f, 1.000f}}, {1.225f, 1.060f, {0.211f}}}, 1));
    case MaterialShape::SemiCircle: return polygon(rectangle(1.6f, 1, r20, r20, r100, r100));
    case MaterialShape::Oval: return transformed(transformed(polygon(circle(8)), 1, 0.64f, 0), 1, 1, -45);
    case MaterialShape::Pill: return polygonC(custom({{0.961f, 0.039f, {0.426f}}, {1.001f, 0.428f, {}}, {1.000f, 0.609f, {1.000f}}}, 2, true));
    case MaterialShape::Triangle: return transformed(polygon(regular(3, 1, r20)), 1, 1, -90);
    case MaterialShape::Diamond: return polygonC(custom({{0.500f, 1.096f, {0.151f, 0.524f}}, {0.040f, 0.500f, {0.159f}}}, 2));
    case MaterialShape::ClamShell: return polygonC(custom({{0.171f, 0.841f, {0.159f}}, {-0.020f, 0.500f, {0.140f}}, {0.170f, 0.159f, {0.159f}}}, 2));
    case MaterialShape::Pentagon: return polygonC(custom({{0.500f, -0.009f, {0.172f}}, {1.030f, 0.365f, {0.164f}}, {0.828f, 0.970f, {0.169f}}}, 1, true));
    case MaterialShape::Gem: return polygonC(custom({{0.499f, 1.023f, {0.241f, 0.778f}}, {-0.005f, 0.792f, {0.208f}}, {0.073f, 0.258f, {0.228f}}, {0.433f, -0.000f, {0.491f}}}, 1, true));
    case MaterialShape::Sunny: return polygon(star(8, .8f, r15));
    case MaterialShape::VerySunny: return polygonC(custom({{0.500f, 1.080f, {0.085f}}, {0.358f, 0.843f, {0.085f}}}, 8));
    case MaterialShape::Cookie4: return polygonC(custom({{1.237f, 1.236f, {0.258f}}, {0.500f, 0.918f, {0.233f}}}, 4));
    case MaterialShape::Cookie6: return polygonC(custom({{0.723f, 0.884f, {0.394f}}, {0.500f, 1.099f, {0.398f}}}, 6));
    case MaterialShape::Cookie7: return transformed(polygon(star(7, .75f, r50)), 1, 1, -90);
    case MaterialShape::Cookie9: return transformed(polygon(star(9, .8f, r50)), 1, 1, -90);
    case MaterialShape::Cookie12: return transformed(polygon(star(12, .8f, r50)), 1, 1, -90);
    case MaterialShape::Ghostish: return polygonC(custom({{0.500f, 0.f, {1.000f}}, {1.f, 0.f, {1.000f}}, {1.f, 1.140f, {0.254f, 0.106f}}, {0.575f, 0.906f, {0.253f}}}, 1, true));
    case MaterialShape::Clover4: return polygonC(custom({{0.500f, 0.074f, {}}, {0.725f, -0.099f, {0.476f}}}, 4, true));
    case MaterialShape::Clover8: return polygonC(custom({{0.500f, 0.036f, {}}, {0.758f, -0.101f, {0.209f}}}, 8));
    case MaterialShape::Burst: return polygonC(custom({{0.500f, -0.006f, {0.006f}}, {0.592f, 0.158f, {0.006f}}}, 12));
    case MaterialShape::SoftBurst: return polygonC(custom({{0.193f, 0.277f, {0.053f}}, {0.176f, 0.055f, {0.053f}}}, 10));
    case MaterialShape::Boom: return polygonC(custom({{0.457f, 0.296f, {0.007f}}, {0.500f, -0.051f, {0.007f}}}, 15));
    case MaterialShape::SoftBoom: return polygonC(custom({{0.733f, 0.454f, {}}, {0.839f, 0.437f, {0.532f}}, {0.949f, 0.449f, {0.439f, 1.000f}}, {0.998f, 0.478f, {0.174f}}}, 16, true));
    case MaterialShape::Flower: return polygonC(custom({{0.370f, 0.187f, {}}, {0.416f, 0.049f, {0.381f}}, {0.479f, 0.001f, {0.095f}}}, 8, true));
    case MaterialShape::Puffy:
      return transformed(polygonC(custom({{0.500f, 0.053f, {}}, {0.545f, -0.040f, {0.405f}}, {0.670f, -0.035f, {0.426f}}, {0.717f, 0.066f, {0.574f}},
                                         {0.722f, 0.128f, {}}, {0.777f, 0.002f, {0.360f}}, {0.914f, 0.149f, {0.660f}}, {0.926f, 0.289f, {0.660f}},
                                         {0.881f, 0.346f, {}}, {0.940f, 0.344f, {0.126f}}, {1.003f, 0.437f, {0.255f}}}, 2, true)), 1, 0.742f, 0);
    case MaterialShape::PuffyDiamond: return polygonC(custom({{0.870f, 0.130f, {0.146f}}, {0.818f, 0.357f, {}}, {1.000f, 0.332f, {0.853f}}}, 4, true));
    case MaterialShape::PixelCircle:
      return polygonC(custom({{0.500f, 0.000f, {}}, {0.704f, 0.000f, {}}, {0.704f, 0.065f, {}}, {0.843f, 0.065f, {}}, {0.843f, 0.148f, {}},
                             {0.926f, 0.148f, {}}, {0.926f, 0.296f, {}}, {1.000f, 0.296f, {}}}, 2, true));
    case MaterialShape::PixelTriangle:
      return polygonC(custom({{0.110f, 0.500f, {}}, {0.113f, 0.000f, {}}, {0.287f, 0.000f, {}}, {0.287f, 0.087f, {}}, {0.421f, 0.087f, {}},
                             {0.421f, 0.170f, {}}, {0.560f, 0.170f, {}}, {0.560f, 0.265f, {}}, {0.674f, 0.265f, {}}, {0.675f, 0.344f, {}},
                             {0.789f, 0.344f, {}}, {0.789f, 0.439f, {}}, {0.888f, 0.439f, {}}}, 1, true));
    case MaterialShape::Bun: return polygonC(custom({{0.796f, 0.500f, {}}, {0.853f, 0.518f, {1.f}}, {0.992f, 0.631f, {1.f}}, {0.968f, 1.000f, {1.f}}}, 2, true));
    case MaterialShape::Heart: return polygonC(custom({{0.500f, 0.268f, {0.016f}}, {0.792f, -0.066f, {0.958f}}, {1.064f, 0.276f, {1.000f}}, {0.501f, 0.946f, {0.129f}}}, 1, true));
  }
  return polygon(circle(10));
}

Outline flatten(const Poly& p) {
  Outline o;
  for (auto& f : p.f) o.insert(o.end(), f.c.begin(), f.c.end());
  return o;
}

constexpr int kSlots = kMaterialShapeCount + 1;   // the extra one is CircleTurned
int slot(MaterialShape s) { int i = (int)s; return i < 0 || i >= kSlots ? 0 : i; }

// built once, fitted into the unit square the way RoundedPolygon.normalized() does it (control-point bounds)
const Poly& unit(MaterialShape s) {
  static std::array<Poly, kSlots> cache;
  int i = slot(s);
  Poly& o = cache[i];
  if (o.f.empty()) {
    o = i == kMaterialShapeCount ? transformed(build(MaterialShape::Circle), 1, 1, 18) : build((MaterialShape)i);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (auto& q : flatten(o))
      for (P p : {q.a0, q.c0, q.c1, q.a1}) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
    float side = std::max(x1 - x0, y1 - y0);
    float ox = (side - (x1 - x0)) / 2 - x0, oy = (side - (y1 - y0)) / 2 - y0;
    eachPoint(o, [&](P& p) { p = {(p.x + ox) / side, (p.y + oy) / side}; });
  }
  return o;
}

// ---- Morph: a port of graphics-shapes PolygonMeasure, FeatureMapping, FloatMapping and Morph
constexpr float kAngleEps = 1e-6f;
float posMod(float a, float m) { return std::fmod(std::fmod(a, m) + m, m); }
float angleOf(P p) { return posMod(std::atan2(p.y, p.x), 2 * PI); }
P onCurve(const Cubic& q, float t) {
  float u = 1 - t;
  return q.a0 * (u * u * u) + q.c0 * (3 * t * u * u) + q.c1 * (3 * t * t * u) + q.a1 * (t * t * t);
}
std::pair<Cubic, Cubic> split(const Cubic& q, float t) {
  float u = 1 - t;
  P m = onCurve(q, t);
  return {{q.a0, q.a0 * u + q.c0 * t, q.a0 * (u * u) + q.c0 * (2 * u * t) + q.c1 * (t * t), m},
          {m, q.c0 * (u * u) + q.c1 * (2 * u * t) + q.a1 * (t * t), q.c1 * u + q.a1 * t, q.a1}};
}

// a cubic "weighs" the angle it sweeps around the shape's centre
float measure(const Cubic& q, P c) {
  float m = posMod(angleOf(q.a1 - c) - angleOf(q.a0 - c), 2 * PI);
  return m > 2 * PI - kEps ? 0 : m;
}
struct Piece { Cubic q; float from, to; };
std::pair<Piece, Piece> cutAt(const Piece& pc, float at, P c) {
  float bounded = clampf(at, pc.from, pc.to);
  float want = (bounded - pc.from) / (pc.to - pc.from) * measure(pc.q, c);
  float a0 = angleOf(pc.q.a0 - c), lo = 0, hi = 1;
  auto err = [&](float t) { return std::fabs(posMod(angleOf(onCurve(pc.q, t) - c) - a0, 2 * PI) - want); };
  while (hi - lo > 1e-5f) {
    float m1 = (2 * lo + hi) / 3, m2 = (2 * hi + lo) / 3;
    if (err(m1) < err(m2)) hi = m2; else lo = m1;
  }
  auto halves = split(pc.q, (lo + hi) / 2);
  return {{halves.first, pc.from, bounded}, {halves.second, bounded, pc.to}};
}

struct Mark { float progress; const Feature* f; };   // a corner and where it sits on the outline
struct Measured { std::vector<Piece> pieces; std::vector<Mark> corners; };

Measured measurePoly(const Poly& p) {
  std::vector<const Cubic*> cubics;
  std::vector<std::pair<const Feature*, size_t>> mids;
  for (auto& f : p.f)
    for (size_t i = 0; i < f.c.size(); i++) {
      if (f.corner && i == f.c.size() / 2) mids.push_back({&f, cubics.size()});
      cubics.push_back(&f.c[i]);
    }
  std::vector<float> at(cubics.size() + 1, 0);
  for (size_t i = 0; i < cubics.size(); i++) at[i + 1] = at[i] + measure(*cubics[i], p.center);
  float total = at.back();
  for (float& v : at) v /= total;
  Measured m;
  float from = 0;
  for (size_t i = 0; i < cubics.size(); i++)
    if (at[i + 1] - at[i] > kEps) { m.pieces.push_back({*cubics[i], from, at[i + 1]}); from = at[i + 1]; }
  m.pieces.back().to = 1;
  for (auto& [f, i] : mids) m.corners.push_back({(at[i] + at[i + 1]) / 2, f});
  return m;
}

// move the start of the outline to `cut`
Measured cutAndShift(const Measured& m, float cut, P c) {
  if (cut < kEps) return m;
  size_t n = m.pieces.size(), target = 0;
  while (target + 1 < n && !(cut >= m.pieces[target].from && cut <= m.pieces[target].to)) target++;
  auto halves = cutAt(m.pieces[target], cut, c);
  std::vector<Cubic> q{halves.second.q};
  for (size_t i = 1; i < n; i++) q.push_back(m.pieces[(i + target) % n].q);
  q.push_back(halves.first.q);
  std::vector<float> at(n + 2);
  at[0] = 0;
  for (size_t i = 1; i <= n; i++) at[i] = posMod(m.pieces[(target + i - 1) % n].to - cut, 1);
  at[n + 1] = 1;
  Measured out;
  float from = 0;
  for (size_t i = 0; i < q.size(); i++)
    if (at[i + 1] - at[i] > kEps) { out.pieces.push_back({q[i], from, at[i + 1]}); from = at[i + 1]; }
  out.pieces.back().to = 1;
  for (auto& mk : m.corners) out.corners.push_back({posMod(mk.progress - cut, 1), mk.f});
  return out;
}

float featureDist(const Feature& a, const Feature& b) {
  if (a.convex != b.convex) return std::numeric_limits<float>::max();
  P d = (a.c.front().a0 + a.c.back().a1) * 0.5f - (b.c.front().a0 + b.c.back().a1) * 0.5f;
  return dot(d, d);
}
// for every corner of the shape with fewer of them, its partner on the other (order preserving)
std::vector<Mark> pickPartners(const std::vector<Mark>& a, const std::vector<Mark>& b) {
  int m = (int)a.size(), n = (int)b.size(), ix = 0;
  for (int i = 1; i < n; i++)
    if (featureDist(*a[0].f, *b[i].f) < featureDist(*a[0].f, *b[ix].f)) ix = i;
  std::vector<Mark> out{b[ix]};
  int last = ix;
  for (int i = 1; i < m; i++) {
    int end = ix - (m - i);
    if (end <= last) end += n;
    int best = last + 1;
    for (int k = last + 2; k <= end; k++)
      if (featureDist(*a[i].f, *b[k % n].f) < featureDist(*a[i].f, *b[best % n].f)) best = k;
    out.push_back(b[best % n]);
    last = best;
  }
  return out;
}

float circularMap(const std::vector<float>& x, const std::vector<float>& y, float v) {
  size_t n = x.size(), i = 0;
  for (; i + 1 < n; i++) {
    float from = x[i], to = x[(i + 1) % n];
    if (to >= from ? (v >= from && v <= to) : (v >= from || v <= to)) break;
  }
  size_t j = (i + 1) % n;
  float dx = posMod(x[j] - x[i], 1), dy = posMod(y[j] - y[i], 1);
  float pos = dx < 0.001f ? 0.5f : posMod(v - x[i], 1) / dx;
  return posMod(y[i] + dy * pos, 1);
}

using Match = std::vector<std::pair<Cubic, Cubic>>;
Match matchShapes(const Poly& a, const Poly& b) {
  Measured m1 = measurePoly(a), m2 = measurePoly(b);
  bool swap = m1.corners.size() > m2.corners.size();
  std::vector<Mark> k1 = swap ? pickPartners(m2.corners, m1.corners) : m1.corners;
  std::vector<Mark> k2 = swap ? m2.corners : pickPartners(m1.corners, m2.corners);
  std::vector<float> src, dst;
  for (size_t i = 0; i < k1.size() && i < k2.size(); i++) { src.push_back(k1[i].progress); dst.push_back(k2[i].progress); }
  if (src.empty()) src = dst = {0.f, 0.5f};
  float cut = circularMap(src, dst, 0);
  Measured s2 = cutAndShift(m2, cut, b.center);

  Match out;
  size_t i1 = 0, i2 = 0;
  const size_t n1 = m1.pieces.size(), n2 = s2.pieces.size();
  auto next = [](const Measured& m, size_t& i, Piece& p) { if (i >= m.pieces.size()) return false; p = m.pieces[i++]; return true; };
  Piece p1, p2;
  bool has1 = next(m1, i1, p1), has2 = next(s2, i2, p2);
  while (has1 && has2 && out.size() < 4 * (n1 + n2)) {
    float end1 = i1 == n1 ? 1 : p1.to;
    float end2 = i2 == n2 ? 1 : circularMap(dst, src, posMod(p2.to + cut, 1));
    float m = std::min(end1, end2);
    Cubic c1 = p1.q, c2 = p2.q;
    if (end1 > m + kAngleEps) { auto h = cutAt(p1, m, a.center); c1 = h.first.q; p1 = h.second; }
    else has1 = next(m1, i1, p1);
    if (end2 > m + kAngleEps) { auto h = cutAt(p2, posMod(circularMap(src, dst, m) - cut, 1), b.center); c2 = h.first.q; p2 = h.second; }
    else has2 = next(s2, i2, p2);
    out.push_back({c1, c2});
  }
  return out;
}

const Match& morphOf(MaterialShape from, MaterialShape to) {
  static std::map<std::pair<int, int>, Match> cache;
  auto key = std::make_pair(slot(from), slot(to));
  auto it = cache.find(key);
  if (it == cache.end()) it = cache.emplace(key, matchShapes(unit(from), unit(to))).first;
  return it->second;
}

}  // namespace

gfx::Path materialShapePath(MaterialShape s, const Rect& r) {
  Outline o = flatten(unit(s));
  float k = std::min(r.w, r.h);
  float ox = r.x + (r.w - k) / 2, oy = r.y + (r.h - k) / 2;
  gfx::Path path;
  path.moveTo(ox + o[0].a0.x * k, oy + o[0].a0.y * k);
  for (auto& q : o) path.cubicTo(ox + q.c0.x * k, oy + q.c0.y * k, ox + q.c1.x * k, oy + q.c1.y * k, ox + q.a1.x * k, oy + q.a1.y * k);
  path.close();
  return path;
}

gfx::Path materialMorphPath(MaterialShape from, MaterialShape to, float t, const Rect& r, float rotation, bool centerOnBounds) {
  const Match& m = morphOf(from, to);
  std::vector<Cubic> q;
  q.reserve(m.size());
  auto mix = [t](P a, P b) { return a + (b - a) * t; };
  for (auto& [a, b] : m) q.push_back({mix(a.a0, b.a0), mix(a.c0, b.c0), mix(a.c1, b.c1), mix(a.a1, b.a1)});
  if (q.empty()) return materialShapePath(from, r);
  q.back().a1 = q.front().a0;
  float k = std::min(r.w, r.h), cx = r.x + r.w / 2, cy = r.y + r.h / 2, c = std::cos(rotation), sn = std::sin(rotation);
  P mid{0.5f, 0.5f};
  if (centerOnBounds) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (auto& s : q)
      for (P p : {s.a0, s.c0, s.c1, s.a1}) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
    mid = {(x0 + x1) / 2, (y0 + y1) / 2};
  }
  auto at = [&](P p) { float x = (p.x - mid.x) * k, y = (p.y - mid.y) * k; return P{cx + x * c - y * sn, cy + x * sn + y * c}; };
  gfx::Path path;
  P start = at(q.front().a0);
  path.moveTo(start.x, start.y);
  for (auto& s : q) {
    P a = at(s.c0), b = at(s.c1), e = at(s.a1);
    path.cubicTo(a.x, a.y, b.x, b.y, e.x, e.y);
  }
  path.close();
  return path;
}

// LoadingIndicator.calculateScaleFactor: room every shape needs to spin without clipping
float materialShapeScale(const MaterialShape* shapes, int count) {
  float scale = 1;
  for (int i = 0; i < count; i++) {
    const Poly& p = unit(shapes[i]);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, far = 0;
    for (auto& s : flatten(p)) {
      for (P v : {s.a0, s.c0, s.c1, s.a1}) { x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); y0 = std::min(y0, v.y); y1 = std::max(y1, v.y); }
      far = std::max({far, len(s.a0 - p.center), len(onCurve(s, 0.5f) - p.center)});
    }
    scale = std::min(scale, std::max((x1 - x0) / (2 * far), (y1 - y0) / (2 * far)));
  }
  return scale;
}

void MorphShapeW::setProps(const MorphShapeProps& v) {
  p = v;
  if (!started_) { started_ = true; from_ = to_ = p.shape; }
  else if (p.shape != to_) { from_ = to_; to_ = p.shape; morph_.snap(0); morph_.to(1); }
}
bool MorphShapeW::tick(float dt) {
  bool a = morph_.step(dt), b = press_.step(dt);
  return a || b;
}
void MorphShapeW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Down) { down_ = true; press_.to(1); }
  else if (e.type == PointerEvent::Leave) { down_ = false; press_.to(0); }
  else if (e.type == PointerEvent::Up) {
    bool click = down_ && bounds.contains(e.pos);
    down_ = false; press_.to(0);
    if (click && p.onClick) p.onClick();
  }
}
void MorphShapeW::paint(Canvas& cv) {
  float side = std::min(bounds.w, bounds.h) * (1 - 0.08f * press_.value);
  Vec2 c = bounds.center();
  PathStyle st; st.fill = p.color;
  float turn = from_ != to_ ? (morph_.value - 1) * 1.5707963f : 0;     // a quarter turn that lands upright
  cv.path(materialMorphPath(from_, to_, morph_.value, {c.x - side / 2, c.y - side / 2, side, side}, turn), st);
}
Element MorphShape(MaterialShape shape, float size, Color color, std::function<void()> onClick) {
  return makeElement<MorphShapeW>(MorphShapeProps{shape, size, color, std::move(onClick)});
}

void ShapeW::paint(Canvas& cv) {
  if (bounds.w <= 0 || bounds.h <= 0) return;
  PathStyle st; st.fill = p.color;
  cv.path(materialShapePath(p.shape, {0, 0, bounds.w, bounds.h}), st, bounds.x, bounds.y);
}
void ShapeW::onPlace(Rect r) {
  for (auto& k : kids) {
    if (k->isOverlay()) continue;
    Vec2 s = k->measure(Constraints::loose(r.w, r.h));
    k->place({r.x + (r.w - s.x) / 2, r.y + (r.h - s.y) / 2, s.x, s.y});
  }
}
Element ShapeBox(MaterialShape shape, float size, Color color, Element child) {
  std::vector<Element> k;
  if (child.make) k.push_back(std::move(child));
  return makeElement<ShapeW>(ShapeProps{shape, color, size, size}, std::move(k));
}

}  // namespace m3
