#include "overlays.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }
static float ease(float t) { return clampf(t, 0.f, 1.f); }

// ============================================================ Dialog
void DialogW::layoutOverlay(Rect window, Rect) {
  bounds = window;
  if (kids.empty()) return;
  Widget& k = *kids[0];
  Vec2 s = k.measure(Constraints{0, std::max(0.f, std::min(560.f, window.w - 48)) - 48, 0, std::max(0.f, window.h - 96) - 48});
  float w = std::max(s.x + 48, 280.f);
  float h = s.y + 48;
  float slide = (1 - clampf(sp_.value, 0, 1.2f)) * 24;
  box_ = {window.x + (window.w - w) / 2, window.y + (window.h - h) / 2 + slide, w, h};
  k.place({box_.x + 24, box_.y + 24, s.x, s.y});
}
void DialogW::paintOverlay(Canvas& cv) {
  float v = ease(vis_.value);
  cv.rrect(bounds, Corners::all(0), Color{0, 0, 0, 0.32f * v});
  cv.setOpacity(v);
  cv.elevation(box_, Corners::all(shape::extraLarge), elev::l3);
  cv.rrect(box_, Corners::all(shape::extraLarge), C().surfaceContainerHigh);
  for (auto& k : kids) if (!k->isOverlay()) k->paintTree(cv);
  cv.setOpacity(1);
}
void DialogW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Up && !box_.contains(e.pos) && open_ && p.onDismiss) p.onDismiss();
}
Element Dialog(bool open, std::function<void()> onDismiss, Element content) {
  std::vector<Element> k; k.push_back(std::move(content));
  return makeElement<DialogW>(DialogProps{open, std::move(onDismiss)}, std::move(k));
}
Element AlertDialog(bool open, std::string title, std::string text, std::string confirm, std::string dismiss,
                    std::function<void()> onConfirm, std::function<void()> onDismiss, std::string icon) {
  auto& T = theme().type;
  std::vector<Element> col;
  bool hasIcon = !icon.empty();
  if (hasIcon) col.push_back(Icon(icon, 24, C().secondary).align(Align::Center));
  col.push_back(Text(std::move(title), T.headlineSmall, C().onSurface).align(hasIcon ? Align::Center : Align::Start));
  col.push_back(Text(std::move(text), T.bodyMedium, C().onSurfaceVariant));
  std::vector<Element> btns;
  if (!dismiss.empty()) btns.push_back(Button(std::move(dismiss), onDismiss, BtnVariant::Text));
  if (!confirm.empty()) btns.push_back(Button(std::move(confirm), std::move(onConfirm), BtnVariant::Text));
  col.push_back(Row(std::move(btns), 8, Align::Center, Arrange::End).fillWidth().padding(Insets{0, 8, 0, 0}));
  Element content = Column(std::move(col), 16, Align::Start).width(280);
  return Dialog(open, std::move(onDismiss), std::move(content));
}

// ============================================================ Menu
void MenuW::layoutOverlay(Rect window, Rect anchor) {
  bounds = window;
  Canvas& cv = app->canvas();
  FontStyle fs = theme().type.bodyLarge.font();
  float w = 112; contentH_ = 16;
  for (auto& it : p.items) {
    float iw = 12 + 12 + cv.measure(fs, it.label).w + (it.icon.empty() ? 0 : 24 + 12) + (it.trailing.empty() ? 0 : 24 + cv.measure(theme().type.labelLarge.font(), it.trailing).w);
    w = std::max(w, iw + 8);
    contentH_ += itemH(it);
  }
  w = std::min(w, 280.f);
  if (p.atPoint) anchor = {p.point.x, p.point.y - 4, 0, 0};
  if (p.matchAnchorWidth) w = std::max(w, anchor.w);
  float x = clampf(anchor.x, window.x + 8, std::max(window.x + 8, window.right() - w - 8));
  float below = window.bottom() - anchor.bottom() - 8, above = anchor.y - window.y - 8;
  up_ = contentH_ > below && above > below;
  float y = up_ ? anchor.y - 4 - contentH_ : anchor.bottom() + 4;
  box_ = {x, std::max(window.y + 8, y), w, contentH_};
  if (!open_) hover_ = -1;
  else if (!wasOpen_) { hover_ = p.selected; }
  wasOpen_ = open_;
  if (hov_.size() != p.items.size()) hov_.assign(p.items.size(), Spring(0, motion::fastEffects, 0.005f));
  for (size_t i = 0; i < hov_.size(); i++) { hov_[i].to((int)i == hover_ ? 1.f : 0.f); hov_[i].step(1.f / 60); }
}
bool MenuW::onKey(const KeyEvent& e) {
  if (!open_ || p.items.empty()) return false;
  int n = (int)p.items.size();
  auto step = [&](int from, int dir) { int i = from; for (int k = 0; k < n; k++) { i = ((i + dir) % n + n) % n; if (!p.items[i].divider && p.items[i].enabled) return i; } return from; };
  if (e.key == Key::Down) { hover_ = step(hover_ < 0 ? -1 : hover_, 1); return true; }
  if (e.key == Key::Up) { hover_ = step(hover_ < 0 ? 0 : hover_, -1); return true; }
  if (e.key == Key::Home) { hover_ = step(-1, 1); return true; }
  if (e.key == Key::End) { hover_ = step(0, -1); return true; }
  if ((e.key == Key::Enter || e.key == Key::Space) && hover_ >= 0) {
    if (p.onSelect) p.onSelect(hover_);
    if (p.onDismiss) p.onDismiss();
    return true;
  }
  return e.key != Key::Tab ? false : (p.onDismiss ? (p.onDismiss(), true) : false);
}
int MenuW::indexAt(Vec2 pt) const {
  if (!box_.contains(pt)) return -1;
  float y = box_.y + 8;
  for (size_t i = 0; i < p.items.size(); i++) {
    float h = itemH(p.items[i]);
    if (pt.y >= y && pt.y < y + h) return p.items[i].divider ? -1 : (int)i;
    y += h;
  }
  return -1;
}
void MenuW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Move || e.type == PointerEvent::Enter) hover_ = indexAt(e.pos);
  else if (e.type == PointerEvent::Leave) hover_ = -1;
  else if (e.type == PointerEvent::Up && open_) {
    int i = indexAt(e.pos);
    if (i >= 0 && p.items[i].enabled) { if (p.onSelect) p.onSelect(i); if (p.onDismiss) p.onDismiss(); }
    else if (i < 0 && !box_.contains(e.pos) && p.onDismiss) p.onDismiss();
  }
}
void MenuW::paintOverlay(Canvas& cv) {
  float v = ease(vis_.value);
  float reveal = clampf(sp_.value, 0, 1.0f);
  float hh = std::max(8.f, box_.h * (0.55f + 0.45f * reveal));
  Rect r{box_.x, up_ ? box_.bottom() - hh : box_.y, box_.w, hh};
  cv.setOpacity(v);
  Corners cr = Corners::all(shape::large);
  cv.elevation(r, cr, elev::l2);
  cv.rrect(r, cr, C().surfaceContainerLow);
  cv.pushClip(r);
  FontStyle fs = theme().type.bodyLarge.font();
  FontStyle tfs = theme().type.labelLarge.font();
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = 24;
  float y = box_.y + 8 + (up_ ? 0 : 0) - (up_ ? 0 : (1 - reveal) * 6);
  for (size_t i = 0; i < p.items.size(); i++) {
    const MenuItem& it = p.items[i];
    float h = itemH(it);
    if (it.divider) { cv.rrect({box_.x + 12, y + 4, box_.w - 24, 1}, Corners::all(0), C().outlineVariant); y += h; continue; }
    Rect ir{box_.x + 4, y, box_.w - 8, h};
    float hv = i < hov_.size() ? hov_[i].value : 0;
    if ((int)i == p.selected) cv.rrect(ir, Corners::all(shape::medium), C().secondaryContainer);
    if (hv > 0.004f && it.enabled) cv.rrect(ir, Corners::all(shape::medium), C().onSurface.alpha(0.08f * hv));
    Color tc = it.enabled ? C().onSurface : C().onSurface.alpha(0.38f);
    Color ic = it.enabled ? C().onSurfaceVariant : C().onSurface.alpha(0.38f);
    float x = box_.x + 16, cy = y + h / 2;
    if (!it.icon.empty()) {
      TextSize m = cv.measure(ifs, it.icon);
      cv.text(ifs, it.icon, x, cy + (m.ascent - m.descent) / 2, ic);
      x += 24 + 12;
    }
    TextSize m = cv.measure(fs, it.label);
    cv.text(fs, it.label, x, cy + (m.ascent - m.descent) / 2, tc);
    if (!it.trailing.empty()) {
      TextSize tm = cv.measure(tfs, it.trailing);
      cv.text(tfs, it.trailing, box_.right() - 16 - tm.w, cy + (tm.ascent - tm.descent) / 2, ic);
    }
    y += h;
  }
  cv.popClip();
  cv.setOpacity(1);
}
Element Menu(bool open, std::vector<MenuItem> items, std::function<void(int)> onSelect, std::function<void()> onDismiss) {
  MenuProps p; p.open = open; p.items = std::move(items); p.onSelect = std::move(onSelect); p.onDismiss = std::move(onDismiss);
  return makeElement<MenuW>(p);
}

// ============================================================ Snackbar
void SnackbarW::setProps(const SnackProps& v) {
  bool was = open_;
  p = v; open_ = v.open;
  if (open_ && !was) { openedAt_ = app ? app->time() : 0; timerArmed_ = true; }
  if (!open_) timerArmed_ = false;
}
bool SnackbarW::tick(float dt) {
  bool m = OverlayBase::tick(dt);
  if (open_ && timerArmed_ && p.duration > 0 && app && app->time() - openedAt_ > p.duration) {
    timerArmed_ = false;
    if (p.onDismiss) p.onDismiss();
  }
  return m || (open_ && timerArmed_);
}
void SnackbarW::layoutOverlay(Rect window, Rect) {
  Canvas& cv = app->canvas();
  FontStyle fs = theme().type.bodyMedium.font(), afs = theme().type.labelLarge.font();
  float tw = cv.measure(fs, p.text).w;
  float aw = p.action.empty() ? 0 : cv.measure(afs, p.action).w + 24;
  float w = clampf(16 + tw + 16 + aw + (p.action.empty() ? 0 : 4), 344, std::min(672.f, window.w - 32));
  float h = 48;
  float slide = (1 - clampf(sp_.value, 0, 1.15f)) * 48;
  box_ = {window.x + (window.w - w) / 2, window.bottom() - p.bottomInset - h + slide, w, h};
  bounds = box_;
  actionR_ = p.action.empty() ? Rect{} : Rect{box_.right() - 4 - aw, box_.y + 4, aw, h - 8};
}
void SnackbarW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Up && open_ && !p.action.empty() && actionR_.contains(e.pos)) {
    if (p.onAction) p.onAction();
    if (p.onDismiss) p.onDismiss();
  }
}
void SnackbarW::paintOverlay(Canvas& cv) {
  cv.setOpacity(ease(vis_.value));
  cv.elevation(box_, Corners::all(shape::extraSmall), elev::l3);
  cv.rrect(box_, Corners::all(shape::extraSmall), C().inverseSurface);
  FontStyle fs = theme().type.bodyMedium.font(), afs = theme().type.labelLarge.font();
  TextSize m = cv.measure(fs, p.text);
  cv.text(fs, p.text, box_.x + 16, box_.y + box_.h / 2 + (m.ascent - m.descent) / 2, C().inverseOnSurface);
  if (!p.action.empty()) {
    TextSize am = cv.measure(afs, p.action);
    cv.text(afs, p.action, actionR_.x + 12, box_.y + box_.h / 2 + (am.ascent - am.descent) / 2, C().inversePrimary);
  }
  cv.setOpacity(1);
}
Element Snackbar(bool open, std::string text, std::string action, std::function<void()> onAction, std::function<void()> onDismiss, float duration) {
  SnackProps p; p.open = open; p.text = std::move(text); p.action = std::move(action);
  p.onAction = std::move(onAction); p.onDismiss = std::move(onDismiss); p.duration = duration;
  return makeElement<SnackbarW>(p);
}

// ============================================================ Tooltip
bool TooltipW::tick(float dt) {
  bool inside = false;
  if (app && parent) for (Widget* w = app->hoveredWidget(); w; w = w->parent) if (w == parent) { inside = true; break; }
  if (inside) hoverT_ += dt; else hoverT_ = 0;
  open_ = hoverT_ > 0.5f;
  bool m = OverlayBase::tick(dt);
  return m || inside;
}
void TooltipW::layoutOverlay(Rect window, Rect anchor) {
  Canvas& cv = app->canvas();
  FontStyle fs = theme().type.bodySmall.font();
  float w = cv.measure(fs, p.text).w + 16, h = 24;
  float x = clampf(anchor.x + (anchor.w - w) / 2, window.x + 4, std::max(window.x + 4, window.right() - w - 4));
  float y = anchor.bottom() + 4;
  if (y + h > window.bottom() - 4) y = anchor.y - 4 - h;
  box_ = {x, y, w, h};
  bounds = Rect{0, 0, 0, 0};   // never intercepts input
}
void TooltipW::paintOverlay(Canvas& cv) {
  cv.setOpacity(ease(vis_.value));
  cv.rrect(box_, Corners::all(shape::extraSmall), C().inverseSurface);
  FontStyle fs = theme().type.bodySmall.font();
  TextSize m = cv.measure(fs, p.text);
  cv.text(fs, p.text, box_.x + 8, box_.y + box_.h / 2 + (m.ascent - m.descent) / 2, C().inverseOnSurface);
  cv.setOpacity(1);
}
Element Tooltip(std::string text) { return makeElement<TooltipW>(TooltipProps{std::move(text)}); }

// ============================================================ Bottom sheet
void BottomSheetW::layoutOverlay(Rect window, Rect) {
  bounds = window;
  if (kids.empty()) return;
  float w = std::min(640.f, window.w);
  Vec2 s = kids[0]->measure(Constraints{w - 32, w - 32, 0, window.h * 0.9f - 22 - 32});
  float h = std::min(window.h * 0.9f, s.y + 22 + 32);
  float y = window.bottom() - h * clampf(sp_.value, 0, 1.2f);
  box_ = {window.x + (window.w - w) / 2, y, w, h + 60};
  kids[0]->place({box_.x + 16, box_.y + 22 + 8, s.x, s.y});
}
void BottomSheetW::paintOverlay(Canvas& cv) {
  float v = ease(vis_.value);
  cv.rrect(bounds, Corners::all(0), Color{0, 0, 0, 0.32f * v});
  Corners cr{shape::extraLarge, shape::extraLarge, 0, 0};
  cv.elevation(box_, cr, elev::l1);
  cv.rrect(box_, cr, C().surfaceContainerLow);
  cv.rrect({box_.x + (box_.w - 32) / 2, box_.y + 16, 32, 4}, Corners::all(2), C().onSurfaceVariant.alpha(0.4f));
  for (auto& k : kids) if (!k->isOverlay()) k->paintTree(cv);
}
void BottomSheetW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Up && open_ && !box_.contains(e.pos) && p.onDismiss) p.onDismiss();
}
Element BottomSheet(bool open, std::function<void()> onDismiss, Element content) {
  std::vector<Element> k; k.push_back(std::move(content));
  return makeElement<BottomSheetW>(SheetProps{open, std::move(onDismiss)}, std::move(k));
}

// ============================================================ FAB menu
void FabMenuW::layoutOverlay(Rect window, Rect anchor) {
  bounds = window;
  anchor_ = anchor;
  Canvas& cv = app->canvas();
  FontStyle fs = theme().type.titleMedium.font();
  rects_.clear();
  float y = anchor.y - 8;
  for (int i = 0; i < (int)p.items.size(); i++) {
    float w = 24 + 24 + 8 + cv.measure(fs, p.items[i].label).w + 24;
    float h = 56;
    y -= h;
    rects_.push_back({anchor.right() - w, y, w, h});
    y -= 4;
  }
}
bool FabMenuW::onKey(const KeyEvent&) { return false; }
int FabMenuW::indexAt(Vec2 pt) const {
  for (int i = 0; i < (int)rects_.size(); i++) if (rects_[i].contains(pt)) return i;
  return -1;
}
void FabMenuW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Move || e.type == PointerEvent::Enter) hover_ = indexAt(e.pos);
  else if (e.type == PointerEvent::Leave) hover_ = -1;
  else if (e.type == PointerEvent::Up && open_) {
    int i = indexAt(e.pos);
    if (i >= 0) { if (p.onSelect) p.onSelect(i); if (p.onDismiss) p.onDismiss(); }
    else if (!anchor_.contains(e.pos) && p.onDismiss) p.onDismiss();
  }
}
void FabMenuW::paintOverlay(Canvas& cv) {
  int n = (int)p.items.size();
  FontStyle fs = theme().type.titleMedium.font(); fs.weight = 500;
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = 24;
  for (int i = 0; i < n; i++) {
    float t = clampf(sp_.value * 1.7f - 0.7f * (n > 1 ? (float)i / (n - 1) : 0.f), 0.f, 1.15f);
    float a = ease(t) * ease(vis_.value * 2);
    if (a <= 0.01f) continue;
    Rect r = rects_[i];
    r.y += (1 - clampf(t, 0, 1)) * 24;
    cv.setOpacity(a);
    Corners cr = Corners::all(28);
    cv.elevation(r, cr, elev::l3);
    ShapeStyle s; s.fill = C().primaryContainer;
    if (i == hover_) s.fill = over(s.fill, C().onPrimaryContainer.alpha(0.08f));
    cv.rrect(r, cr, s);
    float cy = r.y + r.h / 2;
    TextSize im = cv.measure(ifs, p.items[i].icon);
    cv.text(ifs, p.items[i].icon, r.x + 24, cy + (im.ascent - im.descent) / 2, C().onPrimaryContainer);
    TextSize m = cv.measure(fs, p.items[i].label);
    cv.text(fs, p.items[i].label, r.x + 24 + 24 + 8, cy + (m.ascent - m.descent) / 2, C().onPrimaryContainer);
  }
  cv.setOpacity(1);
}
Element FabMenu(bool open, std::vector<FabMenuItem> items, std::function<void(int)> onSelect, std::function<void()> onDismiss) {
  FabMenuProps p; p.open = open; p.items = std::move(items); p.onSelect = std::move(onSelect); p.onDismiss = std::move(onDismiss);
  return makeElement<FabMenuW>(p);
}

}  // namespace m3
