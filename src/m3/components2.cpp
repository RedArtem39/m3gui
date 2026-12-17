#include "components2.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ============================================================ ButtonGroup
Vec2 ButtonGroupW::onMeasure(const Constraints& c) {
  size_t n = kids.size();
  widths_.assign(n, 0);
  std::vector<float> nat(n, 0), press(n, 0);
  height_ = 0;
  for (size_t i = 0; i < n; i++) {
    Vec2 s = kids[i]->measure(Constraints::loose(INF, INF));
    nat[i] = s.x; height_ = std::max(height_, s.y);
    if (auto* b = dynamic_cast<PressableW*>(kids[i].get())) press[i] = b->pressAmount();
  }
  widths_ = nat;
  for (size_t i = 0; i < n; i++) {
    if (press[i] <= 0.001f) continue;
    float grow = nat[i] * p.expandedRatio * press[i];
    widths_[i] += grow;
    bool hasL = i > 0, hasR = i + 1 < n;
    float l = hasL ? (hasR ? grow / 2 : grow) : 0, r = hasR ? (hasL ? grow / 2 : grow) : 0;
    if (hasL) widths_[i - 1] -= l;
    if (hasR) widths_[i + 1] -= r;
  }
  float w = 0;
  for (float x : widths_) w += x;
  if (n > 1) w += p.spacing * (n - 1);
  return {w, height_};
}
void ButtonGroupW::onPlace(Rect r) {
  float x = r.x;
  for (size_t i = 0; i < kids.size(); i++) {
    Vec2 s = kids[i]->measure(Constraints::tight(widths_[i], height_));
    kids[i]->place({x, r.y + (r.h - s.y) / 2, s.x, s.y});
    x += s.x + p.spacing;
  }
}
Element ButtonGroup(std::vector<Element> buttons, float spacing) {
  return makeElement<ButtonGroupW>(GroupProps{spacing, 0.15f}, std::move(buttons));
}

// ============================================================ FAB
static float fabSide(FabSize s) { return s == FabSize::Small ? 40 : (s == FabSize::Medium ? 56 : 96); }
// Material 3 Expressive: baseline (56) 16dp radius, medium (80) 20dp, large (96) 28dp, small (40) 12dp.
static float fabH(FabSize s) { return s == FabSize::Small ? 40 : (s == FabSize::Medium ? 56 : 96); }

float FabW::side() const { return fabH(p.size); }
void FabW::setProps(const FabProps& v) {
  p = v; enabledI_ = v.enabled;
  if (!inited_) {
    inited_ = true;
    expand_.snap(p.expanded ? 1 : 0);
    elev_.snap(elev::l3);
    ColorScheme& c = C();
    cont_ = AnimColor(c.primaryContainer, motion::defaultEffects);
    content_ = AnimColor(c.onPrimaryContainer, motion::defaultEffects);
  }
}
bool FabW::tick(float dt) {
  bool m = tickInteraction(dt);
  ColorScheme& c = C();
  Color cc = c.primaryContainer, ct = c.onPrimaryContainer;
  switch (p.color) {
    case FabColor::Secondary: cc = c.secondaryContainer; ct = c.onSecondaryContainer; break;
    case FabColor::Tertiary: cc = c.tertiaryContainer; ct = c.onTertiaryContainer; break;
    case FabColor::Surface: cc = c.surfaceContainerHigh; ct = c.primary; break;
    case FabColor::Filled: cc = c.primary; ct = c.onPrimary; break;
    default: break;
  }
  cont_.to(cc); content_.to(ct);
  expand_.to(p.expanded ? 1.f : 0.f);
  elev_.to(pressed_ ? elev::l3 : (hover_ ? elev::l4 : elev::l3));
  m |= cont_.step(dt); m |= content_.step(dt); m |= expand_.step(dt); m |= elev_.step(dt);
  return m;
}
Vec2 FabW::onMeasure(const Constraints& c) {
  Canvas& cv = app->canvas();
  float h = side();
  float w = h;
  if (!p.label.empty()) {
    Typography& t = theme().type;
    TextStyle ts = p.size == FabSize::Small ? t.titleMedium : (p.size == FabSize::Medium ? t.titleMedium : t.headlineSmall);
    float pad = p.size == FabSize::Large ? 28 : 16;
    float iconSz = p.size == FabSize::Large ? 36 : 24;
    float tw = cv.measure(ts.font(), p.label).w;
    fullW_ = pad * 2 + iconSz + 12 + tw;
    w = lerpf(h, fullW_, clampf(expand_.value, 0, 1.2f));
  }
  return {w, h};
}
void FabW::paint(Canvas& cv) {
  Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
  float corner = p.size == FabSize::Small ? shape::medium : (p.size == FabSize::Medium ? shape::large : shape::extraLarge);
  Corners cr = Corners::all(corner);
  cv.elevation(r, cr, elev_.value);
  ShapeStyle s; s.fill = cont_.get();
  drawStateLayer(cv, r, cr, s, content_.get());
  cv.rrect(r, cr, s);
  float iconSz = p.size == FabSize::Large ? 36 : 24;
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = iconSz; ifs.weight = 400;
  TextSize it = cv.measure(ifs, p.icon);
  float cy = r.y + r.h / 2;
  float e = clampf(expand_.value, 0, 1);
  if (p.label.empty() || e < 0.02f) {
    cv.text(ifs, p.icon, r.x + (r.w - it.w) / 2, cy + (it.ascent - it.descent) / 2, content_.get());
    return;
  }
  Typography& t = theme().type;
  TextStyle ts = p.size == FabSize::Large ? t.headlineSmall : t.titleMedium;
  FontStyle fs = ts.font(); fs.weight = 500;
  float pad = p.size == FabSize::Large ? 28 : 16;
  // icon slides from centre to the left padding as the FAB expands
  float ix = lerpf(r.x + (r.w - it.w) / 2, r.x + pad, e);
  cv.text(ifs, p.icon, ix, cy + (it.ascent - it.descent) / 2, content_.get());
  TextSize m = cv.measure(fs, p.label);
  cv.pushClip(r);
  cv.text(fs, p.label, r.x + pad + iconSz + 12, cy + (m.ascent - m.descent) / 2, content_.get().withMul(e * e));
  cv.popClip();
}
Element Fab(std::string icon, std::function<void()> onClick, FabSize s, FabColor c) {
  FabProps p; p.icon = std::move(icon); p.onClick = std::move(onClick); p.size = s; p.color = c;
  return makeElement<FabW>(p);
}
Element ExtendedFab(std::string icon, std::string label, std::function<void()> onClick, bool expanded, FabSize s, FabColor c) {
  FabProps p; p.icon = std::move(icon); p.label = std::move(label); p.onClick = std::move(onClick);
  p.expanded = expanded; p.size = s; p.color = c;
  return makeElement<FabW>(p);
}

// ============================================================ Slider
float SliderW::trackH() const {
  switch (p.size) { case BtnSize::XS: return 16; case BtnSize::S: return 24; case BtnSize::M: return 40; case BtnSize::L: return 56; default: return 96; }
}
void SliderW::setProps(const SliderProps& v) {
  p = v; enabledI_ = v.enabled;
  if (!inited_) { inited_ = true; shown_.snap((p.value - p.min) / std::max(1e-6f, p.max - p.min)); }
}
Vec2 SliderW::onMeasure(const Constraints& c) {
  float h = std::max(44.f, trackH() + 12);
  return {c.maxW < INF ? c.maxW : 240, h};
}
bool SliderW::tick(float dt) {
  bool m = tickInteraction(dt);
  handleW_.to(dragging_ ? 2.f : 4.f);
  float f = (p.value - p.min) / std::max(1e-6f, p.max - p.min);
  shown_.to(clampf(f, 0, 1));
  if (dragging_) shown_.snap(clampf(f, 0, 1));   // follow the pointer exactly while dragging
  m |= handleW_.step(dt);
  m |= shown_.step(dt);
  return m;
}
void SliderW::setFromX(float x) {
  float f = clampf((x - track_.x) / std::max(1.f, track_.w), 0, 1);
  if (p.steps > 0) f = std::round(f * p.steps) / p.steps;
  float v = p.min + f * (p.max - p.min);
  if (p.onChange) p.onChange(v);
}
bool SliderW::onKey(const KeyEvent& e) {
  float step = p.steps > 0 ? (p.max - p.min) / p.steps : (p.max - p.min) / 20.f;
  if (e.shift) step *= 5;
  float v = p.value;
  if (e.key == Key::Left || e.key == Key::Down) v -= step;
  else if (e.key == Key::Right || e.key == Key::Up) v += step;
  else if (e.key == Key::Home) v = p.min;
  else if (e.key == Key::End) v = p.max;
  else return false;
  if (p.onChange) p.onChange(clampf(v, p.min, p.max));
  return true;
}
void SliderW::onPointer(const PointerEvent& e) {
  PressableW::onPointer(e);
  if (e.type == PointerEvent::Down) { dragging_ = true; setFromX(e.pos.x); }
  else if (e.type == PointerEvent::Move && dragging_) setFromX(e.pos.x);
  else if (e.type == PointerEvent::Up) dragging_ = false;
}
void SliderW::paint(Canvas& cv) {
  Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
  float th = trackH();
  float hh = std::max(44.f, th + 12);
  float cy = r.y + r.h / 2;
  track_ = {r.x, cy - th / 2, r.w, th};
  float f = clampf(shown_.value, 0, 1);
  float hw = handleW_.value;
  float gap = 6;
  float hx = r.x + f * r.w;
  ColorScheme& c = C();
  Color act = p.enabled ? c.primary : c.onSurface.alpha(0.38f);
  Color inact = p.enabled ? c.secondaryContainer : c.onSurface.alpha(0.12f);
  float outer = th / 2, inner = std::min(2.f, th / 2);
  float aEnd = hx - hw / 2 - gap, iStart = hx + hw / 2 + gap;
  if (aEnd > r.x) cv.rrect({r.x, cy - th / 2, aEnd - r.x, th}, Corners{outer, inner, inner, outer}, act);
  if (iStart < r.right()) cv.rrect({iStart, cy - th / 2, r.right() - iStart, th}, Corners{inner, outer, outer, inner}, inact);
  // tick marks / stop indicator
  Color onAct = p.enabled ? c.onPrimary : c.surface, onIn = p.enabled ? c.onSecondaryContainer : c.onSurface.alpha(0.38f);
  if (p.steps > 0) {
    for (int i = 0; i <= p.steps; i++) {
      float tx = r.x + r.w * i / p.steps;
      bool inA = tx < hx;
      if (std::fabs(tx - hx) < hw / 2 + gap + 2) continue;
      float d = 4;
      float x = clampf(tx, r.x + outer * 0.5f + 2, r.right() - outer * 0.5f - 2);
      cv.rrect({x - d / 2, cy - d / 2, d, d}, Corners::all(d / 2), (inA ? onAct : onIn).alpha(inA ? 0.38f : 0.38f));
    }
  } else if (iStart < r.right() - 8) {
    cv.rrect({r.right() - th / 2 - 2, cy - 2, 4, 4}, Corners::all(2), onIn);
  }
  // handle
  float hs = clampf(pressA_.value, 0, 1);
  Color hc = act;
  if (hover_ || dragging_) cv.rrect({hx - hw / 2 - 2, cy - hh / 2 - 0, hw + 4, hh}, Corners::all((hw + 4) / 2), hc.alpha(0.0f));
  cv.rrect({hx - hw / 2, cy - hh / 2, hw, hh}, Corners::all(hw / 2), hc);
  (void)hs;
  // inset icon on active track (M and up)
  if (!p.icon.empty() && th >= 40) {
    FontStyle fs; fs.font = FontId::Icons; fs.size = th >= 56 ? 24 : 20; fs.weight = 400;
    TextSize m = cv.measure(fs, p.icon);
    if (aEnd - r.x > fs.size + 16) cv.text(fs, p.icon, r.x + 12, cy + (m.ascent - m.descent) / 2, onAct);
  }
}
Element Slider(float value, std::function<void(float)> onChange, float min, float max, int steps, BtnSize size) {
  SliderProps p; p.value = value; p.onChange = std::move(onChange); p.min = min; p.max = max; p.steps = steps; p.size = size;
  return makeElement<SliderW>(p);
}

// ============================================================ Progress
void ProgressW::setProps(const ProgressProps& v) {
  p = v;
  if (!inited_) { inited_ = true; v_.snap(std::max(0.f, p.value)); }
}
bool ProgressW::tick(float dt) {
  v_.to(std::max(0.f, p.value));
  bool m = v_.step(dt);
  return m || p.value < 0 || p.wavy;
}
Vec2 ProgressW::onMeasure(const Constraints& c) {
  if (p.circular) return {p.size, p.size};
  return {c.maxW < INF ? c.maxW : 240, p.wavy ? 14.f : 4.f};
}
static float easeIn(float t) { return t * t * t; }
static float easeOut(float t) { t = 1 - t; return 1 - t * t * t; }

void ProgressW::paint(Canvas& cv) {
  Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
  ColorScheme& c = C();
  float t = app ? app->time() : 0;
  bool indet = p.value < 0;
  const float thick = 4.f;
  PathStyle line; line.stroke = c.primary; line.strokeWidth = thick; line.roundCap = true; line.roundJoin = true;
  PathStyle track = line; track.stroke = c.secondaryContainer;
  if (!p.circular) {
    float cy = r.y + r.h / 2;
    float a0, a1;
    if (indet) {
      float u = std::fmod(t / 1.9f, 1.f);
      float head = easeOut(clampf(u / 0.75f, 0, 1)), tail = easeIn(clampf((u - 0.25f) / 0.75f, 0, 1));
      a0 = tail; a1 = head;
    } else { a0 = 0; a1 = clampf(v_.value, 0, 1); }
    const float amp = p.wavy ? 3.f : 0.f, wl = 40.f, gap = 4 + thick / 2;
    float x0 = r.x + a0 * r.w, x1 = r.x + a1 * r.w;
    auto flat = [&](float xa, float xb) {
      if (xb - xa > thick) { gfx::Path q; q.moveTo(xa + thick / 2, cy); q.lineTo(xb - thick / 2, cy); cv.path(q, track); }
    };
    if (indet) { flat(r.x, std::max(r.x, x0 - gap)); flat(std::min(r.right(), x1 + gap), r.right()); }
    else flat(std::min(r.right(), x1 + gap), r.right());
    if (!indet && r.w - (x1 - r.x) > 6) { gfx::Path q; q.moveTo(r.right() - thick / 2, cy); q.lineTo(r.right() - thick / 2 + 0.01f, cy); cv.path(q, line); }
    float phase = t * 20.f;
    float ampNow = amp * (indet ? 1.f : clampf(a1 * 8, 0, 1) * clampf((1 - a1) * 8, 0, 1));
    gfx::Path q;
    float xs = x0 + thick / 2, xe = std::max(xs + 0.01f, x1 - thick / 2);
    bool first = true;
    for (float x = xs;; x += 1.5f) {
      float xx = std::min(x, xe);
      float y = cy + ampNow * std::sin((xx - r.x - phase) / wl * 6.2831853f);
      if (first) { q.moveTo(xx, y); first = false; } else q.lineTo(xx, y);
      if (xx >= xe) break;
    }
    cv.path(q, line);
  } else {
    Vec2 ctr = r.center();
    float R = r.w / 2 - (p.wavy ? 4.f : thick / 2) - 1;
    float a0, sweep;
    if (indet) {
      float rot = std::fmod(t / 1.4f, 1.f) * 6.2831853f;
      float u = std::fmod(t / 1.333f, 1.f);
      float osc = 0.5f - 0.5f * std::cos(u * 6.2831853f);
      sweep = (0.12f + 0.7f * osc) * 6.2831853f;
      a0 = rot - 1.5707963f + std::fmod(t * 2.7f, 6.2831853f) * 0.5f;
    } else { a0 = -1.5707963f; sweep = clampf(v_.value, 0, 1) * 6.2831853f; }
    float gapA = (4 + thick) / R;
    if (sweep < 6.2831853f - gapA * 2) {
      gfx::Path q; q.arc(ctr.x, ctr.y, R, a0 + sweep + gapA, 6.2831853f - sweep - 2 * gapA, false);
      cv.path(q, track);
    }
    float phase = t * 3.f;
    gfx::Path q;
    bool first = true;
    float tstep = 1.5f / R;
    for (float a = 0;; a += tstep) {
      float aa = std::min(a, sweep), ang = a0 + aa;
      float rr = R + (p.wavy ? 1.6f * std::sin(ang * 9 - phase) : 0.f);
      float x = ctr.x + rr * std::cos(ang), y = ctr.y + rr * std::sin(ang);
      if (first) { q.moveTo(x, y); first = false; } else q.lineTo(x, y);
      if (aa >= sweep) break;
    }
    cv.path(q, line);
  }
}
Element LinearProgress(float value, bool wavy) {
  ProgressProps p; p.value = value; p.wavy = wavy; p.circular = false;
  return makeElement<ProgressW>(p);
}
Element CircularProgress(float value, bool wavy, float size) {
  ProgressProps p; p.value = value; p.wavy = wavy; p.circular = true; p.size = size;
  return makeElement<ProgressW>(p);
}

}  // namespace m3
