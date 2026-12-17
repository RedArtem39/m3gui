#pragma once
#include "pickers.hpp"

namespace m3 {

struct TextAreaProps {
  std::string value, label, placeholder, supporting;
  int rows = 4;                 // visible rows when not auto-growing
  int maxRows = 0;              // >0: grow with the content up to this many rows
  bool outlined = true, error = false, enabled = true, readOnly = false, wrap = true, mono = false;
  std::function<void(const std::string&)> onChange;
  Color background = TRANSPARENT;
};
class TextAreaW : public Widget {
 public:
  TextAreaProps p;
  void setProps(const TextAreaProps& v);
  bool interactive() const override { return p.enabled; }
  bool focusable() const override { return p.enabled; }
  bool drawsFocusRing() const override { return false; }
  bool wantsTextInput() const override { return !p.readOnly; }
  int cursorKind() const override { return 1; }
  void onFocus(bool f) override { focused_ = f; blink_ = now(); if (!f) { preedit_.clear(); dragging_ = false; } }
  bool onKey(const KeyEvent& e) override;
  void onText(const std::string& s) override;
  void onComposition(const std::string& s) override { preedit_ = s; blink_ = now(); }
  void onPointer(const PointerEvent& e) override;
  bool onScroll(Vec2 d) override;
  Rect imeRect() const override;
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
 private:
  struct Line { int s, e; };                // byte range [s,e) of the text; hard newline excluded
  struct Snap { std::string text; int caret; };
  float now() const { return app ? app->time() : 0; }
  float lineH() const { return 24.f; }
  Rect inner() const;                       // text viewport
  void relayout(Canvas& cv, float width);
  int lineOf(int idx) const;
  Vec2 posOf(Canvas& cv, int idx) const;    // x relative to text origin, y = line top (unscrolled)
  int indexAt(Canvas& cv, float x, float y) const;
  FontStyle font() const;
  void commit(const std::string& nt, int caret);
  void insert(const std::string& s);
  void pushUndo();
  void move(int to, bool extend, bool keepX = false);
  int prevCp(int i) const; int nextCp(int i) const; int prevWord(int i) const; int nextWord(int i) const;
  int selStart() const { return std::min(caret_, anchor_); }
  int selEnd() const { return std::max(caret_, anchor_); }
  bool hasSel() const { return caret_ != anchor_; }
  float boxHeight() const;
  std::string text_, preedit_;
  std::vector<Line> lines_;
  std::string laidText_; float laidW_ = -1; std::string laidFont_;
  int caret_ = 0, anchor_ = 0;
  float wantX_ = -1, scrollY_ = 0, blink_ = 0;
  bool focused_ = false, hover_ = false, dragging_ = false, inited_ = false;
  std::vector<Snap> undo_, redo_;
  Spring float_{0, motion::defaultSpatial, 0.002f};
  AnimColor label_, border_;
  float cachedWidth_ = 300;
};
Element TextArea(std::string value, std::function<void(const std::string&)> onChange, std::string label = "", int rows = 4);
Element Styled(Element e, const std::function<void(TextAreaProps&)>& f);

}  // namespace m3
