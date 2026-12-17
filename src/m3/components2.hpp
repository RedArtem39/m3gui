#pragma once
#include "components.hpp"

namespace m3 {

// ---------- ButtonGroup: pressed child expands by 15%, neighbours compress ----------
struct GroupProps { float spacing = 8; float expandedRatio = 0.15f; };
class ButtonGroupW : public Widget {
 public:
  GroupProps p;
  void setProps(const GroupProps& v) { p = v; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  std::vector<float> widths_;
  float height_ = 0;
};
Element ButtonGroup(std::vector<Element> buttons, float spacing = 8);

// ---------- FAB ----------
enum class FabSize { Small, Medium, Large };
enum class FabColor { Primary, Secondary, Tertiary, Surface, Filled };
struct FabProps {
  std::string icon, label;
  FabSize size = FabSize::Medium;
  FabColor color = FabColor::Primary;
  bool expanded = true;      // extended FAB: label visible
  bool enabled = true;
  std::function<void()> onClick;
};
class FabW : public PressableW {
 public:
  FabProps p;
  void setProps(const FabProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void clicked() override { if (p.onClick) p.onClick(); }
 private:
  float side() const;
  float fullWidth(Canvas& cv) const;
  bool inited_ = false;
  float fullW_ = 0;
  Spring expand_{1, motion::defaultSpatial, 0.002f};
  Spring elev_{0, motion::defaultEffects, 0.01f};
  AnimColor cont_, content_;
};
Element Fab(std::string icon, std::function<void()> onClick, FabSize s = FabSize::Medium, FabColor c = FabColor::Primary);
Element ExtendedFab(std::string icon, std::string label, std::function<void()> onClick, bool expanded = true,
                    FabSize s = FabSize::Medium, FabColor c = FabColor::Primary);

// ---------- Slider ----------
struct SliderProps {
  float value = 0, min = 0, max = 1;
  int steps = 0;                 // number of discrete intervals (0 = continuous)
  BtnSize size = BtnSize::XS;    // track height: XS 16, S 24, M 40, L 56, XL 96
  bool enabled = true;
  std::string icon;              // optional inset icon (M and larger)
  std::function<void(float)> onChange;
};
class SliderW : public PressableW {
 public:
  SliderProps p;
  void setProps(const SliderProps& v);
  bool onKey(const KeyEvent& e) override;
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
  void onPointer(const PointerEvent& e) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
 private:
  void setFromX(float x);
  bool dragging_ = false;
  Spring handleW_{4, motion::fastSpatial, 0.02f};
  Spring shown_{0, SpringSpec{1.f, 3000.f}, 0.0005f};
  bool inited_ = false;
  float trackH() const;
  Rect track_;
};
Element Slider(float value, std::function<void(float)> onChange, float min = 0, float max = 1, int steps = 0, BtnSize size = BtnSize::XS);

// ---------- Progress ----------
struct ProgressProps { float value = -1; bool wavy = true; bool circular = false; float size = 0; };  // value < 0: indeterminate
class ProgressW : public Widget {
 public:
  ProgressProps p;
  void setProps(const ProgressProps& v);
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
 private:
  Spring v_{0, motion::slowEffects, 0.001f};
  bool inited_ = false;
};
Element LinearProgress(float value = -1, bool wavy = true);       // value 0..1, <0 = indeterminate
Element CircularProgress(float value = -1, bool wavy = true, float size = 48);

}  // namespace m3
