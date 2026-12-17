#pragma once
#include "components2.hpp"

namespace m3 {

// ---------- Chips ----------
enum class ChipKind { Assist, Filter, Input, Suggestion };
struct ChipProps {
  std::string label, icon;
  ChipKind kind = ChipKind::Assist;
  bool selected = false, enabled = true, elevated = false;
  std::function<void()> onClick;
  std::function<void()> onTrailing;     // Input chip: close button
};
class ChipW : public PressableW {
 public:
  ChipProps p;
  void setProps(const ChipProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
  void onPointer(const PointerEvent& e) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void clicked() override;
 private:
  bool hasLead() const { return !p.icon.empty() || (p.kind == ChipKind::Filter && p.selected); }
  bool inited_ = false;
  bool onTrail_ = false;
  Spring lead_{0, motion::fastSpatial, 0.01f}, elev_{0, motion::defaultEffects, 0.01f};
  AnimColor cont_, border_, label_, icon_;
};
Element AssistChip(std::string label, std::function<void()> onClick, std::string icon = "");
Element FilterChip(std::string label, bool selected, std::function<void(bool)> onChange, std::string icon = "");
Element InputChip(std::string label, std::function<void()> onClose, std::string icon = "");
Element SuggestionChip(std::string label, std::function<void()> onClick);

// ---------- Tabs ----------
struct TabItem { std::string label, icon; };
struct TabsProps {
  std::vector<TabItem> tabs;
  int selected = 0;
  bool secondary = false;
  bool scrollable = false;              // natural tab widths (wrap in HScroll)
  std::function<void(int)> onSelect;
};
class TabRowW : public PressableW {
 public:
  TabsProps p;
  void setProps(const TabsProps& v);
  bool onKey(const KeyEvent& e) override {
    int n = (int)p.tabs.size();
    if (n == 0 || !p.onSelect) return false;
    if (e.key == Key::Left) { p.onSelect((p.selected + n - 1) % n); return true; }
    if (e.key == Key::Right) { p.onSelect((p.selected + 1) % n); return true; }
    return false;
  }
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
  void onPointer(const PointerEvent& e) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void clicked() override { if (pressIdx_ >= 0 && p.onSelect) p.onSelect(pressIdx_); }
 private:
  int indexAt(float x) const;
  std::vector<float> w_, labelW_;
  int hoverIdx_ = -1, pressIdx_ = -1;
  bool inited_ = false;
  Spring indX_{0, motion::defaultSpatial, 0.05f}, indW_{0, motion::defaultSpatial, 0.05f};
  std::vector<AnimColor> col_;
  float total_ = 0;
};
Element TabRow(std::vector<TabItem> tabs, int selected, std::function<void(int)> onSelect, bool secondary = false);
Element ScrollableTabs(std::vector<TabItem> tabs, int selected, std::function<void(int)> onSelect, bool secondary = false);

// ---------- Navigation bar / rail ----------
struct NavItem { std::string icon, label; };
struct NavProps {
  std::vector<NavItem> items;
  int selected = 0;
  bool rail = false;
  std::function<void(int)> onSelect;
};
class NavW : public PressableW {
 public:
  NavProps p;
  void setProps(const NavProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
  void onPointer(const PointerEvent& e) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void clicked() override { if (pressIdx_ >= 0 && p.onSelect) p.onSelect(pressIdx_); }
 private:
  Rect itemRect(int i) const;
  int indexAt(Vec2 pt) const;
  int hoverIdx_ = -1, pressIdx_ = -1;
  std::vector<Spring> sel_, hov_;
  bool inited_ = false;
};
Element NavigationBar(std::vector<NavItem> items, int selected, std::function<void(int)> onSelect);
Element NavigationRail(std::vector<NavItem> items, int selected, std::function<void(int)> onSelect);

}  // namespace m3
