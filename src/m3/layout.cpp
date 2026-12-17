#include "layout.hpp"

namespace m3 {

Vec2 FlexW::onMeasure(const Constraints& c) {
  const bool v = p.vertical;
  auto main = [&](Vec2 s) { return v ? s.y : s.x; };
  auto crossOf = [&](Vec2 s) { return v ? s.x : s.y; };
  float maxMain = v ? c.maxH : c.maxW, maxCross = v ? c.maxW : c.maxH;
  float minCross = v ? c.minW : c.minH;
  ks_.clear();
  for (auto& k : kids) if (!k->isOverlay()) ks_.push_back(k.get());
  sizes_.assign(ks_.size(), {});
  float used = 0, totalWeight = 0;
  float crossMax = 0;
  size_t n = ks_.size();
  for (size_t i = 0; i < n; i++) {
    Widget& k = *ks_[i];
    if (k.mod.weight > 0) { totalWeight += k.mod.weight; continue; }
    Constraints kc;
    if (v) kc = {0, maxCross, 0, INF}; else kc = {0, INF, 0, maxCross};
    if (p.cross == Align::Stretch && maxCross < INF) { if (v) kc.minW = maxCross; else kc.minH = maxCross; }
    sizes_[i] = k.measure(kc);
    used += main(sizes_[i]);
    crossMax = std::max(crossMax, crossOf(sizes_[i]));
  }
  float gaps = n > 1 ? p.spacing * (n - 1) : 0;
  if (totalWeight > 0) {
    float rest = maxMain < INF ? std::max(0.f, maxMain - used - gaps) : 0;
    for (size_t i = 0; i < n; i++) {
      Widget& k = *ks_[i];
      if (k.mod.weight <= 0) continue;
      float share = rest * k.mod.weight / totalWeight;
      Constraints kc;
      if (v) kc = {0, maxCross, share, share}; else kc = {share, share, 0, maxCross};
      sizes_[i] = k.measure(kc);
      used += main(sizes_[i]);
      crossMax = std::max(crossMax, crossOf(sizes_[i]));
    }
  }
  mainTotal_ = used + gaps;
  float mainSize = mainTotal_;
  if (totalWeight > 0 && maxMain < INF) mainSize = maxMain;
  float cross = std::max(crossMax, minCross);
  if (p.cross == Align::Stretch && maxCross < INF) cross = maxCross;
  return v ? Vec2{cross, mainSize} : Vec2{mainSize, cross};
}

void FlexW::onPlace(Rect r) {
  const bool v = p.vertical;
  size_t n = ks_.size();
  float avail = v ? r.h : r.w, crossAvail = v ? r.w : r.h;
  float free = avail - mainTotal_;
  float pos = 0, gap = p.spacing;
  switch (p.arrange) {
    case Arrange::Start: break;
    case Arrange::Center: pos = free / 2; break;
    case Arrange::End: pos = free; break;
    case Arrange::SpaceBetween: if (n > 1) gap += free / (n - 1); break;
    case Arrange::SpaceAround: if (n > 0) { gap += free / n; pos = free / n / 2; } break;
    case Arrange::SpaceEvenly: if (n > 0) { gap += free / (n + 1); pos = free / (n + 1); } break;
  }
  if (free < 0) pos = 0;
  for (size_t i = 0; i < n; i++) {
    Vec2 s = sizes_[i];
    Align a = ks_[i]->mod.hasAlign ? ks_[i]->mod.align : p.cross;
    float cs = v ? s.x : s.y;
    float co = 0;
    if (a == Align::Center) co = (crossAvail - cs) / 2;
    else if (a == Align::End) co = crossAvail - cs;
    Rect kr = v ? Rect{r.x + co, r.y + pos, s.x, s.y} : Rect{r.x + pos, r.y + co, s.x, s.y};
    ks_[i]->place(kr);
    pos += (v ? s.y : s.x) + gap;
  }
}

Vec2 BoxW::onMeasure(const Constraints& c) {
  Vec2 m{0, 0};
  Constraints kc = c.loosen();
  for (auto& k : kids) {
    if (k->isOverlay()) continue;
    Vec2 s = k->measure(kc);
    m.x = std::max(m.x, s.x); m.y = std::max(m.y, s.y);
  }
  return m;
}
void BoxW::onPlace(Rect r) {
  for (auto& k : kids) {
    if (k->isOverlay()) continue;
    Vec2 s = k->measure(Constraints::loose(r.w, r.h));
    Align h = k->mod.hasAlign ? k->mod.align : p.h, v = p.v;
    float x = r.x, y = r.y;
    if (h == Align::Center) x += (r.w - s.x) / 2; else if (h == Align::End) x += r.w - s.x;
    if (v == Align::Center) y += (r.h - s.y) / 2; else if (v == Align::End) y += r.h - s.y;
    k->place({x, y, s.x, s.y});
  }
}

Vec2 ScrollW::onMeasure(const Constraints& c) {
  Vec2 s{0, 0};
  if (p.horizontal) {
    viewH_ = c.maxW < INF ? c.maxW : 400;
    if (!kids.empty()) s = kids[0]->measure({0, INF, 0, c.maxH});
    contentH_ = s.x;
    return {viewH_, std::max(s.y, c.minH)};
  }
  viewH_ = c.maxH < INF ? c.maxH : 400;
  if (!kids.empty()) s = kids[0]->measure({0, c.maxW, 0, INF});
  contentH_ = s.y;
  return {std::max(s.x, c.minW), viewH_};
}
void ScrollW::onPlace(Rect r) {
  viewH_ = p.horizontal ? r.w : r.h;
  float maxOff = std::max(0.f, contentH_ - viewH_);
  target_ = clampf(target_, 0, maxOff);
  if (off_.value > maxOff) off_.snap(maxOff);
  if (p.offset) *p.offset = target_;
  if (kids.empty()) return;
  if (p.horizontal) kids[0]->place({r.x - off_.value, r.y, contentH_, r.h});
  else kids[0]->place({r.x, r.y - off_.value, r.w, contentH_});
}
bool ScrollW::onScroll(Vec2 d) {
  float maxOff = std::max(0.f, contentH_ - viewH_);
  if (maxOff <= 0) return false;
  float delta = p.horizontal ? (d.x != 0 ? d.x : d.y) : d.y;
  if (delta == 0) return false;
  float nt = clampf(target_ + delta, 0, maxOff);
  if (nt == target_ && ((delta < 0 && target_ <= 0) || (delta > 0 && target_ >= maxOff))) return false;   // at the edge: let a parent scroll
  target_ = nt;
  off_.to(target_);
  lastScrollT_ = app ? app->time() : 0;
  return true;
}
void ScrollW::revealChild(const Rect& r) {
  float maxOff = std::max(0.f, contentH_ - viewH_);
  if (maxOff <= 0) return;
  const float pad = 16;
  float lo = p.horizontal ? bounds.x : bounds.y, hi = p.horizontal ? bounds.right() : bounds.bottom();
  float rl = p.horizontal ? r.x : r.y, rh = p.horizontal ? r.right() : r.bottom();
  float t = target_;
  if (rl - pad < lo) t -= lo - (rl - pad);
  else if (rh + pad > hi) t += (rh + pad) - hi;
  t = clampf(t, 0, maxOff);
  if (t != target_) { target_ = t; off_.to(t); lastScrollT_ = app ? app->time() : 0; }
}
bool ScrollW::tick(float dt) {
  bool m = off_.step(dt);
  float t = app ? app->time() : 0;
  float bt = (t - lastScrollT_ < 0.9f) ? 1.f : 0.f;
  barAlpha_ += (bt - barAlpha_) * std::min(1.f, dt * (bt > barAlpha_ ? 25.f : 6.f));
  if (std::fabs(bt - barAlpha_) > 0.01f) m = true;
  return m;
}
void ScrollW::paint(Canvas& cv) {
  float maxOff = std::max(0.f, contentH_ - viewH_);
  if (maxOff <= 0 || barAlpha_ < 0.02f) return;
  float th = std::max(32.f, viewH_ * viewH_ / contentH_);
  float pos = (viewH_ - th) * (off_.value / maxOff);
  Color c = theme().colors.onSurfaceVariant.alpha(0.5f * barAlpha_);
  if (p.horizontal) cv.rrect({bounds.x + pos, bounds.bottom() - 8, th, 4}, Corners::all(2), c);
  else cv.rrect({bounds.right() - 8, bounds.y + pos, 4, th}, Corners::all(2), c);
}

Element Column(std::vector<Element> kids, float spacing, Align cross, Arrange arr) {
  return makeElement<FlexW>(FlexProps{true, spacing, arr, cross}, std::move(kids));
}
Element Row(std::vector<Element> kids, float spacing, Align cross, Arrange arr) {
  return makeElement<FlexW>(FlexProps{false, spacing, arr, cross}, std::move(kids));
}
Element Box(std::vector<Element> kids, Align h, Align v) { return makeElement<BoxW>(BoxProps{h, v}, std::move(kids)); }
Element Scroll(Element child, float* offset) {
  std::vector<Element> k; k.push_back(std::move(child));
  return makeElement<ScrollW>(ScrollProps{offset}, std::move(k));
}
Element HScroll(Element child, float* offset) {
  std::vector<Element> k; k.push_back(std::move(child));
  ScrollProps sp; sp.offset = offset; sp.horizontal = true;
  return makeElement<ScrollW>(sp, std::move(k));
}
Element Spacer(float w, float h) { return makeElement<SpacerW>(SpacerProps{w, h}); }

}  // namespace m3
