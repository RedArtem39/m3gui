#include "components3.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ============================================================ Chips
void ChipW::setProps(const ChipProps& v) {
  p = v; enabledI_ = v.enabled;
  if (!inited_) {
    inited_ = true;
    lead_.snap(hasLead() ? 1 : 0);
    ColorScheme& c = C();
    cont_ = AnimColor(TRANSPARENT, motion::defaultEffects);
    border_ = AnimColor(c.outlineVariant, motion::defaultEffects);
    label_ = AnimColor(c.onSurfaceVariant, motion::defaultEffects);
    icon_ = AnimColor(c.primary, motion::defaultEffects);
    bool sel = p.selected;
    if (sel) cont_.snap(c.secondaryContainer);
  }
}
bool ChipW::tick(float dt) {
  bool m = tickInteraction(dt);
  ColorScheme& c = C();
  Color cont = TRANSPARENT, border = c.outlineVariant, label = c.onSurfaceVariant, icon = c.primary;
  if (p.kind == ChipKind::Assist || p.kind == ChipKind::Suggestion) label = c.onSurface;
  if (p.kind == ChipKind::Input) icon = c.onSurfaceVariant;
  if (p.kind == ChipKind::Suggestion) icon = c.primary;
  if (p.elevated && !p.selected) { cont = c.surfaceContainerLow; border = TRANSPARENT; }
  if (p.selected) { cont = c.secondaryContainer; border = TRANSPARENT; label = c.onSecondaryContainer; icon = c.onSecondaryContainer; }
  if (!p.enabled) { label = c.onSurface.alpha(0.38f); icon = c.onSurface.alpha(0.38f); border = c.onSurface.alpha(0.12f); if (cont.a > 0) cont = c.onSurface.alpha(0.12f); }
  cont_.to(cont); border_.to(border); label_.to(label); icon_.to(icon);
  lead_.to(hasLead() ? 1.f : 0.f);
  elev_.to(p.elevated && !p.selected ? (hover_ ? elev::l2 : elev::l1) : (p.selected && hover_ ? elev::l1 : 0.f));
  m |= cont_.step(dt); m |= border_.step(dt); m |= label_.step(dt); m |= icon_.step(dt);
  m |= lead_.step(dt); m |= elev_.step(dt);
  return m;
}
Vec2 ChipW::onMeasure(const Constraints& c) {
  Canvas& cv = app->canvas();
  FontStyle fs = theme().type.labelLarge.font();
  float w = cv.measure(fs, p.label).w;
  float l = clampf(lead_.value, 0, 1);
  w += 16 + 16;                       // padding
  w += l * (18 + 8) - l * 8;          // leading icon gets 8 padding instead of 16
  if (p.kind == ChipKind::Input) w += 18 + 8 - 8;
  return {std::ceil(w), 32};
}
void ChipW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Down || e.type == PointerEvent::Move || e.type == PointerEvent::Enter)
    onTrail_ = p.kind == ChipKind::Input && e.pos.x > bounds.right() - 30;
  PressableW::onPointer(e);
}
void ChipW::clicked() {
  if (onTrail_ && p.onTrailing) { p.onTrailing(); return; }
  if (p.onClick) p.onClick();
}
void ChipW::paint(Canvas& cv) {
  Rect r = bounds;
  Corners cr = Corners::all(shape::small);
  cv.elevation(r, cr, elev_.value);
  ShapeStyle s; s.fill = cont_.get(); s.border = border_.get(); s.borderWidth = s.border.a > 0.01f ? 1.f : 0.f;
  drawStateLayer(cv, r, cr, s, p.selected ? C().onSecondaryContainer : C().onSurfaceVariant);
  cv.rrect(r, cr, s);
  float cy = r.y + 16, l = clampf(lead_.value, 0, 1);
  float x = r.x + lerpf(16.f, 8.f, l);
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = 18; ifs.weight = 400;
  if (l > 0.02f) {
    bool check = p.kind == ChipKind::Filter && p.selected;
    std::string nm = check ? "check" : p.icon;
    ifs.fill = check ? 0.f : 0.f;
    if (check && !p.icon.empty()) ifs.weight = 600;
    TextSize m = cv.measure(ifs, nm);
    cv.text(ifs, nm, x, cy + (m.ascent - m.descent) / 2, icon_.get().withMul(l));
    x += l * (18 + 8);
  }
  FontStyle fs = theme().type.labelLarge.font();
  TextSize m = cv.measure(fs, p.label);
  cv.text(fs, p.label, x, cy + (m.ascent - m.descent) / 2, label_.get());
  if (p.kind == ChipKind::Input) {
    TextSize cm = cv.measure(ifs, "close");
    cv.text(ifs, "close", r.right() - 8 - 18 + 0, cy + (cm.ascent - cm.descent) / 2, icon_.get());
  }
}
Element AssistChip(std::string label, std::function<void()> onClick, std::string icon) {
  ChipProps p; p.label = std::move(label); p.onClick = std::move(onClick); p.icon = std::move(icon); p.kind = ChipKind::Assist;
  return makeElement<ChipW>(p);
}
Element FilterChip(std::string label, bool selected, std::function<void(bool)> onChange, std::string icon) {
  ChipProps p; p.label = std::move(label); p.kind = ChipKind::Filter; p.selected = selected; p.icon = std::move(icon);
  p.onClick = [selected, f = std::move(onChange)] { if (f) f(!selected); };
  return makeElement<ChipW>(p);
}
Element InputChip(std::string label, std::function<void()> onClose, std::string icon) {
  ChipProps p; p.label = std::move(label); p.kind = ChipKind::Input; p.icon = std::move(icon); p.onTrailing = std::move(onClose);
  return makeElement<ChipW>(p);
}
Element SuggestionChip(std::string label, std::function<void()> onClick) {
  ChipProps p; p.label = std::move(label); p.kind = ChipKind::Suggestion; p.onClick = std::move(onClick);
  return makeElement<ChipW>(p);
}

// ============================================================ Tabs
void TabRowW::setProps(const TabsProps& v) {
  p = v;
  col_.resize(p.tabs.size());
  if (!inited_) {
    inited_ = true;
    for (size_t i = 0; i < col_.size(); i++) col_[i] = AnimColor((int)i == p.selected ? C().primary : C().onSurfaceVariant, motion::defaultEffects);
  }
}
Vec2 TabRowW::onMeasure(const Constraints& c) {
  Canvas& cv = app->canvas();
  FontStyle fs = theme().type.titleSmall.font();
  size_t n = p.tabs.size();
  w_.assign(n, 0); labelW_.assign(n, 0);
  bool icons = false;
  float sum = 0;
  for (size_t i = 0; i < n; i++) {
    labelW_[i] = cv.measure(fs, p.tabs[i].label).w;
    if (!p.tabs[i].icon.empty()) icons = true;
    w_[i] = std::max(90.f, labelW_[i] + 32);
    sum += w_[i];
  }
  float W = c.maxW < INF ? c.maxW : sum;
  if (!p.scrollable && c.maxW < INF && n > 0) { for (auto& w : w_) w = W / n; sum = W; }
  if (p.scrollable) W = sum;
  total_ = sum;
  return {W, icons ? 64.f : 48.f};
}
int TabRowW::indexAt(float x) const {
  float px = bounds.x;
  for (size_t i = 0; i < w_.size(); i++) { if (x >= px && x < px + w_[i]) return (int)i; px += w_[i]; }
  return -1;
}
void TabRowW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Leave) hoverIdx_ = -1;
  else if (e.type == PointerEvent::Move || e.type == PointerEvent::Enter) hoverIdx_ = indexAt(e.pos.x);
  if (e.type == PointerEvent::Down) pressIdx_ = indexAt(e.pos.x);
  if (e.type == PointerEvent::Up && indexAt(e.pos.x) != pressIdx_) pressIdx_ = -1;
  PressableW::onPointer(e);
}
bool TabRowW::tick(float dt) {
  bool m = tickInteraction(dt);
  float x = 0;
  for (int i = 0; i < (int)w_.size(); i++) {
    if (i == p.selected) {
      float iw = p.secondary ? w_[i] : std::max(24.f, labelW_[i]);
      indX_.to(x + (w_[i] - iw) / 2); indW_.to(iw);
      if (!inited_) { indX_.snap(indX_.target); indW_.snap(indW_.target); }
    }
    x += w_[i];
  }
  for (int i = 0; i < (int)col_.size(); i++) {
    col_[i].to(i == p.selected ? C().primary : C().onSurfaceVariant);
    m |= col_[i].step(dt);
  }
  m |= indX_.step(dt); m |= indW_.step(dt);
  return m;
}
void TabRowW::paint(Canvas& cv) {
  ColorScheme& c = C();
  float H = bounds.h;
  cv.rrect({bounds.x, bounds.bottom() - 1, bounds.w, 1}, Corners::all(0), c.outlineVariant);
  float x = bounds.x;
  FontStyle fs = theme().type.titleSmall.font();
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = 24;
  for (int i = 0; i < (int)w_.size(); i++) {
    Rect tr{x, bounds.y, w_[i], H - 1};
    if (i == hoverIdx_ || (pressed_ && i == pressIdx_)) {
      ShapeStyle s; if (i == hoverIdx_) s.fill = c.onSurface.alpha(0.08f * hoverA_.value);
      if (pressed_ && i == pressIdx_ && rippleA_.value > 0.004f) {
        s.hasRipple = true; s.ripple.center = pressPos_; s.ripple.radius = std::max(0.f, rippleR_.value); s.ripple.color = c.onSurface.alpha(0.10f * rippleA_.value);
      }
      cv.rrect(tr, Corners::all(0), s);
    }
    Color col = i < (int)col_.size() ? col_[i].get() : c.onSurfaceVariant;
    float cy = tr.y + tr.h / 2;
    TextSize m = cv.measure(fs, p.tabs[i].label);
    if (!p.tabs[i].icon.empty()) {
      TextSize im = cv.measure(ifs, p.tabs[i].icon);
      cv.text(ifs, p.tabs[i].icon, tr.x + (tr.w - im.w) / 2, tr.y + 8 + 12 + (im.ascent - im.descent) / 2, col);
      cv.text(fs, p.tabs[i].label, tr.x + (tr.w - m.w) / 2, tr.y + 8 + 24 + 6 + 10 + (m.ascent - m.descent) / 2, col);
    } else {
      cv.text(fs, p.tabs[i].label, tr.x + (tr.w - m.w) / 2, cy + (m.ascent - m.descent) / 2, col);
    }
    x += w_[i];
  }
  float ih = p.secondary ? 2.f : 3.f;
  cv.rrect({bounds.x + indX_.value, bounds.bottom() - 1 - ih, std::max(0.f, indW_.value), ih},
           p.secondary ? Corners::all(0) : Corners{ih, ih, 0, 0}, c.primary);
}
Element ScrollableTabs(std::vector<TabItem> tabs, int selected, std::function<void(int)> onSelect, bool secondary) {
  TabsProps p; p.tabs = std::move(tabs); p.selected = selected; p.onSelect = std::move(onSelect); p.secondary = secondary; p.scrollable = true;
  return HScroll(makeElement<TabRowW>(p)).fillWidth();
}
Element TabRow(std::vector<TabItem> tabs, int selected, std::function<void(int)> onSelect, bool secondary) {
  TabsProps p; p.tabs = std::move(tabs); p.selected = selected; p.onSelect = std::move(onSelect); p.secondary = secondary;
  return makeElement<TabRowW>(p);
}

// ============================================================ Navigation bar / rail
void NavW::setProps(const NavProps& v) {
  p = v;
  size_t n = p.items.size();
  if (sel_.size() != n) { sel_.assign(n, Spring(0, motion::fastSpatial, 0.005f)); hov_.assign(n, Spring(0, motion::fastEffects, 0.005f)); inited_ = false; }
  if (!inited_) { inited_ = true; for (size_t i = 0; i < n; i++) sel_[i].snap((int)i == p.selected ? 1 : 0); }
}
Vec2 NavW::onMeasure(const Constraints& c) {
  if (p.rail) return {96, c.maxH < INF ? c.maxH : 400};
  return {c.maxW < INF ? c.maxW : 360, 64};
}
Rect NavW::itemRect(int i) const {
  size_t n = p.items.size();
  if (p.rail) return {bounds.x, bounds.y + 44 + i * (64 + 12), bounds.w, 64};
  float w = bounds.w / std::max<size_t>(1, n);
  return {bounds.x + w * i, bounds.y, w, bounds.h};
}
int NavW::indexAt(Vec2 pt) const {
  for (int i = 0; i < (int)p.items.size(); i++) if (itemRect(i).contains(pt)) return i;
  return -1;
}
void NavW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Leave) hoverIdx_ = -1;
  else if (e.type == PointerEvent::Move || e.type == PointerEvent::Enter) hoverIdx_ = indexAt(e.pos);
  if (e.type == PointerEvent::Down) pressIdx_ = indexAt(e.pos);
  if (e.type == PointerEvent::Up && indexAt(e.pos) != pressIdx_) pressIdx_ = -1;
  PressableW::onPointer(e);
}
bool NavW::tick(float dt) {
  bool m = tickInteraction(dt);
  for (int i = 0; i < (int)sel_.size(); i++) {
    sel_[i].to(i == p.selected ? 1.f : 0.f);
    hov_[i].to(i == hoverIdx_ ? 1.f : 0.f);
    m |= sel_[i].step(dt); m |= hov_[i].step(dt);
  }
  return m;
}
void NavW::paint(Canvas& cv) {
  ColorScheme& c = C();
  if (!p.rail) cv.rrect(bounds, Corners::all(0), c.surfaceContainer);
  else cv.rrect(bounds, Corners::all(0), c.surface);
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = 24;
  FontStyle lfs = theme().type.labelMedium.font();
  for (int i = 0; i < (int)p.items.size(); i++) {
    Rect ir = itemRect(i);
    float s = sel_[i].value;
    float top = ir.y + (p.rail ? 0 : 6);
    Rect pill{ir.x + (ir.w - 56) / 2, top, 56, 32};
    float pw = 56 * clampf(s, 0, 1.15f);
    Rect grow{pill.x + (56 - pw) / 2, pill.y, std::max(0.f, pw), 32};
    Color base = lerp(TRANSPARENT, c.secondaryContainer, clampf(s, 0, 1));
    ShapeStyle st; st.fill = base;
    if (hov_[i].value > 0.004f) {
      st.fill = over(st.fill.a > 0 ? st.fill : TRANSPARENT, c.onSurface.alpha(0.08f * hov_[i].value));
      grow = pill;  // hover layer uses the full pill even when unselected
      if (s > 0.01f) st.fill = over(c.secondaryContainer.alpha(clampf(s, 0, 1)), c.onSurface.alpha(0.08f * hov_[i].value));
    }
    if (pressed_ && i == pressIdx_ && rippleA_.value > 0.004f) {
      st.hasRipple = true; st.ripple.center = pressPos_; st.ripple.radius = std::max(0.f, rippleR_.value);
      st.ripple.color = c.onSurface.alpha(0.10f * rippleA_.value);
      grow = pill;
    }
    cv.rrect(grow, Corners::all(16), st);
    Color ic = lerp(c.onSurfaceVariant, c.onSecondaryContainer, clampf(s, 0, 1));
    Color lc = lerp(c.onSurfaceVariant, c.onSurface, clampf(s, 0, 1));
    ifs.fill = s > 0.5f ? 1.f : 0.f;
    TextSize im = cv.measure(ifs, p.items[i].icon);
    cv.text(ifs, p.items[i].icon, pill.x + (56 - im.w) / 2, pill.y + 16 + (im.ascent - im.descent) / 2, ic);
    lfs.weight = s > 0.5f ? 700.f : 500.f;
    TextSize lm = cv.measure(lfs, p.items[i].label);
    cv.text(lfs, p.items[i].label, ir.x + (ir.w - lm.w) / 2, pill.y + 32 + 4 + 8 + (lm.ascent - lm.descent) / 2, lc);
  }
}
Element NavigationBar(std::vector<NavItem> items, int selected, std::function<void(int)> onSelect) {
  NavProps p; p.items = std::move(items); p.selected = selected; p.onSelect = std::move(onSelect);
  return makeElement<NavW>(p);
}
Element NavigationRail(std::vector<NavItem> items, int selected, std::function<void(int)> onSelect) {
  NavProps p; p.items = std::move(items); p.selected = selected; p.onSelect = std::move(onSelect); p.rail = true;
  return makeElement<NavW>(p);
}

}  // namespace m3
