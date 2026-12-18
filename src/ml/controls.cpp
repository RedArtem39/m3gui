// Overlay-style and compound controls: Menu, Dialog, Drawer, Popup, ComboBox, TabBar, SpinBox, Chip, Fab, Icon, Snackbar.
#include <algorithm>
#include <cmath>
#include "../m3/basic.hpp"
#include "../m3/components.hpp"
#include "../m3/components2.hpp"
#include "../m3/components3.hpp"
#include "../m3/overlays.hpp"
#include "../m3/overlays2.hpp"
#include "../m3/theme.hpp"
#include "view.hpp"

namespace m3ml {

using js::Value;
using m3::BtnVariant;

namespace {
Value num(double d) { return Value::num(d); }
DefVal N(double v) { return DefVal::num(v); }
DefVal B(bool v) { return DefVal::boolean(v); }
DefVal S(const char* v) { return DefVal::str(v); }
void def(MType* t, const char* n, DefVal v) { t->defaults[n] = std::move(v); }
MType* T(Runtime& rt, const char* name, const char* base) { return rt.defineType(name, base, false); }
MType* TV(Runtime& rt, const char* name, const char* base) { return rt.defineType(name, base, true); }

template <class X> X* auxOf(MObj& o) {
  if (!o.aux) o.aux = std::make_shared<X>();
  return static_cast<X*>(o.aux.get());
}
struct OpenState { bool open = false; };

bool isOpen(MObj& o) { return o.boolean("visible") || o.boolean("opened"); }
void setOpen(Runtime& rt, MObj* o, bool v) {
  if (o->dead) return;
  bool was = isOpen(*o);
  o->set("visible", Value::boolean(v)); o->set("opened", Value::boolean(v));
  if (was != v) rt.emit(o, v ? "opened" : "closed");
  if (rt.app) rt.app->invalidate();
}

// collect `Type`-named direct kids
std::vector<MObj*> kidsOf(MObj& o, const char* type) {
  std::vector<MObj*> out;
  for (MObj* k : o.kids) if (!k->dead && k->isA(type)) out.push_back(k);
  return out;
}

// children that should be laid out as content (everything visual)
m3::Element contentColumn(Runtime& rt, MObj& o, float spacing = 8) {
  ItemProps p; p.obj = &o; p.kind = IK::Column; p.spacing = spacing; p.layouts = true;
  return buildChildren(rt, o, IK::Column, p);
}

std::vector<std::string> modelStrings(Runtime& rt, MObj& o, std::vector<Value>* raw = nullptr) {
  std::vector<std::string> out;
  Value m = o.get("model");
  std::string role = o.str("textRole");
  std::vector<Value> rows;
  if (m.isObj() && m.o->kind == js::Kind::Array) rows = static_cast<js::ArrayObj*>(m.o)->el;
  else if (m.isObj()) if (auto* mo = dynamic_cast<MObj*>(m.o)) { Value r = mo->get("\x01rows"); if (r.isObj() && r.o->kind == js::Kind::Array) rows = static_cast<js::ArrayObj*>(r.o)->el; }
  for (auto& v : rows) {
    Value x = v;
    if (v.isObj() && v.o->kind != js::Kind::Array) x = rt.I.get(v, role.empty() ? "text" : role);
    out.push_back(rt.I.toString(x));
    if (raw) raw->push_back(v);
  }
  return out;
}
}  // namespace

void registerControls(Runtime& rt) {
  // ---- MenuItem / Menu
  MType* mi = T(rt, "MenuItem", "QtObject");
  def(mi, "text", S("")); def(mi, "icon.name", S("")); def(mi, "enabled", B(true)); def(mi, "shortcut", S(""));
  mi->signals["triggered"] = {};
  T(rt, "MenuSeparator", "QtObject");
  MType* menu = TV(rt, "Menu", "Item");
  def(menu, "visible", B(false)); def(menu, "opened", B(false)); def(menu, "currentIndex", N(-1));
  menu->signals["opened"] = {}; menu->signals["closed"] = {};
  menu->methods["open"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, true); return Value(); };
  menu->methods["popup"] = menu->methods["open"];
  menu->methods["close"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); return Value(); };
  menu->build = [](Runtime& rt, MObj& o) {
    std::vector<m3::MenuItem> items; std::vector<MObj*> map;
    for (MObj* k : o.kids) {
      if (k->dead) continue;
      if (k->isA("MenuSeparator")) { m3::MenuItem d; d.divider = true; items.push_back(d); map.push_back(nullptr); }
      else if (k->isA("MenuItem")) {
        m3::MenuItem it; it.label = k->str("text"); it.icon = k->str("icon.name"); it.trailing = k->str("shortcut"); it.enabled = k->boolean("enabled", true);
        items.push_back(it); map.push_back(k);
      }
    }
    Runtime* r = &rt; MObj* self = &o;
    return m3::Menu(isOpen(o), items,
      [r, self, map](int i) { setOpen(*r, self, false); if (i >= 0 && i < (int)map.size() && map[i] && !map[i]->dead) r->emit(map[i], "triggered"); },
      [r, self] { setOpen(*r, self, false); });
  };

  // ---- Dialog
  MType* dlg = TV(rt, "Dialog", "Item");
  def(dlg, "title", S("")); def(dlg, "text", S("")); def(dlg, "visible", B(false)); def(dlg, "opened", B(false)); def(dlg, "standardButtons", N(0)); def(dlg, "modal", B(true));
  def(dlg, "acceptText", S("")); def(dlg, "rejectText", S(""));
  for (const char* s : {"accepted", "rejected", "opened", "closed"}) dlg->signals[s] = {};
  dlg->methods["open"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, true); return Value(); };
  dlg->methods["close"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); return Value(); };
  dlg->methods["accept"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); rt.emit(&o, "accepted"); return Value(); };
  dlg->methods["reject"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); rt.emit(&o, "rejected"); return Value(); };
  dlg->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    std::vector<m3::Element> col;
    if (!o.str("title").empty()) col.push_back(m3::Text(o.str("title"), m3::theme().type.headlineSmall));
    if (!o.str("text").empty()) col.push_back(m3::Text(o.str("text"), m3::theme().type.bodyMedium, m3::theme().colors.onSurfaceVariant));
    ItemProps p; p.obj = &o; p.kind = IK::Column; p.spacing = 8; p.layouts = true;
    col.push_back(buildChildren(rt, o, IK::Column, p));
    int sb = (int)o.num("standardButtons");
    std::vector<m3::Element> btns;
    auto add = [&](const char* label, bool accept) {
      btns.push_back(m3::Button(label, [r, self, accept] { setOpen(*r, self, false); r->emit(self, accept ? "accepted" : "rejected"); }, BtnVariant::Text));
    };
    if (sb & 2) add("Cancel", false);
    if (sb & 8) add("No", false);
    if (sb & 16) add("Close", false);
    if (sb & 32) add("Save", true);
    if (sb & 4) add("Yes", true);
    if (sb & 1) add("OK", true);
    if (!o.str("acceptText").empty()) add(o.str("acceptText").c_str(), true);
    if (!btns.empty()) col.push_back(m3::Row(std::move(btns), 8, m3::Align::Center, m3::Arrange::End).fillWidth());
    m3::Element content = m3::Column(std::move(col), 16);
    content.mod.padding = m3::Insets::all(24);
    content.mod.minWidth = 280;
    return m3::Dialog(isOpen(o), [r, self] { setOpen(*r, self, false); r->emit(self, "rejected"); }, std::move(content));
  };
  MType* dc = rt.findType("Dialog"); (void)dc;

  // ---- Drawer
  MType* drawer = TV(rt, "Drawer", "Item");
  def(drawer, "visible", B(false)); def(drawer, "opened", B(false)); def(drawer, "width", N(320));
  drawer->signals["opened"] = {}; drawer->signals["closed"] = {};
  drawer->methods["open"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, true); return Value(); };
  drawer->methods["close"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); return Value(); };
  drawer->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    return m3::ModalDrawer(isOpen(o), [r, self] { setOpen(*r, self, false); }, contentColumn(rt, o, 0), (float)o.num("width", 320));
  };

  // ---- Popup
  MType* popup = TV(rt, "Popup", "Item");
  def(popup, "visible", B(false)); def(popup, "opened", B(false)); def(popup, "padding", N(12)); def(popup, "modal", B(false));
  popup->signals["opened"] = {}; popup->signals["closed"] = {};
  popup->methods["open"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, true); return Value(); };
  popup->methods["close"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); return Value(); };
  popup->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    m3::PopupProps pp; pp.open = isOpen(o); pp.padding = (float)o.num("padding", 12);
    pp.onDismiss = [r, self] { setOpen(*r, self, false); };
    return m3::Popup(pp, contentColumn(rt, o, 8));
  };

  // ---- Snackbar
  MType* snack = TV(rt, "Snackbar", "Item");
  def(snack, "text", S("")); def(snack, "actionText", S("")); def(snack, "visible", B(false)); def(snack, "opened", B(false)); def(snack, "duration", N(4));
  snack->signals["actionTriggered"] = {}; snack->signals["closed"] = {};
  snack->methods["show"] = [](Runtime& rt, MObj& o, std::vector<Value>& a) { if (!a.empty()) o.set("text", a[0]); setOpen(rt, &o, true); return Value(); };
  snack->methods["open"] = snack->methods["show"];
  snack->methods["close"] = [](Runtime& rt, MObj& o, std::vector<Value>&) { setOpen(rt, &o, false); return Value(); };
  snack->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    return m3::Snackbar(isOpen(o), o.str("text"), o.str("actionText"), [r, self] { r->emit(self, "actionTriggered"); setOpen(*r, self, false); }, [r, self] { setOpen(*r, self, false); }, (float)o.num("duration", 4));
  };

  // ---- ComboBox
  MType* cb = TV(rt, "ComboBox", "Item");
  def(cb, "currentIndex", N(-1)); def(cb, "currentText", S("")); def(cb, "displayText", S("")); def(cb, "label", S("")); def(cb, "textRole", S("")); def(cb, "outlined", B(true));
  cb->defaults["model"] = DefVal::list();
  cb->signals["activated"] = {"index"}; cb->signals["accepted"] = {};
  cb->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    std::vector<std::string> items = modelStrings(rt, o);
    int idx = (int)o.num("currentIndex", -1);
    if (idx < 0 && !items.empty() && !o.isSet("currentIndex")) { idx = 0; o.prop("currentIndex")->val = num(0); }
    std::string cur = idx >= 0 && idx < (int)items.size() ? items[idx] : "";
    if (o.str("currentText") != cur) o.set("currentText", rt.I.str(cur), true);
    OpenState* os = auxOf<OpenState>(o);
    m3::Element e = m3::ExposedDropdown(o.str("label"), o.boolean("\x01none") ? "" : cur, items, os->open,
      [os, r](bool v) { os->open = v; if (r->app) r->app->invalidate(); },
      [r, self, os](int i) { os->open = false; if (self->dead) return; self->set("currentIndex", num(i)); r->emit(self, "activated", {num(i)}); },
      o.boolean("outlined", true), idx);
    if (!o.isSet("width")) e.mod.minWidth = 200;
    return e;
  };

  // ---- TabBar / TabButton
  MType* tb = TV(rt, "TabBar", "Item");
  def(tb, "currentIndex", N(0)); def(tb, "secondary", B(false)); def(tb, "scrollable", B(false));
  T(rt, "TabButton", "QtObject");
  def(rt.findType("TabButton"), "text", S("")); def(rt.findType("TabButton"), "icon.name", S(""));
  tb->build = [](Runtime& rt, MObj& o) {
    std::vector<m3::TabItem> tabs;
    for (MObj* k : kidsOf(o, "TabButton")) tabs.push_back({k->str("text"), k->str("icon.name")});
    MObj* self = &o;
    auto sel = [self](int i) { if (!self->dead) self->set("currentIndex", num(i)); };
    int cur = (int)o.num("currentIndex");
    m3::Element e = o.boolean("scrollable") ? m3::ScrollableTabs(tabs, cur, sel, o.boolean("secondary")) : m3::TabRow(tabs, cur, sel, o.boolean("secondary"));
    e.mod.fillW = true;
    (void)rt;
    return e;
  };

  // ---- SpinBox
  MType* sp = TV(rt, "SpinBox", "Item");
  def(sp, "value", N(0)); def(sp, "from", N(0)); def(sp, "to", N(99)); def(sp, "stepSize", N(1));
  sp->signals["valueModified"] = {};
  sp->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    double v = o.num("value"), lo = o.num("from"), hi = o.num("to"), st = o.num("stepSize", 1);
    auto change = [r, self, lo, hi, st](int dir) {
      return [r, self, lo, hi, st, dir] { if (self->dead) return; double nv = std::min(hi, std::max(lo, self->num("value") + dir * st)); self->set("value", num(nv)); r->emit(self, "valueModified"); };
    };
    char buf[32]; std::snprintf(buf, sizeof buf, "%g", v);
    m3::Element label = m3::CenteredText(buf, m3::theme().type.titleMedium, m3::theme().colors.onSurface);
    label.mod.minWidth = 48;
    return m3::Row({m3::IconButton("remove", change(-1), BtnVariant::Tonal), std::move(label), m3::IconButton("add", change(1), BtnVariant::Tonal)}, 8);
  };

  // ---- Chip
  MType* chip = TV(rt, "Chip", "Item");
  def(chip, "text", S("")); def(chip, "icon.name", S("")); def(chip, "checkable", B(false)); def(chip, "checked", B(false)); def(chip, "closable", B(false));
  chip->signals["clicked"] = {}; chip->signals["toggled"] = {}; chip->signals["removed"] = {};
  chip->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    std::string icon = o.str("icon.name"), t = o.str("text");
    if (o.boolean("closable")) return m3::InputChip(t, [r, self] { r->emit(self, "removed"); }, icon);
    if (o.boolean("checkable")) return m3::FilterChip(t, o.boolean("checked"), [r, self](bool c) { if (self->dead) return; self->set("checked", Value::boolean(c)); r->emit(self, "toggled"); r->emit(self, "clicked"); }, icon);
    return m3::AssistChip(t, [r, self] { r->emit(self, "clicked"); }, icon);
  };

  // ---- Fab
  MType* fab = TV(rt, "Fab", "Item");
  def(fab, "icon.name", S("add")); def(fab, "text", S("")); def(fab, "size", N(1));
  fab->signals["clicked"] = {};
  fab->build = [](Runtime& rt, MObj& o) {
    Runtime* r = &rt; MObj* self = &o;
    auto click = [r, self] { r->emit(self, "clicked"); };
    if (!o.str("text").empty()) return m3::ExtendedFab(o.str("icon.name"), o.str("text"), click);
    return m3::Fab(o.str("icon.name"), click, (m3::FabSize)std::min(2, std::max(0, (int)o.num("size", 1))));
  };
  T(rt, "RoundButtonFab", "Fab");

  // ---- Icon
  MType* icon = TV(rt, "Icon", "Item");
  def(icon, "name", S("")); def(icon, "size", N(24)); def(icon, "color", S("")); def(icon, "fill", N(0));
  icon->build = [](Runtime& rt, MObj& o) {
    m3::Color c = colorOf(rt, o, "color", m3::Color{0, 0, 0, 0});
    return m3::Icon(o.str("name"), (float)o.num("size", 24), c, (float)o.num("fill", 0));
  };

  // constants
  js::Interp& I = rt.I;
  js::Obj* d = I.newObject();
  for (auto& kv : std::initializer_list<std::pair<const char*, double>>{{"Ok", 1}, {"Cancel", 2}, {"Yes", 4}, {"No", 8}, {"Close", 16}, {"Save", 32}}) I.defineData(d, kv.first, Value::num(kv.second));
  I.defineData(I.global, "Dialog", Value::obj(d), js::P_HIDDEN);
}

}  // namespace m3ml
