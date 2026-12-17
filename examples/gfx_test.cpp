#include <chrono>
#include <cstdio>
#include "gfx/canvas.hpp"
using namespace gfx;

static double ms(std::chrono::steady_clock::time_point a) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
}

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "gfx_test.png";
  Pixmap pm(1000, 760);
  Canvas c(pm);
  auto t0 = std::chrono::steady_clock::now();
  // background gradient
  c.drawRect({0, 0, 1000, 760}, Paint::fill(makeLinearGradient({0, 0}, {1000, 760}, {{0, Color4f::hex(0xFEF7FF)}, {1, Color4f::hex(0xE8DEF8)}})));

  // shadows + rrects
  c.drawShadow({40, 40, 220, 120}, Radii::all(28), 10, Color4f{0, 0, 0, 0.30f}, {0, 6});
  c.drawRRect({40, 40, 220, 120}, Radii::all(28), Paint::fill(Color4f::hex(0xECE6F0)));
  c.drawShadow({290, 40, 140, 56}, Radii::all(16), 6, Color4f{0, 0, 0, 0.30f}, {0, 4});
  c.drawRRect({290, 40, 140, 56}, Radii::all(16), Paint::fill(Color4f::hex(0x6750A4)));
  c.drawRRect({290, 110, 140, 56}, {28, 8, 28, 8}, Paint::fill(Color4f::hex(0xD0BCFF)));
  c.drawRRect({290.5f, 180.5f, 139, 40}, Radii::all(20), Paint::outline(Color4f::hex(0x79747E), 1));

  // circles & gradients
  c.drawCircle(520, 100, 50, Paint::fill(makeRadialGradient({510, 90}, 60, {{0, Color4f::hex(0xFFD8E4)}, {1, Color4f::hex(0x7D5260)}})));
  c.drawCircle(660, 100, 50, Paint::fill(makeSweepGradient({660, 100}, {{0, Color4f::hex(0xFF5252)}, {0.33f, Color4f::hex(0x52FF52)}, {0.66f, Color4f::hex(0x5252FF)}, {1, Color4f::hex(0xFF5252)}})));

  // strokes: joins & caps
  Path zig; zig.moveTo(30, 260).lineTo(90, 200).lineTo(150, 260).lineTo(210, 200).lineTo(270, 260);
  Paint sp = Paint::outline(Color4f::hex(0x6750A4), 14);
  sp.strokeStyle.join = StrokeStyle::Miter; sp.strokeStyle.cap = StrokeStyle::Butt; c.drawPath(zig, sp);
  c.save(); c.translate(0, 70);
  sp.strokeStyle.join = StrokeStyle::RoundJoin; sp.strokeStyle.cap = StrokeStyle::Round; c.drawPath(zig, sp); c.restore();
  c.save(); c.translate(0, 140);
  sp.strokeStyle.join = StrokeStyle::Bevel; sp.strokeStyle.cap = StrokeStyle::Square; c.drawPath(zig, sp); c.restore();

  // wavy line (the M3 progress wave, now a real path)
  Path wave; wave.moveTo(330, 300);
  for (int i = 0; i < 12; i++) { float x = 330 + i * 40; wave.cubicTo(x + 13, 300 - 18, x + 27, 300 - 18, x + 20, 300); wave.cubicTo(x + 27, 300 + 18, x + 33, 300 + 18, x + 40, 300); }
  Paint wp = Paint::outline(Color4f::hex(0x6750A4), 4); wp.strokeStyle.cap = StrokeStyle::Round; wp.strokeStyle.join = StrokeStyle::RoundJoin;
  Path w2; w2.moveTo(330, 300);
  for (int x = 0; x <= 360; x += 2) w2.lineTo(330 + x, 300 + 6 * std::sin(x / 40.f * 6.2831853f));
  c.drawPath(w2, wp);

  // dashed
  Path dp; dp.addRRect({330, 330, 300, 80}, Radii::all(24));
  Paint dpp = Paint::outline(Color4f::hex(0x625B71), 3); dpp.strokeStyle.dash = {10, 8}; dpp.strokeStyle.cap = StrokeStyle::Round;
  c.drawPath(dp, dpp);

  // even-odd star vs nonzero
  auto star = [](float cx, float cy, float r) { Path p; for (int i = 0; i < 5; i++) { float a = -1.5707963f + i * 4 * 3.14159265f / 5; float x = cx + r * std::cos(a), y = cy + r * std::sin(a); i ? p.lineTo(x, y) : p.moveTo(x, y); } p.close(); return p; };
  Paint s1 = Paint::fill(Color4f::hex(0x7D5260)); s1.rule = FillRule::NonZero; c.drawPath(star(700, 280, 60), s1);
  Paint s2 = Paint::fill(Color4f::hex(0x7D5260)); s2.rule = FillRule::EvenOdd; c.drawPath(star(830, 280, 60), s2);

  // heart via cubics, rotated
  c.save(); c.translate(930, 120); c.rotate(0.3f); c.scale(1.2f, 1.2f);
  Path heart; heart.moveTo(0, 20).cubicTo(-40, -10, -30, -50, 0, -30).cubicTo(30, -50, 40, -10, 0, 20).close();
  c.drawPath(heart, Paint::fill(Color4f::hex(0xB3261E)));
  c.restore();

  // clip to rrect + gradient inside
  c.save(); c.clipRRect({40, 450, 260, 110}, Radii::all(30));
  c.drawRect({40, 450, 260, 110}, Paint::fill(makeLinearGradient({40, 450}, {300, 560}, {{0, Color4f::hex(0x6750A4)}, {1, Color4f::hex(0xEFB8C8)}})));
  c.drawCircle(300, 450, 70, Paint::fill(Color4f{1, 1, 1, 0.35f}));
  c.restore();

  // layer with opacity and blur layer
  c.save(); c.saveLayer(nullptr, 0.5f);
  c.drawCircle(380, 500, 50, Paint::fill(Color4f::hex(0xB3261E))); c.drawCircle(430, 500, 50, Paint::fill(Color4f::hex(0x6750A4)));
  c.restore(); c.restore();
  c.save(); RectF lb{500, 450, 140, 110}; c.saveLayer(&lb, 1.f, 6);
  c.drawRRect({520, 470, 100, 70}, Radii::all(20), Paint::fill(Color4f::hex(0x006A6A))); c.restore(); c.restore();

  // backdrop blur "glass" over stripes
  for (int i = 0; i < 20; i++) c.drawRect({680.f + i * 14, 430, 7, 150}, Paint::fill(i % 2 ? Color4f::hex(0x6750A4) : Color4f::hex(0xFFD8E4)));
  c.save(); c.clipRRect({700, 460, 240, 90}, Radii::all(28)); c.backdropBlur({700, 460, 240, 90}, Radii::all(28), 8);
  c.drawRRect({700, 460, 240, 90}, Radii::all(28), Paint::fill(Color4f{1, 1, 1, 0.35f})); c.restore();
  c.drawRRect({700.5f, 460.5f, 239, 89}, Radii::all(28), Paint::outline(Color4f{1, 1, 1, 0.7f}, 1));

  // thin hairline & blend mode
  c.drawLine({40, 620}, {300, 640}, Paint::outline(Color4f::hex(0x000000), 0.5f));
  c.drawLine({40, 650}, {300, 650}, Paint::outline(Color4f::hex(0x000000), 1.f));
  Paint mul = Paint::fill(Color4f::hex(0xFFD8E4)); mul.blend = BlendMode::Multiply;
  c.drawCircle(420, 660, 45, Paint::fill(Color4f::hex(0x6750A4))); c.drawCircle(470, 660, 45, mul);

  std::printf("scene: %.1f ms\n", ms(t0));
  // perf: many rrects
  auto t1 = std::chrono::steady_clock::now();
  for (int i = 0; i < 100; i++) c.drawRRect({600.f + (i % 10) * 36, 600.f + (i / 10) * 14, 32, 12}, Radii::all(6), Paint::fill(Color4f::hex(0x6750A4)));
  std::printf("100 small rrects: %.2f ms\n", ms(t1));
  auto t2 = std::chrono::steady_clock::now();
  Pixmap big(1920, 1080); Canvas bc(big);
  bc.drawRRect({20, 20, 1880, 1040}, Radii::all(28), Paint::fill(Color4f::hex(0xECE6F0)));
  std::printf("fullscreen rrect 1920x1080: %.2f ms\n", ms(t2));
  auto t3 = std::chrono::steady_clock::now();
  bc.drawShadow({200, 200, 800, 500}, Radii::all(28), 12, Color4f{0, 0, 0, 0.3f});
  std::printf("big shadow (cold): %.2f ms\n", ms(t3));
  auto t4 = std::chrono::steady_clock::now();
  bc.drawShadow({200, 200, 800, 500}, Radii::all(28), 12, Color4f{0, 0, 0, 0.3f});
  std::printf("big shadow (cached): %.2f ms\n", ms(t4));
  auto t5 = std::chrono::steady_clock::now();
  bc.backdropBlur({100, 100, 900, 600}, Radii::all(28), 16);
  std::printf("backdrop blur 900x600 s=16: %.2f ms\n", ms(t5));
  savePNG(pm, out);
  return 0;
}
