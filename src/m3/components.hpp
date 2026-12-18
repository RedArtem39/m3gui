#pragma once
#include "layout.hpp"

namespace m3 {

// ---------- Text & Icon ----------
struct TextProps {
  std::string text;
  TextStyle style;
  Color color;
  bool hasColor = false;
  bool center = false;
  int maxLines = 0;       // 0 = unlimited
};
Element Text(std::string s, TextStyle st, Color color);
Element TextEx(TextProps p);                 // full control (alignment, line limit)
Element Text(std::string s, TextStyle st);   // onSurface
Element Text(std::string s);                 // bodyLarge, onSurface

struct IconProps { std::string name; float size = 24; Color color; float fill = 0; float weight = 400; };
Element Icon(std::string name, float size = 24, Color color = {0, 0, 0, 0}, float fill = 0);

// ---------- Buttons (Material 3 Expressive) ----------
enum class BtnVariant { Filled, Tonal, Elevated, Outlined, Text, Standard };
enum class BtnSize { XS, S, M, L, XL };
enum class IconWidth { Narrow, Default, Wide };

struct ButtonProps {
  std::string label, icon;
  std::string sublabel;        // optional second line (two-line toggle / segment)
  std::string trailingIcon;    // icon after the label
  float height = 0;            // override the size token's height (dp)
  BtnVariant variant = BtnVariant::Filled;
  BtnSize size = BtnSize::S;
  IconWidth iconWidth = IconWidth::Default;
  bool square = false;          // square (vs round) resting shape
  bool toggle = false;
  bool checked = false;
  bool enabled = true;
  std::function<void()> onClick;
  std::function<void(bool)> onChange;
  float extraWidth = 0;         // used by ButtonGroup (animated width)
  int pos = 0;                  // connected group position: 0 none, 1 first, 2 middle, 3 last
};

// Shared interaction behaviour: hover, press, ripple.
class PressableW : public Widget {
 public:
  bool interactive() const override { return enabledI_; }
  bool focusable() const override { return enabledI_; }
  bool onKey(const KeyEvent& e) override;
  void onPointer(const PointerEvent& e) override;
  float pressAmount() const { return pressA_.value; }
  bool isPressed() const { return pressed_; }
 protected:
  virtual void clicked() {}
  bool tickInteraction(float dt);
  void drawStateLayer(Canvas& cv, const Rect& r, const Corners& c, ShapeStyle& s, Color content);
  bool enabledI_ = true, hover_ = false, pressed_ = false;
  Vec2 pressPos_;
  Spring hoverA_{0, motion::fastEffects, 0.004f}, pressA_{0, motion::fastEffects, 0.004f};
  Spring rippleR_{0, SpringSpec{1.0f, 260.f}, 0.5f}, rippleA_{0, SpringSpec{1.0f, 900.f}, 0.004f};
  float rippleMax_ = 0;
};

class ButtonW : public PressableW {
 public:
  ButtonProps p;
  void setProps(const ButtonProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
  float naturalWidth() const { return natW_; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void clicked() override;
 private:
  struct Look { Color container, content, border; float elevation; float borderW; };
  Look target() const;
  float heightDp() const;
  float restRadius() const;
  float targetRadius() const;
  bool inited_ = false;
  float natW_ = 0;
  Spring radius_{0, motion::fastSpatial, 0.02f};
  Spring inner_{0, motion::fastSpatial, 0.02f};
  float targetInner() const;
  Spring elevation_{0, motion::defaultEffects, 0.01f};
  AnimColor container_, content_, border_;
};

Element Button(std::string label, std::function<void()> onClick, BtnVariant v = BtnVariant::Filled,
               BtnSize s = BtnSize::S, std::string icon = "");
Element ToggleButton(std::string label, bool checked, std::function<void(bool)> onChange,
                     BtnVariant v = BtnVariant::Filled, BtnSize s = BtnSize::S, std::string icon = "");
Element IconButton(std::string icon, std::function<void()> onClick, BtnVariant v = BtnVariant::Standard,
                   BtnSize s = BtnSize::S, IconWidth w = IconWidth::Default);
Element IconToggleButton(std::string icon, bool checked, std::function<void(bool)> onChange,
                         BtnVariant v = BtnVariant::Standard, BtnSize s = BtnSize::S, IconWidth w = IconWidth::Default);
Element Styled(Element e, const std::function<void(ButtonProps&)>& f);   // tweak ButtonProps of a button element
Element ConnectedButtonGroup(std::vector<Element> buttons, float spacing = 2);
Element SplitButton(std::string label, std::string icon, bool menuOpen, std::function<void()> onClick,
                    std::function<void()> onMenu, BtnVariant v = BtnVariant::Filled, BtnSize s = BtnSize::S);

// ---------- Selection controls ----------
struct SwitchProps { bool checked = false; bool enabled = true; bool showIcons = true; std::function<void(bool)> onChange; };
class SwitchW : public PressableW {
 public:
  SwitchProps p;
  void setProps(const SwitchProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints&) override { return {52, 32}; }
  void clicked() override { if (p.onChange) p.onChange(!p.checked); }
 private:
  bool inited_ = false;
  Spring pos_{0, motion::fastSpatial, 0.002f}, thumb_{16, motion::fastSpatial, 0.02f};
  AnimColor track_, thumbC_, border_, icon_;
};
Element Switch(bool checked, std::function<void(bool)> onChange, bool showIcons = true);

struct CheckProps { bool checked = false; bool indeterminate = false; bool enabled = true; bool error = false; std::function<void(bool)> onChange; };
class CheckboxW : public PressableW {
 public:
  CheckProps p;
  void setProps(const CheckProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints&) override { return {40, 40}; }
  void clicked() override { if (p.onChange) p.onChange(!p.checked); }
 private:
  bool inited_ = false;
  Spring on_{0, motion::fastEffects, 0.004f};
  Spring tick_{0, motion::fastSpatial, 0.004f};
  AnimColor border_;
};
Element Checkbox(bool checked, std::function<void(bool)> onChange);
Element TriStateCheckbox(bool checked, bool indeterminate, std::function<void(bool)> onChange);

struct RadioProps { bool selected = false; bool enabled = true; std::function<void()> onSelect; };
class RadioW : public PressableW {
 public:
  RadioProps p;
  void setProps(const RadioProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints&) override { return {40, 40}; }
  void clicked() override { if (p.onSelect && !p.selected) p.onSelect(); }
 private:
  bool inited_ = false;
  Spring on_{0, motion::fastSpatial, 0.004f};
  AnimColor col_;
};
Element RadioButton(bool selected, std::function<void()> onSelect);

// ---------- Surfaces ----------
enum class CardKind { Filled, Elevated, Outlined };
struct SurfaceProps {
  Color color; Color border = TRANSPARENT; float borderWidth = 0; float elevation = 0; float corner = 12;
  bool clickable = false; std::function<void()> onClick; Color content = {0, 0, 0, 0};
  bool perCorner = false; Corners corners;      // individual radii (grouped lists); overrides `corner`
};
class SurfaceW : public PressableW {
 public:
  SurfaceProps p;
  void setProps(const SurfaceProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
  bool interactive() const override { return p.clickable; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 public:
  Corners focusCorners() const override { return p.perCorner ? p.corners : Corners::all(std::min(p.corner, std::min(bounds.w, bounds.h) / 2)); }
 protected:
  void clicked() override { if (p.onClick) p.onClick(); }
 private:
  bool inited_ = false;
  AnimColor color_;
  Spring elev_{0, motion::defaultEffects, 0.01f};
};
Element Surface(Color color, float corner, std::vector<Element> kids, float elevation = 0);
// Surface with individual corner radii, clickable when onClick is set.
Element ShapedSurface(Color color, Corners corners, std::vector<Element> kids, std::function<void()> onClick = nullptr);
// Corner radii of item `i` of `n` in a grouped list: large outer corners, small inner ones.
Corners GroupCorners(int i, int n, float outer = 20, float inner = 4);
// Text centred inside its width (give it .fillWidth() or a fixed width).
Element CenteredText(std::string s, TextStyle st, Color color);
Element Card(CardKind k, std::vector<Element> kids, std::function<void()> onClick = nullptr);

}  // namespace m3
