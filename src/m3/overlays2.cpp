#include "overlays2.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }
static float ease(float t) { return clampf(t, 0.f, 1.f); }

// ---------------------------------------------------------------- Popup
void PopupW::layoutOverlay(Rect window, Rect anchor) {
  bounds = window;
  if (kids.empty()) return;
  float minW = std::max(p.minWidth, p.matchWidth ? anchor.w : 0.f);
  float maxW = std::max(minW, p.matchWidth ? std::max(anchor.w, p.minWidth) : p.maxWidth);
  Vec2 s = kids[0]->measure({minW - 2 * p.padding, maxW - 2 * p.padding, 0, p.maxHeight - 2 * p.padding});
  float w = std::max(minW, s.x + 2 * p.padding), h = std::min(p.maxHeight, s.y + 2 * p.padding);
  float x = clampf(anchor.x, window.x + 8, std::max(window.x + 8, window.right() - w - 8));
  float below = window.bottom() - anchor.bottom() - 8, above = anchor.y - window.y - 8;
  up_ = h > below && above > below;
  float y = up_ ? anchor.y - 4 - h : anchor.bottom() + 4;
  box_ = {x, std::max(window.y + 8, y), w, h};
  kids[0]->place({box_.x + p.padding, box_.y + p.padding, box_.w - 2 * p.padding, box_.h - 2 * p.padding});
}
void PopupW::paintOverlay(Canvas& cv) {
  float v = ease(vis_.value), reveal = clampf(sp_.value, 0, 1.f);
  float hh = std::max(8.f, box_.h * (0.55f + 0.45f * reveal));
  Rect r{box_.x, up_ ? box_.bottom() - hh : box_.y, box_.w, hh};
  cv.setOpacity(v);
  Corners cr = Corners::all(p.corner);
  cv.elevation(r, cr, elev::l2);
  cv.rrect(r, cr, p.color.a > 0 ? p.color : C().surfaceContainer);
  cv.pushClip(r);
  for (auto& k : kids) if (!k->isOverlay()) k->paintTree(cv);
  cv.popClip();
  cv.setOpacity(1);
}
void PopupW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Up && open_ && !box_.contains(e.pos) && p.onDismiss) p.onDismiss();
}
Element Popup(PopupProps p, Element content) {
  std::vector<Element> k; k.push_back(std::move(content));
  return makeElement<PopupW>(std::move(p), std::move(k));
}

// ---------------------------------------------------------------- Exposed dropdown
Element ExposedDropdown(std::string label, std::string value, std::vector<std::string> items, bool open,
                        std::function<void(bool)> setOpen, std::function<void(int)> onSelect, bool outlined, int selected) {
  TextFieldProps tp; tp.value = std::move(value); tp.label = std::move(label); tp.outlined = outlined; tp.readOnly = true;
  tp.trailingIcon = open ? "arrow_drop_up" : "arrow_drop_down";
  tp.onPress = [setOpen, open] { setOpen(!open); };
  tp.onTrailingClick = tp.onPress;
  MenuProps mp; mp.open = open; mp.matchAnchorWidth = true; mp.selected = selected;
  for (auto& s : items) mp.items.push_back({s});
  mp.onSelect = std::move(onSelect); mp.onDismiss = [setOpen] { setOpen(false); };
  return Box({makeElement<TextFieldW>(tp).fillWidth(), makeElement<MenuW>(mp)}).width(280);
}

// ---------------------------------------------------------------- Search
Element SearchBar(SearchProps sp) {
  TextFieldProps tp; tp.value = sp.query; tp.placeholder = sp.placeholder; tp.bare = true; tp.onChange = sp.onChange; tp.onSubmit = sp.onSubmit;
  std::vector<Element> row;
  if (!sp.leading.empty()) row.push_back(Icon(sp.leading, 24, C().onSurface));
  row.push_back(makeElement<TextFieldW>(tp).flex(1));
  if (!sp.trailing.empty()) row.push_back(IconButton(sp.trailing, sp.onTrailing ? sp.onTrailing : [] {}, BtnVariant::Standard));
  else if (!sp.query.empty()) { auto cb = sp.onChange; row.push_back(IconButton("close", [cb] { if (cb) cb(""); }, BtnVariant::Standard)); }
  Element content = Row(std::move(row), 16).padding(Insets{16, 0, 8, 0}).fillWidth();
  content.mod.height = 56;
  return Surface(C().surfaceContainerHigh, 28, {std::move(content)}, elev::l1).fillWidth().height(56);
}
Element DockedSearch(SearchProps sp, bool open, std::function<void(bool)> setOpen, Element results) {
  PopupProps pp; pp.open = open; pp.matchWidth = true; pp.maxHeight = 360; pp.corner = 28; pp.color = C().surfaceContainerHigh;
  pp.onDismiss = [setOpen] { setOpen(false); };
  auto change = sp.onChange;
  sp.onChange = [change, setOpen](const std::string& s) { setOpen(true); if (change) change(s); };
  return Box({SearchBar(std::move(sp)), Popup(pp, std::move(results))}).fillWidth();
}

// ---------------------------------------------------------------- Context menu
Element ContextMenu(Element target, ContextState& st, std::vector<MenuItem> items, std::function<void(int)> onSelect) {
  Element area; area.typeId = typeKey<ContextAreaW>();
  area.make = [] { return std::unique_ptr<Widget>(new ContextAreaW()); };
  ContextState* sp = &st;
  area.apply = [sp](Widget& w) { static_cast<ContextAreaW&>(w).st = sp; };
  area.kids.push_back(std::move(target));
  MenuProps mp; mp.open = st.open; mp.items = std::move(items); mp.onSelect = std::move(onSelect); mp.atPoint = true; mp.point = st.pos;
  mp.onDismiss = [sp] { sp->open = false; };
  return Box({std::move(area), makeElement<MenuW>(mp)});
}

// ---------------------------------------------------------------- Rich tooltip
bool RichTooltipW::tick(float dt) {
  bool inside = false;
  if (app && parent) for (Widget* w = app->hoveredWidget(); w; w = w->parent) if (w == parent) { inside = true; break; }
  Vec2 pt = app ? app->pointer() : Vec2{-1, -1};
  bool overBox = open_ && box_.contains(pt);
  if (inside) { hoverT_ += dt; leaveT_ = 0; } else if (overBox) { leaveT_ = 0; } else { hoverT_ = 0; leaveT_ += dt; }
  open_ = (hoverT_ > 0.5f) || (open_ && leaveT_ < 0.25f && hoverT_ > 0);
  if (open_ && !inside && !overBox) { if (leaveT_ >= 0.25f) open_ = false; }
  bool m = OverlayBase::tick(dt);
  return m || inside || open_;
}
void RichTooltipW::layoutOverlay(Rect window, Rect anchor) {
  Canvas& cv = app->canvas();
  FontStyle tf = theme().type.titleSmall.font(), bf = theme().type.bodyMedium.font(), af = theme().type.labelLarge.font();
  float w = 280, inner = w - 32;
  // wrap body text
  std::vector<std::string> lines; std::string line, word; std::stringstream ss(p.text);
  while (ss >> word) { std::string t = line.empty() ? word : line + " " + word; if (!line.empty() && cv.measure(bf, t).w > inner) { lines.push_back(line); line = word; } else line = t; }
  if (!line.empty()) lines.push_back(line);
  float h = 12 + (p.title.empty() ? 0.f : 28.f) + lines.size() * 20.f + 12 + (p.action.empty() ? 0.f : 36.f);
  (void)tf; (void)af;
  float x = clampf(anchor.x + (anchor.w - w) / 2, window.x + 8, std::max(window.x + 8, window.right() - w - 8));
  float y = anchor.bottom() + 4;
  if (y + h > window.bottom() - 8) y = anchor.y - 4 - h;
  box_ = {x, y, w, h};
  bounds = open_ ? box_ : Rect{0, 0, 0, 0};
  lines_ = std::move(lines);
}
void RichTooltipW::paintOverlay(Canvas& cv) {
  cv.setOpacity(ease(vis_.value));
  Corners cr = Corners::all(shape::medium);
  cv.elevation(box_, cr, elev::l2);
  cv.rrect(box_, cr, C().surfaceContainer);
  FontStyle tf = theme().type.titleSmall.font(), bf = theme().type.bodyMedium.font(), af = theme().type.labelLarge.font();
  float y = box_.y + 12;
  auto put = [&](const FontStyle& f, const std::string& s, float lh, Color c) {
    TextSize m = cv.measure(f, s); cv.text(f, s, box_.x + 16, y + lh / 2 + (m.ascent - m.descent) / 2, c); y += lh;
  };
  if (!p.title.empty()) { put(tf, p.title, 28, C().onSurfaceVariant); }
  for (auto& l : lines_) put(bf, l, 20, C().onSurfaceVariant);
  if (!p.action.empty()) { y += 4; put(af, p.action, 32, C().primary); }
  cv.setOpacity(1);
}
Element RichTooltip(std::string title, std::string text, std::string action, std::function<void()> onAction) {
  return makeElement<RichTooltipW>(RichTooltipProps{std::move(title), std::move(text), std::move(action), std::move(onAction)});
}

// ---------------------------------------------------------------- Drawer / side sheet
Element DrawerContent(DrawerProps dp) {
  std::vector<Element> col;
  if (!dp.title.empty()) col.push_back(Text(dp.title, theme().type.titleSmall, C().onSurfaceVariant).padding(Insets{28, 18, 16, 18}));
  for (size_t i = 0; i < dp.items.size(); i++) {
    const DrawerItem& it = dp.items[i];
    if (it.divider) { col.push_back(Divider(28).padding(Insets{0, 6, 0, 6})); continue; }
    if (it.header) { col.push_back(Text(it.label, theme().type.titleSmall, C().onSurfaceVariant).padding(Insets{28, 14, 16, 8})); continue; }
    bool sel = (int)i == dp.selected;
    Color fg = sel ? C().onSecondaryContainer : C().onSurfaceVariant;
    std::vector<Element> row;
    if (!it.icon.empty()) row.push_back(Icon(it.icon, 24, fg));
    row.push_back(Text(it.label, theme().type.labelLarge, sel ? C().onSecondaryContainer : C().onSurfaceVariant).flex(1));
    if (!it.badge.empty()) row.push_back(Text(it.badge, theme().type.labelLarge, fg));
    SurfaceProps sp; sp.color = sel ? C().secondaryContainer : TRANSPARENT; sp.corner = 28; sp.clickable = true;
    auto cb = dp.onSelect; int idx = (int)i; sp.onClick = [cb, idx] { if (cb) cb(idx); };
    sp.content = fg;
    Element e = makeElement<SurfaceW>(sp, std::vector<Element>{Row(std::move(row), 12).padding(Insets{16, 0, 24, 0}).fillWidth().height(56)});
    col.push_back(std::move(e).fillWidth().height(56));
  }
  return Column(std::move(col), 0).fillWidth().padding(Insets{12, 12, 12, 12});
}
void SideSheetW::layoutOverlay(Rect window, Rect) {
  bounds = window;
  float w = std::min(p.width, window.w - 56);
  float vis = clampf(sp_.value, 0, 1.2f);
  float x = p.right ? window.right() - w * vis : window.x - w * (1 - vis);
  box_ = {x, window.y, w, window.h};
  if (!kids.empty()) { Vec2 s = kids[0]->measure({w, w, 0, window.h}); kids[0]->place({box_.x, box_.y, w, std::max(s.y, window.h)}); }
}
void SideSheetW::paintOverlay(Canvas& cv) {
  float v = ease(vis_.value);
  if (p.modal) cv.rrect(bounds, Corners::all(0), Color{0, 0, 0, 0.32f * v});
  Corners cr = p.right ? Corners{shape::large, 0, 0, shape::large} : Corners{0, shape::large, shape::large, 0};
  cv.elevation(box_, cr, elev::l1);
  cv.rrect(box_, cr, C().surfaceContainerLow);
  cv.pushClip(box_);
  for (auto& k : kids) if (!k->isOverlay()) k->paintTree(cv);
  cv.popClip();
}
void SideSheetW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Up && open_ && p.modal && !box_.contains(e.pos) && p.onDismiss) p.onDismiss();
}
Element ModalDrawer(bool open, std::function<void()> onDismiss, Element content, float width) {
  SideSheetProps sp; sp.open = open; sp.onDismiss = std::move(onDismiss); sp.right = false; sp.width = width;
  std::vector<Element> k; k.push_back(std::move(content));
  return makeElement<SideSheetW>(sp, std::move(k));
}
Element SideSheet(bool open, std::function<void()> onDismiss, Element content, bool right, float width) {
  SideSheetProps sp; sp.open = open; sp.onDismiss = std::move(onDismiss); sp.right = right; sp.width = width;
  std::vector<Element> k; k.push_back(std::move(content));
  return makeElement<SideSheetW>(sp, std::move(k));
}

}  // namespace m3
