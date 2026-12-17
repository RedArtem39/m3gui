#pragma once
#include <set>
#include "textarea.hpp"
#include "../platform/platform.hpp"

namespace m3 {

// ---------- Splitter ----------
struct SplitProps { bool vertical = false; float* ratio = nullptr; float minA = 80, minB = 80; };
class SplitW : public Widget {
 public:
  SplitProps p;
  void setProps(const SplitProps& v) { p = v; }
  bool interactive() const override { return true; }
  int cursorKind() const override { return p.vertical ? 4 : 3; }
  void onPointer(const PointerEvent& e) override;
  void paint(Canvas& cv) override;
  bool tick(float dt) override { hoverA_.to((hover_ || drag_) ? 1.f : 0.f); return hoverA_.step(dt); }
  Widget* hitTest(Vec2 pt);
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  Rect handle() const;
  float ratio_ = 0.5f; bool hover_ = false, drag_ = false;
  Spring hoverA_{0, motion::fastEffects, 0.01f};
};
Element Splitter(Element a, Element b, float* ratio, bool vertical = false);

// ---------- Wrap (flow) / Grid ----------
struct WrapProps { float spacing = 8, runSpacing = 8; };
class WrapW : public Widget {
 public:
  WrapProps p;
  void setProps(const WrapProps& v) { p = v; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  struct Pl { Vec2 pos, size; };
  std::vector<Pl> pl_;
};
Element Wrap(std::vector<Element> kids, float spacing = 8, float runSpacing = 8);
struct GridProps { int columns = 2; float spacing = 8; };
class GridW : public Widget {
 public:
  GridProps p;
  void setProps(const GridProps& v) { p = v; }
 protected:
  Vec2 onMeasure(const Constraints& c) override;
  void onPlace(Rect r) override;
 private:
  std::vector<float> rowH_; float cellW_ = 0;
};
Element Grid(int columns, std::vector<Element> kids, float spacing = 8);

// ---------- Data table ----------
struct TableColumn { std::string title; float width = -1; bool numeric = false; bool sortable = true; };   // width<0: flexible
struct TableProps {
  std::vector<TableColumn> cols;
  int rows = 0;
  std::function<std::string(int, int)> cell;
  int selected = -1, sortCol = -1; bool sortAsc = true;
  std::function<void(int)> onSelect;
  std::function<void(int)> onSort;
  float rowHeight = 48;
  float* offset = nullptr;
};
Element DataTable(TableProps p);

// ---------- Tree view ----------
struct TreeNode { int id = 0; std::string label, icon; std::vector<TreeNode> children; };
struct TreeState { std::set<int> expanded; int selected = -1; };
Element TreeView(const std::vector<TreeNode>& roots, TreeState& st, std::function<void(int)> onSelect = nullptr, float* offset = nullptr,
                 std::function<void(int)> onToggle = nullptr);

// ---------- Accordion + labelled controls ----------
Element Accordion(std::string title, bool open, std::function<void()> onToggle, Element content);
Element CheckboxRow(std::string label, bool checked, std::function<void(bool)> onChange);
Element SwitchRow(std::string label, bool checked, std::function<void(bool)> onChange);
Element RadioRow(std::string label, bool selected, std::function<void()> onSelect);

// ---------- Window title bar (client-side decoration) ----------
Element TitleBar(std::string title, App& app, bool maximizable = true);

}  // namespace m3
