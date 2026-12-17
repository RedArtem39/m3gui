#include <cmath>
#include "canvas.hpp"
#include <cstring>
#include <fstream>
#include <map>
#include "../gfx/imgdec.hpp"

namespace m3 {

namespace {
inline uint64_t fnv(const void* p, size_t n, uint64_t h = 1469598103934665603ull) {
  const uint8_t* b = (const uint8_t*)p;
  for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
  return h;
}
gfx::Radii radii(const Corners& c, float k) { return {c.tl * k, c.tr * k, c.br * k, c.bl * k}; }
gfx::IRect outer(float x0, float y0, float x1, float y1, int pad = 1) {
  return {(int)std::floor(x0) - pad, (int)std::floor(y0) - pad, (int)std::ceil(x1) + pad, (int)std::ceil(y1) + pad};
}
}  // namespace

void Canvas::begin(gfx::Pixmap& target, float scale) {
  if (!gc_ || target_ != &target) { gc_ = std::make_unique<gfx::Canvas>(target); target_ = &target; }
  scale_ = scale;
  opacity_ = 1;
  cmds_.clear();
  clips_.clear();
  clips_.push_back({0, 0, target.w, target.h});
}

// Drawing input comes from applications: reject NaN/inf and coordinates far outside any real screen.
static bool sane(float v) { return std::isfinite(v) && std::fabs(v) < 1e7f; }
static bool sane(const Rect& r) { return sane(r.x) && sane(r.y) && sane(r.w) && sane(r.h); }
static FontStyle saneFont(FontStyle f) {
  f.size = std::isfinite(f.size) ? clampf(f.size, 0, 1000) : 0;
  f.weight = std::isfinite(f.weight) ? clampf(f.weight, 1, 1000) : 400;
  return f;
}

// a single line of text: tabs and line breaks become spaces instead of "missing glyph" boxes
static std::string oneLine(const std::string& s) {
  std::string r = s;
  for (char& ch : r)
    if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
  return r;
}

void Canvas::push(Cmd&& c) {
  const gfx::IRect& cl = clips_.back();
  c.clip = cl;
  c.g.clip[0] = cl.x0; c.g.clip[1] = cl.y0; c.g.clip[2] = cl.x1; c.g.clip[3] = cl.y1;
  c.bbox = c.bbox.intersect(cl);
  if (c.bbox.empty()) return;
  c.hash = fnv(&c.g, sizeof(Geo));
  if (!c.str.empty()) {
    c.hash = fnv(c.str.data(), c.str.size(), c.hash);
    c.hash = fnv(&c.fs, offsetof(FontStyle, tracking) + sizeof(float), c.hash);
  }
  if (c.path) {
    c.hash = fnv(c.path->verbs.data(), c.path->verbs.size() * sizeof(c.path->verbs[0]), c.hash);
    c.hash = fnv(c.path->pts.data(), c.path->pts.size() * sizeof(gfx::Pt), c.hash);
  }
  cmds_.push_back(std::move(c));
}

void Canvas::rrect(const Rect& r, const Corners& cin, const ShapeStyle& s) {
  if (!sane(r) || r.w <= 0 || r.h <= 0) return;
  bool hasBorder = s.borderWidth > 0 && s.border.a > 0;
  bool hasRipple = s.hasRipple && s.ripple.color.a > 0 && s.ripple.radius > 0;
  if (s.fill.a * opacity_ <= 0 && !hasBorder && !hasRipple) return;
  Corners c = cin.clamped(r.w, r.h);
  float k = scale_;
  Cmd cmd;
  Geo& g = cmd.g;
  g.type = (int)Type::RRect;
  g.x = r.x * k; g.y = r.y * k; g.w = r.w * k; g.h = r.h * k;
  g.rtl = c.tl * k; g.rtr = c.tr * k; g.rbr = c.br * k; g.rbl = c.bl * k;
  g.fr = s.fill.r; g.fg = s.fill.g; g.fb = s.fill.b; g.fa = s.fill.a * opacity_;
  if (hasBorder) { g.br = s.border.r; g.bg = s.border.g; g.bb = s.border.b; g.ba = s.border.a * opacity_; g.bw = s.borderWidth * k; }
  if (hasRipple) {
    g.ripple = 1; g.cx = s.ripple.center.x * k; g.cy = s.ripple.center.y * k; g.cr = s.ripple.radius * k;
    g.rr = s.ripple.color.r; g.rg = s.ripple.color.g; g.rb = s.ripple.color.b; g.ra = s.ripple.color.a * opacity_;
  }
  cmd.bbox = outer(g.x, g.y, g.x + g.w, g.y + g.h);
  push(std::move(cmd));
}

void Canvas::shadow(const Rect& r, const Corners& cin, float blurDp, float offY, Color c) {
  if (r.w <= 0 || r.h <= 0 || c.a <= 0 || blurDp <= 0) return;
  Corners cc = cin.clamped(r.w, r.h);
  float k = scale_;
  Cmd cmd;
  Geo& g = cmd.g;
  g.type = (int)Type::Shadow;
  g.x = r.x * k; g.y = r.y * k; g.w = r.w * k; g.h = r.h * k;
  g.rtl = cc.tl * k; g.rtr = cc.tr * k; g.rbr = cc.br * k; g.rbl = cc.bl * k;
  g.fr = c.r; g.fg = c.g; g.fb = c.b; g.fa = c.a * opacity_;
  g.sigma = blurDp * 0.5f * k; g.offY = offY * k;
  int pad = (int)std::ceil(g.sigma * 3) + 2;
  cmd.bbox = outer(g.x, g.y + g.offY, g.x + g.w, g.y + g.offY + g.h, pad);
  push(std::move(cmd));
}

void Canvas::elevation(const Rect& r, const Corners& c, float dp) {
  if (dp <= 0.01f) return;
  float f = std::min(1.f, dp);
  shadow(r, c, dp * 1.1f + 1.f, dp * 0.55f, Color{0, 0, 0, 0.20f * f});
  shadow(r, c, dp * 0.45f + 0.5f, 0.f, Color{0, 0, 0, 0.12f * f});
}

void Canvas::backdropBlur(const Rect& r, const Corners& cin, float sigmaDp) {
  Corners c = cin.clamped(r.w, r.h);
  float k = scale_;
  Cmd cmd;
  Geo& g = cmd.g;
  g.type = (int)Type::Backdrop;
  g.x = r.x * k; g.y = r.y * k; g.w = r.w * k; g.h = r.h * k;
  g.rtl = c.tl * k; g.rtr = c.tr * k; g.rbr = c.br * k; g.rbl = c.bl * k;
  g.sigma = sigmaDp * k;
  int pad = (int)std::ceil(g.sigma * 3) + 2;
  cmd.bbox = outer(g.x, g.y, g.x + g.w, g.y + g.h, pad);
  push(std::move(cmd));
}

TextSize Canvas::measure(const FontStyle& in, const std::string& s) {
  const ShapedRun& run = fonts().shape(saneFont(in), oneLine(s), scale_);
  return {run.width / scale_, run.ascent / scale_, run.descent / scale_};
}

void Canvas::text(const FontStyle& in, const std::string& raw, float x, float baseline, Color c) {
  const std::string s = oneLine(raw);
  if (s.empty() || c.a * opacity_ <= 0 || !sane(x) || !sane(baseline)) return;
  const FontStyle st = saneFont(in);
  if (st.size <= 0) return;
  const ShapedRun& run = fonts().shape(st, s, scale_);
  Cmd cmd;
  Geo& g = cmd.g;
  g.type = (int)Type::Text;
  g.x = x * scale_; g.y = std::round(baseline * scale_);
  g.fr = c.r; g.fg = c.g; g.fb = c.b; g.fa = c.a * opacity_;
  cmd.fs = st; cmd.str = s;
  cmd.bbox = outer(g.x, g.y - run.ascent, g.x + run.width, g.y + run.descent, 3);
  push(std::move(cmd));
}

Image Image::fromRGBA(int w, int h, const uint8_t* d) {
  static uint64_t next = 1;
  Image im;
  im.pix = std::make_shared<gfx::Pixmap>(w, h);
  im.id = next++;
  for (int i = 0; i < w * h; i++) {
    uint32_t a = d[i * 4 + 3];
    uint32_t r = (d[i * 4] * a + 127) / 255, g = (d[i * 4 + 1] * a + 127) / 255, b = (d[i * 4 + 2] * a + 127) / 255;
    im.pix->px[i] = (a << 24) | (r << 16) | (g << 8) | b;
  }
  return im;
}

Image Image::decode(const uint8_t* data, size_t size) {
  int w, h; std::vector<uint8_t> px;
  if (!gfx::decodePNG(data, size, w, h, px)) return {};
  return fromRGBA(w, h, px.data());
}
Image Image::load(const std::string& path) {
  static std::map<std::string, Image> cache;
  auto it = cache.find(path);
  if (it != cache.end()) return it->second;
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  Image im = decode(b.data(), b.size());
  cache[path] = im;
  return im;
}

void Canvas::path(const gfx::Path& p, const PathStyle& st, float ox, float oy) {
  bool hasFill = st.fill.a * opacity_ > 0, hasStroke = st.strokeWidth > 0 && st.stroke.a * opacity_ > 0;
  if (p.empty() || (!hasFill && !hasStroke) || !sane(ox) || !sane(oy)) return;
  for (const gfx::Pt& pt : p.pts)
    if (!sane(pt.x) || !sane(pt.y)) return;
  float k = scale_;
  Cmd cmd;
  Geo& g = cmd.g;
  g.type = (int)Type::Path;
  g.fr = st.fill.r; g.fg = st.fill.g; g.fb = st.fill.b; g.fa = hasFill ? st.fill.a * opacity_ : 0;
  g.br = st.stroke.r; g.bg = st.stroke.g; g.bb = st.stroke.b; g.ba = hasStroke ? st.stroke.a * opacity_ : 0; g.bw = hasStroke ? clampf(st.strokeWidth, 0, 2000) * k : 0;
  g.cx = st.roundCap ? 1.f : 0.f; g.cy = st.roundJoin ? 1.f : 0.f; g.cr = st.evenOdd ? 1.f : 0.f;
  cmd.path = std::make_shared<gfx::Path>(p.transformed(gfx::Matrix::translate(ox * k, oy * k) * gfx::Matrix::scale(k, k)));
  gfx::RectF b;
  if (!cmd.path->bounds(b)) return;
  float pad = g.bw * 0.5f * 1.5f + 2;
  cmd.bbox = outer(b.x - pad, b.y - pad, b.x + b.w + pad, b.y + b.h + pad, 1);
  push(std::move(cmd));
}

void Canvas::arc(float cx, float cy, float r, float a0, float sweep, const PathStyle& st) {
  gfx::Path p;
  p.arc(cx, cy, r, a0, sweep, false);
  path(p, st);
}

void Canvas::image(const Image& img, const Rect& r, const Corners& cin, Fit fit, float alpha) {
  if (!img || r.w <= 0 || r.h <= 0 || alpha * opacity_ <= 0) return;
  float k = scale_;
  // destination rect of the image itself inside r
  float iw = (float)img.width(), ih = (float)img.height();
  Rect d = r;
  if (fit == Fit::Contain || fit == Fit::Cover || fit == Fit::None) {
    float s = fit == Fit::Contain ? std::min(r.w / iw, r.h / ih) : fit == Fit::Cover ? std::max(r.w / iw, r.h / ih) : 1.f / k;
    d.w = iw * s; d.h = ih * s; d.x = r.x + (r.w - d.w) / 2; d.y = r.y + (r.h - d.h) / 2;
  }
  Rect vis = r;
  if (fit == Fit::Contain) vis = d;
  Corners c = cin.clamped(vis.w, vis.h);
  Cmd cmd;
  Geo& g = cmd.g;
  g.type = (int)Type::Image;
  g.x = vis.x * k; g.y = vis.y * k; g.w = vis.w * k; g.h = vis.h * k;
  g.rtl = c.tl * k; g.rtr = c.tr * k; g.rbr = c.br * k; g.rbl = c.bl * k;
  g.cx = d.x * k; g.cy = d.y * k; g.cr = d.w * k; g.rr = d.h * k;
  g.fa = alpha * opacity_;
  g.sigma = (float)(img.id & 0xFFFFFF); g.offY = (float)(img.id >> 24);
  cmd.img = img.pix;
  cmd.bbox = outer(g.x, g.y, g.x + g.w, g.y + g.h);
  push(std::move(cmd));
}

void Canvas::pushClip(const Rect& r) {
  float k = scale_;
  gfx::IRect n{(int)std::lround(r.x * k), (int)std::lround(r.y * k), (int)std::lround(r.right() * k), (int)std::lround(r.bottom() * k)};
  n = n.intersect(clips_.back());
  if (n.empty()) n = {0, 0, 0, 0};
  clips_.push_back(n);
}

void Canvas::popClip() {
  if (clips_.size() > 1) clips_.pop_back();
}

void Canvas::replay(const Cmd& c, const gfx::IRect& tile) {
  gfx::IRect clip = c.clip.intersect(tile);
  if (clip.empty()) return;
  gc_->reset();
  gc_->clipRect({(float)clip.x0, (float)clip.y0, (float)clip.w(), (float)clip.h()});
  const Geo& g = c.g;
  gfx::RectF dr{g.x, g.y, g.w, g.h};
  gfx::Radii rad{g.rtl, g.rtr, g.rbr, g.rbl};
  switch ((Type)g.type) {
    case Type::RRect: {
      if (g.fa > 0) gc_->drawRRect(dr, rad, gfx::Paint::fill({g.fr, g.fg, g.fb, g.fa}));
      if (g.ripple) {
        gc_->save();
        gc_->clipRRect(dr, rad);
        gc_->drawCircle(g.cx, g.cy, g.cr, gfx::Paint::fill({g.rr, g.rg, g.rb, g.ra}));
        gc_->restore();
      }
      if (g.bw > 0 && g.ba > 0) {
        float h = g.bw / 2;
        gfx::RectF br{dr.x + h, dr.y + h, dr.w - g.bw, dr.h - g.bw};
        gfx::Radii brad{std::max(0.f, rad.tl - h), std::max(0.f, rad.tr - h), std::max(0.f, rad.br - h), std::max(0.f, rad.bl - h)};
        gc_->drawRRect(br, brad, gfx::Paint::outline({g.br, g.bg, g.bb, g.ba}, g.bw));
      }
      break;
    }
    case Type::Shadow:
      gc_->drawShadow(dr, rad, g.sigma, {g.fr, g.fg, g.fb, g.fa}, {0, g.offY});
      break;
    case Type::Backdrop:
      gc_->backdropBlur(dr, rad, g.sigma);
      break;
    case Type::Path: {
      gfx::Paint p;
      if (g.fa > 0) {
        p = gfx::Paint::fill({g.fr, g.fg, g.fb, g.fa});
        p.rule = g.cr > 0 ? gfx::FillRule::EvenOdd : gfx::FillRule::NonZero;
        gc_->drawPath(*c.path, p);
      }
      if (g.bw > 0 && g.ba > 0) {
        p = gfx::Paint::outline({g.br, g.bg, g.bb, g.ba}, g.bw);
        p.strokeStyle.cap = g.cx > 0 ? gfx::StrokeStyle::Round : gfx::StrokeStyle::Butt;
        p.strokeStyle.join = g.cy > 0 ? gfx::StrokeStyle::RoundJoin : gfx::StrokeStyle::Miter;
        gc_->drawPath(*c.path, p);
      }
      break;
    }
    case Type::Image: {
      float sx = g.cr > 0 ? c.img->w / g.cr : 1.f, sy = g.rr > 0 ? c.img->h / g.rr : 1.f;
      gfx::Matrix m = gfx::Matrix::scale(sx, sy) * gfx::Matrix::translate(-g.cx, -g.cy);
      gfx::Paint p = gfx::Paint::fill(gfx::makeImageShader(c.img, m, gfx::TileMode::Clamp, true));
      p.alpha = g.fa;
      gc_->drawRRect(dr, rad, p);
      break;
    }
    case Type::Text: {
      const ShapedRun& run = fonts().shape(c.fs, c.str, scale_);
      gfx::Paint p = gfx::Paint::fill({g.fr, g.fg, g.fb, g.fa});
      for (const auto& gl : run.glyphs) {
        float fx = g.x + gl.x;
        int ix = (int)std::floor(fx);
        int sub = std::min(3, (int)((fx - ix) * 4.f));
        const GlyphBitmap* gb = fonts().glyph(gl.face, gl.gid, sub);
        if (!gb) continue;
        if (gb->color) {
          float x = (float)(ix + gb->bx), y = g.y + std::round(gl.y) + gb->by;
          gfx::Paint cp = gfx::Paint::fill(gfx::makeImageShader(gb->color, gfx::Matrix::translate(-x, -y), gfx::TileMode::Clamp, false));
          cp.alpha = g.fa;
          gc_->drawRRect({x, y, (float)gb->w, (float)gb->h}, {}, cp);
          continue;
        }
        gc_->drawMask(gb->a.data(), gb->w, gb->w, gb->h, (float)(ix + gb->bx), g.y + std::round(gl.y) + gb->by, p);
      }
      break;
    }
  }
}

void Canvas::end(Color bg) {
  dirty_.clear();
  if (!gc_) return;
  const int W = target_->w, H = target_->h;
  const int tx = (W + kTile - 1) / kTile, ty = (H + kTile - 1) / kTile;
  if (W != prevW_ || H != prevH_ || scale_ != prevScale_ || (int)prevHash_.size() != tx * ty) {
    prevHash_.assign((size_t)tx * ty, 0);   // 0 never equals a real hash (see below): everything dirty
    prevW_ = W; prevH_ = H; prevScale_ = scale_;
  }
  // per-tile command lists + order-dependent hashes
  std::vector<uint64_t> hash((size_t)tx * ty, 1469598103934665603ull);
  std::vector<std::vector<int>> lists((size_t)tx * ty);
  for (int i = 0; i < (int)cmds_.size(); i++) {
    const Cmd& c = cmds_[i];
    int x0 = std::max(0, c.bbox.x0 / kTile), x1 = std::min(tx - 1, (c.bbox.x1 - 1) / kTile);
    int y0 = std::max(0, c.bbox.y0 / kTile), y1 = std::min(ty - 1, (c.bbox.y1 - 1) / kTile);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
      size_t t = (size_t)y * tx + x;
      hash[t] = fnv(&c.hash, sizeof c.hash, hash[t]);
      lists[t].push_back(i);
    }
  }
  uint32_t bgp = gfx::packPremul({bg.r, bg.g, bg.b, 1.f});
  hash.size();
  for (auto& h : hash) { h = fnv(&bgp, sizeof bgp, h); if (h == 0) h = 1; }
  for (int y = 0; y < ty; y++) {
    int runStart = -1;
    for (int x = 0; x <= tx; x++) {
      bool dirty = x < tx && hash[(size_t)y * tx + x] != prevHash_[(size_t)y * tx + x];
      if (dirty) {
        size_t t = (size_t)y * tx + x;
        gfx::IRect tile{x * kTile, y * kTile, std::min(W, (x + 1) * kTile), std::min(H, (y + 1) * kTile)};
        for (int yy = tile.y0; yy < tile.y1; yy++) std::fill(target_->row(yy) + tile.x0, target_->row(yy) + tile.x1, bgp);
        for (int i : lists[t]) replay(cmds_[i], tile);
        if (runStart < 0) runStart = x;
      } else if (runStart >= 0) {
        dirty_.push_back({runStart * kTile, y * kTile, std::min(W, x * kTile), std::min(H, (y + 1) * kTile)});
        runStart = -1;
      }
    }
  }
  prevHash_ = std::move(hash);
}

}  // namespace m3
