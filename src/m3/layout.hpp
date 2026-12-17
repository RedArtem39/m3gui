#pragma once
#include "../core/app.hpp"
#include "theme.hpp"

namespace m3 {

enum class Arrange { Start, Center, End, SpaceBetween, SpaceAround, SpaceEvenly };

struct FlexProps {
  bool vertical = false;
  float spacing = 0;
  Arrange arrange = Arrange::Start;
  Align cross = Align::Start;
};

class FlexW : public Widget {
 public:
  FlexProps p;
  void setProps(const FlexProps& v) { p = v; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  std::vector<Vec2> sizes_;
  std::vector<Widget*> ks_;
  float mainTotal_ = 0;
};

struct BoxProps { Align h = Align::Start, v = Align::Start; };
class BoxW : public Widget {
 public:
  BoxProps p;
  void setProps(const BoxProps& v) { p = v; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
};

struct ScrollProps { float* offset = nullptr; bool horizontal = false; };
class ScrollW : public Widget {
 public:
  ScrollProps p;
  void setProps(const ScrollProps& v) { p = v; }
  bool clips() const override { return true; }
  bool onScroll(Vec2 d) override;
  float scrollPos() const override { return p.horizontal ? 0 : target_; }
  void revealChild(const Rect& r) override;
  bool tick(float dt) override;
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  float contentH_ = 0, viewH_ = 0;     // main-axis content / viewport length (height, or width when horizontal)
  Spring off_{0, motion::fastEffects, 0.05f};
  float target_ = 0;
  float barAlpha_ = 0;
  float lastScrollT_ = -10;
};

struct SpacerProps { float w = 0, h = 0; };
class SpacerW : public Widget {
 public:
  SpacerProps p;
  void setProps(const SpacerProps& v) { p = v; }
 protected:
  Vec2 onMeasure(const Constraints& c) override { return {p.w, p.h}; }
};

Element Column(std::vector<Element> kids, float spacing = 0, Align cross = Align::Start, Arrange arr = Arrange::Start);
Element Row(std::vector<Element> kids, float spacing = 0, Align cross = Align::Center, Arrange arr = Arrange::Start);
Element Box(std::vector<Element> kids, Align h = Align::Start, Align v = Align::Start);
Element Scroll(Element child, float* offset = nullptr);
Element HScroll(Element child, float* offset = nullptr);
Element Spacer(float w = 0, float h = 0);

}  // namespace m3
