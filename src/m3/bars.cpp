#include "bars.hpp"
#include "shapes.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ---------------------------------------------------------------- top app bar
float TopBarW::collapse() const {
  float full = fullH(), range = full - 64.f;
  if (range <= 0) return 1.f;
  return clampf(p.scroll / range, 0, 1);
}
Vec2 TopBarW::onMeasure(const Constraints& c) {
  float h = lerpf(fullH(), 64.f, collapse());
  size_t i = 0;
  for (auto& k : kids) { k->measure(Constraints::loose(48, 48)); (void)i; }
  return {c.maxW < INF ? c.maxW : 360, h};
}
void TopBarW::onPlace(Rect r) {
  size_t i = 0;
  bool nav = !p.navIcon.empty();
  if (nav && i < kids.size()) { kids[i]->place({r.x + 4, r.y + 8, 48, 48}); i++; }
  float x = r.right() - 4 - 48;
  for (size_t a = p.actions.size(); a-- > 0 && i + a < kids.size() + 0;) {}
  // actions were added after the nav button in order; lay out right-to-left from the end
  size_t first = i;
  for (size_t k = kids.size(); k-- > first;) { kids[k]->place({x, r.y + 8, 48, 48}); x -= 48; }
}
void TopBarW::paint(Canvas& cv) {
  ColorScheme& c = C();
  float t = collapse();
  Color bg = lerp(c.surface, c.surfaceContainer, std::max(tint_.value, p.kind == BarKind::Small || p.kind == BarKind::CenterAligned ? 0.f : t));
  cv.rrect(bounds, Corners::all(0), bg);
  Typography& ty = theme().type;
  bool nav = !p.navIcon.empty();
  float left = nav ? 56.f : 16.f;
  float right = 4 + 48.f * p.actions.size() + 4;
  TextStyle big = p.kind == BarKind::Large ? ty.headlineMedium : ty.headlineSmall;
  if (p.kind == BarKind::Small || p.kind == BarKind::CenterAligned) {
    FontStyle fs = ty.titleLarge.font();
    TextSize m = cv.measure(fs, p.title);
    float x = p.kind == BarKind::CenterAligned ? bounds.x + (bounds.w - m.w) / 2 : bounds.x + left;
    cv.text(fs, p.title, x, bounds.y + 32 + (m.ascent - m.descent) / 2, c.onSurface);
    (void)right;
    return;
  }
  // medium / large: title grows from the top row (collapsed) to the lower-left (expanded)
  float size = lerpf(big.size, ty.titleLarge.size, t);
  FontStyle fs = big.font(); fs.size = size;
  TextSize m = cv.measure(fs, p.title);
  float yExpanded = bounds.y + fullH() - 20 - (p.subtitle.empty() ? 0.f : 0.f);
  float yCollapsed = bounds.y + 32 + (m.ascent - m.descent) / 2;
  float baseEx = yExpanded - 4;
  float y = lerpf(baseEx, yCollapsed, t);
  float x = lerpf(bounds.x + 16, bounds.x + left, t);
  cv.pushClip(bounds);
  cv.text(fs, p.title, x, y, c.onSurface);
  cv.popClip();
}
Element TopAppBar(TopBarProps p) {
  std::vector<Element> k;
  if (!p.navIcon.empty()) k.push_back(IconButton(p.navIcon, p.onNav ? p.onNav : [] {}, BtnVariant::Standard));
  for (auto& a : p.actions) k.push_back(IconButton(a.icon, a.onClick ? a.onClick : [] {}, BtnVariant::Standard));
  return makeElement<TopBarW>(std::move(p), std::move(k)).fillWidth();
}

// ---------------------------------------------------------------- bottom app bar / toolbars
Element BottomAppBar(std::vector<BarAction> actions, Element fab) {
  std::vector<Element> row;
  for (auto& a : actions) row.push_back(IconButton(a.icon, a.onClick ? a.onClick : [] {}, BtnVariant::Standard));
  row.push_back(Spacer().flex(1));
  if (fab.typeId) row.push_back(std::move(fab));
  Element r = Row(std::move(row), 0).padding(Insets{4, 0, 16, 0}).fillWidth().height(80);
  return Surface(C().surfaceContainer, 0, {std::move(r)}).fillWidth().height(80);
}
Element FloatingToolbar(std::vector<Element> items, bool vibrant, bool vertical) {
  Element inner = vertical ? Column(std::move(items), 4, Align::Center) : Row(std::move(items), 4, Align::Center);
  inner.mod.padding = Insets::all(8);
  Color bg = vibrant ? C().primaryContainer : C().surfaceContainer;
  return Surface(bg, 32, {std::move(inner)}, elev::l3);
}
Element DockedToolbar(std::vector<Element> items) {
  Element r = Row(std::move(items), 0, Align::Center, Arrange::SpaceAround).padding(Insets{16, 0, 16, 0}).fillWidth().height(64);
  return Surface(C().surfaceContainer, 0, {std::move(r)}).fillWidth().height(64);
}

// ---------------------------------------------------------------- range slider
float RangeSliderW::trackH() const {
  switch (p.size) { case BtnSize::XS: return 16; case BtnSize::S: return 24; case BtnSize::M: return 40; case BtnSize::L: return 56; default: return 96; }
}
Vec2 RangeSliderW::onMeasure(const Constraints& c) { return {c.maxW < INF ? c.maxW : 240, std::max(44.f, trackH() + 12)}; }
float RangeSliderW::valueAt(float x) const {
  float f = clampf((x - track_.x) / std::max(1.f, track_.w), 0, 1);
  if (p.steps > 0) f = std::round(f * p.steps) / p.steps;
  return p.min + f * (p.max - p.min);
}
bool RangeSliderW::tick(float dt) {
  bool m = tickInteraction(dt);
  for (int i = 0; i < 2; i++) { hw_[i].to(dragging_ && active_ == i ? 2.f : 4.f); m |= hw_[i].step(dt); }
  return m;
}
void RangeSliderW::onPointer(const PointerEvent& e) {
  PressableW::onPointer(e);
  auto apply = [&](float x) {
    float v = valueAt(x);
    float lo = p.lo, hi = p.hi;
    if (active_ == 0) lo = std::min(v, hi); else hi = std::max(v, lo);
    if (p.onChange) p.onChange(lo, hi);
  };
  if (e.type == PointerEvent::Down) {
    float v = valueAt(e.pos.x);
    active_ = std::fabs(v - p.lo) <= std::fabs(v - p.hi) ? 0 : 1;
    if (p.lo == p.hi) active_ = v < p.lo ? 0 : 1;
    dragging_ = true; apply(e.pos.x);
  } else if (e.type == PointerEvent::Move && dragging_) apply(e.pos.x);
  else if (e.type == PointerEvent::Up) dragging_ = false;
}
bool RangeSliderW::onKey(const KeyEvent& e) {
  float step = p.steps > 0 ? (p.max - p.min) / p.steps : (p.max - p.min) / 20.f;
  if (e.shift) step *= 5;
  float lo = p.lo, hi = p.hi;
  float& v = active_ == 0 ? lo : hi;
  if (e.key == Key::Left || e.key == Key::Down) v -= step;
  else if (e.key == Key::Right || e.key == Key::Up) v += step;
  else if (e.key == Key::Space || e.key == Key::Enter) { active_ ^= 1; return true; }
  else return false;
  lo = clampf(lo, p.min, hi); hi = clampf(hi, lo, p.max);
  if (active_ == 0) lo = std::min(lo, p.hi); else hi = std::max(hi, p.lo);
  if (p.onChange) p.onChange(lo, hi);
  return true;
}
void RangeSliderW::paint(Canvas& cv) {
  Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
  float th = trackH(), hh = std::max(44.f, th + 12), cy = r.y + r.h / 2;
  track_ = {r.x, cy - th / 2, r.w, th};
  ColorScheme& c = C();
  Color act = p.enabled ? c.primary : c.onSurface.alpha(0.38f);
  Color inact = p.enabled ? c.secondaryContainer : c.onSurface.alpha(0.12f);
  float rng = std::max(1e-6f, p.max - p.min);
  float fl = clampf((p.lo - p.min) / rng, 0, 1), fh = clampf((p.hi - p.min) / rng, 0, 1);
  float xl = r.x + fl * r.w, xh = r.x + fh * r.w, gap = 6, outer = th / 2, inner = std::min(2.f, th / 2);
  float w0 = hw_[0].value, w1 = hw_[1].value;
  float l0 = xl - w0 / 2 - gap, l1 = xl + w0 / 2 + gap, h0 = xh - w1 / 2 - gap, h1 = xh + w1 / 2 + gap;
  if (l0 > r.x) cv.rrect({r.x, cy - th / 2, l0 - r.x, th}, Corners{outer, inner, inner, outer}, inact);
  if (h0 > l1) cv.rrect({l1, cy - th / 2, h0 - l1, th}, Corners::all(inner), act);
  if (h1 < r.right()) cv.rrect({h1, cy - th / 2, r.right() - h1, th}, Corners{inner, outer, outer, inner}, inact);
  cv.rrect({xl - w0 / 2, cy - hh / 2, w0, hh}, Corners::all(w0 / 2), act);
  cv.rrect({xh - w1 / 2, cy - hh / 2, w1, hh}, Corners::all(w1 / 2), act);
}
Element RangeSlider(float lo, float hi, std::function<void(float, float)> onChange, float min, float max, int steps, BtnSize size) {
  RangeProps p; p.lo = lo; p.hi = hi; p.onChange = std::move(onChange); p.min = min; p.max = max; p.steps = steps; p.size = size;
  return makeElement<RangeSliderW>(p);
}

// ---------------------------------------------------------------- loading indicator
// Timing and geometry of androidx LoadingIndicator.
void LoadingW::paint(Canvas& cv) {
  if (!p.active) { started_ = -1; return; }
  using S = MaterialShape;
  static const S spin[] = {S::SoftBurst, S::Cookie9, S::Pentagon, S::Pill, S::Sunny, S::Cookie4, S::Oval};
  static const S fill[] = {S::CircleTurned, S::SoftBurst};
  static const float spinScale = materialShapeScale(spin, 7), fillScale = materialShapeScale(fill, 2);
  constexpr float kActive = 38.f / 48.f, kRad = 3.14159265f / 180;
  Vec2 ctr = bounds.center();
  float box = std::min(bounds.w, bounds.h);
  if (p.contained) cv.rrect({ctr.x - box / 2, ctr.y - box / 2, box, box}, Corners::all(box / 2), C().primaryContainer);
  PathStyle st;
  st.fill = p.contained ? C().onPrimaryContainer : C().primary;
  bool determinate = p.progress >= 0;
  float side = box * kActive * (determinate ? fillScale : spinScale);
  Rect r{ctr.x - side / 2, ctr.y - side / 2, side, side};
  if (determinate) {
    float v = clampf(p.progress, 0, 1);
    cv.path(materialMorphPath(fill[0], fill[1], v, r, -v * 180 * kRad, true), st);
    return;
  }
  float now = app ? app->time() : 0;
  if (started_ < 0) started_ = now;
  float t = now - started_;
  int step = (int)(t / 0.65f);
  float u = t - step * 0.65f;
  // spring(dampingRatio 0.6, stiffness 200) on the morph; it settles (threshold 0.1) after ~0.3 s, then holds
  float morph = 1;
  if (u < 0.298f) {
    const float w0 = std::sqrt(200.f), wd = w0 * 0.8f;
    morph = 1 - std::exp(-0.6f * w0 * u) * (std::cos(wd * u) + 0.75f * std::sin(wd * u));
  } else {
    step++;
    morph = 0;
  }
  float deg = morph * 90 + std::fmod((step + 1) * 90.f, 360.f) + std::fmod(t / 4.666f, 1.f) * 360;
  cv.path(materialMorphPath(spin[step % 7], spin[(step + 1) % 7], morph, r, deg * kRad, true), st);
}
Element LoadingIndicator(bool contained, float size, float progress) { return makeElement<LoadingW>(LoadingProps{contained, size, progress}); }

}  // namespace m3
