#include "m3c.h"
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include "../m3/bars.hpp"
#include "../m3/basic.hpp"
#include "../m3/components3.hpp"
#include "../m3/containers.hpp"
#include "../m3/overlays.hpp"
#include "../m3/overlays2.hpp"
#include "../m3/pickers.hpp"
#include "../m3/refresh.hpp"
#include "../m3/shapes.hpp"
#include "../m3/textarea.hpp"
#include "../platform/platform.hpp"

using namespace m3;

struct m3_element { Element e; };
struct m3_app { std::unique_ptr<App> app; };
struct m3_painter { Canvas* cv; float ox, oy; };

namespace {

const char* S(const char* s) { return s ? s : ""; }
Color col(uint32_t c) { return {((c >> 24) & 255) / 255.f, ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f}; }
uint32_t rgba(Color c) {
  auto q = [](float v) { return (uint32_t)(clampf(v, 0, 1) * 255 + 0.5f); };
  return q(c.r) << 24 | q(c.g) << 16 | q(c.b) << 8 | q(c.a);
}
m3_element* wrap(Element e) { return new m3_element{std::move(e)}; }
Element take(m3_element* p) {
  if (!p) return Element{};
  Element e = std::move(p->e);
  delete p;
  return e;
}
std::vector<Element> takeAll(m3_element** kids, size_t n) {
  std::vector<Element> v;
  v.reserve(n);
  for (size_t i = 0; i < n; i++) v.push_back(take(kids[i]));
  return v;
}

// shared ownership of a foreign closure: `drop` runs when the last widget forgets it
struct Holder {
  m3_cb c;
  explicit Holder(m3_cb c) : c(c) {}
  ~Holder() { if (c.drop) c.drop(c.data); }
  void call(int i = 0, int j = 0, float f = 0, float g = 0, const char* s = nullptr) const {
    if (!c.call) return;
    m3_value v{i, j, f, g, s};
    c.call(c.data, &v);
  }
};
using H = std::shared_ptr<Holder>;
H hold(const m3_cb* c) { return c && (c->call || c->drop) ? std::make_shared<Holder>(*c) : nullptr; }
std::function<void()> fn0(const m3_cb* c) { H h = hold(c); if (!h) return nullptr; return [h] { h->call(); }; }
std::function<void(bool)> fnB(const m3_cb* c) { H h = hold(c); if (!h) return nullptr; return [h](bool v) { h->call(v); }; }
std::function<void(int)> fnI(const m3_cb* c) { H h = hold(c); if (!h) return nullptr; return [h](int v) { h->call(v); }; }
std::function<void(float)> fnF(const m3_cb* c) { H h = hold(c); if (!h) return nullptr; return [h](float v) { h->call(0, 0, v); }; }
std::function<void(const std::string&)> fnS(const m3_cb* c) {
  H h = hold(c);
  if (!h) return nullptr;
  return [h](const std::string& v) { h->call(0, 0, 0, 0, v.c_str()); };
}

TextStyle textStyle(int role, int emph) {
  const Typography& t = theme().type;
  const TextStyle all[] = {t.displayLarge, t.displayMedium, t.displaySmall, t.headlineLarge, t.headlineMedium, t.headlineSmall,
                           t.titleLarge, t.titleMedium, t.titleSmall, t.bodyLarge, t.bodyMedium, t.bodySmall,
                           t.labelLarge, t.labelMedium, t.labelSmall};
  TextStyle s = all[role >= 0 && role < 15 ? role : 9];
  return emph ? Typography::emphasized(s) : s;
}

Color ColorScheme::*kRoles[] = {
#define M3_ROLE(n) &ColorScheme::n,
#include "roles.inc"
#undef M3_ROLE
};
constexpr int kRoleCount = (int)(sizeof(kRoles) / sizeof(kRoles[0]));

// ---- custom drawing widget
struct CanvasData {
  void* data;
  void (*paint)(void*, m3_painter*, float, float);
  void (*drop)(void*);
  ~CanvasData() { if (drop) drop(data); }
};
struct CanvasProps { float w = 0, h = 100; std::shared_ptr<CanvasData> d; H pointer; };
class CustomW : public Widget {
 public:
  CanvasProps p;
  void setProps(const CanvasProps& v) { p = v; }
  bool interactive() const override { return p.pointer != nullptr; }
  void paint(Canvas& cv) override {
    if (!p.d || !p.d->paint) return;
    m3_painter pt{&cv, bounds.x, bounds.y};
    cv.pushClip(bounds);
    p.d->paint(p.d->data, &pt, bounds.w, bounds.h);
    cv.popClip();
  }
  void onPointer(const PointerEvent& e) override {
    if (!p.pointer) return;
    int kind;
    if (e.type == PointerEvent::Down) { down_ = true; kind = 0; }
    else if (e.type == PointerEvent::Move && down_) kind = 1;
    else if (e.type == PointerEvent::Up && down_) { down_ = false; kind = 2; }
    else return;
    p.pointer->call(kind, 0, e.pos.x - bounds.x, e.pos.y - bounds.y);
  }
 protected:
  Vec2 onMeasure(const Constraints& c) override { return c.constrain({p.w > 0 ? p.w : (c.maxW < INF ? c.maxW : 300), p.h}); }
 private:
  bool down_ = false;
};

struct Builder {
  void* data;
  m3_element* (*build)(void*, int);
  void (*drop)(void*);
  ~Builder() { if (drop) drop(data); }
};

}  // namespace

extern "C" {

// ---------------------------------------------------------------- app
m3_app* m3_app_new(const char* title, const char* app_id, int width, int height) {
  AppConfig cfg;
  cfg.title = S(title);
  if (app_id && *app_id) cfg.appId = app_id;
  if (width > 0) cfg.width = width;
  if (height > 0) cfg.height = height;
  return new m3_app{std::make_unique<App>(cfg)};
}
void m3_app_run(m3_app* a, void* data, m3_element* (*view)(void*)) {
  a->app->run([=](App&) { return take(view(data)); });
}
void m3_app_free(m3_app* a) { delete a; }
void m3_app_wake(m3_app* a) { a->app->wake(); }
void m3_app_invalidate(m3_app* a) { a->app->invalidate(); }
void m3_app_quit(m3_app* a) { a->app->quit(); }
void m3_app_size(m3_app* a, float* w, float* h) { Vec2 s = a->app->size(); *w = s.x; *h = s.y; }
void m3_app_set_clipboard(m3_app* a, const char* s) { a->app->setClipboardText(S(s)); }
char* m3_app_clipboard(m3_app* a) { return strdup(a->app->clipboardText().c_str()); }
void m3_app_set_script_hook(m3_app* a, void* data, void (*hook)(void*, const char*, const char*)) {
  a->app->scriptHook = [=](const std::string& cmd, std::istream& in) {
    std::string rest;
    std::getline(in, rest);
    hook(data, cmd.c_str(), rest.c_str());
  };
}
void m3_string_free(char* s) { std::free(s); }
void m3_open_url(const char* url) { plat::openUrl(S(url)); }

// ---------------------------------------------------------------- theme
void m3_theme_set_dark(int d) { theme().setDark(d); }
int m3_theme_is_dark(void) { return theme().dark; }
uint32_t m3_theme_color(int r) { return r >= 0 && r < kRoleCount ? rgba(theme().colors.*kRoles[r]) : 0; }
void m3_theme_set_color(int r, uint32_t c) { if (r >= 0 && r < kRoleCount) theme().colors.*kRoles[r] = col(c); }

// ---------------------------------------------------------------- modifiers
void m3_element_free(m3_element* e) { delete e; }
void m3_padding(m3_element* e, float l, float t, float r, float b) { e->e.mod.padding = {l, t, r, b}; }
void m3_width(m3_element* e, float w) { e->e.mod.width = w; }
void m3_height(m3_element* e, float h) { e->e.mod.height = h; }
void m3_fill_width(m3_element* e) { e->e.mod.fillW = true; }
void m3_fill_height(m3_element* e) { e->e.mod.fillH = true; }
void m3_flex(m3_element* e, float w) { e->e.mod.weight = w; }
void m3_align(m3_element* e, int a) { e->e.mod.hasAlign = true; e->e.mod.align = (Align)a; }
void m3_key(m3_element* e, const char* k) { e->e.key = S(k); }

// ---------------------------------------------------------------- layout
m3_element* m3_flex_box(int vertical, m3_element** kids, size_t n, float spacing, int cross, int arrange) {
  auto v = takeAll(kids, n);
  return wrap(vertical ? Column(std::move(v), spacing, (Align)cross, (Arrange)arrange) : Row(std::move(v), spacing, (Align)cross, (Arrange)arrange));
}
m3_element* m3_box(m3_element** kids, size_t n, int h, int v) { return wrap(Box(takeAll(kids, n), (Align)h, (Align)v)); }
m3_element* m3_scroll(m3_element* child, int horizontal) { return wrap(horizontal ? HScroll(take(child)) : Scroll(take(child))); }
m3_element* m3_spacer(float w, float h) { return wrap(Spacer(w, h)); }
m3_element* m3_wrap(m3_element** kids, size_t n, float s, float rs) { return wrap(Wrap(takeAll(kids, n), s, rs)); }
m3_element* m3_grid(int columns, m3_element** kids, size_t n, float s) { return wrap(Grid(columns < 1 ? 1 : columns, takeAll(kids, n), s)); }
m3_element* m3_lazy_list(int count, float item_height, void* data, m3_element* (*builder)(void*, int), void (*drop)(void*)) {
  auto b = std::shared_ptr<Builder>(new Builder{data, builder, drop});
  return wrap(LazyList(count < 0 ? 0 : count, item_height > 1 ? item_height : 1, [b](int i) { return take(b->build(b->data, i)); }));
}
m3_element* m3_expandable(int open, m3_element* content) { return wrap(Expandable(open, take(content))); }

// ---------------------------------------------------------------- content
m3_element* m3_text(const char* s, int role, int emph, uint32_t color, int centered) {
  TextStyle st = textStyle(role, emph);
  Color c = color ? col(color) : theme().colors.onSurface;
  return wrap(centered ? CenteredText(S(s), st, c) : (color ? Text(S(s), st, c) : Text(S(s), st)));
}
m3_element* m3_icon(const char* name, float size, uint32_t color, float fill) { return wrap(Icon(S(name), size, col(color), fill)); }
m3_element* m3_image(const char* path, int fit, float corner) { return wrap(ImageView(std::string(S(path)), (Fit)fit, corner)); }
m3_element* m3_shape(int shape, float size, uint32_t color, m3_element* child) {
  return wrap(ShapeBox((MaterialShape)(shape >= 0 && shape < kMaterialShapeCount ? shape : 0), size, color ? col(color) : theme().colors.primary, take(child)));
}
m3_element* m3_divider(int vertical) { return wrap(vertical ? VDivider() : Divider()); }
m3_element* m3_badged(m3_element* child, int count) { return wrap(Badged(take(child), count)); }
m3_element* m3_avatar(const char* text, float size) { return wrap(Avatar(S(text), size)); }
m3_element* m3_list_subheader(const char* text) { return wrap(ListSubheader(S(text))); }
m3_element* m3_list_item(const char* headline, const char* supporting, int selected, const m3_cb* on_click, m3_element* leading, m3_element* trailing) {
  ListItemProps p;
  p.headline = S(headline); p.supporting = S(supporting); p.selected = selected; p.onClick = fn0(on_click);
  return wrap(ListItem(p, take(leading), take(trailing)));
}

// ---------------------------------------------------------------- surfaces
m3_element* m3_surface(uint32_t color, float tl, float tr, float br, float bl, const m3_cb* on_click, m3_element* child) {
  std::vector<Element> k;
  if (child) k.push_back(take(child));
  return wrap(ShapedSurface(color ? col(color) : theme().colors.surfaceContainer, Corners{tl, tr, br, bl}, std::move(k), fn0(on_click)));
}
m3_element* m3_card(int kind, const m3_cb* on_click, m3_element* child) {
  std::vector<Element> k;
  k.push_back(take(child));
  return wrap(Card((CardKind)kind, std::move(k), fn0(on_click)));
}

// ---------------------------------------------------------------- actions
m3_element* m3_button(const m3_button_desc* d, const m3_cb* on_click) {
  Element e = d->toggle ? ToggleButton(S(d->label), d->checked, fnB(on_click), (BtnVariant)d->variant, (BtnSize)d->size, S(d->icon))
                        : Button(S(d->label), fn0(on_click), (BtnVariant)d->variant, (BtnSize)d->size, S(d->icon));
  std::string tr = S(d->trailing_icon), sub = S(d->sublabel);
  bool en = d->enabled;
  float h = d->height;
  return wrap(Styled(std::move(e), [tr, sub, en, h](ButtonProps& p) { p.trailingIcon = tr; p.sublabel = sub; p.enabled = en; p.height = h; }));
}
m3_element* m3_icon_button(const char* icon, int variant, int size, int toggle, int checked, const m3_cb* on_click) {
  if (toggle) return wrap(IconToggleButton(S(icon), checked, fnB(on_click), (BtnVariant)variant, (BtnSize)size));
  return wrap(IconButton(S(icon), fn0(on_click), (BtnVariant)variant, (BtnSize)size));
}
m3_element* m3_button_group(int connected, m3_element** buttons, size_t n) {
  auto v = takeAll(buttons, n);
  return wrap(connected ? ConnectedButtonGroup(std::move(v)) : ButtonGroup(std::move(v)));
}
m3_element* m3_split_button(const char* label, const char* icon, int menu_open, const m3_cb* on_click, const m3_cb* on_menu) {
  return wrap(SplitButton(S(label), S(icon), menu_open, fn0(on_click), fn0(on_menu)));
}
m3_element* m3_fab(const char* icon, const char* label, int size, int color, int expanded, const m3_cb* on_click) {
  if (label) return wrap(ExtendedFab(S(icon), label, fn0(on_click), expanded));
  return wrap(Fab(S(icon), fn0(on_click), (FabSize)size, (FabColor)color));
}

// ---------------------------------------------------------------- selection
m3_element* m3_switch(int checked, const m3_cb* cb) { return wrap(Switch(checked, fnB(cb))); }
m3_element* m3_checkbox(int checked, int ind, const m3_cb* cb) { return wrap(TriStateCheckbox(checked, ind, fnB(cb))); }
m3_element* m3_radio(int selected, const m3_cb* cb) { return wrap(RadioButton(selected, fn0(cb))); }
m3_element* m3_slider(float value, float min, float max, int steps, const m3_cb* cb) {
  if (!(max > min)) max = min + 1;
  return wrap(Slider(value, fnF(cb), min, max, steps < 0 ? 0 : steps));
}
m3_element* m3_range_slider(float lo, float hi, float min, float max, int steps, const m3_cb* cb) {
  H h = hold(cb);
  if (!(max > min)) max = min + 1;
  return wrap(RangeSlider(lo, hi, [h](float a, float b) { if (h) h->call(0, 0, a, b); }, min, max, steps < 0 ? 0 : steps));
}
m3_element* m3_chip(int kind, const char* label, const char* icon, int selected, const m3_cb* cb) {
  switch (kind) {
    case 1: return wrap(FilterChip(S(label), selected, fnB(cb), S(icon)));
    case 2: return wrap(InputChip(S(label), fn0(cb), S(icon)));
    case 3: return wrap(SuggestionChip(S(label), fn0(cb)));
    default: return wrap(AssistChip(S(label), fn0(cb), S(icon)));
  }
}
m3_element* m3_tabs(const m3_item* tabs, size_t n, int selected, int secondary, int scrollable, const m3_cb* cb) {
  std::vector<TabItem> v;
  for (size_t i = 0; i < n; i++) v.push_back({S(tabs[i].a), S(tabs[i].b)});
  return wrap(scrollable ? ScrollableTabs(std::move(v), selected, fnI(cb), secondary) : TabRow(std::move(v), selected, fnI(cb), secondary));
}
m3_element* m3_navigation(const m3_item* items, size_t n, int selected, int rail, const m3_cb* cb) {
  std::vector<NavItem> v;
  for (size_t i = 0; i < n; i++) v.push_back({S(items[i].a), S(items[i].b)});
  return wrap(rail ? NavigationRail(std::move(v), selected, fnI(cb)) : NavigationBar(std::move(v), selected, fnI(cb)));
}
m3_element* m3_dropdown(const char* label, const char* value, const char* const* items, size_t n, int open, const m3_cb* on_open, const m3_cb* on_select) {
  std::vector<std::string> v;
  for (size_t i = 0; i < n; i++) v.push_back(S(items[i]));
  return wrap(ExposedDropdown(S(label), S(value), std::move(v), open, fnB(on_open), fnI(on_select)));
}

// ---------------------------------------------------------------- text input
m3_element* m3_text_field(const m3_field_desc* d, const m3_cb* on_change, const m3_cb* on_submit, const m3_cb* on_trailing) {
  if (d->rows > 0) {
    Element e = TextArea(S(d->value), fnS(on_change), S(d->label), d->rows);
    std::string ph = S(d->placeholder), sup = S(d->supporting);
    bool o = d->outlined, er = d->error, en = d->enabled, ro = d->read_only;
    return wrap(Styled(std::move(e), [=](TextAreaProps& p) { p.placeholder = ph; p.supporting = sup; p.outlined = o; p.error = er; p.enabled = en; p.readOnly = ro; }));
  }
  TextFieldProps v;
  v.placeholder = S(d->placeholder); v.supporting = S(d->supporting); v.leadingIcon = S(d->leading_icon); v.trailingIcon = S(d->trailing_icon);
  v.outlined = d->outlined; v.error = d->error; v.enabled = d->enabled; v.password = d->password; v.readOnly = d->read_only;
  v.onSubmit = fn0(on_submit); v.onTrailingClick = fn0(on_trailing);
  Element e = TextField(S(d->value), fnS(on_change), S(d->label), d->outlined);
  return wrap(Styled(std::move(e), [v](TextFieldProps& p) {
    p.placeholder = v.placeholder; p.supporting = v.supporting; p.leadingIcon = v.leadingIcon; p.trailingIcon = v.trailingIcon;
    p.error = v.error; p.enabled = v.enabled; p.password = v.password; p.readOnly = v.readOnly;
    p.onSubmit = v.onSubmit; p.onTrailingClick = v.onTrailingClick;
  }));
}

// ---------------------------------------------------------------- progress
m3_element* m3_progress(int circular, float value, int wavy) { return wrap(circular ? CircularProgress(value, wavy) : LinearProgress(value, wavy)); }
m3_element* m3_loading(int contained, float size, float progress) { return wrap(LoadingIndicator(contained, size, progress)); }

m3_element* m3_table(const m3_item* columns, const float* widths, size_t ncols, int rows, void* data,
                     const char* (*cell)(void*, int, int), void (*drop)(void*), int selected, int sort_col, int sort_asc,
                     const m3_cb* on_select, const m3_cb* on_sort) {
  std::shared_ptr<void> owned(data, [drop](void* d) { if (drop) drop(d); });
  TableProps p;
  for (size_t i = 0; i < ncols; i++) p.cols.push_back({S(columns[i].a), widths[i], columns[i].flags != 0, true});
  p.rows = rows < 0 ? 0 : rows;
  p.cell = [owned, cell](int r, int c) { return std::string(S(cell(owned.get(), r, c))); };
  p.selected = selected; p.sortCol = sort_col; p.sortAsc = sort_asc;
  p.onSelect = fnI(on_select); p.onSort = fnI(on_sort);
  return wrap(DataTable(std::move(p)));
}
m3_element* m3_tree(const m3_item* nodes, const int* ids, size_t n, const int* expanded, size_t nexpanded, int selected,
                    const m3_cb* on_select, const m3_cb* on_toggle) {
  std::vector<TreeNode> roots;
  std::vector<std::vector<TreeNode>*> path{&roots};   // path[d] = the sibling list that takes a node of depth d
  for (size_t i = 0; i < n; i++) {
    size_t depth = nodes[i].flags < 0 ? 0 : (size_t)nodes[i].flags;
    if (depth >= path.size()) depth = path.size() - 1;
    path.resize(depth + 1);
    path[depth]->push_back({ids[i], S(nodes[i].a), S(nodes[i].b), {}});
    path.push_back(&path[depth]->back().children);
  }
  auto st = std::make_shared<TreeState>();
  st->expanded.insert(expanded, expanded + nexpanded);
  st->selected = selected;
  auto sel = fnI(on_select), tog = fnI(on_toggle);
  // the callbacks own the state the widgets point at
  return wrap(TreeView(roots, *st, [st, sel](int id) { if (sel) sel(id); }, nullptr, [st, tog](int id) { if (tog) tog(id); }));
}
m3_element* m3_pull_to_refresh(int refreshing, const m3_cb* on_refresh, m3_element* content) {
  return wrap(PullToRefresh(refreshing, fn0(on_refresh), take(content)));
}
m3_element* m3_accordion(const char* title, int open, const m3_cb* on_toggle, m3_element* content) {
  return wrap(Accordion(S(title), open, fn0(on_toggle), take(content)));
}
m3_element* m3_search_bar(const char* query, const char* placeholder, const m3_cb* on_change, const m3_cb* on_submit) {
  SearchProps p;
  p.query = S(query); p.placeholder = S(placeholder); p.onChange = fnS(on_change); p.onSubmit = fn0(on_submit);
  return wrap(SearchBar(std::move(p)));
}
m3_element* m3_carousel(const m3_item* items, size_t n, int kind, float height, const m3_cb* on_click) {
  std::vector<CarouselItem> v;
  for (size_t i = 0; i < n; i++)
    v.push_back({S(items[i].a), S(items[i].b), S(items[i].c), items[i].flags ? col((uint32_t)items[i].flags) : Color{0, 0, 0, 0}});
  return wrap(Carousel(std::move(v), (CarouselKind)(kind < 0 || kind > 2 ? 0 : kind), height, fnI(on_click)));
}
m3_element* m3_toolbar(m3_element** kids, size_t n, int docked, int vibrant, int vertical) {
  return wrap(docked ? DockedToolbar(takeAll(kids, n)) : FloatingToolbar(takeAll(kids, n), vibrant, vertical));
}
m3_element* m3_bottom_app_bar(const m3_item* actions, size_t n, const m3_cb* on_action, m3_element* fab) {
  auto pick = fnI(on_action);
  std::vector<BarAction> v;
  for (size_t i = 0; i < n; i++) v.push_back({S(actions[i].a), [pick, i] { if (pick) pick((int)i); }});
  return wrap(BottomAppBar(std::move(v), take(fab)));
}

// ---------------------------------------------------------------- overlays
m3_element* m3_dialog(int open, const m3_cb* dismiss, m3_element* content) { return wrap(Dialog(open, fn0(dismiss), take(content))); }
m3_element* m3_alert_dialog(int open, const char* title, const char* text, const char* confirm, const char* dismiss, const char* icon,
                            const m3_cb* on_confirm, const m3_cb* on_dismiss) {
  return wrap(AlertDialog(open, S(title), S(text), S(confirm), S(dismiss), fn0(on_confirm), fn0(on_dismiss), S(icon)));
}
m3_element* m3_bottom_sheet(int open, const m3_cb* dismiss, m3_element* content) { return wrap(BottomSheet(open, fn0(dismiss), take(content))); }
m3_element* m3_snackbar(int open, const char* text, const char* action, const m3_cb* on_action, const m3_cb* on_dismiss) {
  return wrap(Snackbar(open, S(text), S(action), fn0(on_action), fn0(on_dismiss)));
}
m3_element* m3_menu(int open, const m3_item* items, size_t n, const m3_cb* on_select, const m3_cb* on_dismiss) {
  std::vector<MenuItem> v;
  for (size_t i = 0; i < n; i++) v.push_back({S(items[i].a), S(items[i].b), S(items[i].c), !(items[i].flags & 1), (items[i].flags & 2) != 0});
  return wrap(Menu(open, std::move(v), fnI(on_select), fn0(on_dismiss)));
}
m3_element* m3_tooltip(const char* text) { return wrap(Tooltip(S(text))); }
m3_element* m3_modal_drawer(int open, const m3_cb* dismiss, m3_element* content) { return wrap(ModalDrawer(open, fn0(dismiss), take(content))); }
m3_element* m3_side_sheet(int open, const m3_cb* dismiss, m3_element* content) { return wrap(SideSheet(open, fn0(dismiss), take(content))); }

// ---------------------------------------------------------------- bars, pickers
m3_element* m3_top_app_bar(const char* title, const char* subtitle, int kind, const char* nav_icon, const m3_cb* on_nav,
                           const m3_item* actions, size_t n, const m3_cb* on_action) {
  TopBarProps p;
  p.title = S(title); p.subtitle = S(subtitle); p.kind = (BarKind)kind; p.navIcon = S(nav_icon); p.onNav = fn0(on_nav);
  H h = hold(on_action);
  for (size_t i = 0; i < n; i++) {
    int idx = (int)i;
    BarAction a;
    a.icon = S(actions[i].a);
    a.onClick = [h, idx] { if (h) h->call(idx); };
    p.actions.push_back(a);
  }
  return wrap(TopAppBar(p));
}
m3_element* m3_date_picker(int year, int month, int day, const m3_cb* on_select) {
  H h = hold(on_select);
  return wrap(DatePicker(Date{year, month, day}, [h](Date d) { if (h) h->call(d.y * 10000 + d.m * 100 + d.d); }));
}
m3_element* m3_time_picker(int hour, int minute, int is24h, const m3_cb* on_change) {
  H h = hold(on_change);
  return wrap(TimePicker(hour, minute, [h](int a, int b) { if (h) h->call(a, b); }, is24h));
}

// ---------------------------------------------------------------- custom drawing
m3_element* m3_canvas(float width, float height, void* data, void (*paint)(void*, m3_painter*, float, float), void (*drop)(void*), const m3_cb* on_pointer) {
  CanvasProps p;
  p.w = width; p.h = height; p.d = std::shared_ptr<CanvasData>(new CanvasData{data, paint, drop}); p.pointer = hold(on_pointer);
  return wrap(makeElement<CustomW>(p));
}
void m3_paint_rect(m3_painter* p, float x, float y, float w, float h, float r, uint32_t c) { p->cv->rrect({p->ox + x, p->oy + y, w, h}, Corners::all(r), col(c)); }
void m3_paint_circle(m3_painter* p, float cx, float cy, float r, uint32_t c) { m3_paint_rect(p, cx - r, cy - r, r * 2, r * 2, r, c); }
static gfx::Path polyline(const float* xy, size_t n) {
  gfx::Path path;
  if (n) path.moveTo(xy[0], xy[1]);
  for (size_t i = 1; i < n; i++) path.lineTo(xy[2 * i], xy[2 * i + 1]);
  return path;
}
void m3_paint_line(m3_painter* p, const float* xy, size_t n, float width, uint32_t c) {
  if (n < 2) return;
  PathStyle st; st.stroke = col(c); st.strokeWidth = width;
  p->cv->path(polyline(xy, n), st, p->ox, p->oy);
}
void m3_paint_polygon(m3_painter* p, const float* xy, size_t n, uint32_t c) {
  if (n < 3) return;
  gfx::Path path = polyline(xy, n);
  path.close();
  PathStyle st; st.fill = col(c);
  p->cv->path(path, st, p->ox, p->oy);
}
void m3_paint_arc(m3_painter* p, float cx, float cy, float r, float start, float sweep, float width, uint32_t c) {
  PathStyle st; st.stroke = col(c); st.strokeWidth = width;
  p->cv->arc(p->ox + cx, p->oy + cy, r, start, sweep, st);
}
void m3_paint_shape(m3_painter* p, int shape, float x, float y, float w, float h, uint32_t c) {
  if (shape < 0 || shape >= kMaterialShapeCount || w <= 0 || h <= 0) return;
  PathStyle st; st.fill = col(c);
  p->cv->path(materialShapePath((MaterialShape)shape, {0, 0, w, h}), st, p->ox + x, p->oy + y);
}
void m3_paint_text(m3_painter* p, const char* s, float x, float baseline, float size, float weight, uint32_t c) {
  FontStyle f; f.size = size; f.weight = weight;
  p->cv->text(f, S(s), p->ox + x, p->oy + baseline, col(c));
}
float m3_paint_text_width(m3_painter* p, const char* s, float size, float weight) {
  FontStyle f; f.size = size; f.weight = weight;
  return p->cv->measure(f, S(s)).w;
}

}  // extern "C"
