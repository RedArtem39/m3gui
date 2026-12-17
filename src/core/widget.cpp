#include "widget.hpp"
#include "app.hpp"
#include "../m3/theme.hpp"

namespace m3 {

Widget::~Widget() { if (app) app->forget(this); }

Vec2 Widget::measure(const Constraints& c) {
  lastC_ = c;
  Constraints cc = c;
  // fixed / fill sizes
  if (mod.width >= 0) cc.minW = cc.maxW = clampf(mod.width + mod.padding.horiz(), c.minW, c.maxW);
  else if (mod.fillW && c.maxW < INF) cc.minW = c.maxW;
  if (mod.height >= 0) cc.minH = cc.maxH = clampf(mod.height + mod.padding.vert(), c.minH, c.maxH);
  else if (mod.fillH && c.maxH < INF) cc.minH = c.maxH;
  cc.minW = std::max(cc.minW, mod.minWidth + mod.padding.horiz());
  cc.minH = std::max(cc.minH, mod.minHeight + mod.padding.vert());
  Constraints inner = cc.deflate(mod.padding.horiz(), mod.padding.vert());
  Vec2 s = onMeasure(inner);
  s.x += mod.padding.horiz();
  s.y += mod.padding.vert();
  measured_ = cc.constrain(s);
  return measured_;
}

void Widget::place(Rect r) {
  bounds = r;
  onPlace(r.inset(mod.padding.l, mod.padding.t, mod.padding.r, mod.padding.b));
}

void Widget::paint(Canvas& cv) {}

void Widget::paintTree(Canvas& cv) {
  paint(cv);
  if (clips()) cv.pushClip(bounds);
  for (auto& k : kids) if (!k->isOverlay()) k->paintTree(cv);
  if (clips()) cv.popClip();
  if (focusVisible && app && app->focused() == this && focusable() && drawsFocusRing()) {
    Corners c = focusCorners();
    float o = 3.5f;
    ShapeStyle st; st.border = theme().colors.secondary; st.borderWidth = 3;
    cv.rrect({bounds.x - o, bounds.y - o, bounds.w + 2 * o, bounds.h + 2 * o}, Corners{c.tl + o, c.tr + o, c.br + o, c.bl + o}, st);
  }
}

void Widget::paintOverlay(Canvas& cv) {
  paint(cv);
  for (auto& k : kids) if (!k->isOverlay()) k->paintTree(cv);
}

bool Widget::tickTree(float dt) {
  bool a = tick(dt);
  for (auto& k : kids) a |= k->tickTree(dt);
  return a;
}

Widget* Widget::hitTest(Vec2 p) {
  if (!bounds.contains(p)) return nullptr;
  for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
    if ((*it)->isOverlay()) continue;
    if (Widget* h = (*it)->hitTest(p)) return h;
  }
  return interactive() ? this : nullptr;
}

Widget* Widget::hitAny(Vec2 p) {
  if (!bounds.contains(p)) return nullptr;
  for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
    if ((*it)->isOverlay()) continue;
    if (Widget* h = (*it)->hitAny(p)) return h;
  }
  return this;
}

bool Widget::dispatchScroll(Vec2 p, Vec2 d) {
  if (!bounds.contains(p)) return false;
  for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
    if ((*it)->isOverlay()) continue;
    if ((*it)->dispatchScroll(p, d)) return true;
  }
  return onScroll(d);
}

std::unique_ptr<Widget> instantiate(Element& e, Widget* parent, App* app) {
  auto w = e.make();
  w->typeId = e.typeId;
  w->parent = parent;
  w->app = app;
  reconcile(*w, e, app);
  return w;
}

void reconcile(Widget& w, Element& e, App* app) {
  w.mod = e.mod;
  w.key = e.key;
  e.apply(w);
  if (w.managesKids()) return;
  size_t n = e.kids.size();
  std::vector<std::unique_ptr<Widget>> next;
  next.reserve(n);
  std::vector<bool> used(w.kids.size(), false);
  for (size_t i = 0; i < n; i++) {
    Element& ke = e.kids[i];
    std::unique_ptr<Widget> found;
    // keyed match anywhere, otherwise positional match
    if (!ke.key.empty()) {
      for (size_t j = 0; j < w.kids.size(); j++)
        if (!used[j] && w.kids[j] && w.kids[j]->key == ke.key && w.kids[j]->typeId == ke.typeId) {
          found = std::move(w.kids[j]); used[j] = true; break;
        }
    } else if (i < w.kids.size() && !used[i] && w.kids[i] && w.kids[i]->key.empty() && w.kids[i]->typeId == ke.typeId) {
      found = std::move(w.kids[i]); used[i] = true;
    }
    if (found) { reconcile(*found, ke, app); next.push_back(std::move(found)); }
    else next.push_back(instantiate(ke, &w, app));
  }
  w.kids = std::move(next);
}

}  // namespace m3
