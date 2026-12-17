#pragma once
#include <map>
#include <memory>
#include "blur.hpp"
#include "geom.hpp"
#include "pixmap.hpp"
#include "raster.hpp"
#include "shader.hpp"

namespace gfx {

enum class BlendMode { SrcOver, Src, Plus, Multiply, Screen, DstOut, Clear };

struct Paint {
  Color4f color{0, 0, 0, 1};
  std::shared_ptr<const Shader> shader;
  bool stroke = false;
  StrokeStyle strokeStyle;
  FillRule rule = FillRule::NonZero;
  BlendMode blend = BlendMode::SrcOver;
  float alpha = 1.f;

  static Paint fill(Color4f c) { Paint p; p.color = c; return p; }
  static Paint fill(std::shared_ptr<const Shader> s) { Paint p; p.shader = std::move(s); return p; }
  static Paint outline(Color4f c, float width) { Paint p; p.color = c; p.stroke = true; p.strokeStyle.width = width; return p; }
};

class Canvas {
 public:
  explicit Canvas(Pixmap& target);
  ~Canvas();

  // --- state
  void reset();   // drop all state, identity matrix, clip = whole target
  void save();
  void restore();
  void translate(float x, float y) { ctm_ = ctm_ * Matrix::translate(x, y); }
  void scale(float sx, float sy) { ctm_ = ctm_ * Matrix::scale(sx, sy); }
  void rotate(float rad) { ctm_ = ctm_ * Matrix::rotate(rad); }
  void concat(const Matrix& m) { ctm_ = ctm_ * m; }
  void setMatrix(const Matrix& m) { ctm_ = m; }
  const Matrix& matrix() const { return ctm_; }

  // --- clip (intersects with the current clip)
  void clipRect(const RectF& r);
  void clipRRect(const RectF& r, const Radii& rad);
  void clipPath(const Path& p, FillRule rule = FillRule::NonZero);
  IRect clipBounds() const { return clip_.b; }

  // --- drawing
  void clear(Color4f c = {0, 0, 0, 0});
  void drawPath(const Path& p, const Paint& paint);
  void drawRect(const RectF& r, const Paint& paint);
  void drawRRect(const RectF& r, const Radii& rad, const Paint& paint);
  void drawCircle(float cx, float cy, float radius, const Paint& paint);
  void drawLine(Pt a, Pt b, const Paint& paint);
  // Coverage bitmap (e.g. a glyph) whose top-left is at local (x,y); ignores rotation, honours translate/scale-free pixel placement.
  void drawMask(const uint8_t* a8, int stride, int w, int h, float x, float y, const Paint& paint);
  // Gaussian-blurred rounded-rect shadow (cached).
  void drawShadow(const RectF& r, const Radii& rad, float sigma, Color4f color, Pt offset = {0, 0});
  // Blur what is already drawn beneath the shape (frosted glass).
  void backdropBlur(const RectF& r, const Radii& rad, float sigma);

  // --- layers: everything drawn until restore() is composited with opacity (and optional blur) on restore()
  void saveLayer(const RectF* bounds, float alpha = 1.f, float blurSigma = 0.f);

 private:
  struct Clip { IRect b; std::shared_ptr<const Mask> m; };
  struct Target { Pixmap* pm = nullptr; int ox = 0, oy = 0; };
  struct Layer { std::unique_ptr<Pixmap> pm; IRect rect; float alpha = 1, blur = 0; Target prev; Clip prevClip; };
  struct State { Matrix ctm; Clip clip; std::unique_ptr<Layer> layer; };

  struct CovSrc { IRect r; const uint8_t* base; int stride; };
  void blit(const CovSrc& cov, const Paint& paint);
  void setClipMask(Mask&& m);
  uint32_t* rowPtr(int y) const { return target_.pm->row(y - target_.oy) - target_.ox; }
  void popLayer(Layer& l);

  Pixmap* root_;
  Target target_;
  Matrix ctm_;
  Clip clip_;
  std::vector<State> stack_;
  struct ShadowKey { int w, h, r0, r1, r2, r3, s; bool operator<(const ShadowKey& o) const {
    return std::tie(w, h, r0, r1, r2, r3, s) < std::tie(o.w, o.h, o.r0, o.r1, o.r2, o.r3, o.s); } };
  std::map<ShadowKey, std::shared_ptr<Mask>> shadowCache_;
};

}  // namespace gfx
