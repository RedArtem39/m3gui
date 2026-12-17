#include "imgdec.hpp"
#include <algorithm>
#include <cstring>

namespace gfx {

namespace {

struct Bits {
  const uint8_t* p; size_t n, pos = 0; uint32_t buf = 0; int cnt = 0;
  Bits(const uint8_t* d, size_t s) : p(d), n(s) {}
  bool need(int k) { while (cnt < k) { if (pos >= n) return false; buf |= (uint32_t)p[pos++] << cnt; cnt += 8; } return true; }
  int get(int k) { if (k == 0) return 0; if (!need(k)) return -1; int v = buf & ((1u << k) - 1); buf >>= k; cnt -= k; return v; }
};

struct Huff {
  uint16_t count[16] = {0}, symbol[320] = {0};
  bool build(const uint8_t* len, int n) {
    std::memset(count, 0, sizeof count);
    for (int i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    uint16_t offs[16]; offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + count[i];
    for (int i = 0; i < n; i++) if (len[i]) symbol[offs[len[i]]++] = (uint16_t)i;
    return true;
  }
  int decode(Bits& b) const {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
      int bit = b.get(1);
      if (bit < 0) return -1;
      code |= bit;
      int c = count[len];
      if (code - c < first) return symbol[index + (code - first)];
      index += c; first += c; first <<= 1; code <<= 1;
    }
    return -1;
  }
};

const uint16_t kLenBase[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
const uint8_t kLenExtra[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
const uint16_t kDistBase[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
const uint8_t kDistExtra[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

bool inflateBlock(Bits& b, std::vector<uint8_t>& out, const Huff& lit, const Huff& dist) {
  for (;;) {
    int s = lit.decode(b);
    if (s < 0) return false;
    if (s < 256) out.push_back((uint8_t)s);
    else if (s == 256) return true;
    else {
      s -= 257;
      if (s >= 29) return false;
      int e = b.get(kLenExtra[s]); if (e < 0) return false;
      int len = kLenBase[s] + e;
      int ds = dist.decode(b);
      if (ds < 0 || ds >= 30) return false;
      int de = b.get(kDistExtra[ds]); if (de < 0) return false;
      size_t d = kDistBase[ds] + de;
      if (d > out.size()) return false;
      size_t from = out.size() - d;
      for (int i = 0; i < len; i++) out.push_back(out[from + i]);
    }
  }
}

}  // namespace

bool zlibInflate(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t hint) {
  if (size < 2) return false;
  Bits b(data + 2, size - 2);
  out.clear();
  out.reserve(hint);
  for (;;) {
    int final = b.get(1), type = b.get(2);
    if (final < 0 || type < 0) return false;
    if (type == 0) {
      b.buf = 0; b.cnt = 0;
      if (b.pos + 4 > b.n) return false;
      unsigned len = b.p[b.pos] | (b.p[b.pos + 1] << 8);
      b.pos += 4;
      if (b.pos + len > b.n) return false;
      out.insert(out.end(), b.p + b.pos, b.p + b.pos + len);
      b.pos += len;
    } else if (type == 1) {
      static Huff lit, dist; static bool init = false;
      if (!init) {
        uint8_t l[288];
        for (int i = 0; i < 144; i++) l[i] = 8;
        for (int i = 144; i < 256; i++) l[i] = 9;
        for (int i = 256; i < 280; i++) l[i] = 7;
        for (int i = 280; i < 288; i++) l[i] = 8;
        lit.build(l, 288);
        uint8_t d[30]; for (auto& x : d) x = 5;
        dist.build(d, 30);
        init = true;
      }
      if (!inflateBlock(b, out, lit, dist)) return false;
    } else if (type == 2) {
      int hlit = b.get(5) + 257, hdist = b.get(5) + 1, hclen = b.get(4) + 4;
      if (hlit < 257 || hdist < 1 || hclen < 4) return false;
      static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
      uint8_t cl[19] = {0};
      for (int i = 0; i < hclen; i++) { int v = b.get(3); if (v < 0) return false; cl[order[i]] = (uint8_t)v; }
      Huff ch; ch.build(cl, 19);
      uint8_t lens[320] = {0};
      int i = 0;
      while (i < hlit + hdist) {
        int sym = ch.decode(b);
        if (sym < 0) return false;
        if (sym < 16) lens[i++] = (uint8_t)sym;
        else {
          int rep, val = 0;
          if (sym == 16) { if (i == 0) return false; val = lens[i - 1]; rep = 3 + b.get(2); }
          else if (sym == 17) rep = 3 + b.get(3);
          else rep = 11 + b.get(7);
          if (i + rep > hlit + hdist) return false;
          while (rep--) lens[i++] = (uint8_t)val;
        }
      }
      Huff lit, dist;
      lit.build(lens, hlit); dist.build(lens + hlit, hdist);
      if (!inflateBlock(b, out, lit, dist)) return false;
    } else return false;
    if (final) break;
  }
  return true;
}

namespace {
inline uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
int paeth(int a, int b, int c) {
  int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
  return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}
}  // namespace

bool decodePNG(const uint8_t* d, size_t size, int& W, int& H, std::vector<uint8_t>& rgba) {
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (size < 33 || std::memcmp(d, sig, 8) != 0) return false;
  size_t pos = 8;
  int depth = 0, ctype = 0, interlace = 0;
  std::vector<uint8_t> idat, plte, trns;
  W = H = 0;
  while (pos + 12 <= size) {
    uint32_t len = be32(d + pos); const uint8_t* t = d + pos + 4; const uint8_t* body = d + pos + 8;
    if (pos + 12 + len > size) break;
    if (!std::memcmp(t, "IHDR", 4) && len >= 13) { W = (int)be32(body); H = (int)be32(body + 4); depth = body[8]; ctype = body[9]; interlace = body[12]; }
    else if (!std::memcmp(t, "PLTE", 4)) plte.assign(body, body + len);
    else if (!std::memcmp(t, "tRNS", 4)) trns.assign(body, body + len);
    else if (!std::memcmp(t, "IDAT", 4)) idat.insert(idat.end(), body, body + len);
    else if (!std::memcmp(t, "IEND", 4)) break;
    pos += 12 + len;
  }
  if (W <= 0 || H <= 0 || W > 32768 || H > 32768 || idat.empty()) return false;
  int chans = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
  if (!chans || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)) return false;
  int bpp = std::max(1, chans * depth / 8);   // bytes per pixel for filtering
  std::vector<uint8_t> raw;
  if (!zlibInflate(idat.data(), idat.size(), raw, (size_t)W * H * chans)) return false;
  rgba.assign((size_t)W * H * 4, 0);

  auto samplePx = [&](const uint8_t* row, int x, uint8_t* o) {
    auto get = [&](int idx) -> int {   // idx-th sample in the row
      if (depth == 8) return row[idx];
      if (depth == 16) return (row[idx * 2] << 8) | row[idx * 2 + 1];
      int bitpos = idx * depth;
      return (row[bitpos >> 3] >> (8 - depth - (bitpos & 7))) & ((1 << depth) - 1);
    };
    auto to8 = [&](int v) -> uint8_t { return depth == 16 ? (uint8_t)(v >> 8) : depth == 8 ? (uint8_t)v : (uint8_t)(v * 255 / ((1 << depth) - 1)); };
    switch (ctype) {
      case 0: { int v = get(x); uint8_t g = to8(v); o[0] = o[1] = o[2] = g; o[3] = 255;
        if (trns.size() >= 2 && v == ((trns[0] << 8) | trns[1])) o[3] = 0; break; }
      case 2: { o[0] = to8(get(x * 3)); o[1] = to8(get(x * 3 + 1)); o[2] = to8(get(x * 3 + 2)); o[3] = 255;
        if (trns.size() >= 6 && get(x * 3) == ((trns[0] << 8) | trns[1]) && get(x * 3 + 1) == ((trns[2] << 8) | trns[3]) && get(x * 3 + 2) == ((trns[4] << 8) | trns[5])) o[3] = 0; break; }
      case 3: { int i = get(x); if ((size_t)i * 3 + 2 < plte.size()) { o[0] = plte[i * 3]; o[1] = plte[i * 3 + 1]; o[2] = plte[i * 3 + 2]; } o[3] = (size_t)i < trns.size() ? trns[i] : 255; break; }
      case 4: { uint8_t g = to8(get(x * 2)); o[0] = o[1] = o[2] = g; o[3] = to8(get(x * 2 + 1)); break; }
      case 6: { o[0] = to8(get(x * 4)); o[1] = to8(get(x * 4 + 1)); o[2] = to8(get(x * 4 + 2)); o[3] = to8(get(x * 4 + 3)); break; }
    }
  };

  // unfilter one image (or Adam7 pass) of size w x h starting at raw offset `off`; returns bytes consumed or 0 on error
  auto pass = [&](size_t off, int w, int h, int x0, int dx, int y0, int dy) -> size_t {
    if (w <= 0 || h <= 0) return 0;
    size_t stride = ((size_t)w * chans * depth + 7) / 8;
    size_t need = (stride + 1) * h;
    if (off + need > raw.size()) return (size_t)-1;
    std::vector<uint8_t> prev(stride, 0), cur(stride);
    for (int y = 0; y < h; y++) {
      const uint8_t* src = raw.data() + off + (size_t)y * (stride + 1);
      int f = src[0];
      for (size_t i = 0; i < stride; i++) {
        int a = i >= (size_t)bpp ? cur[i - bpp] : 0, b = prev[i], c = i >= (size_t)bpp ? prev[i - bpp] : 0, x = src[1 + i], r;
        switch (f) { case 0: r = x; break; case 1: r = x + a; break; case 2: r = x + b; break; case 3: r = x + ((a + b) >> 1); break; case 4: r = x + paeth(a, b, c); break; default: return (size_t)-1; }
        cur[i] = (uint8_t)r;
      }
      for (int x = 0; x < w; x++) samplePx(cur.data(), x, &rgba[((size_t)(y0 + y * dy) * W + (x0 + x * dx)) * 4]);
      prev = cur;
    }
    return need;
  };
  if (!interlace) { if (pass(0, W, H, 0, 1, 0, 1) == (size_t)-1) return false; }
  else {
    static const int sx[7] = {0, 4, 0, 2, 0, 1, 0}, sy[7] = {0, 0, 4, 0, 2, 0, 1}, dxs[7] = {8, 8, 4, 4, 2, 2, 1}, dys[7] = {8, 8, 8, 4, 4, 2, 2};
    size_t off = 0;
    for (int i = 0; i < 7; i++) {
      int w = (W - sx[i] + dxs[i] - 1) / dxs[i], h = (H - sy[i] + dys[i] - 1) / dys[i];
      size_t n = pass(off, w, h, sx[i], dxs[i], sy[i], dys[i]);
      if (n == (size_t)-1) return false;
      off += n;
    }
  }
  return true;
}

}  // namespace gfx
