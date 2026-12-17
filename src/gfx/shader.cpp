#include "shader.hpp"

namespace gfx {

namespace {

constexpr int kLut = 1024;

struct Lut {
  std::vector<uint32_t> c;
  Lut(std::vector<GradStop> stops) : c(kLut) {
    std::sort(stops.begin(), stops.end(), [](const GradStop& a, const GradStop& b) { return a.t < b.t; });
    if (stops.empty()) stops.push_back({0, {0, 0, 0, 0}});
    for (int i = 0; i < kLut; i++) {
      float t = (float)i / (kLut - 1);
      Color4f col;
      if (t <= stops.front().t) col = stops.front().c;
      else if (t >= stops.back().t) col = stops.back().c;
      else {
        size_t k = 1;
        while (k < stops.size() && stops[k].t < t) k++;
        const GradStop &a = stops[k - 1], &b = stops[k];
        float u = (t - a.t) / std::max(1e-6f, b.t - a.t);
        col = {a.c.r + (b.c.r - a.c.r) * u, a.c.g + (b.c.g - a.c.g) * u, a.c.b + (b.c.b - a.c.b) * u, a.c.a + (b.c.a - a.c.a) * u};
      }
      c[i] = packPremul(col);
    }
  }
  uint32_t at(float t, TileMode m) const {
    if (!std::isfinite(t)) t = 0;
    switch (m) {
      case TileMode::Clamp: t = std::clamp(t, 0.f, 1.f); break;
      case TileMode::Repeat: t -= std::floor(t); break;
      case TileMode::Mirror: { t = std::fabs(t); t -= 2.f * std::floor(t * 0.5f); if (t > 1.f) t = 2.f - t; break; }
    }
    return c[(int)(t * (kLut - 1) + 0.5f)];
  }
};

class Linear : public Shader {
 public:
  Linear(Pt a, Pt b, std::vector<GradStop> s, TileMode t) : lut_(std::move(s)), a_(a), tile_(t) {
    d_ = b - a; float l2 = dot(d_, d_); inv_ = l2 > 0 ? 1.f / l2 : 0.f;
  }
  void shade(const Matrix& m, int x, int y, int n, uint32_t* out) const override {
    for (int i = 0; i < n; i++) {
      Pt p = m.map({x + i + 0.5f, y + 0.5f});
      out[i] = lut_.at(dot(p - a_, d_) * inv_, tile_);
    }
  }
 private:
  Lut lut_; Pt a_, d_; float inv_; TileMode tile_;
};

class Radial : public Shader {
 public:
  Radial(Pt c, float r, std::vector<GradStop> s, TileMode t) : lut_(std::move(s)), c_(c), r_(std::max(r, 1e-6f)), tile_(t) {}
  void shade(const Matrix& m, int x, int y, int n, uint32_t* out) const override {
    for (int i = 0; i < n; i++) {
      Pt p = m.map({x + i + 0.5f, y + 0.5f});
      out[i] = lut_.at(len(p - c_) / r_, tile_);
    }
  }
 private:
  Lut lut_; Pt c_; float r_; TileMode tile_;
};

class Sweep : public Shader {
 public:
  Sweep(Pt c, std::vector<GradStop> s, float start) : lut_(std::move(s)), c_(c), start_(start) {}
  void shade(const Matrix& m, int x, int y, int n, uint32_t* out) const override {
    for (int i = 0; i < n; i++) {
      Pt p = m.map({x + i + 0.5f, y + 0.5f});
      float a = std::atan2(p.y - c_.y, p.x - c_.x) - start_;
      float t = a / 6.2831853f; t -= std::floor(t);
      out[i] = lut_.at(t, TileMode::Clamp);
    }
  }
 private:
  Lut lut_; Pt c_; float start_;
};

}  // namespace

namespace {
class ImageShader : public Shader {
 public:
  ImageShader(std::shared_ptr<const Pixmap> i, Matrix m, TileMode t, bool smooth) : img_(std::move(i)), m_(m), tile_(t), smooth_(smooth) {}
  void shade(const Matrix& dev, int x, int y, int n, uint32_t* out) const override {
    const int W = img_->w, H = img_->h;
    if (W <= 0 || H <= 0) { for (int i = 0; i < n; i++) out[i] = 0; return; }
    auto wrap = [&](int v, int N) -> int {
      switch (tile_) {
        case TileMode::Clamp: return v < 0 ? 0 : (v >= N ? N - 1 : v);
        case TileMode::Repeat: { int r = v % N; return r < 0 ? r + N : r; }
        default: { int r = v % (2 * N); if (r < 0) r += 2 * N; return r < N ? r : 2 * N - 1 - r; }
      }
    };
    for (int i = 0; i < n; i++) {
      Pt p = m_.map(dev.map({x + i + 0.5f, y + 0.5f}));
      if (!smooth_) { out[i] = img_->row(wrap((int)std::floor(p.y), H))[wrap((int)std::floor(p.x), W)]; continue; }
      float fx = p.x - 0.5f, fy = p.y - 0.5f;
      int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
      float tx = fx - x0, ty = fy - y0;
      uint32_t c00 = img_->row(wrap(y0, H))[wrap(x0, W)], c10 = img_->row(wrap(y0, H))[wrap(x0 + 1, W)];
      uint32_t c01 = img_->row(wrap(y0 + 1, H))[wrap(x0, W)], c11 = img_->row(wrap(y0 + 1, H))[wrap(x0 + 1, W)];
      int w00 = (int)((1 - tx) * (1 - ty) * 256), w10 = (int)(tx * (1 - ty) * 256), w01 = (int)((1 - tx) * ty * 256);
      int w11 = 256 - w00 - w10 - w01;
      uint32_t r = 0;
      for (int sh = 0; sh < 32; sh += 8) {
        uint32_t v = (((c00 >> sh) & 255) * w00 + ((c10 >> sh) & 255) * w10 + ((c01 >> sh) & 255) * w01 + ((c11 >> sh) & 255) * w11) >> 8;
        r |= (v > 255 ? 255 : v) << sh;
      }
      out[i] = r;
    }
  }
 private:
  std::shared_ptr<const Pixmap> img_; Matrix m_; TileMode tile_; bool smooth_;
};
}  // namespace
std::shared_ptr<Shader> makeImageShader(std::shared_ptr<const Pixmap> i, Matrix m, TileMode t, bool smooth) { return std::make_shared<ImageShader>(std::move(i), m, t, smooth); }

std::shared_ptr<Shader> makeLinearGradient(Pt a, Pt b, std::vector<GradStop> s, TileMode t) { return std::make_shared<Linear>(a, b, std::move(s), t); }
std::shared_ptr<Shader> makeRadialGradient(Pt c, float r, std::vector<GradStop> s, TileMode t) { return std::make_shared<Radial>(c, r, std::move(s), t); }
std::shared_ptr<Shader> makeSweepGradient(Pt c, std::vector<GradStop> s, float start) { return std::make_shared<Sweep>(c, std::move(s), start); }

}  // namespace gfx
