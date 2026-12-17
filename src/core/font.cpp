#include "font.hpp"
#include "canvas.hpp"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include <hb.h>
#include <hb-ft.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace m3 {

struct FontSystem::Face {
  FT_Face ft = nullptr;
  hb_font_t* hb = nullptr;
  float bitmapScale = 1;
  std::unordered_map<uint32_t, GlyphBitmap> glyphs;
  int size = 0;
};

struct FontSystem::Impl {
  FT_Library lib = nullptr;
  std::string path[2];
  std::unordered_map<std::string, std::string> blobs;   // path -> file bytes (stable addresses, FreeType keeps pointers)
  std::unordered_map<std::string, Face*> faces;
  std::unordered_map<std::string, ShapedRun> runs;
};

static bool readFile(const std::string& p, std::string& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  std::stringstream ss; ss << f.rdbuf(); out = ss.str();
  return !out.empty();
}

FontSystem& fonts() { static FontSystem f; return f; }

FontSystem::FontSystem() : d_(new Impl) {
  FT_Init_FreeType(&d_->lib);
  setFontPaths("", "");
}
FontSystem::~FontSystem() {}

const std::string& FontSystem::blob(const std::string& path) {
  auto it = d_->blobs.find(path);
  if (it != d_->blobs.end()) return it->second;
  std::string data;
  readFile(path, data);
  return d_->blobs.emplace(path, std::move(data)).first->second;
}

static bool exists(const std::string& p) { std::ifstream f(p, std::ios::binary); return (bool)f; }

// directory of the running executable (for bundled fonts), empty if unknown
static std::string exeDir() {
#if defined(_WIN32)
  wchar_t buf[1024]; DWORD n = GetModuleFileNameW(nullptr, buf, 1024);
  std::string s;
  for (DWORD i = 0; i < n; i++) s += buf[i] < 128 ? (char)buf[i] : '?';
  auto k = s.find_last_of("\\/");
  return k == std::string::npos ? "" : s.substr(0, k);
#else
  char buf[1024]; ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) return "";
  std::string s(buf, (size_t)n);
  auto k = s.find_last_of('/');
  return k == std::string::npos ? "" : s.substr(0, k);
#endif
}

void FontSystem::setFontPaths(const std::string& text, const std::string& icons) {
  // order: explicit path, fonts/ next to the executable, the source tree's assets (dev builds), then system fonts
  std::string ed = exeDir();
  std::vector<std::string> textCands, iconCands;
  if (!ed.empty()) { textCands.push_back(ed + "/fonts/GoogleSansFlex.ttf"); iconCands.push_back(ed + "/fonts/MaterialSymbolsRounded.ttf"); }
#ifdef M3_ASSET_DIR
  textCands.push_back(std::string(M3_ASSET_DIR) + "/fonts/GoogleSansFlex.ttf");
  iconCands.push_back(std::string(M3_ASSET_DIR) + "/fonts/MaterialSymbolsRounded.ttf");
#endif
  for (const char* c : {"/usr/share/fonts/TTF/GoogleSansFlex.ttf", "C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf"}) textCands.push_back(c);
  for (const char* c : {"/usr/share/fonts/ttf-material-symbols-variable/MaterialSymbolsRounded[FILL,GRAD,opsz,wght].ttf", "/usr/share/fonts/TTF/MaterialSymbolsRounded.ttf"}) iconCands.push_back(c);
  auto pick = [&](int slot, const std::string& user, const std::vector<std::string>& c) {
    d_->path[slot].clear();
    if (!user.empty() && exists(user)) { d_->path[slot] = user; return; }
    for (auto& f : c) if (exists(f)) { d_->path[slot] = f; return; }
    std::fprintf(stderr, "m3gui: font %d not found\n", slot);
  };
  pick(0, text, textCands);
  pick(1, icons, iconCands);
  for (auto& kv : d_->faces) if (kv.second) { FT_Done_Face(kv.second->ft); hb_font_destroy(kv.second->hb); delete kv.second; }
  d_->faces.clear();
  d_->runs.clear();
}

// Fonts tried in order for each character: primary, then per-weight system fallbacks (Cyrillic, Greek, ...).
std::vector<std::string> FontSystem::chain(const FontStyle& st) const {
  std::vector<std::string> out;
  out.push_back(d_->path[0]);
  int w = st.weight;
  const char* noto = w < 350 ? "Light" : (w < 450 ? "Regular" : (w < 550 ? "Medium" : (w < 650 ? "SemiBold" : "Bold")));
  std::vector<std::string> cands = {
    // colour emoji
    "/usr/share/fonts/noto/NotoColorEmoji.ttf", "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf",
    "/usr/share/fonts/twemoji/twemoji.ttf", "C:/Windows/Fonts/seguiemj.ttf",
    std::string("/usr/share/fonts/noto/NotoSans-") + noto + ".ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    w >= 600 ? "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf" : "/usr/share/fonts/TTF/DejaVuSans.ttf",
    // Windows 11
    w >= 600 ? "C:/Windows/Fonts/segoeuib.ttf" : "C:/Windows/Fonts/segoeui.ttf",
    "C:/Windows/Fonts/arial.ttf",
    "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/malgun.ttf",
    // Linux CJK
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/OTF/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/noto/NotoSansCJK-Regular.ttc",
    "/usr/local/share/fonts/NotoSansCJK/NotoSansCJK-Regular.ttc", "/usr/share/fonts/droid/DroidSansFallbackFull.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
  };
  for (auto& c : cands) {
    if (c == d_->path[0]) continue;
    bool dup = false;
    for (auto& o : out) if (o == c) dup = true;
    if (!dup && exists(c)) out.push_back(c);
  }
  return out;
}

static uint32_t tag(const char* s) { return (uint32_t(s[0]) << 24) | (uint32_t(s[1]) << 16) | (uint32_t(s[2]) << 8) | uint32_t(s[3]); }

FontSystem::Face* FontSystem::face(const FontStyle& st, int sizePx, const std::string& path) {
  char key[600];
  std::snprintf(key, sizeof key, "%s|%d/%.0f/%.0f/%.0f/%.0f", path.c_str(), sizePx, st.weight, st.fill, st.width, st.rond);
  auto it = d_->faces.find(key);
  if (it != d_->faces.end()) return it->second;
  auto* f = new Face;
  f->size = sizePx;
  const std::string& bytes = blob(path);
  if (bytes.empty() ||
      FT_New_Memory_Face(d_->lib, (const FT_Byte*)bytes.data(), (FT_Long)bytes.size(), 0, &f->ft)) {
    delete f;
    d_->faces[key] = nullptr;
    return nullptr;
  }
  FT_MM_Var* mm = nullptr;
  if (!FT_Get_MM_Var(f->ft, &mm) && mm) {
    std::vector<FT_Fixed> coords(mm->num_axis);
    for (FT_UInt i = 0; i < mm->num_axis; i++) {
      FT_Var_Axis& a = mm->axis[i];
      float v = a.def / 65536.f;
      if (a.tag == tag("wght")) v = st.weight;
      else if (a.tag == tag("wdth")) v = st.width;
      else if (a.tag == tag("FILL")) v = st.fill;
      else if (a.tag == tag("ROND")) v = st.rond;
      else if (a.tag == tag("opsz")) v = clampf(sizePx, a.minimum / 65536.f, a.maximum / 65536.f);
      v = clampf(v, a.minimum / 65536.f, a.maximum / 65536.f);
      coords[i] = (FT_Fixed)(v * 65536.f);
    }
    FT_Set_Var_Design_Coordinates(f->ft, mm->num_axis, coords.data());
    FT_Done_MM_Var(d_->lib, mm);
  }
  if (FT_Set_Pixel_Sizes(f->ft, 0, sizePx) && f->ft->num_fixed_sizes > 0) {
    // bitmap-only font (Noto Color Emoji): take its strike and scale it down to the text size
    FT_Select_Size(f->ft, 0);
    f->bitmapScale = sizePx / (f->ft->size->metrics.y_ppem > 0 ? (float)f->ft->size->metrics.y_ppem : (float)sizePx);
  }
  f->hb = hb_ft_font_create_referenced(f->ft);
  hb_ft_font_set_load_flags(f->hb, FT_HAS_COLOR(f->ft) ? FT_LOAD_COLOR : FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
  hb_ft_font_changed(f->hb);
  d_->faces[key] = f;
  return f;
}

const ShapedRun& FontSystem::shape(const FontStyle& st, const std::string& text, float scale) {
  int sizePx = std::max(1, (int)std::lround(st.size * scale));
  char key[200];
  std::snprintf(key, sizeof key, "%d/%d/%.0f/%.0f/%.0f/%.0f/%.2f|", int(st.font), sizePx, st.weight, st.fill, st.width, st.rond, st.tracking);
  std::string k = std::string(key) + text;
  auto it = d_->runs.find(k);
  if (it != d_->runs.end()) return it->second;
  if (d_->runs.size() > 4000) d_->runs.clear();
  ShapedRun run;
  std::vector<std::string> paths;
  if (st.font == FontId::Icons) paths.push_back(d_->path[1]); else paths = chain(st);
  Face* primary = face(st, sizePx, paths[0]);
  if (!primary) return d_->runs[k] = run;
  run.faceKey = primary;
  run.ascent = primary->ft->size->metrics.ascender / 64.f;
  run.descent = -primary->ft->size->metrics.descender / 64.f;

  // split into segments by the first font in the chain that has a glyph for each code point
  struct Seg { size_t b, e; int font; };
  std::vector<Seg> segs;
  size_t i = 0, n = text.size();
  int prev = 0;
  bool joined = false;
  while (i < n) {
    unsigned char c = (unsigned char)text[i];
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (i + len > n) len = n - i;
    uint32_t cp = c;
    if (len == 2) cp = ((c & 0x1F) << 6) | (text[i + 1] & 0x3F);
    else if (len == 3) cp = ((c & 0x0F) << 12) | ((text[i + 1] & 0x3F) << 6) | (text[i + 2] & 0x3F);
    else if (len == 4) cp = ((c & 0x07) << 18) | ((text[i + 1] & 0x3F) << 12) | ((text[i + 2] & 0x3F) << 6) | (text[i + 3] & 0x3F);
    int fi = -1;
    bool neutral = cp < 0x80 && !std::isalnum((int)cp);   // spaces/punctuation stick to the neighbour's font
    // parts of one emoji (joiners, variation selector, skin tones, tags, flag pairs) must stay in one run
    bool glue = cp == 0x200D || cp == 0xFE0F || cp == 0x20E3 || (cp >= 0x1F3FB && cp <= 0x1F3FF) || (cp >= 0xE0020 && cp <= 0xE007F) || joined;
    joined = cp == 0x200D;
    bool emoji = cp >= 0x1F000 || (i + len + 2 < n && text.compare(i + len, 3, "\xEF\xB8\x8F") == 0);
    if (st.font != FontId::Icons && emoji && !glue) {
      for (size_t f = 0; f < paths.size() && fi < 0; f++) {
        Face* fc = face(st, sizePx, paths[f]);
        if (fc && FT_HAS_COLOR(fc->ft) && FT_Get_Char_Index(fc->ft, cp)) fi = (int)f;
      }
    }
    if (fi >= 0) {}
    else if (glue && !segs.empty()) fi = prev;
    else if (st.font == FontId::Icons) fi = 0;
    else if (neutral && !segs.empty() && !(face(st, sizePx, paths[prev]) && FT_HAS_COLOR(face(st, sizePx, paths[prev])->ft))) fi = prev;
    else {
      for (size_t f = 0; f < paths.size() && fi < 0; f++) {
        Face* fc = face(st, sizePx, paths[f]);
        if (fc && FT_Get_Char_Index(fc->ft, cp)) fi = (int)f;
      }
      if (fi < 0) fi = 0;
    }
    if (!segs.empty() && segs.back().font == fi) segs.back().e = i + len;
    else segs.push_back({i, i + len, fi});
    prev = fi;
    i += len;
  }
  float x = 0, trackPx = st.tracking * scale;
  for (const Seg& sg : segs) {
    Face* f = face(st, sizePx, paths[sg.font]);
    if (!f) continue;
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_utf8(buf, text.c_str() + sg.b, (int)(sg.e - sg.b), 0, (int)(sg.e - sg.b));
    hb_buffer_guess_segment_properties(buf);
    hb_shape(f->hb, buf, nullptr, 0);
    unsigned cnt;
    hb_glyph_info_t* gi = hb_buffer_get_glyph_infos(buf, &cnt);
    hb_glyph_position_t* gp = hb_buffer_get_glyph_positions(buf, &cnt);
    for (unsigned g = 0; g < cnt; g++) {
      float k = f->bitmapScale;
      run.glyphs.push_back({gi[g].codepoint, x + gp[g].x_offset / 64.f * k, -gp[g].y_offset / 64.f * k, f});
      x += gp[g].x_advance / 64.f * k + trackPx;
    }
    hb_buffer_destroy(buf);
  }
  run.width = x;
  return d_->runs[k] = std::move(run);
}

// premultiplied BGRA from FreeType -> box-filtered to `k` of its size
static void colorGlyph(FT_GlyphSlot slot, float k, GlyphBitmap& gb) {
  const FT_Bitmap& bm = slot->bitmap;
  if (bm.pixel_mode != FT_PIXEL_MODE_BGRA || !bm.width || !bm.rows) return;
  int w = std::max(1, (int)std::lround(bm.width * k)), h = std::max(1, (int)std::lround(bm.rows * k));
  std::vector<uint8_t> rgba((size_t)w * h * 4, 0);
  for (int y = 0; y < h; y++) {
    int y0 = y * (int)bm.rows / h, y1 = std::max(y0 + 1, (y + 1) * (int)bm.rows / h);
    for (int x = 0; x < w; x++) {
      int x0 = x * (int)bm.width / w, x1 = std::max(x0 + 1, (x + 1) * (int)bm.width / w);
      unsigned sum[4] = {0, 0, 0, 0}, count = (unsigned)((x1 - x0) * (y1 - y0));
      for (int sy = y0; sy < y1; sy++)
        for (int sx = x0; sx < x1; sx++)
          for (int c = 0; c < 4; c++) sum[c] += bm.buffer[(ptrdiff_t)sy * bm.pitch + sx * 4 + c];
      uint8_t* out = &rgba[((size_t)y * w + x) * 4];
      unsigned a = sum[3] / count;
      auto straight = [&](unsigned v) { return (uint8_t)(a ? std::min(255u, v / count * 255 / a) : 0); };
      out[0] = straight(sum[2]); out[1] = straight(sum[1]); out[2] = straight(sum[0]); out[3] = (uint8_t)a;
    }
  }
  gb.w = w; gb.h = h;
  gb.bx = (int)std::lround(slot->bitmap_left * k); gb.by = -(int)std::lround(slot->bitmap_top * k);
  gb.color = Image::fromRGBA(w, h, rgba.data()).pix;
}

const GlyphBitmap* FontSystem::glyph(void* faceKey, uint32_t gid, int sub) {
  Face* f = (Face*)faceKey;
  if (!f) return nullptr;
  uint32_t key = gid * 4 + (uint32_t)(sub & 3);
  auto it = f->glyphs.find(key);
  if (it != f->glyphs.end()) return it->second.w ? &it->second : nullptr;
  GlyphBitmap gb;
  if (FT_HAS_COLOR(f->ft)) {
    if (!FT_Load_Glyph(f->ft, gid, FT_LOAD_COLOR | FT_LOAD_RENDER)) colorGlyph(f->ft->glyph, f->bitmapScale, gb);
  } else if (!FT_Load_Glyph(f->ft, gid, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) {
    FT_GlyphSlot slot = f->ft->glyph;
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE && sub) FT_Outline_Translate(&slot->outline, (sub & 3) * 16, 0);
    if (!FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) {
      FT_Bitmap& bm = slot->bitmap;
      gb.w = bm.width; gb.h = bm.rows; gb.bx = slot->bitmap_left; gb.by = -slot->bitmap_top;
      gb.a.resize((size_t)gb.w * gb.h);
      for (int y = 0; y < gb.h; y++) std::memcpy(&gb.a[(size_t)y * gb.w], bm.buffer + (size_t)y * bm.pitch, gb.w);
    }
  }
  auto& slot = f->glyphs[key];
  slot = std::move(gb);
  return slot.w ? &slot : nullptr;
}

}  // namespace m3
