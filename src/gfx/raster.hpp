#pragma once
#include <memory>
#include "geom.hpp"

namespace gfx {

enum class FillRule { NonZero, EvenOdd };

// 8-bit coverage over a device-space rectangle.
struct Mask {
  IRect r;
  std::vector<uint8_t> a;
  bool empty() const { return r.empty(); }
  const uint8_t* row(int y) const { return a.data() + (size_t)(y - r.y0) * r.w() - r.x0; }
  uint8_t* row(int y) { return a.data() + (size_t)(y - r.y0) * r.w() - r.x0; }
};

// Exact-area analytic coverage rasterizer (signed-area accumulation).
// NonZero is approximated by min(|winding area|,1), which is exact for non-self-overlapping
// shapes and for unions of equally oriented pieces (strokes); EvenOdd folds the accumulated value.
Mask rasterize(const std::vector<Polyline>& polys, FillRule rule, const IRect& clip);

// Intersect two masks (product), result bounds = overlap.
Mask intersectMasks(const Mask& a, const Mask& b);

struct StrokeStyle {
  float width = 1;
  enum Cap { Butt, Round, Square } cap = Butt;
  enum Join { Miter, RoundJoin, Bevel } join = Miter;
  float miterLimit = 4;
  std::vector<float> dash;   // on,off,on,off...
  float dashPhase = 0;
};

// Converts polylines (device space) into positively oriented polygons whose non-zero union is the stroke.
// `width` is in device pixels.
std::vector<Polyline> strokePolylines(const std::vector<Polyline>& in, const StrokeStyle& st);

}  // namespace gfx
