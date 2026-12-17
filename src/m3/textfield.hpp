#pragma once
#include "overlays.hpp"

namespace m3 {

struct TextFieldProps {
  std::string value, label, placeholder, supporting, leadingIcon, trailingIcon;
  bool outlined = false, error = false, enabled = true, password = false;
  bool readOnly = false;                 // not editable (still focusable/selectable); onPress fires on click
  bool bare = false;                     // no container/label: just text + caret (used inside search bars)
  std::function<void()> onPress;
  std::function<void(const std::string&)> onChange;
  std::function<void()> onSubmit;
  std::function<void()> onTrailingClick;
  Color background = TRANSPARENT;     // outlined: colour behind the field (for the label notch); default = surface
};

class TextFieldW : public Widget {
 public:
  TextFieldProps p;
  void setProps(const TextFieldProps& v);
  bool interactive() const override { return p.enabled; }
  bool focusable() const override { return p.enabled; }
  bool drawsFocusRing() const override { return false; }
  bool wantsTextInput() const override { return !p.readOnly; }
  int cursorKind() const override { return p.readOnly ? 0 : 1; }
  void onFocus(bool f) override;
  bool onKey(const KeyEvent& e) override;
  void onText(const std::string& s) override;
  void onComposition(const std::string& s) override { preedit_ = s; blinkStart_ = now(); }
  void onPointer(const PointerEvent& e) override;
  Rect imeRect() const override;
  void paint(Canvas& cv) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override;
 private:
  struct Snap { std::string text; int caret; };
  float now() const { return app ? app->time() : 0; }
  Rect container() const;
  Rect leadingRect() const; Rect trailingRect() const;
  float textLeft() const; float textRight() const;
  std::string display(const std::string& s) const;
  std::string shown() const;
  float xAt(Canvas& cv, int idx) const;
  int indexAt(Canvas& cv, float x) const;
  int selStart() const { return std::min(caret_, anchor_); }
  int selEnd() const { return std::max(caret_, anchor_); }
  bool hasSel() const { return caret_ != anchor_; }
  void commit(const std::string& nt, int newCaret);
  void insert(const std::string& s);
  void pushUndo();
  int prevCp(int i) const; int nextCp(int i) const; int prevWord(int i) const; int nextWord(int i) const;
  void move(int to, bool extend);
  FontStyle inputFont() const { return theme().type.bodyLarge.font(); }

  std::string text_, preedit_;
  int caret_ = 0, anchor_ = 0;
  bool focused_ = false, hover_ = false, dragging_ = false, downOnTrailing_ = false, inited_ = false;
  float scrollX_ = 0, blinkStart_ = 0;
  std::vector<Snap> undo_, redo_;
  Spring float_{0, motion::defaultSpatial, 0.002f}, ind_{1, motion::fastEffects, 0.01f}, hoverA_{0, motion::fastEffects, 0.004f};
  AnimColor label_, indicator_, border_;
};

Element TextField(std::string value, std::function<void(const std::string&)> onChange, std::string label = "",
                  bool outlined = false);
Element Styled(Element e, const std::function<void(TextFieldProps&)>& f);   // tweak TextFieldProps (overload)

}  // namespace m3
