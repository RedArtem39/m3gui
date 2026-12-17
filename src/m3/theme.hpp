#pragma once
#include "../core/anim.hpp"
#include "../core/font.hpp"
#include "../core/types.hpp"
#include "scheme_data.hpp"

namespace m3 {

struct TextStyle {
  float size = 14, lineHeight = 20, weight = 400, tracking = 0;
  FontStyle font() const {
    FontStyle f; f.size = size; f.weight = weight; f.tracking = tracking; return f;
  }
};

// Material 3 type scale (baseline + emphasized variants of the Expressive spec)
struct Typography {
  TextStyle displayLarge{57, 64, 400, -0.25f}, displayMedium{45, 52, 400, 0}, displaySmall{36, 44, 400, 0};
  TextStyle headlineLarge{32, 40, 400, 0}, headlineMedium{28, 36, 400, 0}, headlineSmall{24, 32, 400, 0};
  TextStyle titleLarge{22, 28, 400, 0}, titleMedium{16, 24, 500, 0.15f}, titleSmall{14, 20, 500, 0.1f};
  TextStyle bodyLarge{16, 24, 400, 0.5f}, bodyMedium{14, 20, 400, 0.25f}, bodySmall{12, 16, 400, 0.4f};
  TextStyle labelLarge{14, 20, 500, 0.1f}, labelMedium{12, 16, 500, 0.5f}, labelSmall{11, 16, 500, 0.5f};
  static TextStyle emphasized(TextStyle s) { s.weight = std::min(700.f, s.weight + 200.f); return s; }
};

// Shape scale (dp) — ShapeTokens
namespace shape {
constexpr float none = 0, extraSmall = 4, small = 8, medium = 12, large = 16, largeIncreased = 20,
                extraLarge = 28, extraLargeIncreased = 32, extraExtraLarge = 48, full = 1e4f;
}

struct Theme {
  ColorScheme colors = lightColorScheme();
  Typography type;
  bool dark = false;
  void setDark(bool d) { dark = d; colors = d ? darkColorScheme() : lightColorScheme(); }
};

Theme& theme();

// Elevation levels (dp)
namespace elev { constexpr float l0 = 0, l1 = 1, l2 = 3, l3 = 6, l4 = 8, l5 = 12; }

}  // namespace m3
