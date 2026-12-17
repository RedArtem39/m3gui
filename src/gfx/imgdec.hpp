#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gfx {

// Decodes to straight (non-premultiplied) RGBA8. Returns false on unsupported/corrupt input.
bool decodePNG(const uint8_t* data, size_t size, int& w, int& h, std::vector<uint8_t>& rgba);
// zlib (RFC1950) stream -> raw bytes
bool zlibInflate(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t expectedHint = 0);

}  // namespace gfx
