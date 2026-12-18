#include "components.hpp"
#include <sstream>

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ============================================================ Text
class TextW : public Widget {
 public:
  TextProps p;
  void setProps(const TextProps& v) { p = v; lines_.clear(); wrapW_ = -1; }
  void paint(Canvas& cv) override {
    Color col = p.hasColor ? p.color : C().onSurface;
    FontStyle fs = p.style.font();
    float lh = p.style.lineHeight;
    Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
    float y = r.y;
    for (auto& ln : lines_) {
      TextSize ts = cv.measure(fs, ln);
      float x = p.center ? r.x + (r.w - ts.w) / 2 : r.x;
      float base = y + lh / 2 + (ts.ascent - ts.descent) / 2;
      cv.text(fs, ln, x, base, col);
      y += lh;
    }
  }
 protected:
  Vec2 onMeasure(const Constraints& c) override {
    Canvas& cv = app->canvas();
    FontStyle fs = p.style.font();
    layoutLines(cv, fs, c.maxW);
    float w = 0;
    for (auto& ln : lines_) w = std::max(w, cv.measure(fs, ln).w);
    return {std::ceil(w * cv.scale()) / cv.scale(), p.style.lineHeight * std::max<size_t>(1, lines_.size())};
  }
 private:
  void layoutLines(Canvas& cv, const FontStyle& fs, float maxW) {
    lines_.clear();
    std::stringstream paras(p.text);
    std::string para;
    while (std::getline(paras, para, '\n')) {
      if (maxW >= INF) { lines_.push_back(para); continue; }
      std::stringstream ws(para);
      std::string word, line;
      while (ws >> word) {
        std::string t = line.empty() ? word : line + " " + word;
        if (!line.empty() && cv.measure(fs, t).w > maxW) { lines_.push_back(line); line = word; }
        else line = t;
        // a word longer than the whole line is split between characters
        while (maxW > 0 && line.size() > 1 && cv.measure(fs, line).w > maxW) {
          std::vector<size_t> cut;
          for (size_t i = 1; i < line.size(); i++) if (((unsigned char)line[i] & 0xC0) != 0x80) cut.push_back(i);
          if (cut.empty()) break;
          size_t lo = 0, hi = cut.size() - 1;
          while (lo < hi) {
            size_t mid = (lo + hi + 1) / 2;
            if (cv.measure(fs, line.substr(0, cut[mid])).w <= maxW) lo = mid; else hi = mid - 1;
          }
          lines_.push_back(line.substr(0, cut[lo]));
          line.erase(0, cut[lo]);
        }
      }
      lines_.push_back(line);
    }
    if (lines_.empty()) lines_.push_back("");
    if (p.maxLines > 0 && (int)lines_.size() > p.maxLines) lines_.resize(p.maxLines);
  }
  std::vector<std::string> lines_;
  float wrapW_ = -1;
};

Element TextEx(TextProps p) { return makeElement<TextW>(p); }
Element Text(std::string s, TextStyle st, Color color) {
  TextProps p; p.text = std::move(s); p.style = st; p.color = color; p.hasColor = true;
  return makeElement<TextW>(p);
}
Element Text(std::string s, TextStyle st) {
  TextProps p; p.text = std::move(s); p.style = st;
  return makeElement<TextW>(p);
}

Element Text(std::string s) { return Text(std::move(s), theme().type.bodyLarge); }

// ============================================================ Icon
class IconW : public Widget {
 public:
  IconProps p;
  void setProps(const IconProps& v) { p = v; }
  void paint(Canvas& cv) override {
    FontStyle fs; fs.font = FontId::Icons; fs.size = p.size; fs.fill = p.fill; fs.weight = p.weight;
    Color col = p.color.a > 0 ? p.color : C().onSurface;
    Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
    TextSize ts = cv.measure(fs, p.name);
    cv.text(fs, p.name, r.x + (r.w - ts.w) / 2, r.y + r.h / 2 + (ts.ascent - ts.descent) / 2, col);
  }
 protected:
  Vec2 onMeasure(const Constraints&) override { return {p.size, p.size}; }
};
Element Icon(std::string name, float size, Color color, float fill) {
  IconProps p; p.name = std::move(name); p.size = size; p.color = color; p.fill = fill;
  return makeElement<IconW>(p);
}

// ============================================================ Pressable
bool PressableW::onKey(const KeyEvent& e) {
  if (!enabledI_ || e.repeat || (e.key != Key::Space && e.key != Key::Enter)) return false;
  PointerEvent d; d.type = PointerEvent::Down; d.pos = bounds.center();
  onPointer(d);
  PointerEvent u; u.type = PointerEvent::Up; u.pos = bounds.center();
  onPointer(u);
  return true;
}

void PressableW::onPointer(const PointerEvent& e) {
  switch (e.type) {
    case PointerEvent::Enter: hover_ = true; break;
    case PointerEvent::Leave: hover_ = false; break;
    case PointerEvent::Down: {
      pressed_ = true; pressPos_ = e.pos;
      float mx = std::max(e.pos.x - bounds.x, bounds.right() - e.pos.x), my = std::max(e.pos.y - bounds.y, bounds.bottom() - e.pos.y);
      rippleMax_ = std::sqrt(mx * mx + my * my) + 2;
      rippleR_.snap(0); rippleR_.to(rippleMax_);
      rippleA_.snap(0.01f); rippleA_.to(1);
      break;
    }
    case PointerEvent::Up:
      if (pressed_ && bounds.contains(e.pos)) clicked();
      pressed_ = false; rippleA_.to(0);
      break;
    default: break;
  }
}

bool PressableW::tickInteraction(float dt) {
  hoverA_.to(hover_ ? 1.f : 0.f);
  pressA_.to(pressed_ ? 1.f : 0.f);
  bool m = hoverA_.step(dt);
  m |= pressA_.step(dt);
  m |= rippleR_.step(dt);
  m |= rippleA_.step(dt);
  return m;
}

void PressableW::drawStateLayer(Canvas& cv, const Rect& r, const Corners& c, ShapeStyle& s, Color content) {
  if (hoverA_.value > 0.002f) s.fill = over(s.fill, content.alpha(0.08f * hoverA_.value));
  if (rippleA_.value > 0.004f) {
    s.hasRipple = true;
    s.ripple.center = pressPos_;
    s.ripple.radius = std::max(0.f, rippleR_.value);
    s.ripple.color = content.alpha(0.10f * rippleA_.value);
  }
}

// ============================================================ Button
static float sizeHeight(BtnSize s) {
  switch (s) { case BtnSize::XS: return 32; case BtnSize::S: return 40; case BtnSize::M: return 56; case BtnSize::L: return 96; default: return 136; }
}
static float sizeIcon(BtnSize s) {
  switch (s) { case BtnSize::XS: return 20; case BtnSize::S: return 20; case BtnSize::M: return 24; case BtnSize::L: return 32; default: return 40; }
}
static float sizePad(BtnSize s) {
  switch (s) { case BtnSize::XS: return 12; case BtnSize::S: return 16; case BtnSize::M: return 24; case BtnSize::L: return 48; default: return 64; }
}
static float sizeGap(BtnSize s) {
  switch (s) { case BtnSize::XS: return 4; case BtnSize::S: return 8; case BtnSize::M: return 8; case BtnSize::L: return 12; default: return 16; }
}
static float squareRadius(BtnSize s) {
  switch (s) { case BtnSize::XS: case BtnSize::S: return shape::medium; case BtnSize::M: return shape::large; default: return shape::extraLarge; }
}
static float pressedRadius(BtnSize s) {
  switch (s) { case BtnSize::XS: case BtnSize::S: return shape::small; case BtnSize::M: return shape::medium; default: return shape::large; }
}
static TextStyle sizeText(BtnSize s) {
  Typography& t = theme().type;
  switch (s) { case BtnSize::XS: return t.labelMedium; case BtnSize::S: return t.labelLarge; case BtnSize::M: return t.titleMedium; case BtnSize::L: return t.headlineSmall; default: return t.headlineLarge; }
}
static float iconBtnWidth(BtnSize s, IconWidth w) {
  static const float tbl[5][3] = {{28, 32, 40}, {32, 40, 52}, {48, 56, 72}, {64, 96, 128}, {104, 136, 184}};
  return tbl[(int)s][(int)w];
}

float ButtonW::heightDp() const { return sizeHeight(p.size); }
float ButtonW::restRadius() const {
  bool round = !p.square;
  if (p.toggle && p.checked) round = !round;
  return round ? 1e4f : squareRadius(p.size);
}
float ButtonW::targetRadius() const {
  if (p.toggle && pressed_) return pressedRadius(p.size);
  if (!p.toggle && pressed_) return pressedRadius(p.size);
  float r = restRadius();
  return r >= 1e3f ? heightDp() / 2 : r;
}

float ButtonW::targetInner() const {
  float h = heightDp();
  if (pressed_) return pressedRadius(p.size) * 0.7f;
  if (p.toggle && p.checked) return h / 2;
  switch (p.size) { case BtnSize::XS: case BtnSize::S: return 8; case BtnSize::M: return 12; case BtnSize::L: return 16; default: return 20; }
}

ButtonW::Look ButtonW::target() const {
  ColorScheme& c = C();
  const bool icon = p.label.empty();
  Look l{TRANSPARENT, c.primary, TRANSPARENT, 0, 0};
  const bool on = p.toggle && p.checked;
  switch (p.variant) {
    case BtnVariant::Filled:
      if (p.toggle && !on) l = {icon ? c.surfaceContainerHighest : c.surfaceContainer, icon ? c.primary : c.onSurfaceVariant, TRANSPARENT, 0, 0};
      else l = {c.primary, c.onPrimary, TRANSPARENT, 0, 0};
      break;
    case BtnVariant::Tonal:
      if (on) l = {c.secondary, c.onSecondary, TRANSPARENT, 0, 0};
      else l = {c.secondaryContainer, c.onSecondaryContainer, TRANSPARENT, 0, 0};
      break;
    case BtnVariant::Elevated:
      if (on) l = {c.primary, c.onPrimary, TRANSPARENT, 0, 0};
      else l = {c.surfaceContainerLow, c.primary, TRANSPARENT, elev::l1, 0};
      break;
    case BtnVariant::Outlined:
      if (on) l = {c.inverseSurface, c.inverseOnSurface, TRANSPARENT, 0, 0};
      else l = {TRANSPARENT, c.onSurfaceVariant, c.outlineVariant, 0, 1};
      break;
    case BtnVariant::Text:
      l = {TRANSPARENT, c.primary, TRANSPARENT, 0, 0};
      if (on) l = {c.primary, c.onPrimary, TRANSPARENT, 0, 0};
      break;
    case BtnVariant::Standard:
      l = {TRANSPARENT, on ? c.primary : c.onSurfaceVariant, TRANSPARENT, 0, 0};
      break;
  }
  if (!p.enabled) {
    l.container = l.container.a > 0 ? c.onSurface.alpha(0.10f) : TRANSPARENT;
    l.content = c.onSurface.alpha(0.38f);
    l.border = l.border.a > 0 ? c.onSurface.alpha(0.12f) : TRANSPARENT;
    l.elevation = 0;
  } else if (hover_ && !pressed_) {
    if (p.variant == BtnVariant::Elevated && !on) l.elevation = elev::l2;
    else if (p.variant == BtnVariant::Filled || p.variant == BtnVariant::Tonal) l.elevation = elev::l1;
  }
  return l;
}

void ButtonW::setProps(const ButtonProps& v) {
  p = v;
  enabledI_ = p.enabled;
  if (!p.enabled) { hover_ = false; pressed_ = false; }
  Look l = target();
  if (!inited_) {
    inited_ = true;
    radius_.snap(p.pos ? heightDp() / 2 : targetRadius());
    inner_.snap(targetInner());
    elevation_.snap(l.elevation);
    container_ = AnimColor(l.container, motion::defaultEffects);
    content_ = AnimColor(l.content, motion::defaultEffects);
    border_ = AnimColor(l.border, motion::defaultEffects);
  }
}

bool ButtonW::tick(float dt) {
  bool m = tickInteraction(dt);
  Look l = target();
  radius_.to(p.pos ? (pressed_ ? pressedRadius(p.size) : heightDp() / 2) : targetRadius());
  inner_.to(targetInner());
  m |= inner_.step(dt);
  elevation_.to(pressed_ ? (p.variant == BtnVariant::Elevated ? elev::l1 : 0.f) : l.elevation);
  container_.to(l.container); content_.to(l.content); border_.to(l.border);
  m |= radius_.step(dt);
  m |= elevation_.step(dt);
  m |= container_.step(dt);
  m |= content_.step(dt);
  m |= border_.step(dt);
  return m;
}

Vec2 ButtonW::onMeasure(const Constraints& c) {
  Canvas& cv = app->canvas();
  float h = p.height > 0 ? p.height : heightDp();
  float w;
  if (p.label.empty()) w = iconBtnWidth(p.size, p.iconWidth);
  else {
    FontStyle fs = sizeText(p.size).font();
    float tw = cv.measure(fs, p.label).w;
    if (!p.sublabel.empty()) tw = std::max(tw, cv.measure(theme().type.labelMedium.font(), p.sublabel).w);
    w = sizePad(p.size) * 2 + tw;
    if (!p.icon.empty()) w += sizeIcon(p.size) + sizeGap(p.size);
    if (!p.trailingIcon.empty()) w += sizeIcon(p.size) + sizeGap(p.size);
    w = std::max(w, 48.f);
  }
  natW_ = w;
  return {w + p.extraWidth, h};
}

void ButtonW::paint(Canvas& cv) {
  Rect r = bounds.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b);
  float rad = clampf(radius_.value, 0, std::min(r.w, r.h) / 2);
  Corners cr = Corners::all(rad);
  if (p.pos) {
    float in = clampf(inner_.value, 0, std::min(r.w, r.h) / 2);
    float L = (p.pos == 1) ? rad : in, R = (p.pos == 3) ? rad : in;
    cr = Corners{L, R, R, L};
  }
  Look l = target();
  Color content = content_.get();
  cv.elevation(r, cr, elevation_.value);
  ShapeStyle s;
  s.fill = container_.get();
  s.border = border_.get();
  s.borderWidth = l.borderW;
  drawStateLayer(cv, r, cr, s, content);
  cv.rrect(r, cr, s);

  float cy = r.y + r.h / 2;
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = sizeIcon(p.size); ifs.fill = (p.toggle && p.checked) ? 1.f : 0.f; ifs.weight = 400;
  float isz = sizeIcon(p.size);
  auto drawIcon = [&](float x) {
    TextSize ts = cv.measure(ifs, p.icon);
    cv.text(ifs, p.icon, x + (isz - ts.w) / 2, cy + (ts.ascent - ts.descent) / 2, content);
  };
  if (p.label.empty()) { if (!p.icon.empty()) drawIcon(r.x + (r.w - isz) / 2); return; }
  TextStyle ts = sizeText(p.size);
  FontStyle fs = ts.font(); fs.weight = 500;
  float tw = cv.measure(fs, p.label).w;
  FontStyle sfs = theme().type.labelMedium.font();
  float sw = p.sublabel.empty() ? 0 : cv.measure(sfs, p.sublabel).w;
  float col = std::max(tw, sw);
  float total = col + (p.icon.empty() ? 0 : isz + sizeGap(p.size)) + (p.trailingIcon.empty() ? 0 : isz + sizeGap(p.size));
  float x = r.x + (r.w - total) / 2;
  if (!p.icon.empty()) { drawIcon(x); x += isz + sizeGap(p.size); }
  TextSize m = cv.measure(fs, p.label);
  float off = p.sublabel.empty() ? 0 : 9;
  cv.text(fs, p.label, x + (col - tw) / 2, cy - off + (m.ascent - m.descent) / 2, content);
  if (!p.sublabel.empty()) {
    TextSize sm = cv.measure(sfs, p.sublabel);
    cv.text(sfs, p.sublabel, x + (col - sw) / 2, cy + 11 + (sm.ascent - sm.descent) / 2, content);
  }
  if (!p.trailingIcon.empty()) {
    TextSize ts2 = cv.measure(ifs, p.trailingIcon);
    float ix = x + col + sizeGap(p.size);
    cv.text(ifs, p.trailingIcon, ix + (isz - ts2.w) / 2, cy + (ts2.ascent - ts2.descent) / 2, content);
  }
}

void ButtonW::clicked() {
  if (p.toggle) { if (p.onChange) p.onChange(!p.checked); }
  else if (p.onClick) p.onClick();
}

Element Button(std::string label, std::function<void()> onClick, BtnVariant v, BtnSize s, std::string icon) {
  ButtonProps p; p.label = std::move(label); p.onClick = std::move(onClick); p.variant = v; p.size = s; p.icon = std::move(icon);
  return makeElement<ButtonW>(p);
}
Element ToggleButton(std::string label, bool checked, std::function<void(bool)> onChange, BtnVariant v, BtnSize s, std::string icon) {
  ButtonProps p; p.label = std::move(label); p.toggle = true; p.checked = checked; p.onChange = std::move(onChange);
  p.variant = v; p.size = s; p.icon = std::move(icon);
  return makeElement<ButtonW>(p);
}
Element IconButton(std::string icon, std::function<void()> onClick, BtnVariant v, BtnSize s, IconWidth w) {
  ButtonProps p; p.icon = std::move(icon); p.onClick = std::move(onClick); p.variant = v; p.size = s; p.iconWidth = w;
  return makeElement<ButtonW>(p);
}
Element IconToggleButton(std::string icon, bool checked, std::function<void(bool)> onChange, BtnVariant v, BtnSize s, IconWidth w) {
  ButtonProps p; p.icon = std::move(icon); p.toggle = true; p.checked = checked; p.onChange = std::move(onChange);
  p.variant = v; p.size = s; p.iconWidth = w;
  return makeElement<ButtonW>(p);
}
Element ConnectedButtonGroup(std::vector<Element> buttons, float spacing) {
  size_t n = buttons.size();
  for (size_t i = 0; i < n; i++) {
    int pos = n == 1 ? 0 : (i == 0 ? 1 : (i + 1 == n ? 3 : 2));
    buttons[i] = Styled(std::move(buttons[i]), [pos](ButtonProps& p) { p.pos = pos; });
  }
  return Row(std::move(buttons), spacing, Align::Center);
}

Element SplitButton(std::string label, std::string icon, bool menuOpen, std::function<void()> onClick,
                    std::function<void()> onMenu, BtnVariant v, BtnSize s) {
  Element lead = Button(std::move(label), std::move(onClick), v, s, std::move(icon));
  Element trail = IconButton(menuOpen ? "keyboard_arrow_up" : "keyboard_arrow_down", std::move(onMenu), v, s);
  trail = Styled(std::move(trail), [](ButtonProps& p) { p.extraWidth = 12; });
  std::vector<Element> k; k.push_back(std::move(lead)); k.push_back(std::move(trail));
  return ConnectedButtonGroup(std::move(k), 2);
}

Element Styled(Element e, const std::function<void(ButtonProps&)>& f) {
  // re-wrap apply so the tweak happens on every rebuild
  auto base = e.apply;
  e.apply = [base, f](Widget& w) {
    base(w);
    auto& b = static_cast<ButtonW&>(w);
    ButtonProps np = b.p;
    f(np);
    b.setProps(np);
  };
  return e;
}

// ============================================================ Switch
void SwitchW::setProps(const SwitchProps& v) {
  p = v;
  enabledI_ = p.enabled;
  if (!inited_) {
    inited_ = true;
    pos_.snap(p.checked ? 1 : 0);
    thumb_.snap(p.checked ? 24 : (p.showIcons ? 24 : 16));
    ColorScheme& c = C();
    track_ = AnimColor(p.checked ? c.primary : c.surfaceContainerHighest, motion::defaultEffects);
    thumbC_ = AnimColor(p.checked ? c.onPrimary : c.outline, motion::defaultEffects);
    border_ = AnimColor(p.checked ? c.primary : c.outline, motion::defaultEffects);
    icon_ = AnimColor(p.checked ? c.onPrimaryContainer : c.surfaceContainerHighest, motion::defaultEffects);
  }
}
bool SwitchW::tick(float dt) {
  bool m = tickInteraction(dt);
  ColorScheme& c = C();
  bool on = p.checked;
  pos_.to(on ? 1.f : 0.f);
  thumb_.to(pressed_ ? 28.f : (on ? 24.f : (p.showIcons ? 24.f : 16.f)));
  Color tr = on ? c.primary : c.surfaceContainerHighest, th = on ? c.onPrimary : c.outline;
  Color bd = on ? c.primary : c.outline, ic = on ? c.onPrimaryContainer : c.surfaceContainerHighest;
  if (!p.enabled) { tr = on ? c.onSurface.alpha(0.12f) : c.surfaceContainerHighest.alpha(0.12f); th = on ? c.surface : c.onSurface.alpha(0.38f); bd = c.onSurface.alpha(on ? 0 : 0.12f); }
  track_.to(tr); thumbC_.to(th); border_.to(bd); icon_.to(ic);
  m |= pos_.step(dt); m |= thumb_.step(dt);
  m |= track_.step(dt); m |= thumbC_.step(dt); m |= border_.step(dt); m |= icon_.step(dt);
  return m;
}
void SwitchW::paint(Canvas& cv) {
  Rect r{bounds.x + mod.padding.l, bounds.y + mod.padding.t, 52, 32};
  float t = pos_.value;
  Color bc = border_.get();
  ShapeStyle ts; ts.fill = track_.get(); ts.border = bc; ts.borderWidth = 2.f * clampf(1 - t, 0, 1);
  cv.rrect(r, Corners::all(16), ts);
  float cx = r.x + lerpf(16.f, 36.f, t), cy = r.y + 16;
  // state layer
  Color base = p.checked ? C().primary : C().onSurface;
  float sl = std::max(0.08f * hoverA_.value, 0.10f * pressA_.value);
  if (sl > 0.002f) cv.rrect({cx - 20, cy - 20, 40, 40}, Corners::all(20), base.alpha(sl));
  float d = thumb_.value;
  cv.rrect({cx - d / 2, cy - d / 2, d, d}, Corners::all(d / 2), thumbC_.get());
  if (p.showIcons) {
    FontStyle fs; fs.font = FontId::Icons; fs.size = 16; fs.fill = 1; fs.weight = 600;
    const char* name = p.checked ? "check" : "close";
    TextSize m = cv.measure(fs, name);
    cv.text(fs, name, cx - m.w / 2, cy + (m.ascent - m.descent) / 2, icon_.get());
  }
}
Element Switch(bool checked, std::function<void(bool)> onChange, bool showIcons) {
  SwitchProps p; p.checked = checked; p.onChange = std::move(onChange); p.showIcons = showIcons;
  return makeElement<SwitchW>(p);
}

// ============================================================ Checkbox
void CheckboxW::setProps(const CheckProps& v) {
  p = v; enabledI_ = p.enabled;
  if (!inited_) { inited_ = true; on_.snap(p.checked ? 1 : 0); tick_.snap(p.checked ? 1 : 0); border_ = AnimColor(C().onSurfaceVariant, motion::defaultEffects); }
}
bool CheckboxW::tick(float dt) {
  bool m = tickInteraction(dt);
  bool onn = p.checked || p.indeterminate;
  on_.to(onn ? 1.f : 0.f); tick_.to(onn ? 1.f : 0.f);
  border_.to(p.enabled ? (onn ? C().primary : C().onSurfaceVariant) : C().onSurface.alpha(0.38f));
  m |= on_.step(dt); m |= tick_.step(dt); m |= border_.step(dt);
  return m;
}
void CheckboxW::paint(Canvas& cv) {
  Rect a{bounds.x + mod.padding.l, bounds.y + mod.padding.t, 40, 40};
  Vec2 c = a.center();
  Color base = (p.checked || p.indeterminate) ? C().primary : C().onSurface;
  float sl = std::max(0.08f * hoverA_.value, 0.10f * pressA_.value);
  if (sl > 0.002f) cv.rrect({c.x - 20, c.y - 20, 40, 40}, Corners::all(20), base.alpha(sl));
  Rect b{c.x - 9, c.y - 9, 18, 18};
  float o = clampf(on_.value, 0, 1);
  ShapeStyle s;
  Color fillC = p.enabled ? C().primary : C().onSurface.alpha(0.38f);
  s.fill = fillC.withMul(o);
  s.border = border_.get();
  s.borderWidth = 2.f * (1 - o);
  cv.rrect(b, Corners::all(2), s);
  if (tick_.value > 0.02f) {
    FontStyle fs; fs.font = FontId::Icons; fs.size = 18 * clampf(tick_.value, 0, 1.3f); fs.weight = 700; fs.fill = 0;
    const char* ic = p.indeterminate ? "remove" : "check";
    TextSize m = cv.measure(fs, ic);
    cv.text(fs, ic, c.x - m.w / 2, c.y + (m.ascent - m.descent) / 2, C().onPrimary.withMul(o));
  }
}
Element TriStateCheckbox(bool checked, bool indeterminate, std::function<void(bool)> onChange) {
  CheckProps p; p.checked = checked; p.indeterminate = indeterminate; p.onChange = std::move(onChange);
  return makeElement<CheckboxW>(p);
}
Element Checkbox(bool checked, std::function<void(bool)> onChange) {
  CheckProps p; p.checked = checked; p.onChange = std::move(onChange);
  return makeElement<CheckboxW>(p);
}

// ============================================================ Radio
void RadioW::setProps(const RadioProps& v) {
  p = v; enabledI_ = p.enabled;
  if (!inited_) { inited_ = true; on_.snap(p.selected ? 1 : 0); col_ = AnimColor(C().onSurfaceVariant, motion::defaultEffects); }
}
bool RadioW::tick(float dt) {
  bool m = tickInteraction(dt);
  on_.to(p.selected ? 1.f : 0.f);
  col_.to(p.enabled ? (p.selected ? C().primary : C().onSurfaceVariant) : C().onSurface.alpha(0.38f));
  m |= on_.step(dt); m |= col_.step(dt);
  return m;
}
void RadioW::paint(Canvas& cv) {
  Rect a{bounds.x + mod.padding.l, bounds.y + mod.padding.t, 40, 40};
  Vec2 c = a.center();
  Color base = p.selected ? C().primary : C().onSurface;
  float sl = std::max(0.08f * hoverA_.value, 0.10f * pressA_.value);
  if (sl > 0.002f) cv.rrect({c.x - 20, c.y - 20, 40, 40}, Corners::all(20), base.alpha(sl));
  ShapeStyle s; s.border = col_.get(); s.borderWidth = 2;
  cv.rrect({c.x - 10, c.y - 10, 20, 20}, Corners::all(10), s);
  float d = 10 * clampf(on_.value, 0, 1.2f);
  if (d > 0.2f) cv.rrect({c.x - d / 2, c.y - d / 2, d, d}, Corners::all(d / 2), col_.get());
}
Element RadioButton(bool selected, std::function<void()> onSelect) {
  RadioProps p; p.selected = selected; p.onSelect = std::move(onSelect);
  return makeElement<RadioW>(p);
}

// ============================================================ Surface / Card
void SurfaceW::setProps(const SurfaceProps& v) {
  p = v;
  if (!inited_) { inited_ = true; color_ = AnimColor(p.color, motion::defaultEffects); elev_.snap(p.elevation); }
}
bool SurfaceW::tick(float dt) {
  bool m = p.clickable ? tickInteraction(dt) : false;
  color_.to(p.color);
  float e = p.elevation;
  if (p.clickable && hover_ && !pressed_ && p.elevation > 0) e = p.elevation + 2;
  elev_.to(e);
  m |= color_.step(dt); m |= elev_.step(dt);
  return m;
}
Vec2 SurfaceW::onMeasure(const Constraints& c) {
  Vec2 s{0, 0};
  for (auto& k : kids) { if (k->isOverlay()) continue; Vec2 ks = k->measure(c.loosen()); s.x = std::max(s.x, ks.x); s.y = std::max(s.y, ks.y); }
  return s;
}
void SurfaceW::onPlace(Rect r) {
  for (auto& k : kids) if (!k->isOverlay()) k->place({r.x, r.y, r.w, r.h});
}
void SurfaceW::paint(Canvas& cv) {
  Corners cr = p.perCorner ? p.corners : Corners::all(p.corner);
  cv.elevation(bounds, cr, elev_.value);
  ShapeStyle s;
  s.fill = color_.get();
  s.border = p.border; s.borderWidth = p.borderWidth;
  Color content = p.content.a > 0 ? p.content : C().onSurface;
  if (p.clickable) drawStateLayer(cv, bounds, cr, s, content);
  cv.rrect(bounds, cr, s);
}
Element Surface(Color color, float corner, std::vector<Element> kids, float elevation) {
  SurfaceProps p; p.color = color; p.corner = corner; p.elevation = elevation;
  return makeElement<SurfaceW>(p, std::move(kids));
}
Element ShapedSurface(Color color, Corners corners, std::vector<Element> kids, std::function<void()> onClick) {
  SurfaceProps p; p.color = color; p.perCorner = true; p.corners = corners;
  p.clickable = (bool)onClick; p.onClick = std::move(onClick);
  return makeElement<SurfaceW>(p, std::move(kids));
}
Corners GroupCorners(int i, int n, float outer, float inner) {
  float t = i == 0 ? outer : inner, b = i == n - 1 ? outer : inner;
  return {t, t, b, b};
}
Element CenteredText(std::string s, TextStyle st, Color color) {
  TextProps p; p.text = std::move(s); p.style = st; p.color = color; p.hasColor = true; p.center = true;
  return makeElement<TextW>(p);
}
Element Card(CardKind k, std::vector<Element> kids, std::function<void()> onClick) {
  SurfaceProps p; p.corner = shape::medium;
  switch (k) {
    case CardKind::Filled: p.color = C().surfaceContainerHighest; break;
    case CardKind::Elevated: p.color = C().surfaceContainerLow; p.elevation = elev::l1; break;
    case CardKind::Outlined: p.color = C().surface; p.border = C().outlineVariant; p.borderWidth = 1; break;
  }
  p.clickable = (bool)onClick; p.onClick = std::move(onClick);
  return makeElement<SurfaceW>(p, std::move(kids));
}

}  // namespace m3
