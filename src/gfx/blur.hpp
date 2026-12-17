#pragma once
#include <cstdint>

namespace gfx {
// Gaussian blur approximated by three successive box blurs (accurate to ~3%), O(1) per pixel in sigma.
// Pixels outside the buffer are treated as transparent.
void blurA8(uint8_t* data, int w, int h, float sigma);
void blurPremul(uint32_t* px, int w, int h, float sigma);   // packed 8-bit premultiplied ARGB
}  // namespace gfx
