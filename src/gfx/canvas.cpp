#include "canvas.hpp"
#include <cstring>
#include <tuple>

namespace gfx {

namespace {

inline uint32_t scale32(uint32_t c, uint32_t k) {   // c * k / 255 per channel, k in 0..255
  uint32_t rb = (c & 0x00FF00FFu) * k + 0x00800080u;
  rb = ((rb + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
  uint32_t ag = ((c >> 8) & 0x00FF00FFu) * k + 0x00800080u;
  ag = (ag + ((ag >> 8) & 0x00FF00FFu)) & 0xFF00FF00u;
  return rb | ag;
}

inline uint32_t srcOver(uint32_t d, uint32_t s, uint32_t cov) {
  if (cov == 255) {
    uint32_t sa = s >> 24;
    if (sa == 255) return s;
    return s + scale32(d, 255 - sa);
  }
  uint32_t sc = scale32(s, cov);
  return sc + scale32(d, 255 - (sc >> 24));
}

struct F4 { float a, r, g, b; };
inline F4 unpack(uint32_t p) { return {(p >> 24) / 255.f, ((p >> 16) & 255) / 255.f, ((p >> 8) & 255) / 255.f, (p & 255) / 255.f}; }
inline uint32_t pack(F4 c) {
  auto q = [](float v) { return (uint32_t)(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
  return (q(c.a) << 24) | (q(c.r) << 16) | (q(c.g) << 8) | q(c.b);
}

inline uint32_t blendGeneric(uint32_t d, uint32_t s, uint32_t cov, BlendMode m) {
  F4 D = unpack(d), S = unpack(s);
  float k = cov / 255.f;
  F4 R;
  switch (m) {
    case BlendMode::Src: R = {S.a, S.r, S.g, S.b}; break;
    case BlendMode::Plus: R = {S.a + D.a, S.r + D.r, S.g + D.g, S.b + D.b}; break;
    case BlendMode::Multiply:
      R = {S.a + D.a - S.a * D.a, S.r * (1 - D.a) + D.r * (1 - S.a) + S.r * D.r, S.g * (1 - D.a) + D.g * (1 - S.a) + S.g * D.g,
           S.b * (1 - D.a) + D.b * (1 - S.a) + S.b * D.b};
      break;
    case BlendMode::Screen: R = {S.a + D.a - S.a * D.a, S.r + D.r - S.r * D.r, S.g + D.g - S.g * D.g, S.b + D.b - S.b * D.b}; break;
    case BlendMode::DstOut: R = {D.a * (1 - S.a), D.r * (1 - S.a), D.g * (1 - S.a), D.b * (1 - S.a)}; break;
    case BlendMode::Clear: R = {0, 0, 0, 0}; break;
    default: R = {S.a + D.a * (1 - S.a), S.r + D.r * (1 - S.a), S.g + D.g * (1 - S.a), S.b + D.b * (1 - S.a)}; break;
  }
  F4 O = {D.a + (R.a - D.a) * k, D.r + (R.r - D.r) * k, D.g + (R.g - D.g) * k, D.b + (R.b - D.b) * k};
  return pack(O);
}

}  // namespace

Canvas::Canvas(Pixmap& target) : root_(&target) {
  target_ = {&target, 0, 0};
  clip_.b = {0, 0, target.w, target.h};
}
Canvas::~Canvas() {
  while (!stack_.empty()) restore();
}

void Canvas::reset() {
  while (!stack_.empty()) restore();
  target_ = {root_, 0, 0};
  ctm_ = Matrix{};
  clip_.b = {0, 0, root_->w, root_->h};
  clip_.m = nullptr;
}

void Canvas::save() {
  State s; s.ctm = ctm_; s.clip = clip_;
  stack_.push_back(std::move(s));
}

void Canvas::restore() {
  if (stack_.empty()) return;
  State s = std::move(stack_.back());
  stack_.pop_back();
  if (s.layer) popLayer(*s.layer);
  ctm_ = s.ctm;
  clip_ = s.clip;
}

void Canvas::saveLayer(const RectF* bounds, float alpha, float blurSigma) {
  State s; s.ctm = ctm_; s.clip = clip_;
  IRect r = clip_.b;
  if (bounds) {
    Path p; p.addRect(*bounds);
    RectF bb; p.transformed(ctm_).bounds(bb);
    int pad = blurSigma > 0 ? (int)std::ceil(blurSigma * 3) : 0;
    IRect br{(int)std::floor(bb.x) - pad, (int)std::floor(bb.y) - pad, (int)std::ceil(bb.r()) + pad, (int)std::ceil(bb.b()) + pad};
    r = r.intersect(br);
    if (blurSigma > 0) {  // blur may pull content in from outside the clip: allow full target
      r = br.intersect(IRect{target_.ox, target_.oy, target_.ox + target_.pm->w, target_.oy + target_.pm->h});
    }
  }
  if (r.empty()) r = {0, 0, 1, 1};
  auto L = std::make_unique<Layer>();
  L->pm = std::make_unique<Pixmap>(r.w(), r.h());
  L->rect = r; L->alpha = alpha; L->blur = blurSigma; L->prev = target_; L->prevClip = clip_;
  s.layer = std::move(L);
  Layer* lp = s.layer.get();
  stack_.push_back(std::move(s));
  target_ = {lp->pm.get(), r.x0, r.y0};
  clip_.b = r;
  clip_.m = nullptr;
}

void Canvas::popLayer(Layer& l) {
  if (l.blur > 0) blurPremul(l.pm->px.data(), l.pm->w, l.pm->h, l.blur);
  target_ = l.prev;
  Clip pc = l.prevClip;
  IRect r = l.rect.intersect(pc.b);
  if (r.empty()) return;
  uint32_t a = (uint32_t)std::clamp(l.alpha * 255.f + 0.5f, 0.f, 255.f);
  for (int y = r.y0; y < r.y1; y++) {
    uint32_t* d = rowPtr(y);
    const uint32_t* s = l.pm->row(y - l.rect.y0) - l.rect.x0;
    const uint8_t* cm = pc.m && y >= pc.m->r.y0 && y < pc.m->r.y1 ? pc.m->row(y) : nullptr;
    for (int x = r.x0; x < r.x1; x++) {
      uint32_t px = s[x];
      if (!px) continue;
      uint32_t cov = a;
      if (pc.m) {
        if (!cm || x < pc.m->r.x0 || x >= pc.m->r.x1) continue;
        cov = (a * cm[x] + 127) / 255;
      }
      d[x] = srcOver(d[x], px, cov);
    }
  }
}

void Canvas::setClipMask(Mask&& m) {
  if (clip_.m) m = intersectMasks(m, *clip_.m);
  IRect b = clip_.b.intersect(m.r);
  clip_.b = b;
  clip_.m = std::make_shared<Mask>(std::move(m));
  if (b.empty()) clip_.b = {0, 0, 0, 0};
}

void Canvas::clipPath(const Path& p, FillRule rule) {
  auto polys = flatten(p, ctm_);
  Mask m = rasterize(polys, rule, clip_.b);
  if (m.empty()) { clip_.b = {0, 0, 0, 0}; return; }
  setClipMask(std::move(m));
}

void Canvas::clipRRect(const RectF& r, const Radii& rad) { Path p; p.addRRect(r, rad); clipPath(p); }

void Canvas::clipRect(const RectF& r) {
  if (ctm_.isScaleTranslate()) {
    Pt a = ctm_.map({r.x, r.y}), b = ctm_.map({r.r(), r.b()});
    float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x), y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
    auto near = [](float v) { return std::fabs(v - std::round(v)) < 1e-3f; };
    if (near(x0) && near(x1) && near(y0) && near(y1)) {
      clip_.b = clip_.b.intersect(IRect{(int)std::lround(x0), (int)std::lround(y0), (int)std::lround(x1), (int)std::lround(y1)});
      return;
    }
  }
  Path p; p.addRect(r);
  clipPath(p);
}

void Canvas::clear(Color4f c) {
  uint32_t v = packPremul(c);
  IRect b = clip_.b;
  if (b.empty()) return;
  if (!clip_.m) {
    for (int y = b.y0; y < b.y1; y++) std::fill(rowPtr(y) + b.x0, rowPtr(y) + b.x1, v);
    return;
  }
  Paint p = Paint::fill(c); p.blend = BlendMode::Src;
  Mask full; full.r = b; full.a.assign((size_t)b.w() * b.h(), 255);
  blit({full.r, full.a.data(), b.w()}, p);
}

void Canvas::blit(const CovSrc& cov, const Paint& paint) {
  IRect r = cov.r.intersect(clip_.b);
  if (r.empty()) return;
  Color4f c = paint.color; c.a *= paint.alpha;
  const uint32_t solid = packPremul(c);
  const bool useShader = (bool)paint.shader;
  Matrix inv;
  if (useShader && !ctm_.invert(inv)) return;
  const uint32_t aScale = (uint32_t)std::clamp(paint.alpha * 255.f + 0.5f, 0.f, 255.f);
  std::vector<uint32_t> sh;
  if (useShader) sh.resize(r.w());
  const Clip& cl = clip_;
  for (int y = r.y0; y < r.y1; y++) {
    uint32_t* d = rowPtr(y);
    const uint8_t* cr = cov.base + (size_t)(y - cov.r.y0) * cov.stride - cov.r.x0;
    const uint8_t* mr = nullptr;
    if (cl.m) { if (y < cl.m->r.y0 || y >= cl.m->r.y1) continue; mr = cl.m->row(y); }
    int xa = r.x0, xb = r.x1;
    if (cl.m) { xa = std::max(xa, cl.m->r.x0); xb = std::min(xb, cl.m->r.x1); }
    if (useShader) paint.shader->shade(inv, r.x0, y, r.w(), sh.data());
    const bool fast = !useShader && !mr && paint.blend == BlendMode::SrcOver && (solid >> 24) == 255;
    for (int x = xa; x < xb; x++) {
      uint32_t k = cr[x];
      if (!k) continue;
      if (fast && k == 255) {
        int e = x + 1;
        while (e + 8 <= xb) { uint64_t q; std::memcpy(&q, cr + e, 8); if (q != 0xFFFFFFFFFFFFFFFFull) break; e += 8; }
        while (e < xb && cr[e] == 255) e++;
        std::fill(d + x, d + e, solid);
        x = e - 1;
        continue;
      }
      if (mr) { k = (k * mr[x] + 127) / 255; if (!k) continue; }
      uint32_t s = useShader ? (aScale == 255 ? sh[x - r.x0] : scale32(sh[x - r.x0], aScale)) : solid;
      if (paint.blend == BlendMode::SrcOver) d[x] = srcOver(d[x], s, k);
      else d[x] = blendGeneric(d[x], s, k, paint.blend);
    }
  }
}

void Canvas::drawPath(const Path& path, const Paint& paint) {
  if (clip_.b.empty() || path.empty()) return;
  auto polys = flatten(path, ctm_);
  Paint p = paint;
  FillRule rule = paint.rule;
  if (paint.stroke) {
    StrokeStyle st = paint.strokeStyle;
    float s = ctm_.meanScale();
    st.width *= s;
    for (auto& d : st.dash) d *= s;
    st.dashPhase *= s;
    if (st.width < 1.f) { p.alpha *= std::max(0.f, st.width); st.width = 1.f; }   // hairline: modulate coverage
    polys = strokePolylines(polys, st);
    rule = FillRule::NonZero;
  }
  Mask m = rasterize(polys, rule, clip_.b);
  if (m.empty()) return;
  blit({m.r, m.a.data(), m.r.w()}, p);
}

void Canvas::drawRect(const RectF& r, const Paint& paint) { Path p; p.addRect(r); drawPath(p, paint); }
void Canvas::drawRRect(const RectF& r, const Radii& rad, const Paint& paint) { Path p; p.addRRect(r, rad); drawPath(p, paint); }
void Canvas::drawCircle(float cx, float cy, float radius, const Paint& paint) { Path p; p.addCircle(cx, cy, radius); drawPath(p, paint); }
void Canvas::drawLine(Pt a, Pt b, const Paint& paint) { Path p; p.moveTo(a.x, a.y); p.lineTo(b.x, b.y); Paint q = paint; q.stroke = true; drawPath(p, q); }

void Canvas::drawMask(const uint8_t* a8, int stride, int w, int h, float x, float y, const Paint& paint) {
  Pt o = ctm_.map({x, y});
  int ix = (int)std::lround(o.x), iy = (int)std::lround(o.y);
  blit({IRect{ix, iy, ix + w, iy + h}, a8, stride}, paint);
}

void Canvas::drawShadow(const RectF& r, const Radii& rad, float sigma, Color4f color, Pt offset) {
  if (sigma <= 0.1f || clip_.b.empty()) return;
  float s = ctm_.meanScale();
  RectF rr{r.x + offset.x, r.y + offset.y, r.w, r.h};
  Pt tl = ctm_.map({rr.x, rr.y});
  int dw = std::max(1, (int)std::lround(rr.w * s)), dh = std::max(1, (int)std::lround(rr.h * s));
  float ds = sigma * s;
  int pad = (int)std::ceil(ds * 3);
  ShadowKey key{dw, dh, (int)std::lround(rad.tl * s * 2), (int)std::lround(rad.tr * s * 2), (int)std::lround(rad.br * s * 2),
                (int)std::lround(rad.bl * s * 2), (int)std::lround(ds * 4)};
  auto it = shadowCache_.find(key);
  std::shared_ptr<Mask> m;
  if (it != shadowCache_.end()) m = it->second;
  else {
    if (shadowCache_.size() > 96) shadowCache_.clear();
    m = std::make_shared<Mask>();
    int W = dw + pad * 2, H = dh + pad * 2;
    Path p; p.addRRect({(float)pad, (float)pad, (float)dw, (float)dh}, {rad.tl * s, rad.tr * s, rad.br * s, rad.bl * s});
    *m = rasterize(flatten(p, Matrix{}), FillRule::NonZero, IRect{0, 0, W, H});
    if (m->empty()) { m->r = {0, 0, W, H}; m->a.assign((size_t)W * H, 0); }
    // rasterize() trims to the shape bounds; expand back to the full padded buffer before blurring
    Mask full; full.r = {0, 0, W, H}; full.a.assign((size_t)W * H, 0);
    for (int y = m->r.y0; y < m->r.y1; y++) std::copy(m->row(y) + m->r.x0, m->row(y) + m->r.x1, full.row(y) + m->r.x0);
    blurA8(full.a.data(), W, H, ds);
    *m = std::move(full);
    shadowCache_[key] = m;
  }
  int ix = (int)std::lround(tl.x) - pad, iy = (int)std::lround(tl.y) - pad;
  Paint p = Paint::fill(color);
  blit({IRect{ix, iy, ix + m->r.w(), iy + m->r.h()}, m->a.data(), m->r.w()}, p);
}

void Canvas::backdropBlur(const RectF& r, const Radii& rad, float sigma) {
  if (clip_.b.empty()) return;
  Path p; p.addRRect(r, rad);
  Mask m = rasterize(flatten(p, ctm_), FillRule::NonZero, clip_.b);
  if (m.empty()) return;
  float ds = sigma * ctm_.meanScale();
  int pad = (int)std::ceil(ds * 3);
  IRect tb{target_.ox, target_.oy, target_.ox + target_.pm->w, target_.oy + target_.pm->h};
  IRect src = IRect{m.r.x0 - pad, m.r.y0 - pad, m.r.x1 + pad, m.r.y1 + pad}.intersect(tb);
  Pixmap tmp(src.w(), src.h());
  for (int y = src.y0; y < src.y1; y++) std::copy(rowPtr(y) + src.x0, rowPtr(y) + src.x1, tmp.row(y - src.y0));
  blurPremul(tmp.px.data(), tmp.w, tmp.h, ds);
  for (int y = m.r.y0; y < m.r.y1; y++) {
    if (y < clip_.b.y0 || y >= clip_.b.y1) continue;
    uint32_t* d = rowPtr(y);
    const uint8_t* mr = m.row(y);
    const uint8_t* cm = clip_.m && y >= clip_.m->r.y0 && y < clip_.m->r.y1 ? clip_.m->row(y) : nullptr;
    const uint32_t* s = tmp.row(y - src.y0) - src.x0;
    for (int x = std::max(m.r.x0, clip_.b.x0); x < std::min(m.r.x1, clip_.b.x1); x++) {
      uint32_t k = mr[x];
      if (clip_.m) { if (!cm || x < clip_.m->r.x0 || x >= clip_.m->r.x1) continue; k = (k * cm[x] + 127) / 255; }
      if (!k) continue;
      d[x] = scale32(d[x], 255 - k) + scale32(s[x], k);
    }
  }
}

}  // namespace gfx
