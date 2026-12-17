#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "types.hpp"

namespace gfx { struct Pixmap; }

namespace m3 {

enum class FontId { Text, Icons };

struct FontStyle {
  FontId font = FontId::Text;
  float size = 14;      // dp
  float weight = 400;   // wght axis
  float fill = 0;       // FILL axis (icons)
  float width = 100;    // wdth axis (text)
  float rond = 0;       // ROND axis (text)
  float tracking = 0;   // dp, added after every glyph
};

struct GlyphPlacement { uint32_t gid; float x, y; void* face; };  // px, relative to origin baseline; face = font that owns gid (fallback aware)

struct ShapedRun {
  std::vector<GlyphPlacement> glyphs;
  float width = 0;      // px
  float ascent = 0, descent = 0;  // px (positive)
  void* faceKey = nullptr;
};

struct GlyphBitmap {
  int w = 0, h = 0, bx = 0, by = 0;   // size & bearing (px), by is relative to the baseline (negative = above)
  std::vector<uint8_t> a;             // 8-bit coverage
  std::shared_ptr<const gfx::Pixmap> color;   // set instead of `a` for colour emoji
};

class FontSystem {
 public:
  FontSystem();
  ~FontSystem();
  // shape text at physical pixel scale `scale` (dp -> px)
  const ShapedRun& shape(const FontStyle& st, const std::string& text, float scale);
  // sub = horizontal sub-pixel position in quarters (0..3)
  const GlyphBitmap* glyph(void* faceKey, uint32_t gid, int sub);
  void setFontPaths(const std::string& text, const std::string& icons);

 private:
  struct Face;
  Face* face(const FontStyle& st, int sizePx, const std::string& path);
  std::vector<std::string> chain(const FontStyle& st) const;
  const std::string& blob(const std::string& path);
  struct Impl;
  Impl* d_;
};

FontSystem& fonts();

}  // namespace m3
