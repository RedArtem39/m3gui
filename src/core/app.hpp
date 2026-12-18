#pragma once
#include <atomic>
#include <functional>
#include <sstream>
#include <string>
#include "widget.hpp"

namespace m3::plat { class Window; }
namespace m3 {

struct AppConfig {
  std::string title = "m3gui";
  std::string appId = "m3gui";   // Wayland app_id / window class (compositor rules, launchers)
  int width = 900, height = 800;   // dp
  bool escapeQuits = false;        // close the window on Escape when nothing else consumes it
};

class App {
 public:
  explicit App(const AppConfig& cfg);
  ~App();
  void run(std::function<Element(App&)> view);
  void invalidate() { dirty_ = true; }
  // Thread-safe: request a redraw from any thread and wake the event loop if it is sleeping.
  void wake();
  Canvas& canvas() { return *canvas_; }
  Vec2 size() const { return {winW_, winH_}; }
  Vec2 pointer() const { return pointer_; }
  float time() const { return time_; }
  void quit() { quit_ = true; }
  // Embedders with their own animations/timers: keep frames coming (capped at ~60 fps) / schedule a frame in `seconds`.
  void keepAnimating() { animReq_ = true; }
  void wakeIn(double seconds);
  Widget* root() { return root_.get(); }
  Widget* hoveredWidget() const { return hovered_; }
  Widget* focused() const { return focus_; }
  void setFocus(Widget* w, bool viaKeyboard = false);
  void focusNext(bool backwards);
  void forget(Widget* w);            // called by ~Widget: drop dangling hover/press/focus pointers
  std::string clipboardText();
  void setClipboardText(const std::string& s);
  plat::Window& window();
  std::function<void(const std::string&, std::istream&)> scriptHook;
  // called for key presses the focused widget did not consume (shortcuts, Keys.onPressed); return true if handled
  std::function<bool(const KeyEvent&)> keyHook;

 private:
  void handleEvents(bool wait);
  Widget* hitAt(Vec2 p);
  bool scrollAt(Vec2 p, Vec2 d);
  void collectOverlays(Widget* w);
  void keyEvent(const KeyEvent& e);
  void secondaryClick();
  void applyCursor();
  void pointerMove(Vec2 p);
  void pointerButton(bool down, Vec2 p);
  void frame(float dt);
  void runScript();
  void screenshot(const std::string& path);
  struct Impl;
  Impl* d_;
  gfx::Pixmap pixmap_;
  std::unique_ptr<Canvas> canvas_;
  std::unique_ptr<Widget> root_;
  std::function<Element(App&)> view_;
  float winW_ = 0, winH_ = 0, scale_ = 1, userScale_ = 1;
  std::atomic<bool> wakeFlag_{false};
  bool escapeQuits_ = false;
  bool dirty_ = true, quit_ = false, animating_ = false, inFrame_ = false, animReq_ = false;
  double wakeAt_ = 0;
  float time_ = 0;
  Vec2 pointer_{-1, -1};
  Widget* hovered_ = nullptr;
  Widget* pressed_ = nullptr;
  Widget* pullFrom_ = nullptr;     // deepest widget under the pointer at button-down
  Widget* puller_ = nullptr;       // widget that took over the drag
  Vec2 pressStart_;
  Widget* focus_ = nullptr;
  double lastClickT_ = -10; Vec2 lastClickPos_; int clickCount_ = 0;
  std::vector<Widget*> overlays_;
};

}  // namespace m3
