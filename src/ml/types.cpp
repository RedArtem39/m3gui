#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "../core/app.hpp"
#include "../m3/basic.hpp"
#include "../m3/bars.hpp"
#include "../m3/components2.hpp"
#include "../m3/components3.hpp"
#include "../m3/overlays.hpp"
#include "../m3/overlays2.hpp"
#include "../m3/textarea.hpp"
#include "../m3/textfield.hpp"
#include "../m3/theme.hpp"
#include "../platform/platform.hpp"
#include "view.hpp"

namespace m3ml {

using js::Value;
using js::Interp;
using m3::BtnVariant;

// ------------------------------------------------------------------ small helpers
static Value num(double d) { return Value::num(d); }

static std::string resolvePath(Runtime& rt, const std::string& src) {
  std::string s = src;
  if (s.compare(0, 7, "file://") == 0) s = s.substr(7);
  else if (s.compare(0, 5, "qrc:/") == 0) s = s.substr(5);
  if (!s.empty() && s[0] != '/' && !(s.size() > 1 && s[1] == ':')) s = rt.baseDir + "/" + s;
  return s;
}

struct ScrollState { float off = 0; };
template <class T> static T* auxOf(MObj& o) {
  if (!o.aux) o.aux = std::make_shared<T>();
  return static_cast<T*>(o.aux.get());
}

static m3::TextStyle textStyleOf(MObj& o) {
  m3::TextStyle st;
  float px = (float)o.num("font.pixelSize", 0);
  if (px <= 0) { float pt = (float)o.num("font.pointSize", 0); px = pt > 0 ? pt * 4.f / 3.f : 16.f; }
  st.size = px; st.lineHeight = std::round(px * 1.4f);
  float lh = (float)o.num("lineHeight", 1);
  if (lh > 0 && lh != 1 && !o.boolean("\x01lhFixed")) st.lineHeight = std::round(px * 1.4f * lh);
  st.weight = o.boolean("font.bold") ? 700.f : (float)o.num("font.weight", 400);
  if (st.weight < 100) st.weight = 400;
  st.tracking = (float)o.num("font.letterSpacing", 0);
  return st;
}

// ---------------------------------------------------------------- model handling (Repeater / ListView / Loader)
struct RepState {
  std::vector<MObj*> items;
  std::vector<MObj*> locals;
  MObj* lastModelObj = nullptr; js::Obj* lastArray = nullptr; size_t lastCount = (size_t)-1; MObj* lastDelegate = nullptr; double lastNum = -1;
};

static MObj* modelObjOf(const Value& v) { return v.isObj() ? dynamic_cast<MObj*>(v.o) : nullptr; }

// rows of a model: numbers produce indexes, arrays their elements, ListModel its rows
static size_t modelRows(Runtime& rt, const Value& model, std::vector<Value>* rows) {
  if (model.isNum()) { size_t n = model.n > 0 ? (size_t)model.n : 0; if (rows) for (size_t i = 0; i < n; i++) rows->push_back(num((double)i)); return n; }
  if (model.isObj()) {
    if (model.o->kind == js::Kind::Array) { auto* a = static_cast<js::ArrayObj*>(model.o); if (rows) *rows = a->el; return a->el.size(); }
    if (MObj* m = modelObjOf(model)) {
      Value r = m->get("\x01rows");
      if (r.isObj() && r.o->kind == js::Kind::Array) { auto* a = static_cast<js::ArrayObj*>(r.o); if (rows) *rows = a->el; return a->el.size(); }
    }
  }
  (void)rt;
  return 0;
}

static void fillLocals(Runtime& rt, MObj* lo, size_t index, const Value& row) {
  lo->set("index", num((double)index), true);
  lo->set("modelData", row, true);
  if (row.isObj() && row.o->kind != js::Kind::Array && row.o->kind != js::Kind::Func) {
    if (auto* mo = dynamic_cast<MObj*>(row.o)) { (void)mo; return; }
    for (auto& k : rt.I.keysOf(row.o)) lo->set(k, rt.I.get(row, k), true);
  }
}

void syncRepeater(Runtime& rt, MObj& rep) {
  RepState* st = auxOf<RepState>(rep);
  Value model = rep.get("model"), deleg = rep.get("delegate");
  MObj* comp = modelObjOf(deleg);
  std::vector<Value> rows; size_t count = modelRows(rt, model, &rows);
  if (getenv("M3ML_DEBUG")) fprintf(stderr, "sync rep: count=%zu comp=%p model.obj=%d\n", count, (void*)comp, (int)model.isObj());
  MObj* mo = modelObjOf(model);
  js::Obj* arr = (model.isObj() && model.o->kind == js::Kind::Array) ? model.o : nullptr;
  bool rebuild = st->items.size() != count || comp != st->lastDelegate || (mo && mo != st->lastModelObj) || (arr && arr != st->lastArray) || (model.isNum() && model.n != st->lastNum) || (!model.isNum() && !mo && !arr && st->lastCount != count);
  if (rebuild) {
    for (auto* it : st->items) rt.destroy(it);
    for (auto* lo : st->locals) rt.destroy(lo);
    st->items.clear(); st->locals.clear();
    if (comp && comp->def) {
      MObj* parent = rep.parentObj;
      for (size_t i = 0; i < count; i++) {
        MObj* lo = rt.createType("QtObject", rep.defCtx, nullptr);
        lo->completed = true;
        fillLocals(rt, lo, i, rows[i]);
        MObj* item = rt.instantiateComponent(comp, parent, lo, Value(), true);
        st->locals.push_back(lo); st->items.push_back(item);
      }
    }
    st->lastModelObj = mo; st->lastArray = arr; st->lastCount = count; st->lastDelegate = comp; st->lastNum = model.isNum() ? model.n : -1;
    rep.set("count", num((double)count), true);
    if (mo) mo->auxNum[2] = mo->auxNum[1];
    rt.flush();
    return;
  }
  for (size_t i = 0; i < st->locals.size() && i < rows.size(); i++) fillLocals(rt, st->locals[i], i, rows[i]);
}

std::vector<MObj*> visualKids(Runtime& rt, MObj& o) {
  std::vector<MObj*> out;
  for (MObj* k : o.kids) {
    if (k->dead) continue;
    if (k->type->name == "Repeater") {
      syncRepeater(rt, *k);
      for (MObj* it : auxOf<RepState>(*k)->items) if (it && !it->dead && it->boolean("visible", true)) out.push_back(it);
      continue;
    }
    if (!k->type->visual) continue;
    if (!k->boolean("visible", true)) continue;
    out.push_back(k);
  }
  return out;
}

// ---------------------------------------------------------------- generic element assembly
static float optNum(MObj& o, const char* name, float dflt) { return o.isSet(name) ? (float)o.num(name, dflt) : dflt; }

static void anchorRef(Runtime& rt, MObj& parent, const std::vector<MObj*>& sibs, MObj& c, const char* prop, AnchorRef& ref) {
  Value v = c.get(prop);
  if (!v.isObj()) return;
  Value item = rt.I.get(v, "\x01item"), edge = rt.I.get(v, "\x01" "edge");
  MObj* t = modelObjOf(item);
  if (!t || !edge.isNum()) return;
  ref.edge = (int)edge.n;
  if (t == &parent) { ref.kind = 1; return; }
  for (size_t i = 0; i < sibs.size(); i++) if (sibs[i] == t) { ref.kind = 2; ref.idx = (int)i; return; }
}

ChildInfo childInfo(Runtime& rt, MObj& c, MObj& parent, const std::vector<MObj*>& sibs) {
  ChildInfo ci; ci.obj = &c;
  ci.hasX = c.isSet("x"); ci.hasY = c.isSet("y");
  ci.x = (float)c.num("x"); ci.y = (float)c.num("y");
  if (c.isSet("width")) ci.w = (float)c.num("width");
  if (c.isSet("height")) ci.h = (float)c.num("height");
  float margins = (float)c.num("anchors.margins", 0);
  auto margin = [&](const char* nm, float& dst) { dst = c.isSet(nm) ? (float)c.num(nm) : margins; };
  margin("anchors.leftMargin", ci.m[E_LEFT]); margin("anchors.rightMargin", ci.m[E_RIGHT]);
  margin("anchors.topMargin", ci.m[E_TOP]); margin("anchors.bottomMargin", ci.m[E_BOTTOM]);
  ci.m[E_HCENTER] = (float)c.num("anchors.horizontalCenterOffset"); ci.m[E_VCENTER] = (float)c.num("anchors.verticalCenterOffset");
  auto target = [&](const char* prop, bool& flag, int& kind, int& idx) {
    Value v = c.get(prop); MObj* t = modelObjOf(v);
    if (!t) return;
    flag = true; kind = 1; idx = -1;
    if (t == &parent) return;
    for (size_t i = 0; i < sibs.size(); i++) if (sibs[i] == t) { kind = 2; idx = (int)i; return; }
  };
  target("anchors.fill", ci.fill, ci.fillTarget, ci.fillIdx);
  target("anchors.centerIn", ci.centerIn, ci.centerTarget, ci.centerIdx);
  anchorRef(rt, parent, sibs, c, "anchors.left", ci.a[E_LEFT]); anchorRef(rt, parent, sibs, c, "anchors.right", ci.a[E_RIGHT]);
  anchorRef(rt, parent, sibs, c, "anchors.top", ci.a[E_TOP]); anchorRef(rt, parent, sibs, c, "anchors.bottom", ci.a[E_BOTTOM]);
  anchorRef(rt, parent, sibs, c, "anchors.horizontalCenter", ci.a[E_HCENTER]); anchorRef(rt, parent, sibs, c, "anchors.verticalCenter", ci.a[E_VCENTER]);
  ci.fillW = c.boolean("Layout.fillWidth"); ci.fillH = c.boolean("Layout.fillHeight");
  ci.prefW = optNum(c, "Layout.preferredWidth", -1); ci.prefH = optNum(c, "Layout.preferredHeight", -1);
  ci.minW = optNum(c, "Layout.minimumWidth", 0); ci.minH = optNum(c, "Layout.minimumHeight", 0);
  ci.maxW = optNum(c, "Layout.maximumWidth", kInf); ci.maxH = optNum(c, "Layout.maximumHeight", kInf);
  if (ci.prefW < 0 && ci.w >= 0 && parent.type->name.find("Layout") != std::string::npos) ci.prefW = ci.w;
  if (ci.prefH < 0 && ci.h >= 0 && parent.type->name.find("Layout") != std::string::npos) ci.prefH = ci.h;
  ci.align = (int)c.num("Layout.alignment", 0);
  float lm = (float)c.num("Layout.margins", 0);
  ci.lm = c.isSet("Layout.leftMargin") ? (float)c.num("Layout.leftMargin") : lm; ci.rm = c.isSet("Layout.rightMargin") ? (float)c.num("Layout.rightMargin") : lm;
  ci.tm = c.isSet("Layout.topMargin") ? (float)c.num("Layout.topMargin") : lm; ci.bm = c.isSet("Layout.bottomMargin") ? (float)c.num("Layout.bottomMargin") : lm;
  ci.weightW = (float)c.num("Layout.horizontalStretchFactor", 1); ci.weightH = (float)c.num("Layout.verticalStretchFactor", 1);
  if (ci.weightW <= 0) ci.weightW = 1; if (ci.weightH <= 0) ci.weightH = 1;
  return ci;
}

void applyBox(Runtime&, MObj& o, Element& e) {
  if (o.isSet("width")) e.mod.width = std::max(0.f, (float)o.num("width"));
  if (o.isSet("height")) e.mod.height = std::max(0.f, (float)o.num("height"));
}

static ItemProps baseProps(MObj& o, IK kind) {
  ItemProps p; p.obj = &o; p.kind = kind;
  p.clip = o.boolean("clip"); p.opacity = (float)o.num("opacity", 1);
  return p;
}

static void paddingOf(MObj& o, ItemProps& p) {
  float all = (float)o.num("padding", 0);
  p.pl = o.isSet("leftPadding") ? (float)o.num("leftPadding") : all; p.pr = o.isSet("rightPadding") ? (float)o.num("rightPadding") : all;
  p.pt = o.isSet("topPadding") ? (float)o.num("topPadding") : all; p.pb = o.isSet("bottomPadding") ? (float)o.num("bottomPadding") : all;
}

Element wrapItem(Runtime&, MObj& o, IK kind, std::vector<Element> kids, std::vector<ChildInfo> infos) {
  ItemProps p = baseProps(o, kind); p.kids = std::move(infos);
  return m3::makeElement<ItemW>(p, std::move(kids));
}

Element buildChildren(Runtime& rt, MObj& o, IK kind, ItemProps p) {
  std::vector<MObj*> ks = visualKids(rt, o);
  std::stable_sort(ks.begin(), ks.end(), [](MObj* a, MObj* b) { return a->num("z") < b->num("z"); });
  std::vector<Element> els; p.kids.clear();
  for (MObj* k : ks) {
    els.push_back(buildAny(rt, *k));
    p.kids.push_back(childInfo(rt, *k, o, ks));
  }
  p.obj = &o; p.kind = kind;
  return m3::makeElement<ItemW>(p, std::move(els));
}

Element buildAny(Runtime& rt, MObj& o) {
  const auto* b = o.type->findBuild();
  Element e;
  if (!b) e = buildChildren(rt, o, IK::Free, baseProps(o, IK::Free));
  else e = (*b)(rt, o);
  if (e.typeId != m3::typeKey<ItemW>()) {
    // controls and leaf items: wrap so that geometry/opacity/anchors apply uniformly
    ItemProps p = baseProps(o, IK::Stack);
    p.kids.push_back(ChildInfo{});
    std::vector<Element> k; k.push_back(std::move(e));
    // overlays declared inside a control (`Button { Menu {} }`) are not built by the control itself
    for (MObj* c : o.kids) {
      if (c->dead || !(c->isA("Menu") || c->isA("Dialog") || c->isA("Popup") || c->isA("Drawer") || c->isA("Snackbar"))) continue;
      k.push_back(buildAny(rt, *c)); p.kids.push_back(ChildInfo{});
    }
    e = m3::makeElement<ItemW>(p, std::move(k));
  }
  applyBox(rt, o, e);
  e.key = "o" + std::to_string(o.serial);
  return e;
}

// ---------------------------------------------------------------- events from widgets
struct Ref {
  Runtime* rt; MObj* o;
  bool ok() const { return o && !o->dead; }
};

static std::function<void()> onClickFor(Runtime& rt, MObj& o, const char* sig = "clicked") {
  MObj* p = &o; Runtime* r = &rt; std::string s = sig;
  return [r, p, s] { if (p->dead) return; r->emit(p, s); };
}

// ---------------------------------------------------------------- type registration
static void def(MType* t, const char* name, DefVal v) { t->defaults[name] = std::move(v); }
static DefVal N(double v) { return DefVal::num(v); }
static DefVal B(bool v) { return DefVal::boolean(v); }
static DefVal S(const char* v) { return DefVal::str(v); }

static MType* T(Runtime& rt, const char* name, const char* base, bool visual = false) { return rt.defineType(name, base, visual); }

static std::string str(Runtime& rt, const Value& v) { return rt.I.toString(v); }

static BtnVariant variantOf(MObj& o, BtnVariant dflt) {
  std::string v = o.str("variant", "");
  if (v == "filled") return BtnVariant::Filled; if (v == "tonal") return BtnVariant::Tonal; if (v == "outlined") return BtnVariant::Outlined;
  if (v == "text") return BtnVariant::Text; if (v == "elevated") return BtnVariant::Elevated;
  if (o.boolean("flat")) return BtnVariant::Text;
  if (o.boolean("highlighted")) return BtnVariant::Filled;
  return dflt;
}

// ---------------------------------------------------------------- virtualized ListView
struct LvItem { MObj* obj; MObj* locals; unsigned long stamp; };
struct LvState {
  std::map<int, LvItem> items; float offset = 0, est = 0; unsigned long frame = 0; int gen = 0; bool horizontal = false;
  MObj* lastDelegate = nullptr; MObj* lastModel = nullptr; js::Obj* lastArr = nullptr; double lastEpoch = -1; size_t lastCount = (size_t)-1; double lastNum = -1;
};
static Value rowAt(Runtime& rt, const Value& model, size_t i) {
  if (model.isNum()) return num((double)i);
  if (model.isObj()) {
    if (model.o->kind == js::Kind::Array) { auto* a = static_cast<js::ArrayObj*>(model.o); return i < a->el.size() ? a->el[i] : Value(); }
    if (MObj* m = modelObjOf(model)) { Value r = m->get("\x01rows"); if (r.isObj() && r.o->kind == js::Kind::Array) { auto* a = static_cast<js::ArrayObj*>(r.o); return i < a->el.size() ? a->el[i] : Value(); } }
  }
  (void)rt;
  return Value();
}
static float lp_height(MObj& o, bool horizontal) { return (float)o.num(horizontal ? "width" : "height"); }
static bool lp_horizontal(LvState* st) { return st->horizontal; }

static int cursorSyncCounter = 0;

void registerTypes(Runtime& rt) {
  // ---- Item and visuals
  MType* obj = T(rt, "QtObject", "");
  obj->signals["completed"] = {};
  MType* item = T(rt, "Item", "", true);
  for (const char* k : {"x", "y", "z", "width", "height", "implicitWidth", "implicitHeight", "rotation"}) def(item, k, N(0));
  def(item, "scale", N(1)); def(item, "opacity", N(1)); def(item, "visible", B(true)); def(item, "enabled", B(true)); def(item, "clip", B(false));
  def(item, "focus", B(false)); def(item, "activeFocus", B(false)); def(item, "state", S("")); def(item, "states", DefVal::list());
  def(item, "transitions", DefVal::list()); def(item, "smooth", B(true)); def(item, "antialiasing", B(false));
  def(item, "childrenRect.width", N(0)); def(item, "childrenRect.height", N(0));
  item->build = [](Runtime& rt, MObj& o) { return buildChildren(rt, o, IK::Free, baseProps(o, IK::Free)); };
  item->methods["forceActiveFocus"] = [](Runtime&, MObj&, std::vector<Value>&) { return Value(); };
  item->methods["destroy"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { rt.afterFlush.push_back([&rt, &o] { rt.destroy(&o); }); return Value(); };
  item->methods["mapToItem"] = [](Runtime&, MObj&, std::vector<Value>& a) { return a.size() > 1 ? a[1] : Value(); };

  MType* rect = T(rt, "Rectangle", "Item");
  def(rect, "color", S("white")); def(rect, "radius", N(0)); def(rect, "border.width", N(0)); def(rect, "border.color", S("black"));
  rect->build = [](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Free); p.rect = true;
    p.color = colorOf(rt, o, "color", Color{1, 1, 1, 1}); p.radius = (float)o.num("radius");
    p.bw = (float)o.num("border.width"); p.border = colorOf(rt, o, "border.color", Color{0, 0, 0, 1});
    return buildChildren(rt, o, IK::Free, p);
  };

  // Text / Label
  MType* text = T(rt, "Text", "Item");
  def(text, "text", S("")); def(text, "color", S("")); def(text, "font.pixelSize", N(0)); def(text, "font.pointSize", N(0)); def(text, "font.bold", B(false));
  def(text, "font.italic", B(false)); def(text, "font.weight", N(400)); def(text, "font.family", S("")); def(text, "font.letterSpacing", N(0));
  def(text, "wrapMode", N(0)); def(text, "elide", N(3)); def(text, "horizontalAlignment", N(1)); def(text, "verticalAlignment", N(32));
  def(text, "maximumLineCount", N(0)); def(text, "lineHeight", N(1)); def(text, "textFormat", N(0)); def(text, "contentWidth", N(0)); def(text, "contentHeight", N(0));
  def(text, "linkColor", S("")); def(text, "style", N(0));
  text->build = [](Runtime& rt, MObj& o) {
    m3::TextProps tp; tp.text = o.str("text"); tp.style = textStyleOf(o);
    Color c = colorOf(rt, o, "color", m3::theme().colors.onSurface);
    tp.color = c; tp.hasColor = true;
    int ha = (int)o.num("horizontalAlignment", 1);
    tp.center = ha == 4;
    tp.maxLines = (int)o.num("maximumLineCount", 0);
    return m3::TextEx(tp);
  };
  T(rt, "Label", "Text");

  MType* image = T(rt, "Image", "Item");
  def(image, "source", S("")); def(image, "fillMode", N(0)); def(image, "status", N(1)); def(image, "sourceSize.width", N(0)); def(image, "sourceSize.height", N(0));
  def(image, "paintedWidth", N(0)); def(image, "paintedHeight", N(0)); def(image, "asynchronous", B(false)); def(image, "radius", N(0));
  image->build = [](Runtime& rt, MObj& o) {
    std::string src = o.str("source");
    int fm = (int)o.num("fillMode", 0);
    m3::Fit fit = fm == 1 ? m3::Fit::Contain : fm == 2 ? m3::Fit::Cover : fm == 6 ? m3::Fit::None : m3::Fit::Fill;
    if (src.empty()) return m3::Spacer(0, 0);
    return m3::ImageView(resolvePath(rt, src), fit, (float)o.num("radius", 0));
  };

  // ---- positioners
  auto spacingOf = [](MObj& o, ItemProps& p) {
    p.spacing = (float)o.num("spacing", 0);
    paddingOf(o, p);
  };
  MType* row = T(rt, "Row", "Item");
  def(row, "spacing", N(0)); def(row, "padding", N(0)); def(row, "layoutDirection", N(0)); def(row, "topPadding", N(0)); def(row, "bottomPadding", N(0));
  row->defaults.erase("topPadding"); row->defaults.erase("bottomPadding");
  row->build = [spacingOf](Runtime& rt, MObj& o) { ItemProps p = baseProps(o, IK::Row); spacingOf(o, p); p.reverse = o.num("layoutDirection") == 1; return buildChildren(rt, o, IK::Row, p); };
  MType* col = T(rt, "Column", "Item");
  def(col, "spacing", N(0)); def(col, "padding", N(0));
  col->build = [spacingOf](Runtime& rt, MObj& o) { ItemProps p = baseProps(o, IK::Column); spacingOf(o, p); return buildChildren(rt, o, IK::Column, p); };
  MType* grid = T(rt, "Grid", "Item");
  def(grid, "spacing", N(0)); def(grid, "columns", N(0)); def(grid, "rows", N(0)); def(grid, "rowSpacing", N(-1)); def(grid, "columnSpacing", N(-1)); def(grid, "padding", N(0));
  grid->build = [spacingOf](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Grid); spacingOf(o, p);
    p.columns = (int)o.num("columns"); p.rows = (int)o.num("rows");
    if (o.isSet("rowSpacing")) p.rowSpacing = (float)o.num("rowSpacing"); if (o.isSet("columnSpacing")) p.colSpacing = (float)o.num("columnSpacing");
    return buildChildren(rt, o, IK::Grid, p);
  };
  MType* flow = T(rt, "Flow", "Item");
  def(flow, "spacing", N(0)); def(flow, "padding", N(0));
  flow->build = [spacingOf](Runtime& rt, MObj& o) { ItemProps p = baseProps(o, IK::Flow); spacingOf(o, p); return buildChildren(rt, o, IK::Flow, p); };
  // layouts (Layout.* attached properties)
  MType* rl = T(rt, "RowLayout", "Item");
  def(rl, "spacing", N(8)); def(rl, "layoutDirection", N(0));
  rl->build = [spacingOf](Runtime& rt, MObj& o) { ItemProps p = baseProps(o, IK::Row); spacingOf(o, p); p.layouts = true; p.cross = 1; p.reverse = o.num("layoutDirection") == 1; return buildChildren(rt, o, IK::Row, p); };
  MType* cl = T(rt, "ColumnLayout", "Item");
  def(cl, "spacing", N(8));
  cl->build = [spacingOf](Runtime& rt, MObj& o) { ItemProps p = baseProps(o, IK::Column); spacingOf(o, p); p.layouts = true; return buildChildren(rt, o, IK::Column, p); };
  MType* gl = T(rt, "GridLayout", "Item");
  def(gl, "columns", N(0)); def(gl, "rows", N(0)); def(gl, "columnSpacing", N(8)); def(gl, "rowSpacing", N(8)); def(gl, "flow", N(0));
  gl->build = [](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Grid); paddingOf(o, p); p.layouts = true;
    p.columns = (int)o.num("columns"); p.rows = (int)o.num("rows"); p.rowSpacing = (float)o.num("rowSpacing"); p.colSpacing = (float)o.num("columnSpacing");
    return buildChildren(rt, o, IK::Grid, p);
  };
  MType* sl = T(rt, "StackLayout", "Item");
  def(sl, "currentIndex", N(0));
  sl->build = [](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Stack);
    std::vector<MObj*> ks; for (MObj* k : o.kids) if (!k->dead && k->type->visual) ks.push_back(k);
    int cur = (int)o.num("currentIndex");
    std::vector<Element> els; p.kids.clear();
    if (cur >= 0 && cur < (int)ks.size()) { els.push_back(buildAny(rt, *ks[cur])); ChildInfo ci = childInfo(rt, *ks[cur], o, ks); ci.fill = false; p.kids.push_back(ci); }
    return m3::makeElement<ItemW>(p, std::move(els));
  };

  // ---- scrolling containers
  auto scrollBuild = [](Runtime& rt, MObj& o, Element content) {
    ScrollState* st = auxOf<ScrollState>(o);
    bool horiz = o.num("flickableDirection", 0) == 1 || o.num("orientation", 2) == 1;
    Element e = horiz ? m3::HScroll(std::move(content), &st->off) : m3::Scroll(std::move(content), &st->off);
    (void)rt;
    return e;
  };
  MType* flick = T(rt, "Flickable", "Item");
  def(flick, "contentWidth", N(0)); def(flick, "contentHeight", N(0)); def(flick, "contentX", N(0)); def(flick, "contentY", N(0)); def(flick, "flickableDirection", N(0));
  def(flick, "boundsBehavior", N(0)); def(flick, "interactive", B(true)); def(flick, "clip", B(true));
  flick->build = [scrollBuild](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Free); p.clip = false;
    Element content = buildChildren(rt, o, IK::Free, p);
    if (o.isSet("contentWidth")) content.mod.width = (float)o.num("contentWidth");
    if (o.isSet("contentHeight")) content.mod.height = (float)o.num("contentHeight");
    return scrollBuild(rt, o, std::move(content));
  };
  T(rt, "ScrollView", "Flickable");

  // Repeater
  MType* rep = T(rt, "Repeater", "Item");
  def(rep, "model", DefVal::num(0)); def(rep, "count", N(0)); rep->visual = false;
  rep->defaults["delegate"] = DefVal::null();
  rep->methods["itemAt"] = [](Runtime& rt, MObj& o, std::vector<Value>& a) { auto* st = auxOf<RepState>(o); size_t i = a.empty() ? 0 : (size_t)rt.I.toNumber(a[0]); return i < st->items.size() ? Value::obj(st->items[i]) : Value::null(); };

  // ListView / GridView
  MType* lv = T(rt, "ListView", "Flickable");
  def(lv, "model", DefVal::num(0)); def(lv, "count", N(0)); def(lv, "currentIndex", N(0)); def(lv, "spacing", N(0)); def(lv, "orientation", N(2));
  lv->defaults["delegate"] = DefVal::null(); lv->defaults["header"] = DefVal::null(); lv->defaults["footer"] = DefVal::null();
  lv->build = [](Runtime& rt, MObj& o) {
    LvState* st = auxOf<LvState>(o);
    Value model = o.get("model"), deleg = o.get("delegate");
    MObj* comp = modelObjOf(deleg);
    size_t count = modelRows(rt, model, nullptr);
    MObj* mo = modelObjOf(model);
    js::Obj* arr = (model.isObj() && model.o->kind == js::Kind::Array) ? model.o : nullptr;
    double epoch = mo ? mo->auxNum[1] : 0;
    bool changed = comp != st->lastDelegate || mo != st->lastModel || arr != st->lastArr || epoch != st->lastEpoch || count != st->lastCount || (model.isNum() && model.n != st->lastNum);
    if (changed) {
      for (auto& kv : st->items) { rt.destroy(kv.second.obj); rt.destroy(kv.second.locals); }
      st->items.clear(); st->gen++;
      st->lastDelegate = comp; st->lastModel = mo; st->lastArr = arr; st->lastEpoch = epoch; st->lastCount = count; st->lastNum = model.isNum() ? model.n : -1;
      o.set("count", num((double)count), true);
    }
    st->frame++;
    // drop delegates that have not been on screen for a while
    for (auto it = st->items.begin(); it != st->items.end();) {
      if (st->frame - it->second.stamp > 90) { rt.destroy(it->second.obj); rt.destroy(it->second.locals); it = st->items.erase(it); }
      else ++it;
    }
    Runtime* r = &rt; MObj* self = &o;
    auto getItem = [r, self, st, comp](int i) -> LvItem* {
      auto it = st->items.find(i);
      if (it != st->items.end()) return &it->second;
      if (!comp || !comp->def) return nullptr;
      Value row = rowAt(*r, self->get("model"), (size_t)i);
      MObj* lo = r->createType("QtObject", self->defCtx, nullptr); lo->completed = true;
      fillLocals(*r, lo, (size_t)i, row);
      MObj* item = r->instantiateComponent(comp, self, lo, Value(), true);
      r->flush();
      LvItem li{item, lo, st->frame};
      if (r->app) r->app->invalidate();
      return &st->items.emplace(i, li).first->second;
    };
    m3::LazyProps lp;
    lp.count = (int)count; lp.spacing = (float)o.num("spacing"); lp.generation = st->gen; lp.horizontal = o.num("orientation", 2) == 1; lp.offset = &st->offset;
    lp.heightOf = [st](int i) -> float {
      auto it = st->items.find(i);
      if (it != st->items.end() && !it->second.obj->dead) {
        float h = lp_height(*it->second.obj, lp_horizontal(st));
        if (h > 0) { if (st->est <= 0) st->est = h; return h; }
      }
      return st->est > 0 ? st->est : 48.f;
    };
    st->horizontal = lp.horizontal;
    lp.item = [r, st, getItem](int i) -> Element {
      LvItem* it = getItem(i);
      if (!it) return m3::Spacer(0, 0);
      it->stamp = st->frame;
      // keep roles/index in sync with the model
      MObj* self = it->obj; (void)self;
      return buildAny(*r, *it->obj);
    };
    // refresh roles of visible delegates (modelData / roles may have changed in place)
    for (auto& kv : st->items) fillLocals(rt, kv.second.locals, (size_t)kv.first, rowAt(rt, model, (size_t)kv.first));
    m3::Element e = m3::makeElement<m3::LazyW>(lp);
    if (!o.isSet("width")) e.mod.fillW = true;
    if (!o.isSet("height")) e.mod.fillH = true;
    return e;
  };
  lv->methods["positionViewAtIndex"] = [](Runtime&, MObj&, std::vector<Value>&) { return Value(); };
  lv->methods["positionViewAtBeginning"] = [](Runtime&, MObj&, std::vector<Value>&) { return Value(); };
  MType* gv = T(rt, "GridView", "ListView");
  def(gv, "cellWidth", N(100)); def(gv, "cellHeight", N(100));
  gv->build = [scrollBuild](Runtime& rt, MObj& o) {
    syncRepeater(rt, o);
    RepState* st = auxOf<RepState>(o);
    ItemProps p = baseProps(o, IK::Flow);
    std::vector<Element> els; std::vector<MObj*> ks;
    for (MObj* it : st->items) if (it && !it->dead) ks.push_back(it);
    for (MObj* it : ks) { Element e = buildAny(rt, *it); e.mod.width = (float)o.num("cellWidth", 100); e.mod.height = (float)o.num("cellHeight", 100); els.push_back(std::move(e)); p.kids.push_back(childInfo(rt, *it, o, ks)); }
    Element content = m3::makeElement<ItemW>(p, std::move(els));
    content.mod.fillW = true;
    return scrollBuild(rt, o, std::move(content));
  };

  // ---- Loader
  struct LoaderState { MObj* item = nullptr; MObj* lastComp = nullptr; std::string lastSrc; bool lastActive = false, init = false; };
  MType* loader = T(rt, "Loader", "Item");
  def(loader, "active", B(true)); def(loader, "source", S("")); loader->defaults["sourceComponent"] = DefVal::null(); loader->defaults["item"] = DefVal::null(); def(loader, "status", N(0));
  loader->signals["loaded"] = {};
  loader->build = [](Runtime& rt, MObj& o) {
    LoaderState* st = auxOf<LoaderState>(o);
    bool active = o.boolean("active", true);
    MObj* comp = modelObjOf(o.get("sourceComponent"));
    std::string src = o.str("source");
    if (!st->init || active != st->lastActive || comp != st->lastComp || src != st->lastSrc) {
      st->init = true; st->lastActive = active; st->lastComp = comp; st->lastSrc = src;
      if (st->item) { rt.destroy(st->item); st->item = nullptr; }
      MObj* c = comp;
      if (active && !c && !src.empty()) {
        std::string path = resolvePath(rt, src);
        try {
          Document* d = rt.loadDoc(path);
          if (d && d->root) { c = rt.createType("Component", o.defCtx, &o); c->def = d->root; c->defOuter = rt.newCtx(d, nullptr); }
        } catch (ParseError& e) { rt.warn(e.msg); }
      }
      if (active && c && c->def) st->item = rt.instantiateComponent(c, &o, nullptr, Value(), true);
      o.set("item", st->item ? Value::obj(st->item) : Value::null(), true);
      o.set("status", num(st->item ? 1 : 0), true);
      rt.flush();
      if (st->item) rt.emit(&o, "loaded");
    }
    if (!st->item || st->item->dead) return m3::Spacer(0, 0);
    return buildAny(rt, *st->item);
  };

  // ---- MouseArea
  MType* ma = T(rt, "MouseArea", "Item");
  def(ma, "hoverEnabled", B(false)); def(ma, "containsMouse", B(false)); def(ma, "pressed", B(false)); def(ma, "mouseX", N(0)); def(ma, "mouseY", N(0));
  def(ma, "acceptedButtons", N(1)); def(ma, "cursorShape", N(0)); def(ma, "drag.active", B(false)); ma->defaults["drag.target"] = DefVal::null(); def(ma, "drag.axis", N(3));
  for (const char* s : {"clicked", "pressed", "released", "doubleClicked", "positionChanged", "wheel"}) ma->signals[s] = {s == std::string("wheel") ? "wheel" : "mouse"};
  ma->signals["entered"] = {}; ma->signals["exited"] = {}; ma->signals["pressAndHold"] = {"mouse"};
  ma->build = [](Runtime& rt, MObj& o) {
    MouseProps p; p.obj = &o; p.rt = &rt; p.enabled = o.boolean("enabled", true);
    return m3::makeElement<MouseW>(p);
  };

  // ---- Controls
  MType* btn = T(rt, "Button", "Item");
  def(btn, "text", S("")); def(btn, "flat", B(false)); def(btn, "highlighted", B(false)); def(btn, "checkable", B(false)); def(btn, "checked", B(false));
  def(btn, "icon.name", S("")); def(btn, "variant", S("")); def(btn, "down", B(false)); def(btn, "size", N(1));
  for (const char* s : {"clicked", "pressed", "released", "canceled"}) btn->signals[s] = {};
  btn->signals["toggled"] = {};
  btn->build = [](Runtime& rt, MObj& o) {
    std::string label = o.str("text"), icon = o.str("icon.name");
    BtnVariant v = variantOf(o, BtnVariant::Filled);
    m3::BtnSize sz = (m3::BtnSize)std::min(4, std::max(0, (int)o.num("size", 1)));
    MObj* p = &o; Runtime* r = &rt;
    Element e;
    if (o.boolean("checkable")) {
      e = m3::ToggleButton(label, o.boolean("checked"), [r, p](bool c) { if (p->dead) return; p->set("checked", Value::boolean(c)); r->emit(p, "toggled"); r->emit(p, "clicked"); }, v, sz, icon);
    } else if (label.empty() && !icon.empty()) {
      e = m3::IconButton(icon, onClickFor(rt, o), v == BtnVariant::Filled && !o.boolean("highlighted") ? BtnVariant::Standard : v, sz);
    } else e = m3::Button(label, onClickFor(rt, o), v, sz, icon);
    if (!o.boolean("enabled", true)) e = m3::Styled(e, [](m3::ButtonProps& bp) { bp.enabled = false; });
    return e;
  };
  T(rt, "ToolButton", "Button")->defaults["flat"] = B(true);
  T(rt, "RoundButton", "Button");

  MType* cb = T(rt, "CheckBox", "Item");
  def(cb, "text", S("")); def(cb, "checked", B(false)); def(cb, "checkState", N(0)); def(cb, "tristate", B(false));
  cb->signals["toggled"] = {}; cb->signals["clicked"] = {};
  cb->build = [](Runtime& rt, MObj& o) {
    MObj* p = &o; Runtime* r = &rt;
    Element box = m3::Checkbox(o.boolean("checked"), [r, p](bool c) { if (p->dead) return; p->set("checked", Value::boolean(c)); p->set("checkState", num(c ? 2 : 0), true); r->emit(p, "toggled"); r->emit(p, "clicked"); });
    std::string t = o.str("text");
    if (t.empty()) return box;
    return m3::Row({std::move(box), m3::Text(t)}, 4);
  };
  MType* sw = T(rt, "Switch", "Item");
  def(sw, "text", S("")); def(sw, "checked", B(false));
  sw->signals["toggled"] = {}; sw->signals["clicked"] = {};
  sw->build = [](Runtime& rt, MObj& o) {
    MObj* p = &o; Runtime* r = &rt;
    Element s = m3::Switch(o.boolean("checked"), [r, p](bool c) { if (p->dead) return; p->set("checked", Value::boolean(c)); r->emit(p, "toggled"); r->emit(p, "clicked"); });
    std::string t = o.str("text");
    if (t.empty()) return s;
    return m3::Row({m3::Text(t), std::move(s)}, 12);
  };
  MType* rb = T(rt, "RadioButton", "Item");
  def(rb, "text", S("")); def(rb, "checked", B(false));
  rb->signals["toggled"] = {}; rb->signals["clicked"] = {};
  rb->build = [](Runtime& rt, MObj& o) {
    MObj* p = &o; Runtime* r = &rt;
    Element b = m3::RadioButton(o.boolean("checked"), [r, p] {
      if (p->dead) return;
      // exclusive within the parent
      if (p->parentObj) for (MObj* sib : p->parentObj->kids) if (sib != p && sib->isA("RadioButton") && sib->boolean("checked")) sib->set("checked", Value::boolean(false));
      p->set("checked", Value::boolean(true)); r->emit(p, "toggled"); r->emit(p, "clicked");
    });
    std::string t = o.str("text");
    if (t.empty()) return b;
    return m3::Row({std::move(b), m3::Text(t)}, 4);
  };
  MType* slider = T(rt, "Slider", "Item");
  def(slider, "value", N(0)); def(slider, "from", N(0)); def(slider, "to", N(1)); def(slider, "stepSize", N(0)); def(slider, "pressed", B(false));
  slider->signals["moved"] = {};
  slider->build = [](Runtime& rt, MObj& o) {
    MObj* p = &o; Runtime* r = &rt;
    double from = o.num("from", 0), to = o.num("to", 1), step = o.num("stepSize", 0);
    int steps = step > 0 ? (int)std::round((to - from) / step) : 0;
    Element e = m3::Slider((float)o.num("value"), [r, p](float v) { if (p->dead) return; p->set("value", num(v)); r->emit(p, "moved"); }, (float)from, (float)to, steps);
    e.mod.minWidth = 120;
    return e;
  };
  MType* pb = T(rt, "ProgressBar", "Item");
  def(pb, "value", N(0)); def(pb, "from", N(0)); def(pb, "to", N(1)); def(pb, "indeterminate", B(false));
  pb->build = [](Runtime& rt, MObj& o) {
    double from = o.num("from", 0), to = o.num("to", 1), v = o.num("value");
    float f = to > from ? (float)((v - from) / (to - from)) : 0.f;
    Element e = m3::LinearProgress(o.boolean("indeterminate") ? -1.f : f, true);
    if (!o.isSet("width")) e.mod.minWidth = 160;
    (void)rt;
    return e;
  };
  MType* bi = T(rt, "BusyIndicator", "Item");
  def(bi, "running", B(true));
  bi->build = [](Runtime&, MObj& o) { if (!o.boolean("running", true)) return m3::Spacer(0, 0); return m3::CircularProgress(-1.f, true, 40); };

  MType* tf = T(rt, "TextField", "Item");
  def(tf, "text", S("")); def(tf, "placeholderText", S("")); def(tf, "label", S("")); def(tf, "readOnly", B(false)); def(tf, "echoMode", N(0)); def(tf, "outlined", B(true));
  def(tf, "helperText", S("")); def(tf, "leadingIcon", S("")); def(tf, "trailingIcon", S("")); def(tf, "error", B(false)); def(tf, "displayText", S(""));
  for (const char* s : {"accepted", "editingFinished", "textEdited"}) tf->signals[s] = {};
  tf->methods["clear"] = [](Runtime&, MObj& o, std::vector<Value>&) { o.set("text", o.rt->I.str("")); return Value(); };
  tf->build = [](Runtime& rt, MObj& o) {
    MObj* p = &o; Runtime* r = &rt;
    std::string label = o.str("label"); if (label.empty()) label = o.str("placeholderText");
    Element e = m3::TextField(o.str("text"), [r, p](const std::string& s) { if (p->dead) return; p->set("text", r->I.str(s)); r->emit(p, "textEdited"); }, label, o.boolean("outlined", true));
    bool pw = o.num("echoMode") == 2, ro = o.boolean("readOnly"); bool en = o.boolean("enabled", true);
    std::string help = o.str("helperText"), li = o.str("leadingIcon"), ti = o.str("trailingIcon"); bool er = o.boolean("error");
    e = m3::Styled(e, [=](m3::TextFieldProps& tp) {
      tp.password = pw; tp.readOnly = ro; tp.enabled = en; tp.supporting = help; tp.leadingIcon = li; tp.trailingIcon = ti; tp.error = er;
      tp.onSubmit = [r, p] { if (p->dead) return; r->emit(p, "accepted"); r->emit(p, "editingFinished"); };
    });
    if (!o.isSet("width")) e.mod.minWidth = 200;
    return e;
  };
  T(rt, "TextInput", "TextField")->defaults["outlined"] = B(false);
  MType* ta = T(rt, "TextArea", "Item");
  def(ta, "text", S("")); def(ta, "placeholderText", S("")); def(ta, "label", S("")); def(ta, "readOnly", B(false)); def(ta, "rows", N(4));
  ta->signals["textEdited"] = {};
  ta->build = [](Runtime& rt, MObj& o) {
    MObj* p = &o; Runtime* r = &rt;
    std::string label = o.str("label"); if (label.empty()) label = o.str("placeholderText");
    Element e = m3::TextArea(o.str("text"), [r, p](const std::string& s) { if (p->dead) return; p->set("text", r->I.str(s)); r->emit(p, "textEdited"); }, label, (int)o.num("rows", 4));
    if (!o.isSet("width")) e.mod.minWidth = 240;
    return e;
  };

  MType* div = T(rt, "Divider", "Item");
  div->build = [](Runtime&, MObj&) { return m3::Divider(); };
  T(rt, "ToolSeparator", "Divider");
  MType* spacer = T(rt, "Spacer", "Item");
  spacer->build = [](Runtime&, MObj& o) { return m3::Spacer((float)o.num("width"), (float)o.num("height")); };

  // Card / Surface style container: Material card with children
  MType* card = T(rt, "Card", "Item");
  def(card, "kind", S("filled")); def(card, "padding", N(16)); def(card, "radius", N(12));
  card->signals["clicked"] = {};
  card->build = [](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Column); paddingOf(o, p); p.spacing = (float)o.num("spacing", 8);
    Element inner = buildChildren(rt, o, IK::Column, p);
    std::string k = o.str("kind");
    m3::CardKind ck = k == "elevated" ? m3::CardKind::Elevated : k == "outlined" ? m3::CardKind::Outlined : m3::CardKind::Filled;
    bool click = o.signals.count("clicked") && !o.signals["clicked"].handlers.empty();
    return m3::Card(ck, {std::move(inner)}, click ? onClickFor(rt, o) : std::function<void()>());
  };

  // ---- Window
  MType* win = T(rt, "Window", "Item");
  def(win, "title", S("")); def(win, "color", S("")); def(win, "visible", B(true)); def(win, "minimumWidth", N(0)); def(win, "minimumHeight", N(0));
  win->defaults["header"] = DefVal::null(); win->defaults["footer"] = DefVal::null();
  win->build = [](Runtime& rt, MObj& o) {
    ItemProps p = baseProps(o, IK::Free);
    p.rect = true; p.color = colorOf(rt, o, "color", m3::theme().colors.surface);
    return buildChildren(rt, o, IK::Free, p);
  };
  T(rt, "ApplicationWindow", "Window");

  // ---- non-visual
  MType* timer = T(rt, "Timer", "QtObject");
  def(timer, "interval", N(1000)); def(timer, "running", B(false)); def(timer, "repeat", B(false)); def(timer, "triggeredOnStart", B(false));
  timer->signals["triggered"] = {};
  timer->onCreate = [](Runtime& rt, MObj& o) { rt.timers.push_back(&o); };
  timer->methods["start"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { o.auxNum[0] = 0; o.set("running", Value::boolean(true)); if (rt.app) rt.app->invalidate(); return Value(); };
  timer->methods["stop"] = [](Runtime&, MObj& o, std::vector<Value>&) { o.set("running", Value::boolean(false)); return Value(); };
  timer->methods["restart"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { o.auxNum[0] = 0; o.set("running", Value::boolean(true)); if (rt.app) rt.app->invalidate(); return Value(); };

  MType* sc = T(rt, "Shortcut", "QtObject");
  def(sc, "sequence", S("")); def(sc, "sequences", DefVal::list()); def(sc, "enabled", B(true));
  sc->signals["activated"] = {};
  sc->onCreate = [](Runtime& rt, MObj& o) { rt.keyObjs.push_back(&o); };

  MType* comp = T(rt, "Component", "QtObject");
  comp->methods["createObject"] = [](Runtime& rt, MObj& o, std::vector<Value>& a) {
    MObj* parent = a.size() > 0 ? modelObjOf(a[0]) : nullptr;
    MObj* r = rt.instantiateComponent(&o, parent, nullptr, a.size() > 1 ? a[1] : Value());
    return r ? Value::obj(r) : Value::null();
  };

  MType* lm = T(rt, "ListModel", "QtObject");
  lm->defaults["count"] = N(0);
  auto rowsOf = [](Runtime& rt, MObj& o) -> js::ArrayObj* {
    MProp* p = o.prop("\x01rows", true);
    if (!p->val.isObj()) p->val = Value::obj(rt.I.newArray());
    return static_cast<js::ArrayObj*>(p->val.o);
  };
  auto touch = [](Runtime& rt, MObj& o, js::ArrayObj* rows) { o.auxNum[1] += 1; o.set("count", Value::num((double)rows->el.size()), true); MProp* p = o.prop("\x01rows"); rt.notify(*p); rt.I.mutationEpoch++; };
  lm->methods["append"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>& a) {
    auto* r = rowsOf(rt, o);
    if (!a.empty() && a[0].isObj() && a[0].o->kind == js::Kind::Array) for (auto& e : static_cast<js::ArrayObj*>(a[0].o)->el) r->el.push_back(e); else if (!a.empty()) r->el.push_back(a[0]);
    touch(rt, o, r); return Value();
  };
  lm->methods["insert"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>& a) {
    auto* r = rowsOf(rt, o); size_t i = a.empty() ? 0 : (size_t)std::max(0.0, std::min((double)r->el.size(), rt.I.toNumber(a[0])));
    if (a.size() > 1) r->el.insert(r->el.begin() + i, a[1]);
    touch(rt, o, r); return Value();
  };
  lm->methods["remove"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>& a) {
    auto* r = rowsOf(rt, o); size_t i = a.empty() ? 0 : (size_t)std::max(0.0, rt.I.toNumber(a[0])); size_t c = a.size() > 1 ? (size_t)rt.I.toNumber(a[1]) : 1;
    if (i < r->el.size()) r->el.erase(r->el.begin() + i, r->el.begin() + std::min(r->el.size(), i + c));
    touch(rt, o, r); return Value();
  };
  lm->methods["clear"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>&) { auto* r = rowsOf(rt, o); r->el.clear(); touch(rt, o, r); return Value(); };
  lm->methods["get"] = [rowsOf](Runtime& rt, MObj& o, std::vector<Value>& a) { auto* r = rowsOf(rt, o); size_t i = a.empty() ? 0 : (size_t)rt.I.toNumber(a[0]); return i < r->el.size() ? r->el[i] : Value(); };
  lm->methods["set"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>& a) { auto* r = rowsOf(rt, o); size_t i = a.empty() ? 0 : (size_t)rt.I.toNumber(a[0]); if (i < r->el.size() && a.size() > 1) r->el[i] = a[1]; touch(rt, o, r); return Value(); };
  lm->methods["setProperty"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>& a) {
    auto* r = rowsOf(rt, o); size_t i = a.empty() ? 0 : (size_t)rt.I.toNumber(a[0]);
    if (i < r->el.size() && a.size() > 2 && r->el[i].isObj()) rt.I.put(r->el[i], rt.I.toString(a[1]), a[2]);
    touch(rt, o, r); return Value();
  };
  lm->methods["move"] = [rowsOf, touch](Runtime& rt, MObj& o, std::vector<Value>& a) {
    auto* r = rowsOf(rt, o); if (a.size() < 2) return Value(); size_t f = (size_t)rt.I.toNumber(a[0]), t = (size_t)rt.I.toNumber(a[1]);
    if (f < r->el.size() && t < r->el.size()) { Value v = r->el[f]; r->el.erase(r->el.begin() + f); r->el.insert(r->el.begin() + t, v); }
    touch(rt, o, r); return Value();
  };
  lm->onCompleted = [rowsOf, touch](Runtime& rt, MObj& o) {
    // ListElement children define the initial rows
    auto* r = rowsOf(rt, o);
    for (MObj* k : o.kids) if (k->type->name == "ListElement") {
      js::Obj* row = rt.I.newObject();
      for (auto& kv : k->props) if (kv.first.compare(0, 1, "\x01") != 0) rt.I.defineData(row, kv.first, kv.second.val);
      r->el.push_back(Value::obj(row));
    }
    touch(rt, o, r);
  };
  T(rt, "ListElement", "QtObject");

  MType* conn = T(rt, "Connections", "QtObject");
  conn->defaults["target"] = DefVal::null(); def(conn, "enabled", B(true));

  // animations
  MType* anim = T(rt, "Animation", "QtObject");
  def(anim, "running", B(false)); def(anim, "paused", B(false)); def(anim, "duration", N(250)); def(anim, "loops", N(1)); anim->defaults["target"] = DefVal::null();
  anim->defaults["targets"] = DefVal::null();
  def(anim, "property", S("")); def(anim, "properties", S("")); def(anim, "easing.type", N(0)); anim->defaults["from"] = DefVal(); anim->defaults["to"] = DefVal();
  anim->signals["finished"] = {}; anim->signals["started"] = {}; anim->signals["stopped"] = {};
  auto animSetRunning = [](bool v) { return [v](Runtime&, MObj& o, std::vector<Value>&) { o.set("running", Value::boolean(v)); return Value(); }; };
  anim->methods["start"] = animSetRunning(true);
  anim->methods["stop"] = animSetRunning(false);
  anim->methods["resume"] = animSetRunning(true);
  anim->methods["pause"] = animSetRunning(false);
  anim->methods["restart"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { if (o.boolean("running")) rt.stopRun(&o, false); o.set("running", Value::boolean(true)); return Value(); };
  anim->methods["complete"] = animSetRunning(false);
  for (const char* n : {"NumberAnimation", "PropertyAnimation", "ColorAnimation", "SpringAnimation", "PauseAnimation", "SequentialAnimation", "ParallelAnimation", "PropertyAction"}) T(rt, n, "Animation");
  rt.findType("SpringAnimation")->defaults["spring"] = N(3);
  rt.findType("SpringAnimation")->defaults["damping"] = N(0.4);
  rt.findType("PropertyAction")->defaults["value"] = DefVal();
  for (const char* n : {"Animation", "NumberAnimation", "PropertyAnimation", "ColorAnimation", "SpringAnimation", "PauseAnimation", "SequentialAnimation", "ParallelAnimation", "PropertyAction"})
    rt.findType(n)->onCreate = [](Runtime& rt, MObj& o) { rt.animObjs.push_back(&o); };
  T(rt, "Behavior", "QtObject");
  MType* state = T(rt, "State", "QtObject");
  def(state, "name", S("")); def(state, "when", B(false));
  MType* pc = T(rt, "PropertyChanges", "QtObject");
  pc->defaults["target"] = DefVal::null(); def(pc, "explicit", B(false)); def(pc, "restoreEntryValues", B(true)); def(pc, "enabled", B(true));
  MType* tr = T(rt, "Transition", "QtObject");
  def(tr, "from", S("*")); def(tr, "to", S("*")); def(tr, "reversible", B(false)); def(tr, "enabled", B(true));
  registerControls(rt);
}

// ------------------------------------------------------------------ globals (Qt, Theme, Easing, timers)
static Value colorFn(Runtime& rt, const Value& v, std::function<Color(Color)> f) {
  Color c;
  if (!v.isStr() || !parseColor(v.s->s, c)) return v;
  return rt.I.str(colorToString(f(c)));
}

void Runtime::setupGlobals() {
  js::Interp& I = this->I;
  auto defObj = [&](const char* name) { js::Obj* o = I.newObject(); I.defineData(I.global, name, Value::obj(o), js::P_HIDDEN); return o; };
  auto consts = [&](js::Obj* o, std::initializer_list<std::pair<const char*, double>> l) { for (auto& kv : l) I.defineData(o, kv.first, Value::num(kv.second)); };

  js::Obj* qt = defObj("Qt");
  consts(qt, {{"AlignLeft", 1}, {"AlignRight", 2}, {"AlignHCenter", 4}, {"AlignJustify", 8}, {"AlignTop", 32}, {"AlignBottom", 64}, {"AlignVCenter", 128}, {"AlignCenter", 132},
              {"LeftButton", 1}, {"RightButton", 2}, {"MiddleButton", 4}, {"LeftToRight", 0}, {"RightToLeft", 1}, {"Horizontal", 1}, {"Vertical", 2},
              {"ArrowCursor", 0}, {"PointingHandCursor", 13}, {"IBeamCursor", 4}, {"ControlModifier", 0x04000000}, {"ShiftModifier", 0x02000000}, {"AltModifier", 0x08000000}, {"NoModifier", 0}});
  {
    static const std::pair<const char*, m3::Key> ks[] = {{"Left", m3::Key::Left}, {"Right", m3::Key::Right}, {"Up", m3::Key::Up}, {"Down", m3::Key::Down},
      {"Home", m3::Key::Home}, {"End", m3::Key::End}, {"Backspace", m3::Key::Backspace}, {"Delete", m3::Key::Delete}, {"Return", m3::Key::Enter}, {"Enter", m3::Key::Enter},
      {"Escape", m3::Key::Escape}, {"Tab", m3::Key::Tab}, {"Space", m3::Key::Space}, {"PageUp", m3::Key::PageUp}, {"PageDown", m3::Key::PageDown},
      {"Insert", m3::Key::Insert}, {"Plus", m3::Key::Plus}, {"Minus", m3::Key::Minus}};
    for (auto& k : ks) I.defineData(qt, (std::string("Key_") + k.first).c_str(), Value::num((double)k.second));
    for (char c = 'A'; c <= 'Z'; c++) I.defineData(qt, (std::string("Key_") + c).c_str(), Value::num((double)m3::keyFromChar(c)));
    for (char c = '0'; c <= '9'; c++) I.defineData(qt, (std::string("Key_") + c).c_str(), Value::num((double)m3::keyFromChar(c)));
    for (int i = 1; i <= 12; i++) I.defineData(qt, ("Key_F" + std::to_string(i)).c_str(), Value::num((double)((int)m3::Key::F1 + i - 1)));
  }
  I.defineFn(qt, "rgba", 4, [](Interp& I, const Value&, Value* a, int n) -> Value {
    Color c{(float)I.toNumber(n > 0 ? a[0] : Value()), (float)I.toNumber(n > 1 ? a[1] : Value()), (float)I.toNumber(n > 2 ? a[2] : Value()), n > 3 ? (float)I.toNumber(a[3]) : 1.f};
    return I.str(colorToString(c));
  });
  I.defineFn(qt, "hsla", 4, [](Interp& I, const Value&, Value* a, int n) -> Value {
    float h = (float)I.toNumber(n > 0 ? a[0] : Value()), s = (float)I.toNumber(n > 1 ? a[1] : Value()), l = (float)I.toNumber(n > 2 ? a[2] : Value()), al = n > 3 ? (float)I.toNumber(a[3]) : 1.f;
    auto f = [&](float nn) { float k = std::fmod(nn + h * 12.f, 12.f); float aa = s * std::min(l, 1 - l); return l - aa * std::max(-1.f, std::min(std::min(k - 3, 9 - k), 1.f)); };
    return I.str(colorToString(Color{f(0), f(8), f(4), al}));
  });
  auto hsv = [](Color c, float& h, float& s, float& v) {
    float mx = std::max(c.r, std::max(c.g, c.b)), mn = std::min(c.r, std::min(c.g, c.b)), d = mx - mn;
    v = mx; s = mx > 0 ? d / mx : 0; h = 0;
    if (d > 0) { if (mx == c.r) h = std::fmod((c.g - c.b) / d, 6.f); else if (mx == c.g) h = (c.b - c.r) / d + 2; else h = (c.r - c.g) / d + 4; h /= 6; if (h < 0) h += 1; }
  };
  auto fromHsv = [](float h, float s, float v, float a) {
    float c = v * s, x = c * (1 - std::fabs(std::fmod(h * 6, 2.f) - 1)), m = v - c, r = 0, g = 0, b = 0; int i = (int)(h * 6) % 6;
    switch (i) { case 0: r = c; g = x; break; case 1: r = x; g = c; break; case 2: g = c; b = x; break; case 3: g = x; b = c; break; case 4: r = x; b = c; break; default: r = c; b = x; }
    return Color{r + m, g + m, b + m, a};
  };
  Runtime* self = this;
  I.defineFn(qt, "lighter", 2, [self, hsv, fromHsv](Interp& I, const Value&, Value* a, int n) -> Value {
    float f = n > 1 ? (float)I.toNumber(a[1]) : 1.5f;
    return colorFn(*self, n > 0 ? a[0] : Value(), [&](Color c) { float h, s, v; hsv(c, h, s, v); v *= f; if (v > 1) { s = std::max(0.f, s - (v - 1)); v = 1; } return fromHsv(h, s, v, c.a); });
  });
  I.defineFn(qt, "darker", 2, [self, hsv, fromHsv](Interp& I, const Value&, Value* a, int n) -> Value {
    float f = n > 1 ? (float)I.toNumber(a[1]) : 2.0f;
    return colorFn(*self, n > 0 ? a[0] : Value(), [&](Color c) { float h, s, v; hsv(c, h, s, v); return fromHsv(h, s, v / f, c.a); });
  });
  I.defineFn(qt, "tint", 2, [self](Interp& I, const Value&, Value* a, int n) -> Value {
    Color b, t;
    if (n < 2 || !a[0].isStr() || !a[1].isStr() || !parseColor(a[0].s->s, b) || !parseColor(a[1].s->s, t)) return n > 0 ? a[0] : Value();
    return self->I.str(colorToString(m3::over(b, t)));
  });
  I.defineFn(qt, "alpha", 2, [self](Interp& I, const Value&, Value* a, int n) -> Value {   // convenience: Qt.alpha(color, 0.5)
    float al = n > 1 ? (float)I.toNumber(a[1]) : 1.f;
    return colorFn(*self, n > 0 ? a[0] : Value(), [&](Color c) { c.a = al; return c; });
  });
  I.defineFn(qt, "quit", 0, [self](Interp&, const Value&, Value*, int) -> Value { if (self->app) self->app->quit(); return Value(); });
  I.defineFn(qt, "openUrlExternally", 1, [](Interp& I, const Value&, Value* a, int n) -> Value { if (n > 0) m3::plat::openUrl(I.toString(a[0])); return Value(); });
  I.defineFn(qt, "point", 2, [](Interp& I, const Value&, Value* a, int n) -> Value { js::Obj* o = I.newObject(); I.defineData(o, "x", n > 0 ? a[0] : Value::num(0)); I.defineData(o, "y", n > 1 ? a[1] : Value::num(0)); return Value::obj(o); });
  I.defineFn(qt, "size", 2, [](Interp& I, const Value&, Value* a, int n) -> Value { js::Obj* o = I.newObject(); I.defineData(o, "width", n > 0 ? a[0] : Value::num(0)); I.defineData(o, "height", n > 1 ? a[1] : Value::num(0)); return Value::obj(o); });
  I.defineFn(qt, "rect", 4, [](Interp& I, const Value&, Value* a, int n) -> Value { js::Obj* o = I.newObject(); const char* k[] = {"x", "y", "width", "height"}; for (int i = 0; i < 4; i++) I.defineData(o, k[i], i < n ? a[i] : Value::num(0)); return Value::obj(o); });
  I.defineFn(qt, "callLater", 1, [self](Interp&, const Value&, Value* a, int n) -> Value { if (n > 0) { Value f = a[0]; self->I.pin(f); self->afterFlush.push_back([self, f] { self->callFn(f); }); } return Value(); });
  I.defineFn(qt, "formatDateTime", 2, [](Interp& I, const Value&, Value* a, int n) -> Value {
    Value d = n > 0 ? a[0] : Value(); std::string fmt = n > 1 ? I.toString(a[1]) : "yyyy-MM-dd HH:mm:ss";
    auto get = [&](const char* m) { return (int)I.toNumber(I.call(I.get(d, m), d)); };
    static const char* mon[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    static const char* day[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    auto p2 = [](int v) { char b[8]; std::snprintf(b, sizeof b, "%02d", v); return std::string(b); };
    std::string out;
    for (size_t i = 0; i < fmt.size();) {
      auto starts = [&](const char* s) { return fmt.compare(i, std::strlen(s), s) == 0; };
      if (starts("yyyy")) { out += std::to_string(get("getFullYear")); i += 4; }
      else if (starts("yy")) { out += p2(get("getFullYear") % 100); i += 2; }
      else if (starts("MMMM")) { out += mon[get("getMonth")]; i += 4; }
      else if (starts("MMM")) { out += std::string(mon[get("getMonth")]).substr(0, 3); i += 3; }
      else if (starts("MM")) { out += p2(get("getMonth") + 1); i += 2; }
      else if (starts("dddd")) { out += day[get("getDay")]; i += 4; }
      else if (starts("ddd")) { out += std::string(day[get("getDay")]).substr(0, 3); i += 3; }
      else if (starts("dd")) { out += p2(get("getDate")); i += 2; }
      else if (starts("d")) { out += std::to_string(get("getDate")); i += 1; }
      else if (starts("HH")) { out += p2(get("getHours")); i += 2; }
      else if (starts("H")) { out += std::to_string(get("getHours")); i += 1; }
      else if (starts("hh")) { int h = get("getHours") % 12; out += p2(h ? h : 12); i += 2; }
      else if (starts("mm")) { out += p2(get("getMinutes")); i += 2; }
      else if (starts("ss")) { out += p2(get("getSeconds")); i += 2; }
      else if (starts("AP") || starts("ap")) { out += get("getHours") < 12 ? "AM" : "PM"; i += 2; }
      else if (starts("zzz")) { char b[8]; std::snprintf(b, sizeof b, "%03d", get("getMilliseconds")); out += b; i += 3; }
      else out += fmt[i++];
    }
    return I.str(out);
  });
  I.defineFn(qt, "formatDate", 2, [qt](Interp& I, const Value&, Value* a, int n) -> Value { return I.call(I.get(Value::obj(qt), "formatDateTime"), Value(), {n > 0 ? a[0] : Value(), I.str(n > 1 ? I.toString(a[1]) : "yyyy-MM-dd")}); });
  I.defineFn(qt, "formatTime", 2, [qt](Interp& I, const Value&, Value* a, int n) -> Value { return I.call(I.get(Value::obj(qt), "formatDateTime"), Value(), {n > 0 ? a[0] : Value(), I.str(n > 1 ? I.toString(a[1]) : "HH:mm:ss")}); });
  js::Obj* plat = I.newObject();
#ifdef _WIN32
  I.defineData(plat, "os", I.str("windows"));
#else
  I.defineData(plat, "os", I.str("linux"));
#endif
  I.defineData(qt, "platform", Value::obj(plat));
  js::Obj* application = I.newObject(); I.defineData(application, "name", I.str("m3ml")); I.defineData(qt, "application", Value::obj(application));
  I.defineData(I.global, "Application", Value::obj(application), js::P_HIDDEN);
  I.defineFn(qt, "createComponent", 1, [self](Interp& I, const Value&, Value* a, int n) -> Value {
    std::string path = n > 0 ? I.toString(a[0]) : "";
    if (!path.empty() && path[0] != '/') path = self->baseDir + "/" + path;
    Document* d = nullptr;
    try { d = self->loadDoc(path); } catch (ParseError& e) { self->warn(e.msg); }
    if (!d || !d->root) return Value::null();
    MObj* c = self->createType("Component", self->root() ? self->root()->defCtx : nullptr, nullptr);
    c->def = d->root; c->defOuter = self->newCtx(d, nullptr);
    return Value::obj(c);
  });

  js::Obj* tx = defObj("Text");
  consts(tx, {{"AlignLeft", 1}, {"AlignRight", 2}, {"AlignHCenter", 4}, {"AlignJustify", 8}, {"AlignTop", 32}, {"AlignBottom", 64}, {"AlignVCenter", 128},
              {"NoWrap", 0}, {"WordWrap", 1}, {"WrapAnywhere", 2}, {"Wrap", 3}, {"ElideLeft", 0}, {"ElideRight", 1}, {"ElideMiddle", 2}, {"ElideNone", 3},
              {"PlainText", 0}, {"RichText", 1}, {"StyledText", 4}, {"AutoText", 2}});
  js::Obj* ea = defObj("Easing");
  consts(ea, {{"Linear", 0}, {"InQuad", 1}, {"OutQuad", 2}, {"InOutQuad", 3}, {"InCubic", 4}, {"OutCubic", 5}, {"InOutCubic", 6}, {"InQuart", 7}, {"OutQuart", 8},
              {"InOutQuart", 9}, {"InSine", 10}, {"OutSine", 11}, {"InOutSine", 12}, {"InExpo", 13}, {"OutExpo", 14}, {"InOutExpo", 15}, {"InBack", 16}, {"OutBack", 17},
              {"InOutBack", 18}, {"InElastic", 19}, {"OutElastic", 20}, {"InOutElastic", 21}, {"InBounce", 22}, {"OutBounce", 23}, {"InOutBounce", 24}, {"InCirc", 25},
              {"OutCirc", 26}, {"InOutCirc", 27}, {"InQuint", 28}, {"OutQuint", 29}, {"InOutQuint", 30}});
  js::Obj* an = defObj("Animation");
  consts(an, {{"Infinite", -2}});
  js::Obj* im = defObj("Image");
  consts(im, {{"Stretch", 0}, {"PreserveAspectFit", 1}, {"PreserveAspectCrop", 2}, {"Tile", 3}, {"Pad", 6}, {"Null", 0}, {"Ready", 1}, {"Loading", 2}, {"Error", 3}});
  js::Obj* tf = defObj("TextField");
  consts(tf, {{"Normal", 0}, {"NoEcho", 1}, {"Password", 2}, {"PasswordEchoOnEdit", 3}});
  js::Obj* ti = defObj("TextInput");
  consts(ti, {{"Normal", 0}, {"NoEcho", 1}, {"Password", 2}, {"PasswordEchoOnEdit", 3}});
  js::Obj* ff = defObj("Font");
  consts(ff, {{"Thin", 100}, {"Light", 300}, {"Normal", 400}, {"Medium", 500}, {"DemiBold", 600}, {"Bold", 700}, {"Black", 900}});

  // setTimeout / setInterval backed by the frame loop
  struct JsTimer { double due; double interval; Value fn; int id; bool repeat; };
  auto timersPtr = std::make_shared<std::vector<JsTimer>>();
  auto nextId = std::make_shared<int>(1);
  I.rootTracers.push_back([timersPtr](js::Marker& m) { for (auto& t : *timersPtr) m.mark(t.fn); });
  auto mkTimer = [self, timersPtr, nextId](bool repeat) {
    return [self, timersPtr, nextId, repeat](Interp& I, const Value&, Value* a, int n) -> Value {
      if (n < 1) return Value();
      double ms = n > 1 ? std::max(0.0, I.toNumber(a[1])) : 0.0;
      JsTimer t{self->now + ms / 1000.0, ms / 1000.0, a[0], (*nextId)++, repeat};
      timersPtr->push_back(t);
      if (self->app) { self->app->wakeIn(ms / 1000.0); }
      return Value::num(t.id);
    };
  };
  I.defineFn(I.global, "setTimeout", 2, mkTimer(false));
  I.defineFn(I.global, "setInterval", 2, mkTimer(true));
  auto clear = [timersPtr](Interp& I, const Value&, Value* a, int n) -> Value {
    if (n > 0) { int id = (int)I.toNumber(a[0]); timersPtr->erase(std::remove_if(timersPtr->begin(), timersPtr->end(), [&](JsTimer& t) { return t.id == id; }), timersPtr->end()); }
    return Value();
  };
  I.defineFn(I.global, "clearTimeout", 1, clear);
  I.defineFn(I.global, "clearInterval", 1, clear);
  // driven from the frame callback
  tickJs = [self, timersPtr]() {
    for (size_t i = 0; i < timersPtr->size();) {
      JsTimer t = (*timersPtr)[i];
      if (t.due > self->now) { if (self->app) self->app->wakeIn(t.due - self->now); ++i; continue; }
      if (t.repeat) { (*timersPtr)[i].due = self->now + std::max(0.001, t.interval); if (self->app) self->app->wakeIn(std::max(0.001, t.interval)); ++i; }
      else timersPtr->erase(timersPtr->begin() + i);
      self->callFn(t.fn);
      i = std::min(i, timersPtr->size());
    }
  };
}

}  // namespace m3ml
