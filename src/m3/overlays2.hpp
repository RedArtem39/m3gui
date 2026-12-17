#pragma once
#include "basic.hpp"

namespace m3 {

// ---------- Popup: anchored overlay with arbitrary content ----------
struct PopupProps {
  bool open = false;
  std::function<void()> onDismiss;
  bool matchWidth = false;         // at least as wide as the anchor (parent)
  float maxHeight = 320;
  float minWidth = 0, maxWidth = 360;
  Color color = {0, 0, 0, 0};      // default surfaceContainer
  float corner = shape::large;
  float padding = 0;
};
class PopupW : public OverlayBase {
 public:
  PopupProps p;
  void setProps(const PopupProps& v) { p = v; open_ = v.open; }
  bool interactive() const override { return true; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onEscape() override { if (open_ && p.onDismiss) { p.onDismiss(); return true; } return false; }
 private:
  Rect box_; bool up_ = false;
};
Element Popup(PopupProps p, Element content);

// ---------- Exposed dropdown (read-only field + menu) ----------
Element ExposedDropdown(std::string label, std::string value, std::vector<std::string> items, bool open,
                        std::function<void(bool)> setOpen, std::function<void(int)> onSelect, bool outlined = false, int selected = -1);

// ---------- Search bar ----------
struct SearchProps { std::string query, placeholder = "Search"; std::string leading = "search", trailing; std::function<void(const std::string&)> onChange; std::function<void()> onSubmit, onTrailing; };
Element SearchBar(SearchProps p);
// Search bar with a docked results panel below it.
Element DockedSearch(SearchProps p, bool open, std::function<void(bool)> setOpen, Element results);

// ---------- Context menu ----------
struct ContextState { bool open = false; Vec2 pos; };
class ContextAreaW : public Widget {
 public:
  ContextState* st = nullptr;
  bool onContext(Vec2 pos) override { if (st) { st->open = true; st->pos = pos; } return st != nullptr; }
 protected:
  Vec2 onMeasure(const Constraints& c) override { return kids.empty() ? c.constrain({0, 0}) : kids[0]->measure(c); }
  void onPlace(Rect r) override { if (!kids.empty()) kids[0]->place(r); }
};
Element ContextMenu(Element target, ContextState& st, std::vector<MenuItem> items, std::function<void(int)> onSelect);

// ---------- Rich tooltip ----------
struct RichTooltipProps { std::string title, text, action; std::function<void()> onAction; };
class RichTooltipW : public OverlayBase {
 public:
  RichTooltipProps p;
  void setProps(const RichTooltipProps& v) { p = v; }
  bool interactive() const override { return false; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  bool tick(float dt) override;
 private:
  Rect box_; float hoverT_ = 0, leaveT_ = 0; std::vector<std::string> lines_;
};
Element RichTooltip(std::string title, std::string text, std::string action = "", std::function<void()> onAction = nullptr);

// ---------- Navigation drawer ----------
struct DrawerItem { std::string icon, label, badge; bool header = false; bool divider = false; };
struct DrawerProps { std::vector<DrawerItem> items; int selected = 0; std::function<void(int)> onSelect; std::string title; };
Element DrawerContent(DrawerProps p);                      // the sheet's content (use inside ModalDrawer or as a standard side panel)
struct SideSheetProps { bool open = false; std::function<void()> onDismiss; bool right = false; float width = 360; bool modal = true; };
class SideSheetW : public OverlayBase {
 public:
  SideSheetProps p;
  void setProps(const SideSheetProps& v) { p = v; open_ = v.open; }
  bool interactive() const override { return p.modal; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onEscape() override { if (open_ && p.onDismiss) { p.onDismiss(); return true; } return false; }
 private:
  Rect box_;
};
Element ModalDrawer(bool open, std::function<void()> onDismiss, Element content, float width = 360);
Element SideSheet(bool open, std::function<void()> onDismiss, Element content, bool right = true, float width = 360);

}  // namespace m3
