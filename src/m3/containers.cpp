#include "containers.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ---------------------------------------------------------------- Splitter
Vec2 SplitW::onMeasure(const Constraints& c) {
  Vec2 s{c.maxW < INF ? c.maxW : 600, c.maxH < INF ? c.maxH : 400};
  return s;
}
Rect SplitW::handle() const {
  float pos = p.vertical ? bounds.h * ratio_ : bounds.w * ratio_;
  return p.vertical ? Rect{bounds.x, bounds.y + pos - 4, bounds.w, 8} : Rect{bounds.x + pos - 4, bounds.y, 8, bounds.h};
}
void SplitW::onPlace(Rect r) {
  if (p.ratio) ratio_ = *p.ratio;
  float total = p.vertical ? r.h : r.w;
  float lo = std::min(0.5f, p.minA / std::max(1.f, total)), hi = 1 - std::min(0.5f, p.minB / std::max(1.f, total));
  ratio_ = clampf(ratio_, lo, hi);
  float a = total * ratio_;
  if (kids.size() < 2) return;
  if (p.vertical) { kids[0]->measure(Constraints::tight(r.w, a - 0.5f)); kids[0]->place({r.x, r.y, r.w, a - 0.5f});
                    kids[1]->measure(Constraints::tight(r.w, total - a - 0.5f)); kids[1]->place({r.x, r.y + a + 0.5f, r.w, total - a - 0.5f}); }
  else { kids[0]->measure(Constraints::tight(a - 0.5f, r.h)); kids[0]->place({r.x, r.y, a - 0.5f, r.h});
         kids[1]->measure(Constraints::tight(total - a - 0.5f, r.h)); kids[1]->place({r.x + a + 0.5f, r.y, total - a - 0.5f, r.h}); }
}
Widget* SplitW::hitTest(Vec2 pt) { if (bounds.contains(pt) && handle().contains(pt)) return this; return Widget::hitTest(pt); }
void SplitW::onPointer(const PointerEvent& e) {
  Rect h = handle();
  switch (e.type) {
    case PointerEvent::Enter: hover_ = true; break;
    case PointerEvent::Leave: hover_ = false; break;
    case PointerEvent::Down: drag_ = true; break;
    case PointerEvent::Move: if (drag_) { float total = p.vertical ? bounds.h : bounds.w; float pos = p.vertical ? e.pos.y - bounds.y : e.pos.x - bounds.x; ratio_ = clampf(pos / std::max(1.f, total), 0.02f, 0.98f); if (p.ratio) *p.ratio = ratio_; } break;
    case PointerEvent::Up: drag_ = false; break;
    default: break;
  }
  (void)h;
}
void SplitW::paint(Canvas& cv) {
  Rect h = handle();
  float a = hoverA_.value;
  Color line = lerp(C().outlineVariant, C().primary, a);
  if (p.vertical) { cv.rrect({h.x, h.y + 3.5f, h.w, 1.f + a}, {}, line); cv.rrect({h.x + h.w / 2 - 16, h.y + 2, 32, 4}, Corners::all(2), C().outline.alpha(0.6f * a)); }
  else { cv.rrect({h.x + 3.5f, h.y, 1.f + a, h.h}, {}, line); cv.rrect({h.x + 2, h.y + h.h / 2 - 16, 4, 32}, Corners::all(2), C().outline.alpha(0.6f * a)); }
}
Element Splitter(Element a, Element b, float* ratio, bool vertical) {
  SplitProps p; p.vertical = vertical; p.ratio = ratio;
  std::vector<Element> k; k.push_back(std::move(a)); k.push_back(std::move(b));
  return makeElement<SplitW>(p, std::move(k));
}

// ---------------------------------------------------------------- Wrap
Vec2 WrapW::onMeasure(const Constraints& c) {
  float maxW = c.maxW < INF ? c.maxW : 600;
  pl_.assign(kids.size(), {});
  float x = 0, y = 0, rowH = 0, used = 0;
  for (size_t i = 0; i < kids.size(); i++) {
    Vec2 s = kids[i]->measure({0, maxW, 0, INF});
    if (x > 0 && x + s.x > maxW) { y += rowH + p.runSpacing; x = 0; rowH = 0; }
    pl_[i] = {{x, y}, s};
    x += s.x + p.spacing; rowH = std::max(rowH, s.y); used = std::max(used, x - p.spacing);
  }
  return {c.maxW < INF && c.minW > 0 ? std::max(used, c.minW) : used, y + rowH};
}
void WrapW::onPlace(Rect r) { for (size_t i = 0; i < kids.size() && i < pl_.size(); i++) kids[i]->place({r.x + pl_[i].pos.x, r.y + pl_[i].pos.y, pl_[i].size.x, pl_[i].size.y}); }
Element Wrap(std::vector<Element> kids, float spacing, float runSpacing) { return makeElement<WrapW>(WrapProps{spacing, runSpacing}, std::move(kids)); }

Vec2 GridW::onMeasure(const Constraints& c) {
  int cols = std::max(1, p.columns);
  float W = c.maxW < INF ? c.maxW : 600;
  cellW_ = (W - p.spacing * (cols - 1)) / cols;
  int rows = ((int)kids.size() + cols - 1) / cols;
  rowH_.assign(rows, 0);
  for (size_t i = 0; i < kids.size(); i++) { Vec2 s = kids[i]->measure({cellW_, cellW_, 0, INF}); rowH_[i / cols] = std::max(rowH_[i / cols], s.y); }
  float h = 0; for (float r : rowH_) h += r; h += p.spacing * std::max(0, rows - 1);
  return {W, h};
}
void GridW::onPlace(Rect r) {
  int cols = std::max(1, p.columns);
  float y = r.y;
  for (size_t i = 0; i < kids.size(); i++) {
    int row = (int)i / cols, col = (int)i % cols;
    if (col == 0 && row > 0) y += rowH_[row - 1] + p.spacing;
    kids[i]->place({r.x + col * (cellW_ + p.spacing), y, cellW_, rowH_[row]});
  }
}
Element Grid(int columns, std::vector<Element> kids, float spacing) { return makeElement<GridW>(GridProps{columns, spacing}, std::move(kids)); }

// ---------------------------------------------------------------- DataTable
Element DataTable(TableProps t) {
  auto sizeOf = [](Element e, const TableColumn& c) { return c.width > 0 ? std::move(e).width(c.width) : std::move(e).flex(1); };
  std::vector<Element> head;
  for (size_t i = 0; i < t.cols.size(); i++) {
    const TableColumn& col = t.cols[i];
    bool sorted = (int)i == t.sortCol;
    std::vector<Element> h;
    if (col.numeric) h.push_back(Spacer().flex(1));
    h.push_back(Text(col.title, theme().type.titleSmall, C().onSurface));
    if (sorted) h.push_back(Icon(t.sortAsc ? "arrow_upward" : "arrow_downward", 16, C().onSurfaceVariant));
    Element cell = Row(std::move(h), 4);
    cell.mod.padding = Insets{16, 0, 16, 0};
    SurfaceProps sp; sp.color = TRANSPARENT; sp.corner = 0; sp.clickable = col.sortable && (bool)t.onSort; int idx = (int)i; auto cb = t.onSort; sp.onClick = [cb, idx] { cb(idx); };
    head.push_back(sizeOf(makeElement<SurfaceW>(sp, std::vector<Element>{std::move(cell).height(56)}), col).height(56));
  }
  Element header = Row(std::move(head), 0, Align::Stretch).fillWidth().height(56);
  auto tp = std::make_shared<TableProps>(t);
  Element body = LazyList(t.rows, t.rowHeight, [tp, sizeOf](int r) {
    std::vector<Element> cells;
    for (size_t c = 0; c < tp->cols.size(); c++) {
      std::vector<Element> in;
      if (tp->cols[c].numeric) in.push_back(Spacer().flex(1));
      in.push_back(Text(tp->cell(r, (int)c), theme().type.bodyMedium, C().onSurface));
      Element cell = Row(std::move(in), 0).padding(Insets{16, 0, 16, 0});
      cells.push_back(sizeOf(Column({std::move(cell)}, 0, Align::Stretch, Arrange::Center), tp->cols[c]).fillHeight());
    }
    SurfaceProps sp; sp.color = r == tp->selected ? C().secondaryContainer : TRANSPARENT; sp.corner = 0; sp.clickable = (bool)tp->onSelect;
    auto cb = tp->onSelect; sp.onClick = [cb, r] { cb(r); };
    Element row = Row(std::move(cells), 0, Align::Center).fillWidth().fillHeight();
    return makeElement<SurfaceW>(sp, std::vector<Element>{std::move(row)});
  }, t.offset).flex(1).fillWidth();
  return Column({std::move(header), Divider(), std::move(body)}).fill();
}

// ---------------------------------------------------------------- Tree
static void flatten(const std::vector<TreeNode>& nodes, int depth, const TreeState& st, std::vector<std::pair<const TreeNode*, int>>& out) {
  for (auto& n : nodes) {
    out.push_back({&n, depth});
    if (!n.children.empty() && st.expanded.count(n.id)) flatten(n.children, depth + 1, st, out);
  }
}
Element TreeView(const std::vector<TreeNode>& roots, TreeState& st, std::function<void(int)> onSelect, float* offset, std::function<void(int)> onToggle) {
  auto rows = std::make_shared<std::vector<std::pair<TreeNode, int>>>();
  std::vector<std::pair<const TreeNode*, int>> flat;
  flatten(roots, 0, st, flat);
  for (auto& f : flat) { TreeNode copy; copy.id = f.first->id; copy.label = f.first->label; copy.icon = f.first->icon; copy.children.resize(f.first->children.size()); rows->push_back({std::move(copy), f.second}); }
  TreeState* sp = &st;
  return LazyList((int)rows->size(), 40, [rows, sp, onSelect, onToggle](int i) {
    const TreeNode& n = (*rows)[i].first; int depth = (*rows)[i].second;
    bool has = !n.children.empty(), open = sp->expanded.count(n.id) > 0, sel = sp->selected == n.id;
    std::vector<Element> row;
    row.push_back(Spacer(depth * 24.f, 1));
    if (has) { int id = n.id; row.push_back(IconButton(open ? "expand_more" : "chevron_right", [sp, id, onToggle] { if (sp->expanded.count(id)) sp->expanded.erase(id); else sp->expanded.insert(id); if (onToggle) onToggle(id); }, BtnVariant::Standard, BtnSize::XS)); }
    else row.push_back(Spacer(32, 1));
    if (!n.icon.empty()) row.push_back(Icon(n.icon, 20, C().onSurfaceVariant));
    row.push_back(Text(n.label, theme().type.bodyMedium, sel ? C().onSecondaryContainer : C().onSurface));
    SurfaceProps sprops; sprops.color = sel ? C().secondaryContainer : TRANSPARENT; sprops.corner = 20; sprops.clickable = true;
    int id = n.id; sprops.onClick = [sp, id, onSelect] { sp->selected = id; if (onSelect) onSelect(id); };
    return makeElement<SurfaceW>(sprops, std::vector<Element>{Row(std::move(row), 8).padding(Insets{4, 0, 12, 0}).fillWidth().height(40)});
  }, offset);
}

// ---------------------------------------------------------------- Accordion / labelled controls
Element Accordion(std::string title, bool open, std::function<void()> onToggle, Element content) {
  Element head = Row({Text(std::move(title), theme().type.titleMedium, C().onSurface).flex(1), Icon(open ? "expand_less" : "expand_more", 24, C().onSurfaceVariant)}, 12)
                     .padding(Insets{16, 0, 16, 0}).fillWidth().height(56);
  SurfaceProps sp; sp.color = TRANSPARENT; sp.corner = 0; sp.clickable = true; sp.onClick = std::move(onToggle);
  return Column({makeElement<SurfaceW>(sp, std::vector<Element>{std::move(head)}).fillWidth().height(56), Expandable(open, std::move(content)), Divider()}).fillWidth();
}
static Element labelled(Element control, std::string label, std::function<void()> toggle) {
  Element r = Row({std::move(control), Text(std::move(label), theme().type.bodyLarge, C().onSurface)}, 4).padding(Insets{0, 0, 16, 0});
  SurfaceProps sp; sp.color = TRANSPARENT; sp.corner = 20; sp.clickable = true; sp.onClick = std::move(toggle);
  return makeElement<SurfaceW>(sp, std::vector<Element>{std::move(r)});
}
Element CheckboxRow(std::string label, bool checked, std::function<void(bool)> onChange) {
  return labelled(Checkbox(checked, [](bool) {}), std::move(label), [checked, onChange] { if (onChange) onChange(!checked); });
}
Element SwitchRow(std::string label, bool checked, std::function<void(bool)> onChange) {
  return labelled(Switch(checked, [](bool) {}), std::move(label), [checked, onChange] { if (onChange) onChange(!checked); });
}
Element RadioRow(std::string label, bool selected, std::function<void()> onSelect) {
  return labelled(RadioButton(selected, [] {}), std::move(label), std::move(onSelect));
}

// ---------------------------------------------------------------- Title bar
class TitleBarW : public Widget {
 public:
  App* appp = nullptr; std::string title; bool maximizable = true;
  bool interactive() const override { return true; }
  void onPointer(const PointerEvent& e) override {
    if (e.type == PointerEvent::Down && appp) { if (e.clicks == 2 && maximizable) appp->window().toggleMaximize(); else appp->window().beginMove(); }
  }
  void paint(Canvas& cv) override {
    cv.rrect(bounds, {}, C().surfaceContainer);
    FontStyle f = theme().type.titleSmall.font(); TextSize m = cv.measure(f, title);
    cv.text(f, title, bounds.x + 16, bounds.y + bounds.h / 2 + (m.ascent - m.descent) / 2, C().onSurface);
  }
 protected:
  Vec2 onMeasure(const Constraints& c) override { for (auto& k : kids) k->measure(Constraints::loose(48, 48)); return {c.maxW < INF ? c.maxW : 400, 40}; }
  void onPlace(Rect r) override { float x = r.right() - 4; for (size_t i = kids.size(); i-- > 0;) { x -= 40; kids[i]->place({x, r.y, 40, 40}); } }
};
Element TitleBar(std::string title, App& app, bool maximizable) {
  Element e; e.typeId = typeKey<TitleBarW>();
  App* ap = &app;
  e.make = [] { return std::unique_ptr<Widget>(new TitleBarW()); };
  e.apply = [ap, title, maximizable](Widget& w) { auto& t = static_cast<TitleBarW&>(w); t.appp = ap; t.title = title; t.maximizable = maximizable; };
  e.kids.push_back(IconButton("remove", [ap] { ap->window().minimize(); }, BtnVariant::Standard, BtnSize::XS));
  if (maximizable) e.kids.push_back(IconButton("crop_square", [ap] { ap->window().toggleMaximize(); }, BtnVariant::Standard, BtnSize::XS));
  e.kids.push_back(IconButton("close", [ap] { ap->quit(); }, BtnVariant::Standard, BtnSize::XS));
  return std::move(e).fillWidth();
}

}  // namespace m3
