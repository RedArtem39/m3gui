#pragma once
#include "components3.hpp"

namespace m3 {

// Overlays are declared next to the thing they belong to:  Box({ Button(...), Menu(...) })
// The parent's bounds are the anchor rect for anchored overlays (Menu, Tooltip, FabMenu).

class OverlayBase : public Widget {
 public:
  bool isOverlay() const override { return true; }
  bool overlayActive() const override { return open_ || vis_.value > 0.002f; }
  bool tick(float dt) override {
    vis_.to(open_ ? 1.f : 0.f);
    sp_.to(open_ ? 1.f : 0.f);
    bool m = vis_.step(dt);
    m |= sp_.step(dt);
    return m;
  }
 protected:
  Vec2 onMeasure(const Constraints&) override { return {0, 0}; }
  bool open_ = false;
  Spring vis_{0, SpringSpec{1.f, 1600.f}, 0.002f};     // effects (opacity)
  Spring sp_{0, motion::defaultSpatial, 0.002f};        // spatial (position/size)
};

// ---------- Dialog ----------
struct DialogProps { bool open = false; std::function<void()> onDismiss; };
class DialogW : public OverlayBase {
 public:
  DialogProps p;
  void setProps(const DialogProps& v) { p = v; open_ = v.open; }
  bool interactive() const override { return true; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onEscape() override { if (open_ && p.onDismiss) { p.onDismiss(); return true; } return false; }
 private:
  Rect box_;
};
Element Dialog(bool open, std::function<void()> onDismiss, Element content);
Element AlertDialog(bool open, std::string title, std::string text, std::string confirm, std::string dismiss,
                    std::function<void()> onConfirm, std::function<void()> onDismiss, std::string icon = "");

// ---------- Menu ----------
struct MenuItem { std::string label, icon, trailing; bool enabled = true; bool divider = false; };
struct MenuProps {
  bool open = false; std::vector<MenuItem> items; std::function<void(int)> onSelect; std::function<void()> onDismiss;
  bool atPoint = false; Vec2 point;          // context menu: open at a pointer position instead of below the parent
  bool matchAnchorWidth = false;             // dropdowns: menu is at least as wide as the anchor
  int selected = -1;                         // highlighted (current) item
};
class MenuW : public OverlayBase {
 public:
  MenuProps p;
  void setProps(const MenuProps& v) { p = v; open_ = v.open; }
  bool interactive() const override { return true; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onKey(const KeyEvent& e) override;
  bool onEscape() override { if (open_ && p.onDismiss) { p.onDismiss(); return true; } return false; }
 private:
  int indexAt(Vec2 pt) const;
  float itemH(const MenuItem& m) const { return m.divider ? 9.f : 48.f; }
  Rect box_;
  float contentH_ = 0;
  bool up_ = false;
  int hover_ = -1;
  bool wasOpen_ = false;
  std::vector<Spring> hov_;
};
Element Menu(bool open, std::vector<MenuItem> items, std::function<void(int)> onSelect, std::function<void()> onDismiss);

// ---------- Snackbar ----------
struct SnackProps {
  bool open = false; std::string text, action;
  std::function<void()> onAction, onDismiss;
  float duration = 4.f;   // seconds, 0 = stays
  float bottomInset = 16;
};
class SnackbarW : public OverlayBase {
 public:
  SnackProps p;
  void setProps(const SnackProps& v);
  bool interactive() const override { return true; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool tick(float dt) override;
 private:
  Rect box_, actionR_;
  float openedAt_ = 0; bool timerArmed_ = false;
};
Element Snackbar(bool open, std::string text, std::string action, std::function<void()> onAction, std::function<void()> onDismiss, float duration = 4.f);

// ---------- Tooltip (plain) ----------
struct TooltipProps { std::string text; };
class TooltipW : public OverlayBase {
 public:
  TooltipProps p;
  void setProps(const TooltipProps& v) { p = v; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  bool tick(float dt) override;
 private:
  Rect box_;
  float hoverT_ = 0;
};
Element Tooltip(std::string text);

// ---------- Modal bottom sheet ----------
struct SheetProps { bool open = false; std::function<void()> onDismiss; };
class BottomSheetW : public OverlayBase {
 public:
  SheetProps p;
  void setProps(const SheetProps& v) { p = v; open_ = v.open; }
  bool interactive() const override { return true; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onEscape() override { if (open_ && p.onDismiss) { p.onDismiss(); return true; } return false; }
 private:
  Rect box_;
};
Element BottomSheet(bool open, std::function<void()> onDismiss, Element content);

// ---------- FAB menu ----------
struct FabMenuItem { std::string icon, label; };
struct FabMenuProps { bool open = false; std::vector<FabMenuItem> items; std::function<void(int)> onSelect; std::function<void()> onDismiss; };
class FabMenuW : public OverlayBase {
 public:
  FabMenuProps p;
  void setProps(const FabMenuProps& v) { p = v; open_ = v.open; }
  bool interactive() const override { return true; }
  void layoutOverlay(Rect window, Rect anchor) override;
  void paintOverlay(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onKey(const KeyEvent& e) override;
  bool onEscape() override { if (open_ && p.onDismiss) { p.onDismiss(); return true; } return false; }
 private:
  int indexAt(Vec2 pt) const;
  std::vector<Rect> rects_;
  int hover_ = -1;
  Rect anchor_;
};
Element FabMenu(bool open, std::vector<FabMenuItem> items, std::function<void(int)> onSelect, std::function<void()> onDismiss);

}  // namespace m3
