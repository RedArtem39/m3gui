#pragma once
#include <functional>
#include "../core/anim.hpp"
#include "components.hpp"

namespace m3 {

// The Material 3 Expressive shape library: all 35 androidx MaterialShapes, built with the same vertices,
// rounding and smoothing (graphics-shapes RoundedPolygon).
enum class MaterialShape {
  Circle, Square, Slanted, Arch, Fan, Arrow, SemiCircle, Oval, Pill, Triangle, Diamond, ClamShell, Pentagon, Gem,
  Sunny, VerySunny, Cookie4, Cookie6, Cookie7, Cookie9, Cookie12, Ghostish, Clover4, Clover8, Burst, SoftBurst,
  Boom, SoftBoom, Flower, Puffy, PuffyDiamond, PixelCircle, PixelTriangle, Bun, Heart,
  CircleTurned,   // Circle rotated 18 degrees, used by the determinate loading indicator; not one of the 35
};
constexpr int kMaterialShapeCount = 35;

// Outline of the shape, normalised to fill `r` (dp).
gfx::Path materialShapePath(MaterialShape s, const Rect& r);
// The androidx Morph between two shapes: corners are matched to corners. t = 0..1 (spring overshoot beyond it works).
// `rotation` is in radians about the centre of `r`; centerOnBounds centres the outline's bounding box instead of its
// unit square, as the loading indicator does.
gfx::Path materialMorphPath(MaterialShape from, MaterialShape to, float t, const Rect& r, float rotation = 0,
                            bool centerOnBounds = false);
// How much a set of morphing, spinning shapes must shrink to stay inside their box (LoadingIndicator).
float materialShapeScale(const MaterialShape* shapes, int count);

struct ShapeProps { MaterialShape shape = MaterialShape::Circle; Color color; float w = 48, h = 48; };
class ShapeW : public Widget {
 public:
  ShapeProps p;
  void setProps(const ShapeProps& v) { p = v; }
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return c.constrain({p.w, p.h}); }
  void onPlace(Rect r) override;
};
// A shape that morphs, on a spring, whenever `shape` changes; clickable when onClick is set.
struct MorphShapeProps { MaterialShape shape = MaterialShape::Circle; float size = 0; Color color; std::function<void()> onClick; };
class MorphShapeW : public Widget {
 public:
  MorphShapeProps p;
  void setProps(const MorphShapeProps& v);
  bool tick(float dt) override;
  void paint(Canvas& cv) override;
  bool interactive() const override { return (bool)p.onClick; }
  void onPointer(const PointerEvent& e) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return c.constrain({p.size, p.size}); }
 private:
  bool started_ = false, down_ = false;
  MaterialShape from_ = MaterialShape::Circle, to_ = MaterialShape::Circle;
  Spring morph_{1, SpringSpec{0.7f, 14.f}, 0.002f};      // deliberately slow (about 1 s): a click has to be seen
  Spring press_{0, motion::fastSpatial, 0.002f};
};
Element MorphShape(MaterialShape shape, float size, Color color, std::function<void()> onClick = nullptr);

// A filled shape of the given size with an optional child centred on it.
Element ShapeBox(MaterialShape shape, float size, Color color, Element child = {});

}  // namespace m3
