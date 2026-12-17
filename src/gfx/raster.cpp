#include "raster.hpp"
#include <cmath>
#include <cstring>

namespace gfx {

namespace {

struct Accum {
  int w, h;               // visible size
  int stride;             // w + 3
  std::vector<float>& a;
  static std::vector<float>& pool() { thread_local std::vector<float> p; return p; }
  Accum(int w_, int h_) : w(w_), h(h_), stride(w_ + 3), a(pool()) { a.assign((size_t)(w_ + 3) * h_, 0.f); }

  void line(Pt p0, Pt p1) {
    if (p0.y == p1.y) return;
    float dir = 1.f;
    if (p0.y > p1.y) { std::swap(p0, p1); dir = -1.f; }
    if (p1.y <= 0 || p0.y >= h) return;
    float dxdy = (p1.x - p0.x) / (p1.y - p0.y);
    float x = p0.x;
    if (p0.y < 0) { x -= p0.y * dxdy; p0.y = 0; }
    int y0 = (int)p0.y;
    int y1 = std::min(h, (int)std::ceil(p1.y));
    for (int y = y0; y < y1; y++) {
      float* row = a.data() + (size_t)y * stride;
      float dy = std::min((float)(y + 1), p1.y) - std::max((float)y, p0.y);
      float xn = x + dxdy * dy;
      float d = dy * dir;
      float xa = std::clamp(x, 0.f, (float)w), xb = std::clamp(xn, 0.f, (float)w);
      float lo = std::min(xa, xb), hi = std::max(xa, xb);
      float lof = std::floor(lo);
      int x0i = (int)lof;
      float hic = std::ceil(hi);
      int x1i = (int)hic;
      if (x1i <= x0i + 1) {
        float xmf = 0.5f * (xa + xb) - lof;
        row[x0i] += d - d * xmf;
        row[x0i + 1] += d * xmf;
      } else {
        float s = 1.f / (hi - lo);
        float x0f = lo - lof;
        float a0 = 0.5f * s * (1.f - x0f) * (1.f - x0f);
        float x1f = hi - hic + 1.f;
        float am = 0.5f * s * x1f * x1f;
        row[x0i] += d * a0;
        if (x1i == x0i + 2) {
          row[x0i + 1] += d * (1.f - a0 - am);
        } else {
          float a1 = s * (1.5f - x0f);
          row[x0i + 1] += d * (a1 - a0);
          for (int xi = x0i + 2; xi < x1i - 1; xi++) row[xi] += d * s;
          float a2 = a1 + (float)(x1i - x0i - 3) * s;
          row[x1i - 1] += d * (1.f - a2 - am);
        }
        row[x1i] += d * am;
      }
      x = xn;
    }
  }
};

}  // namespace

Mask rasterize(const std::vector<Polyline>& polys, FillRule rule, const IRect& clip) {
  Mask m;
  float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
  size_t count = 0;
  for (auto& pl : polys) for (Pt p : pl.pts) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return m;
    x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); count++;
  }
  if (count < 2) return m;
  IRect b{(int)std::floor(x0), (int)std::floor(y0), (int)std::ceil(x1), (int)std::ceil(y1)};
  b = b.intersect(clip);
  if (b.empty()) return m;
  int w = b.w(), h = b.h();
  Accum acc(w, h);
  for (auto& pl : polys) {
    size_t n = pl.pts.size();
    if (n < 2) continue;
    for (size_t i = 0; i + 1 < n; i++)
      acc.line({pl.pts[i].x - b.x0, pl.pts[i].y - b.y0}, {pl.pts[i + 1].x - b.x0, pl.pts[i + 1].y - b.y0});
    acc.line({pl.pts[n - 1].x - b.x0, pl.pts[n - 1].y - b.y0}, {pl.pts[0].x - b.x0, pl.pts[0].y - b.y0});
  }
  m.r = b;
  m.a.resize((size_t)w * h);
  auto conv = [&](float s) -> uint8_t {
    float v = std::fabs(s);
    if (rule == FillRule::EvenOdd) { v -= 2.f * std::floor(v * 0.5f); if (v > 1.f) v = 2.f - v; }
    else if (v > 1.f) v = 1.f;
    return (uint8_t)(v * 255.f + 0.5f);
  };
  for (int y = 0; y < h; y++) {
    const float* row = acc.a.data() + (size_t)y * acc.stride;
    uint8_t* out = m.a.data() + (size_t)y * w;
    float s = 0;
    uint8_t cur = 0;
    int x = 0;
    while (x < w) {
      // skip a run of untouched accumulator cells: coverage stays constant across it
      int nx = x;
      while (nx + 8 <= w) {
        uint32_t bits[8];
        std::memcpy(bits, row + nx, sizeof bits);
        if (bits[0] | bits[1] | bits[2] | bits[3] | bits[4] | bits[5] | bits[6] | bits[7]) break;
        nx += 8;
      }
      while (nx < w && row[nx] == 0.f) nx++;
      if (nx > x) { std::memset(out + x, cur, nx - x); x = nx; if (x >= w) break; }
      s += row[x];
      cur = conv(s);
      out[x++] = cur;
    }
  }
  return m;
}

Mask intersectMasks(const Mask& a, const Mask& b) {
  Mask m;
  IRect r = a.r.intersect(b.r);
  if (r.empty()) return m;
  m.r = r;
  m.a.resize((size_t)r.w() * r.h());
  for (int y = r.y0; y < r.y1; y++) {
    const uint8_t* ra = a.row(y); const uint8_t* rb = b.row(y);
    uint8_t* o = m.row(y);
    for (int x = r.x0; x < r.x1; x++) o[x] = (uint8_t)((ra[x] * rb[x] + 127) / 255);
  }
  return m;
}

}  // namespace gfx
