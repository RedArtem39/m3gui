#include "refresh.hpp"
#include <algorithm>
#include "bars.hpp"

namespace m3 {

constexpr float kThreshold = 80;   // dp, PullToRefreshDefaults.PositionalThreshold

void PullW::release() {
  dragging_ = wheel_ = false;
  bool fire = pos_.value >= 1 && !p.refreshing;
  pos_.to(fire || p.refreshing ? 1.f : 0.f);
  if (fire && p.onRefresh) p.onRefresh();
}
void PullW::onPull(float dy, bool released) {
  if (released) { release(); return; }
  dragging_ = true;
  // half the finger travel, up to the threshold; then it keeps giving, more and more stiffly (as Compose does)
  float f = std::max(0.f, dy * 0.5f) / kThreshold;
  if (f > 1) { float over = std::min(f - 1, 2.f); f = 1 + over - over * over / 4; }
  pos_.snap(f);
}
bool PullW::onScroll(Vec2 d) {
  if (p.refreshing || dragging_) return false;
  if (d.y >= 0 && pos_.value <= 0.01f) return false;
  float f = std::max(0.f, std::min(1.25f, pos_.value - d.y * 0.5f / kThreshold));
  pos_.snap(f);
  wheel_ = true; idle_ = 0;
  return true;
}
bool PullW::tick(float dt) {
  // a wheel has no "release": a short pause stands in for it
  if (wheel_) { idle_ += dt; if (idle_ > 0.25f) release(); }
  if (!dragging_ && !wheel_) pos_.to(p.refreshing ? 1.f : 0.f);
  bool moving = pos_.step(dt);
  if (kids.size() > 1) {
    if (auto* li = dynamic_cast<LoadingW*>(kids[1].get())) {
      li->p.active = p.refreshing || pos_.value > 0.01f;
      li->p.progress = p.refreshing ? -1.f : std::max(0.f, std::min(1.f, pos_.value));
    }
  }
  return moving || wheel_;
}
Vec2 PullW::onMeasure(const Constraints& c) {
  Vec2 s = kids.empty() ? c.constrain({0, 0}) : kids[0]->measure(c);
  if (kids.size() > 1) kids[1]->measure(Constraints::loose(48, 48));
  return s;
}
void PullW::onPlace(Rect r) {
  if (!kids.empty()) kids[0]->place(r);
  if (kids.size() > 1) kids[1]->place({r.x + (r.w - 48) / 2, r.y - 48 + pos_.value * kThreshold, 48, 48});
}

Element PullToRefresh(bool refreshing, std::function<void()> onRefresh, Element content) {
  Element indicator = LoadingIndicator(true, 48);
  return makeElement<PullW>(PullProps{refreshing, std::move(onRefresh)}, {std::move(content), std::move(indicator)});
}

}  // namespace m3
