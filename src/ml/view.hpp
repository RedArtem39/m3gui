#pragma once
#include <limits>
#include "../m3/components.hpp"
#include "../m3/layout.hpp"
#include "runtime.hpp"

namespace m3ml {

using m3::Align;
using m3::Canvas;
using m3::Color;
using m3::Constraints;
using m3::Element;
using m3::Rect;
using m3::Vec2;
using m3::Widget;

constexpr float kInf = std::numeric_limits<float>::infinity();

enum Edge { E_LEFT, E_RIGHT, E_TOP, E_BOTTOM, E_HCENTER, E_VCENTER, E_COUNT };

struct AnchorRef { int kind = 0; int idx = -1; int edge = 0; };   // kind: 0 none, 1 parent, 2 sibling

struct ChildInfo {
  MObj* obj = nullptr;
  bool hasX = false, hasY = false;
  float x = 0, y = 0;
  float w = -1, h = -1;                    // explicit size, -1 = unset
  bool fill = false, centerIn = false; int fillTarget = 1, centerTarget = 1, fillIdx = -1, centerIdx = -1;
  AnchorRef a[E_COUNT];
  float m[E_COUNT] = {0, 0, 0, 0, 0, 0};   // left/right/top/bottom margins, hc/vc offsets
  float margins = 0;
  // layout attachments
  bool fillW = false, fillH = false;
  float prefW = -1, prefH = -1, minW = 0, minH = 0, maxW = kInf, maxH = kInf;
  int align = 0;                           // Qt.Align* flags (0 = default)
  float lm = 0, rm = 0, tm = 0, bm = 0;
  float weightW = 1, weightH = 1;
};

enum class IK { Free, Row, Column, Grid, Flow, Content, Stack };

struct ItemProps {
  MObj* obj = nullptr;
  IK kind = IK::Free;
  float w = -1, h = -1;
  bool clip = false; float opacity = 1;
  bool rect = false; Color color; float radius = 0; Color border; float bw = 0;
  float spacing = 0, rowSpacing = -1, colSpacing = -1;
  int columns = 0, rows = 0;
  float pl = 0, pr = 0, pt = 0, pb = 0;
  bool layouts = false;                    // RowLayout / ColumnLayout semantics (Layout.* attachments)
  bool reverse = false;                    // right-to-left / bottom-to-top
  int cross = 0;                           // cross-axis default alignment: 0 start, 1 center, 2 end, 3 stretch
  std::vector<ChildInfo> kids;
};

class ItemW : public Widget {
 public:
  ItemProps p;
  void setProps(const ItemProps& v) { p = v; }
  bool clips() const override { return p.clip; }
  void paint(Canvas& cv) override;
  void paintTree(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  Vec2 measureFree(const Constraints& c);
  Vec2 measureLinear(const Constraints& c);
  Vec2 measureGrid(const Constraints& c);
  Vec2 measureFlow(const Constraints& c);
  void placeFree(Rect r);
  void placeLinear(Rect r);
  void placeGrid(Rect r);
  void placeFlow(Rect r);
  std::vector<Vec2> nat_;
};

// transparent pointer area (MouseArea)
struct MouseProps {
  MObj* obj = nullptr; Runtime* rt = nullptr;
  bool enabled = true, hover = false; int buttons = 1; int cursor = 0;
  float w = -1, h = -1;
};
class MouseW : public Widget {
 public:
  MouseProps p;
  void setProps(const MouseProps& v) { p = v; }
  bool interactive() const override { return p.enabled; }
  void onPointer(const m3::PointerEvent& e) override;
  int cursorKind() const override { return 0; }
  bool onScroll(Vec2 d) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return {0, 0}; }
 private:
  bool pressed_ = false, moved_ = false;
  Vec2 downPos_;
  double downT_ = 0;
};

// color helpers
Color themeColor(const std::string& name, bool& found);

// builder helpers used by types.cpp
ChildInfo childInfo(Runtime& rt, MObj& c, MObj& parent, const std::vector<MObj*>& sibs);
std::vector<MObj*> visualKids(Runtime& rt, MObj& o);          // expands Repeaters; honours `visible`
void syncRepeater(Runtime& rt, MObj& rep);
Element wrapItem(Runtime& rt, MObj& o, IK kind, std::vector<Element> kids, std::vector<ChildInfo> infos);
Element buildChildren(Runtime& rt, MObj& o, IK kind, ItemProps base);   // builds all visual children of `o` into one ItemW
Element buildAny(Runtime& rt, MObj& o);
void applyBox(Runtime& rt, MObj& o, Element& e);               // explicit width/height → Mod

}  // namespace m3ml
