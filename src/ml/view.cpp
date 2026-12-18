#include "view.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include "../core/app.hpp"
#include "../m3/theme.hpp"

namespace m3ml {

using m3::Corners;
using m3::ShapeStyle;
using js::Value;

namespace {
constexpr int AL_LEFT = 1, AL_RIGHT = 2, AL_HCENTER = 4, AL_TOP = 32, AL_BOTTOM = 64, AL_VCENTER = 128;
float clamp0(float v) { return v < 0 ? 0 : v; }
}  // namespace

// ------------------------------------------------------------------ ItemW
void ItemW::paint(Canvas& cv) {
  if (!p.rect || bounds.w <= 0 || bounds.h <= 0) return;
  if (p.color.a <= 0 && !(p.bw > 0 && p.border.a > 0)) return;
  ShapeStyle st; st.fill = p.color; st.border = p.border; st.borderWidth = p.bw;
  cv.rrect(bounds, Corners::all(p.radius).clamped(bounds.w, bounds.h), st);
}

void ItemW::paintTree(Canvas& cv) {
  float saved = cv.opacity();
  if (p.opacity < 1) cv.setOpacity(saved * std::max(0.f, p.opacity));
  Widget::paintTree(cv);
  cv.setOpacity(saved);
}

Vec2 ItemW::onMeasure(const Constraints& c) {
  switch (p.kind) {
    case IK::Row: case IK::Column: return measureLinear(c);
    case IK::Grid: return measureGrid(c);
    case IK::Flow: return measureFlow(c);
    default: return measureFree(c);
  }
}

void ItemW::onPlace(Rect r) {
  if (p.obj && !p.obj->dead) {
    p.obj->setLayout("width", bounds.w); p.obj->setLayout("height", bounds.h);
    float px = parent ? parent->bounds.x : 0, py = parent ? parent->bounds.y : 0;
    p.obj->setLayout("x", bounds.x - px); p.obj->setLayout("y", bounds.y - py);
  }
  switch (p.kind) {
    case IK::Row: case IK::Column: placeLinear(r); break;
    case IK::Grid: placeGrid(r); break;
    case IK::Flow: placeFlow(r); break;
    default: placeFree(r); break;
  }
}

// ---- free layout (Item / Rectangle / Window content / Stack)
Vec2 ItemW::measureFree(const Constraints&) {
  nat_.assign(kids.size(), {});
  float bw = 0, bh = 0;
  for (size_t i = 0; i < kids.size(); i++) {
    const ChildInfo& ci = p.kids[i];
    Vec2 s = kids[i]->measure(Constraints::loose(kInf, kInf));
    nat_[i] = s;
    float mx = (ci.hasX ? ci.x : 0) + (ci.a[E_LEFT].kind ? ci.m[E_LEFT] : 0) + (ci.fill ? ci.m[E_LEFT] : 0);
    float my = (ci.hasY ? ci.y : 0) + (ci.a[E_TOP].kind ? ci.m[E_TOP] : 0) + (ci.fill ? ci.m[E_TOP] : 0);
    float mr = ci.fill || ci.a[E_RIGHT].kind ? ci.m[E_RIGHT] : 0, mb = ci.fill || ci.a[E_BOTTOM].kind ? ci.m[E_BOTTOM] : 0;
    bw = std::max(bw, mx + s.x + mr);
    bh = std::max(bh, my + s.y + mb);
  }
  if (p.kind == IK::Stack) { bw = bh = 0; for (auto& s : nat_) { bw = std::max(bw, s.x); bh = std::max(bh, s.y); } }
  return {bw, bh};
}

void ItemW::placeFree(Rect r) {
  const size_t n = kids.size();
  struct R { float x = 0, y = 0, w = 0, h = 0; int state = 0; };
  std::vector<R> rc(n);
  R parentR{r.x, r.y, r.w, r.h, 2};
  std::function<R&(int)> resolve;
  auto targetRect = [&](int kind, int idx) -> R& {
    if (kind == 2 && idx >= 0 && idx < (int)n) return resolve(idx);
    return parentR;
  };
  auto edgeVal = [&](const AnchorRef& a) -> float {
    R& t = targetRect(a.kind, a.idx);
    switch (a.edge) {
      case E_LEFT: return t.x; case E_RIGHT: return t.x + t.w; case E_TOP: return t.y; case E_BOTTOM: return t.y + t.h;
      case E_HCENTER: return t.x + t.w / 2; default: return t.y + t.h / 2;
    }
  };
  resolve = [&](int i) -> R& {
    R& out = rc[i];
    if (out.state == 2) return out;
    if (out.state == 1) { out = {r.x, r.y, nat_[i].x, nat_[i].y, 2}; return out; }   // cycle: fall back
    out.state = 1;
    const ChildInfo& ci = p.kids[i];
    float w = ci.w >= 0 ? ci.w : nat_[i].x, h = ci.h >= 0 ? ci.h : nat_[i].y;
    float x = r.x + (ci.hasX ? ci.x : 0), y = r.y + (ci.hasY ? ci.y : 0);
    if (ci.fill) {
      R& t = targetRect(ci.fillTarget, ci.fillIdx);
      x = t.x + ci.m[E_LEFT]; y = t.y + ci.m[E_TOP]; w = clamp0(t.w - ci.m[E_LEFT] - ci.m[E_RIGHT]); h = clamp0(t.h - ci.m[E_TOP] - ci.m[E_BOTTOM]);
    } else {
      bool L = ci.a[E_LEFT].kind, Rr = ci.a[E_RIGHT].kind, HC = ci.a[E_HCENTER].kind, T = ci.a[E_TOP].kind, B = ci.a[E_BOTTOM].kind, VC = ci.a[E_VCENTER].kind;
      if (L && Rr) { float l = edgeVal(ci.a[E_LEFT]) + ci.m[E_LEFT], rr = edgeVal(ci.a[E_RIGHT]) - ci.m[E_RIGHT]; x = l; w = clamp0(rr - l); }
      else if (L) x = edgeVal(ci.a[E_LEFT]) + ci.m[E_LEFT];
      else if (Rr) x = edgeVal(ci.a[E_RIGHT]) - ci.m[E_RIGHT] - w;
      else if (HC) x = edgeVal(ci.a[E_HCENTER]) - w / 2 + ci.m[E_HCENTER];
      if (T && B) { float t = edgeVal(ci.a[E_TOP]) + ci.m[E_TOP], b = edgeVal(ci.a[E_BOTTOM]) - ci.m[E_BOTTOM]; y = t; h = clamp0(b - t); }
      else if (T) y = edgeVal(ci.a[E_TOP]) + ci.m[E_TOP];
      else if (B) y = edgeVal(ci.a[E_BOTTOM]) - ci.m[E_BOTTOM] - h;
      else if (VC) y = edgeVal(ci.a[E_VCENTER]) - h / 2 + ci.m[E_VCENTER];
      if (ci.centerIn) { R& t = targetRect(ci.centerTarget, ci.centerIdx); x = t.x + t.w / 2 - w / 2 + ci.m[E_HCENTER]; y = t.y + t.h / 2 - h / 2 + ci.m[E_VCENTER]; }
    }
    if (p.kind == IK::Stack && !ci.fill) { x = r.x; y = r.y; w = r.w; h = r.h; }
    out = {x, y, w, h, 2};
    return out;
  };
  for (size_t i = 0; i < n; i++) {
    R& q = resolve((int)i);
    kids[i]->measure(Constraints::tight(q.w, q.h));
    kids[i]->place({q.x, q.y, q.w, q.h});
  }
}

// ---- linear layouts (Row / Column / RowLayout / ColumnLayout)
Vec2 ItemW::measureLinear(const Constraints& c) {
  const bool vert = p.kind == IK::Column;
  nat_.assign(kids.size(), {});
  float main = 0, cross = 0; int count = 0; bool anyFill = false;
  for (size_t i = 0; i < kids.size(); i++) {
    const ChildInfo& ci = p.kids[i];
    Vec2 s = kids[i]->measure(Constraints::loose(kInf, kInf));
    if (p.layouts) {
      if (ci.prefW >= 0) s.x = ci.prefW; if (ci.prefH >= 0) s.y = ci.prefH;
      s.x = std::min(std::max(s.x, ci.minW), ci.maxW); s.y = std::min(std::max(s.y, ci.minH), ci.maxH);
      s.x += ci.lm + ci.rm; s.y += ci.tm + ci.bm;
      if (vert ? ci.fillH : ci.fillW) anyFill = true;
    }
    nat_[i] = s;
    main += vert ? s.y : s.x; cross = std::max(cross, vert ? s.x : s.y); count++;
  }
  if (count > 1) main += p.spacing * (count - 1);
  float padMain = vert ? p.pt + p.pb : p.pl + p.pr, padCross = vert ? p.pl + p.pr : p.pt + p.pb;
  main += padMain; cross += padCross;
  float maxMain = vert ? c.maxH : c.maxW;
  if (anyFill && maxMain < kInf) main = std::max(main, maxMain);
  return vert ? Vec2{cross, main} : Vec2{main, cross};
}

void ItemW::placeLinear(Rect r) {
  const bool vert = p.kind == IK::Column;
  const size_t n = kids.size();
  if (!n) return;
  float ix = r.x + p.pl, iy = r.y + p.pt, iw = clamp0(r.w - p.pl - p.pr), ih = clamp0(r.h - p.pt - p.pb);
  float availMain = vert ? ih : iw, availCross = vert ? iw : ih;
  std::vector<float> mainSz(n), crossSz(n);
  float total = 0; int fills = 0; float fillWeight = 0;
  for (size_t i = 0; i < n; i++) {
    const ChildInfo& ci = p.kids[i];
    mainSz[i] = vert ? nat_[i].y : nat_[i].x; crossSz[i] = vert ? nat_[i].x : nat_[i].y;
    total += mainSz[i];
    if (p.layouts && (vert ? ci.fillH : ci.fillW)) { fills++; fillWeight += vert ? ci.weightH : ci.weightW; }
  }
  total += p.spacing * (float)(n - 1);
  if (fills) {
    float extra = availMain - total;
    for (size_t i = 0; i < n; i++) {
      const ChildInfo& ci = p.kids[i];
      if (!(vert ? ci.fillH : ci.fillW)) continue;
      float wgt = vert ? ci.weightH : ci.weightW;
      float v = mainSz[i] + extra * wgt / std::max(0.0001f, fillWeight);
      float mn = vert ? ci.minH : ci.minW, mx = vert ? ci.maxH : ci.maxW;
      mainSz[i] = std::min(std::max(v, mn), mx);
    }
  }
  float pos = vert ? iy : ix;
  if (p.reverse) {
    float used = 0; for (size_t i = 0; i < n; i++) used += mainSz[i]; used += p.spacing * (float)(n - 1);
    pos = (vert ? iy + availMain : ix + availMain);
    for (size_t k = 0; k < n; k++) {
      size_t i = k; const ChildInfo& ci = p.kids[i];
      pos -= mainSz[i];
      float cs = crossSz[i];
      float mLead = vert ? ci.tm : ci.lm, mTrail = vert ? ci.bm : ci.rm, cLead = vert ? ci.lm : ci.tm, cTrail = vert ? ci.rm : ci.bm;
      (void)mLead; (void)mTrail;
      if (p.layouts && (vert ? ci.fillW : ci.fillH)) cs = clamp0(availCross - cLead - cTrail);
      float off = 0;
      int al = ci.align; bool center = vert ? (al & AL_HCENTER) : (al & AL_VCENTER), end = vert ? (al & AL_RIGHT) : (al & AL_BOTTOM);
      if (center) off = (availCross - cs) / 2; else if (end) off = availCross - cs - cTrail; else off = cLead;
      float ox = vert ? ix + off : pos, oy = vert ? pos : iy + off;
      float w = vert ? cs : mainSz[i], h = vert ? mainSz[i] : cs;
      kids[i]->measure(Constraints::tight(w - (vert ? ci.lm + ci.rm : ci.lm + ci.rm), h)); kids[i]->place({ox, oy, w, h});
      pos -= p.spacing;
    }
    return;
  }
  for (size_t i = 0; i < n; i++) {
    const ChildInfo& ci = p.kids[i];
    float cs = crossSz[i];
    float cLead = vert ? ci.lm : ci.tm, cTrail = vert ? ci.rm : ci.bm;
    float mLead = vert ? ci.tm : ci.lm, mTrail = vert ? ci.bm : ci.rm;
    bool stretch = (p.layouts && (vert ? ci.fillW : ci.fillH)) || (ci.fill) || (!p.layouts && p.cross == 3);
    if (stretch) cs = clamp0(availCross - cLead - cTrail);
    int al = ci.align;
    bool center = (vert ? (al & AL_HCENTER) : (al & AL_VCENTER)) || (!al && p.cross == 1) || ci.a[vert ? E_HCENTER : E_VCENTER].kind;
    bool end = (vert ? (al & AL_RIGHT) : (al & AL_BOTTOM)) || (!al && p.cross == 2) || ci.a[vert ? E_RIGHT : E_BOTTOM].kind;
    float off;
    if (center) off = (availCross - cs) / 2 + (p.layouts ? 0 : (vert ? ci.m[E_HCENTER] : ci.m[E_VCENTER]));
    else if (end) off = availCross - cs - cTrail;
    else off = cLead + (p.layouts ? 0 : (vert ? (ci.hasX ? ci.x : 0) : (ci.hasY ? ci.y : 0))) + (!p.layouts && ci.a[vert ? E_LEFT : E_TOP].kind ? ci.m[vert ? E_LEFT : E_TOP] : 0);
    float ms = mainSz[i] - mLead - mTrail;
    float mpos = pos + mLead;
    float w = vert ? cs : ms, h = vert ? ms : cs;
    kids[i]->measure(Constraints::tight(w, h));
    kids[i]->place({vert ? ix + off : mpos, vert ? mpos : iy + off, w, h});
    pos += mainSz[i] + p.spacing;
  }
}

// ---- grid
Vec2 ItemW::measureGrid(const Constraints& c) {
  const size_t n = kids.size();
  nat_.assign(n, {});
  int cols = p.columns > 0 ? p.columns : (p.rows > 0 ? (int)((n + p.rows - 1) / p.rows) : std::max(1, (int)std::ceil(std::sqrt((double)n))));
  if (cols <= 0) cols = 1;
  int rowsN = (int)((n + cols - 1) / cols);
  std::vector<float> cw(cols, 0), rh(std::max(rowsN, 1), 0);
  for (size_t i = 0; i < n; i++) {
    Vec2 s = kids[i]->measure(Constraints::loose(kInf, kInf));
    const ChildInfo& ci = p.kids[i];
    if (p.layouts) { if (ci.prefW >= 0) s.x = ci.prefW; if (ci.prefH >= 0) s.y = ci.prefH; s.x += ci.lm + ci.rm; s.y += ci.tm + ci.bm; }
    nat_[i] = s;
    cw[i % cols] = std::max(cw[i % cols], s.x); rh[i / cols] = std::max(rh[i / cols], s.y);
  }
  float cs = p.colSpacing >= 0 ? p.colSpacing : p.spacing, rs = p.rowSpacing >= 0 ? p.rowSpacing : p.spacing;
  float w = p.pl + p.pr, h = p.pt + p.pb;
  for (float v : cw) w += v; for (float v : rh) h += v;
  if (cols > 1) w += cs * (cols - 1); if (rowsN > 1) h += rs * (rowsN - 1);
  (void)c;
  return {w, h};
}
void ItemW::placeGrid(Rect r) {
  const size_t n = kids.size(); if (!n) return;
  int cols = p.columns > 0 ? p.columns : (p.rows > 0 ? (int)((n + p.rows - 1) / p.rows) : std::max(1, (int)std::ceil(std::sqrt((double)n))));
  int rowsN = (int)((n + cols - 1) / cols);
  std::vector<float> cw(cols, 0), rh(std::max(rowsN, 1), 0); std::vector<bool> cfill(cols, false), rfill(std::max(rowsN, 1), false);
  for (size_t i = 0; i < n; i++) {
    cw[i % cols] = std::max(cw[i % cols], nat_[i].x); rh[i / cols] = std::max(rh[i / cols], nat_[i].y);
    if (p.layouts) { if (p.kids[i].fillW) cfill[i % cols] = true; if (p.kids[i].fillH) rfill[i / cols] = true; }
  }
  float cs = p.colSpacing >= 0 ? p.colSpacing : p.spacing, rs = p.rowSpacing >= 0 ? p.rowSpacing : p.spacing;
  float totalW = p.pl + p.pr, totalH = p.pt + p.pb; for (float v : cw) totalW += v; for (float v : rh) totalH += v;
  totalW += cs * (cols - 1); totalH += rs * (rowsN - 1);
  int nfc = (int)std::count(cfill.begin(), cfill.end(), true), nfr = (int)std::count(rfill.begin(), rfill.end(), true);
  if (nfc) { float e = (r.w - totalW) / nfc; for (int i = 0; i < cols; i++) if (cfill[i]) cw[i] = std::max(0.f, cw[i] + e); }
  if (nfr) { float e = (r.h - totalH) / nfr; for (size_t i = 0; i < rh.size(); i++) if (rfill[i]) rh[i] = std::max(0.f, rh[i] + e); }
  std::vector<float> cx(cols), ry(rh.size());
  float x = r.x + p.pl; for (int i = 0; i < cols; i++) { cx[i] = x; x += cw[i] + cs; }
  float y = r.y + p.pt; for (size_t i = 0; i < rh.size(); i++) { ry[i] = y; y += rh[i] + rs; }
  for (size_t i = 0; i < n; i++) {
    const ChildInfo& ci = p.kids[i];
    int c = (int)(i % cols), rw = (int)(i / cols);
    float w = (p.layouts && ci.fillW) ? cw[c] - ci.lm - ci.rm : nat_[i].x - (p.layouts ? ci.lm + ci.rm : 0);
    float h = (p.layouts && ci.fillH) ? rh[rw] - ci.tm - ci.bm : nat_[i].y - (p.layouts ? ci.tm + ci.bm : 0);
    float ox = cx[c] + (p.layouts ? ci.lm : 0), oy = ry[rw] + (p.layouts ? ci.tm : 0);
    if (ci.align & AL_HCENTER) ox += (cw[c] - w) / 2; else if (ci.align & AL_RIGHT) ox += cw[c] - w;
    if (ci.align & AL_VCENTER) oy += (rh[rw] - h) / 2; else if (ci.align & AL_BOTTOM) oy += rh[rw] - h;
    kids[i]->measure(Constraints::tight(w, h)); kids[i]->place({ox, oy, w, h});
  }
}

// ---- flow
Vec2 ItemW::measureFlow(const Constraints& c) {
  const size_t n = kids.size(); nat_.assign(n, {});
  float avail = c.maxW < kInf ? c.maxW - p.pl - p.pr : kInf;
  float x = 0, y = 0, rowH = 0, maxX = 0;
  for (size_t i = 0; i < n; i++) {
    Vec2 s = kids[i]->measure(Constraints::loose(kInf, kInf)); nat_[i] = s;
    if (x > 0 && x + s.x > avail) { y += rowH + p.spacing; x = 0; rowH = 0; }
    x += s.x + p.spacing; rowH = std::max(rowH, s.y); maxX = std::max(maxX, x - p.spacing);
  }
  return {maxX + p.pl + p.pr, y + rowH + p.pt + p.pb};
}
void ItemW::placeFlow(Rect r) {
  const size_t n = kids.size();
  float avail = r.w - p.pl - p.pr;
  float x = 0, y = 0, rowH = 0;
  for (size_t i = 0; i < n; i++) {
    Vec2 s = nat_[i];
    if (x > 0 && x + s.x > avail + 0.01f) { y += rowH + p.spacing; x = 0; rowH = 0; }
    kids[i]->measure(Constraints::tight(s.x, s.y)); kids[i]->place({r.x + p.pl + x, r.y + p.pt + y, s.x, s.y});
    x += s.x + p.spacing; rowH = std::max(rowH, s.y);
  }
}

// ------------------------------------------------------------------ MouseW
static js::Obj* mouseEvent(Runtime& rt, Vec2 local, int button, bool wasHeld = false) {
  js::Obj* e = rt.I.newObject();
  rt.I.defineData(e, "x", Value::num(local.x)); rt.I.defineData(e, "y", Value::num(local.y));
  rt.I.defineData(e, "button", Value::num(button)); rt.I.defineData(e, "buttons", Value::num(button));
  rt.I.defineData(e, "modifiers", Value::num(0)); rt.I.defineData(e, "accepted", Value::boolean(true));
  rt.I.defineData(e, "wasHeld", Value::boolean(wasHeld));
  return e;
}

void MouseW::onPointer(const m3::PointerEvent& e) {
  MObj* o = p.obj;
  if (!o || o->dead || !p.rt) return;
  Runtime& rt = *p.rt;
  Vec2 local{e.pos.x - bounds.x, e.pos.y - bounds.y};
  switch (e.type) {
    case m3::PointerEvent::Enter: case m3::PointerEvent::Move:
      o->set("mouseX", Value::num(local.x), true); o->set("mouseY", Value::num(local.y), true);
      if (!o->boolean("containsMouse") && (o->boolean("hoverEnabled") || pressed_)) { o->set("containsMouse", Value::boolean(true), true); rt.emit(o, "entered"); }
      if (o->boolean("hoverEnabled") || pressed_) rt.emit(o, "positionChanged", {Value::obj(mouseEvent(rt, local, 1))});
      if (pressed_) {
        Vec2 d{e.pos.x - downPos_.x, e.pos.y - downPos_.y};
        if (std::fabs(d.x) + std::fabs(d.y) > 4) moved_ = true;
        // simple drag support: drag.target moves with the pointer
        Value tgt = o->get("drag.target");
        if (tgt.isObj()) {
          if (auto* t = dynamic_cast<MObj*>(tgt.o)) {
            float nx = (float)o->auxNum[0] + d.x, ny = (float)o->auxNum[1] + d.y;
            if (o->boolean("drag.active") || moved_) {
              std::string axis = o->str("drag.axis", "");
              o->set("drag.active", Value::boolean(true), true);
              if (axis != "2") t->set("x", Value::num(nx)); if (axis != "1") t->set("y", Value::num(ny));
            }
          }
        }
      }
      break;
    case m3::PointerEvent::Leave:
      if (!pressed_) { o->set("containsMouse", Value::boolean(false), true); rt.emit(o, "exited"); }
      break;
    case m3::PointerEvent::Down:
      pressed_ = true; moved_ = false; downPos_ = e.pos;
      o->set("pressed", Value::boolean(true), true);
      o->set("mouseX", Value::num(local.x), true); o->set("mouseY", Value::num(local.y), true);
      { Value tgt = o->get("drag.target"); if (tgt.isObj()) if (auto* t = dynamic_cast<MObj*>(tgt.o)) { o->auxNum[0] = t->num("x"); o->auxNum[1] = t->num("y"); } }
      rt.emit(o, "pressed", {Value::obj(mouseEvent(rt, local, 1))});
      if (e.clicks == 2) rt.emit(o, "doubleClicked", {Value::obj(mouseEvent(rt, local, 1))});
      if (app) app->invalidate();
      break;
    case m3::PointerEvent::Up:
      if (pressed_) {
        pressed_ = false;
        o->set("pressed", Value::boolean(false), true);
        o->set("drag.active", Value::boolean(false), true);
        bool inside = bounds.contains(e.pos);
        rt.emit(o, "released", {Value::obj(mouseEvent(rt, local, 1))});
        if (inside && !(moved_ && o->get("drag.target").isObj())) rt.emit(o, "clicked", {Value::obj(mouseEvent(rt, local, 1))});
        if (!inside) { o->set("containsMouse", Value::boolean(false), true); }
        if (app) app->invalidate();
      }
      break;
    default: break;
  }
}

bool MouseW::onScroll(Vec2 d) {
  MObj* o = p.obj;
  if (!o || o->dead || !p.rt) return false;
  auto it = o->signals.find("wheel");
  if (it == o->signals.end() || it->second.handlers.empty()) return false;
  Runtime& rt = *p.rt;
  js::Obj* ev = rt.I.newObject();
  js::Obj* ad = rt.I.newObject();
  rt.I.defineData(ad, "x", Value::num(-d.x * 3)); rt.I.defineData(ad, "y", Value::num(-d.y * 3));
  rt.I.defineData(ev, "angleDelta", Value::obj(ad)); rt.I.defineData(ev, "x", Value::num(0)); rt.I.defineData(ev, "y", Value::num(0));
  rt.I.defineData(ev, "accepted", Value::boolean(true)); rt.I.defineData(ev, "modifiers", Value::num(0));
  rt.emit(o, "wheel", {Value::obj(ev)});
  return rt.I.truthy(rt.I.get(Value::obj(ev), "accepted"));
}

// ------------------------------------------------------------------ colors
static const std::pair<const char*, uint32_t> kNamed[] = {
  {"black", 0x000000}, {"white", 0xffffff}, {"red", 0xff0000}, {"green", 0x008000}, {"blue", 0x0000ff}, {"yellow", 0xffff00}, {"gray", 0x808080},
  {"grey", 0x808080}, {"orange", 0xffa500}, {"purple", 0x800080}, {"pink", 0xffc0cb}, {"cyan", 0x00ffff}, {"magenta", 0xff00ff}, {"brown", 0xa52a2a},
  {"lightgray", 0xd3d3d3}, {"lightgrey", 0xd3d3d3}, {"darkgray", 0xa9a9a9}, {"darkgrey", 0xa9a9a9}, {"lightblue", 0xadd8e6}, {"lightgreen", 0x90ee90},
  {"darkblue", 0x00008b}, {"darkgreen", 0x006400}, {"darkred", 0x8b0000}, {"navy", 0x000080}, {"teal", 0x008080}, {"lime", 0x00ff00}, {"gold", 0xffd700},
  {"silver", 0xc0c0c0}, {"maroon", 0x800000}, {"olive", 0x808000}, {"coral", 0xff7f50}, {"salmon", 0xfa8072}, {"tomato", 0xff6347}, {"crimson", 0xdc143c},
  {"indigo", 0x4b0082}, {"violet", 0xee82ee}, {"khaki", 0xf0e68c}, {"beige", 0xf5f5dc}, {"ivory", 0xfffff0}, {"lavender", 0xe6e6fa}, {"skyblue", 0x87ceeb},
  {"steelblue", 0x4682b4}, {"royalblue", 0x4169e1}, {"dodgerblue", 0x1e90ff}, {"orangered", 0xff4500}, {"forestgreen", 0x228b22}, {"seagreen", 0x2e8b57},
  {"whitesmoke", 0xf5f5f5}, {"gainsboro", 0xdcdcdc}, {"slategray", 0x708090}, {"dimgray", 0x696969}, {"turquoise", 0x40e0d0}, {"chocolate", 0xd2691e},
};

Color themeColor(const std::string& name, bool& found) {
  const m3::ColorScheme& c = m3::theme().colors;
  found = true;
#define F(n) if (name == #n) return c.n;
  F(background) F(error) F(errorContainer) F(inverseOnSurface) F(inversePrimary) F(inverseSurface) F(onBackground) F(onError) F(onErrorContainer)
  F(onPrimary) F(onPrimaryContainer) F(onSecondary) F(onSecondaryContainer) F(onSurface) F(onSurfaceVariant) F(onTertiary) F(onTertiaryContainer)
  F(outline) F(outlineVariant) F(primary) F(primaryContainer) F(scrim) F(secondary) F(secondaryContainer) F(surface) F(surfaceBright) F(surfaceContainer)
  F(surfaceContainerHigh) F(surfaceContainerHighest) F(surfaceContainerLow) F(surfaceContainerLowest) F(surfaceDim) F(surfaceVariant) F(tertiary) F(tertiaryContainer)
#undef F
  found = false; return {};
}

bool parseColor(const std::string& sIn, Color& out) {
  std::string s = sIn;
  while (!s.empty() && s.front() == ' ') s.erase(s.begin());
  while (!s.empty() && s.back() == ' ') s.pop_back();
  if (s.empty()) return false;
  if (s[0] == '#') {
    auto hv = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    std::string h = s.substr(1);
    for (char c : h) if (hv(c) < 0) return false;
    auto b = [&](size_t i) { return (hv(h[i]) * 16 + hv(h[i + 1])) / 255.f; };
    if (h.size() == 6) { out = {b(0), b(2), b(4), 1}; return true; }
    if (h.size() == 8) { out = {b(2), b(4), b(6), b(0)}; return true; }      // QML: #AARRGGBB
    if (h.size() == 3) { auto n = [&](size_t i) { return hv(h[i]) * 17 / 255.f; }; out = {n(0), n(1), n(2), 1}; return true; }
    return false;
  }
  if (s.compare(0, 4, "rgb(") == 0 || s.compare(0, 5, "rgba(") == 0) {
    float v[4] = {0, 0, 0, 1}; const char* p = std::strchr(s.c_str(), '(') + 1; int i = 0;
    while (*p && i < 4) { char* e; double d = std::strtod(p, &e); if (e == p) break; v[i++] = (float)d; p = e; while (*p == ',' || *p == ' ' || *p == '/') p++; if (*p == '%') p++; }
    out = {v[0] / 255.f, v[1] / 255.f, v[2] / 255.f, v[3]}; return true;
  }
  std::string l = s; for (auto& c : l) c = (char)std::tolower((unsigned char)c);
  if (l == "transparent") { out = m3::TRANSPARENT; return true; }
  for (auto& n : kNamed) if (l == n.first) { out = Color::hex(n.second); return true; }
  bool found; Color tc = themeColor(s, found);
  if (found) { out = tc; return true; }
  return false;
}

std::string colorToString(const Color& c) {
  char b[16]; auto q = [](float v) { return (int)std::lround(std::min(1.f, std::max(0.f, v)) * 255); };
  std::snprintf(b, sizeof b, "#%02x%02x%02x%02x", q(c.a), q(c.r), q(c.g), q(c.b));
  return b;
}

Color colorOf(Runtime& rt, MObj& o, const std::string& prop, Color dflt) {
  Value v = o.get(prop);
  if (v.isUndef() || v.isNull()) return dflt;
  Color c;
  if (v.isStr()) { if (v.s->s.empty()) return dflt; if (parseColor(v.s->s, c)) return c; return dflt; }
  if (v.isObj()) {   // {r,g,b,a} object (Qt.rgba result when exposed as object)
    Value r = rt.I.get(v, "r"), g = rt.I.get(v, "g"), b = rt.I.get(v, "b"), a = rt.I.get(v, "a");
    if (r.isNum()) return {(float)r.n, (float)g.n, (float)b.n, a.isNum() ? (float)a.n : 1.f};
  }
  return dflt;
}

}  // namespace m3ml

namespace m3ml {
m3::Element Runtime::buildRoot(m3::App& a) {
  beginFrame(a);
  flush();
  if (!root_) return m3::Text(error.empty() ? "no root object" : error);
  Element e = buildAny(*this, *root_);
  if (root_->isA("Window")) { e.mod.fillW = e.mod.fillH = true; e.mod.width = e.mod.height = -1; }
  flush();
  return e;
}
}  // namespace m3ml
