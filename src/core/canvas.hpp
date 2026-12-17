#pragma once
#include <memory>
#include <string>
#include <vector>
#include "../gfx/canvas.hpp"
#include "../gfx/shader.hpp"
#include "font.hpp"
#include "types.hpp"

namespace m3 {

struct Ripple { Vec2 center; float radius = 0; Color color; };

struct ShapeStyle {
  Color fill = TRANSPARENT;
  Color border = TRANSPARENT;
  float borderWidth = 0;
  bool hasRipple = false;
  Ripple ripple;
};

struct TextSize { float w, ascent, descent; };

// Decoded raster image (premultiplied ARGB). Cheap to copy around via shared_ptr; `id` identifies the pixels for damage tracking.
struct Image {
  std::shared_ptr<gfx::Pixmap> pix;
  uint64_t id = 0;
  int width() const { return pix ? pix->w : 0; }
  int height() const { return pix ? pix->h : 0; }
  explicit operator bool() const { return pix && pix->w > 0; }
  static Image fromRGBA(int w, int h, const uint8_t* straightRgba);   // straight (non-premultiplied) RGBA8
  static Image decode(const uint8_t* data, size_t size);               // PNG (JPEG not yet)
  static Image load(const std::string& path);                          // cached by path
};
enum class Fit { Fill, Contain, Cover, None };

struct PathStyle {
  Color fill = TRANSPARENT;
  Color stroke = TRANSPARENT;
  float strokeWidth = 0;       // dp
  bool roundCap = true, roundJoin = true;
  bool evenOdd = false;
};

// dp-based drawing API on top of the software rasterizer (gfx::Canvas).
// Draw calls are recorded; end() re-rasterizes only the 64x64 tiles whose command list changed
// since the previous frame (automatic damage tracking, no cooperation from widgets needed).
class Canvas {
 public:
  Canvas() = default;
  void begin(gfx::Pixmap& target, float scale);
  // bg: window background; returns after rasterizing dirty tiles. dirtyRects() lists what changed (device px).
  void end(Color bg);
  const std::vector<gfx::IRect>& dirtyRects() const { return dirty_; }
  void invalidateAll() { prevHash_.clear(); }
  float scale() const { return scale_; }
  void setScale(float s) { scale_ = s; }
  void setOpacity(float o) { opacity_ = o; }
  float opacity() const { return opacity_; }

  void rrect(const Rect& r, const Corners& c, const ShapeStyle& s);
  void rrect(const Rect& r, const Corners& c, Color fill) { ShapeStyle s; s.fill = fill; rrect(r, c, s); }
  void elevation(const Rect& r, const Corners& c, float dp);
  void shadow(const Rect& r, const Corners& c, float blurDp, float offY, Color col);
  // frosted glass: blurs whatever is already drawn below the shape
  void backdropBlur(const Rect& r, const Corners& c, float sigmaDp);

  // Path in dp coordinates, translated by (ox, oy).
  void path(const gfx::Path& p, const PathStyle& st, float ox = 0, float oy = 0);
  // Draws `img` into r (dp) with the given fit; rounded by corners; opacity multiplies.
  void image(const Image& img, const Rect& r, const Corners& c = {}, Fit fit = Fit::Cover, float alpha = 1.f);
  void arc(float cx, float cy, float radius, float startRad, float sweepRad, const PathStyle& st);

  TextSize measure(const FontStyle& st, const std::string& s);
  void text(const FontStyle& st, const std::string& s, float x, float baseline, Color col);

  void pushClip(const Rect& r);
  void popClip();

 private:
  enum class Type : uint8_t { RRect, Shadow, Text, Backdrop, Path, Image };
  struct Geo {                      // hashed as raw bytes: keep it padding-free (all 4-byte fields)
    float x = 0, y = 0, w = 0, h = 0;
    float rtl = 0, rtr = 0, rbr = 0, rbl = 0;
    float fr = 0, fg = 0, fb = 0, fa = 0;
    float br = 0, bg = 0, bb = 0, ba = 0, bw = 0;
    float cx = 0, cy = 0, cr = 0, rr = 0, rg = 0, rb = 0, ra = 0;
    float sigma = 0, offY = 0;
    int32_t clip[4] = {0, 0, 0, 0};
    int32_t type = 0, ripple = 0;
  };
  struct Cmd {
    Geo g;
    FontStyle fs;
    std::string str;
    std::shared_ptr<gfx::Path> path;      // device space
    std::shared_ptr<gfx::Pixmap> img;
    gfx::IRect clip, bbox;
    uint64_t hash = 0;
  };
  void push(Cmd&& c);
  void replay(const Cmd& c, const gfx::IRect& tile);
  gfx::Color4f col(Color c) const { return {c.r, c.g, c.b, c.a * opacity_}; }

  std::unique_ptr<gfx::Canvas> gc_;
  gfx::Pixmap* target_ = nullptr;
  float scale_ = 1, opacity_ = 1;
  std::vector<gfx::IRect> clips_;
  std::vector<Cmd> cmds_;
  std::vector<uint64_t> prevHash_;
  int prevW_ = 0, prevH_ = 0;
  float prevScale_ = 0;
  std::vector<gfx::IRect> dirty_;
  static constexpr int kTile = 64;
};

}  // namespace m3
