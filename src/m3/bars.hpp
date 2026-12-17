#pragma once
#include "overlays2.hpp"

namespace m3 {

// ---------- Top app bar ----------
enum class BarKind { Small, CenterAligned, Medium, Large };
struct BarAction { std::string icon; std::function<void()> onClick; };
struct TopBarProps {
  std::string title, subtitle;
  BarKind kind = BarKind::Small;
  std::string navIcon;                  // e.g. "arrow_back", "menu"
  std::function<void()> onNav;
  std::vector<BarAction> actions;
  float scroll = 0;                     // content scroll offset: collapses Medium/Large and tints the container
};
class TopBarW : public Widget {
 public:
  TopBarProps p;
  void setProps(const TopBarProps& v) { p = v; }
  bool tick(float dt) override { tint_.to(p.scroll > 1.f ? 1.f : 0.f); return tint_.step(dt); }
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  float collapse() const;
  float fullH() const { return p.kind == BarKind::Medium ? 112.f : p.kind == BarKind::Large ? 152.f : 64.f; }
  Spring tint_{0, motion::defaultEffects, 0.005f};
};
Element TopAppBar(TopBarProps p);

// ---------- Bottom app bar ----------
Element BottomAppBar(std::vector<BarAction> actions, Element fab = {});

// ---------- Floating toolbars (M3 Expressive) ----------
Element FloatingToolbar(std::vector<Element> items, bool vibrant = false, bool vertical = false);
Element DockedToolbar(std::vector<Element> items);

// ---------- Range slider ----------
struct RangeProps { float lo = 0.2f, hi = 0.8f, min = 0, max = 1; int steps = 0; BtnSize size = BtnSize::XS; bool enabled = true; std::function<void(float, float)> onChange; };
class RangeSliderW : public PressableW {
 public:
  RangeProps p;
  void setProps(const RangeProps& v) { p = v; enabledI_ = v.enabled; }
  void paint(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onKey(const KeyEvent& e) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
 private:
  float trackH() const;
  float valueAt(float x) const;
  int active_ = 0; bool dragging_ = false;
  Rect track_;
  Spring hw_[2] = {Spring(4, motion::fastSpatial, 0.05f), Spring(4, motion::fastSpatial, 0.05f)};
};
Element RangeSlider(float lo, float hi, std::function<void(float, float)> onChange, float min = 0, float max = 1, int steps = 0, BtnSize size = BtnSize::XS);

// ---------- Loading indicator (morphing shape) ----------
// progress < 0: indeterminate (spins and morphs through 7 shapes); 0..1: determinate (circle into soft burst).
struct LoadingProps { bool contained = false; float size = 48; float progress = -1; bool active = true; };
class LoadingW : public Widget {
 public:
  LoadingProps p;
  void setProps(const LoadingProps& v) { p = v; }
  bool tick(float) override { return p.active; }
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return c.constrain({p.size, p.size}); }
 private:
  float started_ = -1;
};
Element LoadingIndicator(bool contained = false, float size = 48, float progress = -1);

}  // namespace m3
