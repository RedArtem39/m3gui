#pragma once
#include "textfield.hpp"

namespace m3 {

// ---------- Divider ----------
struct DividerProps { bool vertical = false; float inset = 0; Color color = {0, 0, 0, 0}; float thickness = 1; };
class DividerW : public Widget {
 public:
  DividerProps p;
  void setProps(const DividerProps& v) { p = v; }
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
};
Element Divider(float inset = 0);
Element VDivider();

// ---------- Badge ----------
struct BadgeProps { int count = -1; std::string text; };   // count<0 and empty text = small dot
class BadgeW : public Widget {
 public:
  BadgeProps p;
  void setProps(const BadgeProps& v) { p = v; }
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
};
Element Badge(int count = -1);
Element BadgeText(std::string text);
// child with a badge at its top-right corner
class BadgedW : public Widget {
 public:
  bool dot = true;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
};
Element Badged(Element child, int count = -1);

// ---------- Image ----------
struct ImageProps { Image img; std::string path; Fit fit = Fit::Cover; float corner = 0; float alpha = 1; };
class ImageW : public Widget {
 public:
  ImageProps p;
  void setProps(const ImageProps& v);
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
 private:
  Image img_;
};
Element ImageView(const std::string& path, Fit fit = Fit::Cover, float corner = 0);
Element ImageView(Image img, Fit fit = Fit::Cover, float corner = 0);

// ---------- Expandable (animated height) ----------
struct ExpandProps { bool open = false; };
class ExpandW : public Widget {
 public:
  ExpandProps p;
  void setProps(const ExpandProps& v) { p = v; f_.to(v.open ? 1.f : 0.f); if (!inited_) { inited_ = true; f_.snap(v.open ? 1.f : 0.f); } }
  bool clips() const override { return true; }
  bool tick(float dt) override { return f_.step(dt); }
  bool interactive() const override { return false; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  float full_ = 0;
  bool inited_ = false;
  Spring f_{0, motion::defaultSpatial, 0.002f};
};
Element Expandable(bool open, Element content);

// ---------- Stack (children overlapped, each aligned inside) ----------
Element Stack(std::vector<Element> kids, Align h = Align::Start, Align v = Align::Start);   // alias of Box

// ---------- ListItem ----------
struct ListItemProps {
  std::string headline, supporting, overline;
  int lines = 0;                  // 0 = infer from supporting text
  bool selected = false, enabled = true, divider = false;
  std::function<void()> onClick;
  Color container = {0, 0, 0, 0}; // default: transparent (M3E: surfaceContainer)
  float corner = 0;
};
// leading/trailing: any element (Icon, Avatar, Checkbox, Switch, Text, ImageView...)
Element ListItem(ListItemProps p, Element leading = {}, Element trailing = {});
Element ListItem(std::string headline, std::string supporting = "", std::function<void()> onClick = nullptr, Element leading = {}, Element trailing = {});
Element Avatar(std::string text, float size = 40);                 // circle with initials
Element AvatarIcon(std::string icon, float size = 40);
Element ListSubheader(std::string text);

// ---------- Lazy (virtualized) list ----------
struct LazyProps {
  int count = 0;
  std::function<float(int)> heightOf;           // item height (dp)
  std::function<Element(int)> item;             // builds the element of an item; only visible ones are built
  float* offset = nullptr;
  float spacing = 0;
  Insets contentPadding;
  bool horizontal = false;
  int generation = 0;                           // bump to force rebuilding all visible items when data changed
  float cellW = 0;                              // >0: grid mode — `count` cells of cellW x heightOf(0), columns derived from the width
};
class LazyW : public Widget {
 public:
  LazyProps p;
  void setProps(const LazyProps& v) { p = v; }
  bool clips() const override { return true; }
  bool managesKids() const override { return true; }
  bool onScroll(Vec2 d) override;
  float scrollPos() const override { return target_; }
  void revealChild(const Rect& r) override;
  bool tick(float dt) override;
  void paint(Canvas& cv) override;
  void scrollToIndex(int i);
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  void buildVisible();
  int cols_ = 1;
  std::vector<float> start_;      // main-axis start of each item (+ total at the end)
  std::vector<int> index_;        // item index of each current kid
  float viewLen_ = 0, crossLen_ = 0, contentLen_ = 0, target_ = 0, barAlpha_ = 0, lastT_ = -10;
  Spring off_{0, motion::fastEffects, 0.05f};
  int gen_ = -1, cnt_ = -1;
};
Element LazyList(int count, float itemHeight, std::function<Element(int)> item, float* offset = nullptr);
Element LazyGrid(int count, float cellW, float cellH, std::function<Element(int)> item, float spacing = 8, float* offset = nullptr);
Element LazyListVar(int count, std::function<float(int)> heightOf, std::function<Element(int)> item, float* offset = nullptr);

}  // namespace m3
