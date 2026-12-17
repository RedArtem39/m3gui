#pragma once
#include <functional>
#include "../core/anim.hpp"
#include "../core/widget.hpp"

namespace m3 {

// Material 3 Expressive pull-to-refresh: drag (or wheel) a scrolled-to-top list down and the loading indicator slides in,
// morphing with the pull; past the threshold, releasing calls onRefresh and it spins while `refreshing` is true.
struct PullProps { bool refreshing = false; std::function<void()> onRefresh; };
class PullW : public Widget {
 public:
  PullProps p;
  void setProps(const PullProps& v) { p = v; }
  bool clips() const override { return true; }
  bool wantsPull() const override { return !p.refreshing; }
  void onPull(float dy, bool released) override;
  bool onScroll(Vec2 d) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  void release();
  Spring pos_{0, motion::defaultSpatial, 0.002f};   // 0 hidden, 1 at the refresh threshold
  float idle_ = 0;
  bool dragging_ = false, wheel_ = false;
};
Element PullToRefresh(bool refreshing, std::function<void()> onRefresh, Element content);

}  // namespace m3
