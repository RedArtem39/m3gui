#pragma once
#include <functional>
#include <memory>
#include <string>
#include <typeinfo>
#include <vector>
#include "anim.hpp"
#include "canvas.hpp"
#include "input.hpp"
#include "types.hpp"

namespace m3 {

enum class Align { Start, Center, End, Stretch };

// Common layout modifiers, applicable to every element.
struct Mod {
  Insets padding;
  float width = -1, height = -1;       // fixed size (dp), -1 = unspecified
  float minWidth = 0, minHeight = 0;
  bool fillW = false, fillH = false;
  float weight = 0;                    // flex in Row/Column
  bool hasAlign = false; Align align = Align::Start;  // per-child cross/box alignment override
};

struct PointerEvent {
  enum Type { Move, Down, Up, Leave, Enter, Scroll } type = Move;
  Vec2 pos;
  float dx = 0, dy = 0;   // scroll
  int button = 1;
  int clicks = 1;         // 1 = single, 2 = double, 3 = triple (on Down)
};

class App;
struct Element;

class Widget {
 public:
  virtual ~Widget();
  Mod mod;
  Rect bounds;               // absolute window rect (dp), set by place()
  Widget* parent = nullptr;
  std::vector<std::unique_ptr<Widget>> kids;
  std::string key;
  const void* typeId = nullptr;
  App* app = nullptr;

  Vec2 measure(const Constraints& c);
  void place(Rect r);
  virtual void paint(Canvas& cv);
  virtual void paintTree(Canvas& cv);
  // advance animations; return true while still animating
  virtual bool tick(float dt) { return false; }
  bool tickTree(float dt);
  virtual bool interactive() const { return false; }
  virtual void onPointer(const PointerEvent& e) {}
  virtual bool onScroll(Vec2 delta) { return false; }
  virtual float scrollPos() const { return 0; }           // scrolling containers: distance from the start
  // drag-down gesture (pull to refresh): a downward drag that starts inside, with every scroller above it at its start
  virtual bool wantsPull() const { return false; }
  virtual void onPull(float dy, bool released) {}
  virtual bool onContext(Vec2 pos) { return false; }      // secondary (right) click anywhere inside bounds; walks up the parents until handled
  // a descendant wants `r` (window coordinates) to be visible; scrolling containers react
  virtual void revealChild(const Rect& r) {}
  // ---- overlay layer: widgets rendered above the tree, outside normal layout
  virtual bool isOverlay() const { return false; }
  virtual bool overlayActive() const { return true; }
  virtual void layoutOverlay(Rect window, Rect anchor) {}
  virtual void paintOverlay(Canvas& cv);
  virtual bool onEscape() { return false; }
  // ---- keyboard focus
  virtual bool focusable() const { return false; }
  virtual bool drawsFocusRing() const { return true; }
  bool focusVisible = false;                                // keyboard-driven focus: draw the focus ring
  virtual Corners focusCorners() const { return Corners::all(std::min(bounds.w, bounds.h) / 2); }
  virtual void onFocus(bool focused) {}
  virtual bool onKey(const KeyEvent& e) { return false; }
  virtual void onText(const std::string& utf8) {}
  virtual void onComposition(const std::string& utf8) {}   // IME pre-edit text (empty = cancelled)
  virtual bool wantsTextInput() const { return false; }
  virtual Rect imeRect() const { return bounds; }
  virtual int cursorKind() const { return 0; }             // 0 arrow, 1 text (I-beam)
  virtual bool clips() const { return false; }
  virtual bool managesKids() const { return false; }      // widget builds its own children (lazy lists)
  virtual Widget* hitTest(Vec2 p);
  Widget* hitAny(Vec2 p);
  // offers a scroll delta to every widget under p, topmost first, until one consumes it
  bool dispatchScroll(Vec2 p, Vec2 delta);

 protected:
  virtual Vec2 onMeasure(const Constraints& c) = 0;
  virtual void onPlace(Rect content) {}
  Vec2 measured_;
  Constraints lastC_;
};

// Declarative description of a widget; cheap to rebuild every frame.
struct Element {
  const void* typeId = nullptr;
  std::function<std::unique_ptr<Widget>()> make;
  std::function<void(Widget&)> apply;
  std::vector<Element> kids;
  std::string key;
  Mod mod;

  Element&& padding(float v) && { mod.padding = Insets::all(v); return std::move(*this); }
  Element&& padding(float h, float v) && { mod.padding = Insets::sym(h, v); return std::move(*this); }
  Element&& padding(Insets i) && { mod.padding = i; return std::move(*this); }
  Element&& size(float w, float h) && { mod.width = w; mod.height = h; return std::move(*this); }
  Element&& width(float w) && { mod.width = w; return std::move(*this); }
  Element&& height(float h) && { mod.height = h; return std::move(*this); }
  Element&& fillWidth() && { mod.fillW = true; return std::move(*this); }
  Element&& fillHeight() && { mod.fillH = true; return std::move(*this); }
  Element&& fill() && { mod.fillW = mod.fillH = true; return std::move(*this); }
  Element&& flex(float w = 1) && { mod.weight = w; return std::move(*this); }
  Element&& align(Align a) && { mod.hasAlign = true; mod.align = a; return std::move(*this); }
  Element&& withKey(std::string k) && { key = std::move(k); return std::move(*this); }
};

template <class W> inline const void* typeKey() { static char k; return &k; }

template <class W, class P>
Element makeElement(P props, std::vector<Element> kids = {}) {
  Element e;
  e.typeId = typeKey<W>();
  e.make = [] { return std::unique_ptr<Widget>(new W()); };
  e.apply = [p = std::move(props)](Widget& w) { static_cast<W&>(w).setProps(p); };
  e.kids = std::move(kids);
  return e;
}

void reconcile(Widget& w, Element& e, App* app);
std::unique_ptr<Widget> instantiate(Element& e, Widget* parent, App* app);

}  // namespace m3
