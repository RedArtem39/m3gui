#pragma once
#include <memory>
#include <vector>
#include "geom.hpp"
#include "pixmap.hpp"

namespace gfx {

enum class TileMode { Clamp, Repeat, Mirror };
struct GradStop { float t; Color4f c; };

class Shader {
 public:
  virtual ~Shader() = default;
  // Fill out[0..n) with premultiplied colours for device pixels (x..x+n-1, y). devToLocal maps device -> shader space.
  virtual void shade(const Matrix& devToLocal, int x, int y, int n, uint32_t* out) const = 0;
};

std::shared_ptr<Shader> makeLinearGradient(Pt a, Pt b, std::vector<GradStop> stops, TileMode tile = TileMode::Clamp);
std::shared_ptr<Shader> makeRadialGradient(Pt center, float radius, std::vector<GradStop> stops, TileMode tile = TileMode::Clamp);
std::shared_ptr<Shader> makeSweepGradient(Pt center, std::vector<GradStop> stops, float startAngle = 0);

// Samples `img` (premultiplied) bilinearly. localToImage maps shader-local coordinates to image pixel coordinates.
std::shared_ptr<Shader> makeImageShader(std::shared_ptr<const Pixmap> img, Matrix localToImage, TileMode tile = TileMode::Clamp, bool smooth = true);

}  // namespace gfx
