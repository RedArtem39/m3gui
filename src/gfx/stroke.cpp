#include "raster.hpp"

namespace gfx {

namespace {

void addPoly(std::vector<Polyline>& out, std::vector<Pt> pts) {
  // ensure positive orientation (cross sum > 0)
  double area = 0;
  size_t n = pts.size();
  for (size_t i = 0; i < n; i++) { Pt a = pts[i], b = pts[(i + 1) % n]; area += (double)a.x * b.y - (double)b.x * a.y; }
  if (area < 0) std::reverse(pts.begin(), pts.end());
  Polyline pl; pl.pts = std::move(pts); pl.closed = true;
  out.push_back(std::move(pl));
}

void addCircle(std::vector<Polyline>& out, Pt c, float r) {
  int n = std::clamp((int)std::ceil(3.14159265f / std::acos(std::max(0.f, 1.f - 0.08f / std::max(r, 0.1f)))), 8, 64);
  std::vector<Pt> p;
  for (int i = 0; i < n; i++) { float a = 6.2831853f * i / n; p.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)}); }
  addPoly(out, std::move(p));
}

// pie slice centred at c: from angle a0 sweeping `sweep` radians, radius r
void addPie(std::vector<Polyline>& out, Pt c, float r, float a0, float sweep) {
  int n = std::clamp((int)std::ceil(std::fabs(sweep) / std::max(0.05f, 2.f * std::acos(std::max(0.f, 1.f - 0.08f / std::max(r, 0.1f))))), 2, 64);
  std::vector<Pt> p;
  p.push_back(c);
  for (int i = 0; i <= n; i++) { float a = a0 + sweep * i / n; p.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)}); }
  addPoly(out, std::move(p));
}

Pt normalize(Pt v) { float l = len(v); return l > 1e-9f ? Pt{v.x / l, v.y / l} : Pt{0, 0}; }

// split polylines into dashes
std::vector<Polyline> applyDash(const std::vector<Polyline>& in, const StrokeStyle& st) {
  std::vector<Polyline> out;
  float total = 0;
  for (float d : st.dash) total += d;
  if (st.dash.empty() || total <= 0) return in;
  for (auto& pl : in) {
    std::vector<Pt> pts = pl.pts;
    if (pl.closed && pts.size() > 1) pts.push_back(pts[0]);
    size_t di = 0;
    float phase = std::fmod(st.dashPhase, total);
    if (phase < 0) phase += total;
    while (phase >= st.dash[di % st.dash.size()]) { phase -= st.dash[di % st.dash.size()]; di++; }
    float remain = st.dash[di % st.dash.size()] - phase;
    bool on = (di % 2) == 0;
    Polyline cur;
    if (on && !pts.empty()) cur.pts.push_back(pts[0]);
    for (size_t i = 0; i + 1 < pts.size(); i++) {
      Pt a = pts[i], b = pts[i + 1];
      float segLen = len(b - a);
      float pos = 0;
      while (segLen - pos > remain) {
        pos += remain;
        Pt p = a + (b - a) * (pos / segLen);
        if (on) { cur.pts.push_back(p); out.push_back(std::move(cur)); cur = Polyline{}; }
        else { cur.pts.push_back(p); }
        on = !on; di++;
        remain = st.dash[di % st.dash.size()];
      }
      remain -= segLen - pos;
      if (on) cur.pts.push_back(b);
    }
    if (on && cur.pts.size() >= 2) out.push_back(std::move(cur));
  }
  return out;
}

}  // namespace

std::vector<Polyline> strokePolylines(const std::vector<Polyline>& input, const StrokeStyle& st) {
  std::vector<Polyline> out;
  float hw = st.width * 0.5f;
  std::vector<Polyline> in = applyDash(input, st);
  for (auto& pl : in) {
    // dedupe points
    std::vector<Pt> p;
    for (Pt q : pl.pts) if (p.empty() || len(q - p.back()) > 1e-4f) p.push_back(q);
    bool closed = pl.closed;
    if (closed && p.size() > 1 && len(p.front() - p.back()) <= 1e-4f) p.pop_back();
    size_t n = p.size();
    if (n == 0) continue;
    if (n == 1) {  // dot
      if (st.cap == StrokeStyle::Round) addCircle(out, p[0], hw);
      else if (st.cap == StrokeStyle::Square) addPoly(out, {{p[0].x - hw, p[0].y - hw}, {p[0].x + hw, p[0].y - hw}, {p[0].x + hw, p[0].y + hw}, {p[0].x - hw, p[0].y + hw}});
      continue;
    }
    size_t segs = closed ? n : n - 1;
    std::vector<Pt> dir(segs);
    for (size_t i = 0; i < segs; i++) dir[i] = normalize(p[(i + 1) % n] - p[i]);
    for (size_t i = 0; i < segs; i++) {
      Pt a = p[i], b = p[(i + 1) % n];
      Pt u = dir[i], nn{-u.y * hw, u.x * hw};
      Pt ea = a, eb = b;
      if (!closed && st.cap == StrokeStyle::Square) {
        if (i == 0) ea = a - u * hw;
        if (i == segs - 1) eb = b + u * hw;
      }
      addPoly(out, {ea + nn, eb + nn, eb - nn, ea - nn});
    }
    // joins
    size_t jStart = closed ? 0 : 1, jEnd = closed ? n : n - 1;
    for (size_t i = jStart; i < jEnd; i++) {
      Pt v = p[i];
      Pt u1 = dir[(i + segs - 1) % segs], u2 = dir[i % segs];
      float cr = cross(u1, u2), dt = dot(u1, u2);
      if (std::fabs(cr) < 1e-6f && dt > 0) continue;  // collinear
      float s = cr > 0 ? -1.f : 1.f;
      Pt n1{-u1.y * s, u1.x * s}, n2{-u2.y * s, u2.x * s};
      if (st.join == StrokeStyle::RoundJoin) {
        float a1 = std::atan2(n1.y, n1.x), a2 = std::atan2(n2.y, n2.x);
        float sw = a2 - a1;
        while (sw > 3.14159265f) sw -= 6.2831853f;
        while (sw < -3.14159265f) sw += 6.2831853f;
        addPie(out, v, hw, a1, sw);
        continue;
      }
      Pt a = v + n1 * hw, b = v + n2 * hw;
      if (st.join == StrokeStyle::Miter) {
        float c2 = 1.f + dot(n1, n2);   // 1 + cos(turn)
        float ratio = c2 > 1e-6f ? std::sqrt(2.f / c2) : 1e9f;
        if (ratio <= st.miterLimit) {
          Pt tip = v + (n1 + n2) * (hw / c2);
          addPoly(out, {v, a, tip, b});
          continue;
        }
      }
      addPoly(out, {v, a, b});
    }
    if (!closed && st.cap == StrokeStyle::Round) {
      Pt u0 = dir[0], uN = dir[segs - 1];
      addPie(out, p[0], hw, std::atan2(u0.x, -u0.y), 3.14159265f);        // from left normal around the back
      addPie(out, p[n - 1], hw, std::atan2(uN.x, -uN.y), -3.14159265f);   // from left normal around the front
    }
  }
  return out;
}

}  // namespace gfx
