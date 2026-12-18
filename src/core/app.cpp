#include "app.hpp"
#include "../m3/theme.hpp"
#include <chrono>
#include <typeinfo>
#include <thread>
#include "../platform/platform.hpp"
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace m3 {

static double nowS() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct App::Impl {
  std::unique_ptr<plat::Window> win;
  // scripted input for automated testing: M3_SCRIPT="move 100 200;wait 20;down;wait 5;shot /tmp/a.png;quit"
  std::vector<std::string> script;
  size_t sp = 0;
  int waitFrames = 0;
  double pauseUntil = 0;
  int cursorKind = 0; bool textInput = false;
  int lastW = 0, lastH = 0; bool needFull = true;
};

App::App(const AppConfig& cfg) : d_(new Impl) {
  if (const char* s = std::getenv("M3_SCALE")) userScale_ = std::max(0.5f, (float)std::atof(s));
  escapeQuits_ = cfg.escapeQuits;
  plat::WindowConfig wc;
  wc.title = cfg.title; wc.appId = cfg.appId;
  wc.width = (int)(cfg.width * userScale_); wc.height = (int)(cfg.height * userScale_);
  d_->win = plat::Window::create(wc);
  if (!d_->win) { std::fprintf(stderr, "m3gui: cannot create a window\n"); std::exit(1); }
  canvas_ = std::make_unique<Canvas>();
  // OS modal loops (Windows live-resize/move) own the thread: let the window ask us to redraw from inside them
  d_->win->setRedrawCallback([this] { if (view_ && !inFrame_) { inFrame_ = true; frame(0.f); inFrame_ = false; } });
  if (const char* sc = std::getenv("M3_SCRIPT")) {
    std::stringstream ss(sc);
    std::string cmd;
    while (std::getline(ss, cmd, ';')) d_->script.push_back(cmd);
  }
}

plat::Window& App::window() { return *d_->win; }

App::~App() { root_.reset(); hovered_ = pressed_ = focus_ = nullptr; delete d_; d_ = nullptr; }

bool App::scrollAt(Vec2 p, Vec2 d) {
  for (auto it = overlays_.rbegin(); it != overlays_.rend(); ++it) {
    if ((*it)->dispatchScroll(p, d)) return true;
    if ((*it)->interactive() && (*it)->bounds.contains(p)) return false;   // modal overlay swallows the wheel
  }
  return root_ && root_->dispatchScroll(p, d);
}

Widget* App::hitAt(Vec2 p) {
  for (auto it = overlays_.rbegin(); it != overlays_.rend(); ++it)
    if (Widget* h = (*it)->hitTest(p)) return h;
  return root_ ? root_->hitTest(p) : nullptr;
}

void App::collectOverlays(Widget* w) {
  for (auto& k : w->kids) {
    if (k->isOverlay() && k->overlayActive()) overlays_.push_back(k.get());
    collectOverlays(k.get());
  }
}

void App::forget(Widget* w) {
  if (hovered_ == w) hovered_ = nullptr;
  if (pressed_ == w) pressed_ = nullptr;
  if (pullFrom_ == w) pullFrom_ = nullptr;
  if (puller_ == w) puller_ = nullptr;
  if (focus_ == w) { focus_ = nullptr; if (d_ && d_->textInput) { d_->win->setTextInput(false, 0, 0, 0, 0); d_->textInput = false; } }
}

void App::setFocus(Widget* w, bool kb) {
  if (w == focus_) { if (w && kb) w->focusVisible = true; return; }
  Widget* old = focus_;
  focus_ = w;
  if (old) old->focusVisible = false;
  if (w) w->focusVisible = kb;
  if (old) old->onFocus(false);
  if (w) w->onFocus(true);
  if (w) for (Widget* a = w->parent; a; a = a->parent) a->revealChild(w->bounds);
  bool want = w && w->wantsTextInput();
  if (want != d_->textInput) { d_->win->setTextInput(want, 0, 0, 1, 1); d_->textInput = want; }
  dirty_ = true;
}

std::string App::clipboardText() { return d_->win->clipboard(); }
void App::setClipboardText(const std::string& s) { d_->win->setClipboard(s); }

static void collectFocusable(Widget* w, std::vector<Widget*>& out) {
  if (w->focusable()) out.push_back(w);
  for (auto& k : w->kids) if (!k->isOverlay()) collectFocusable(k.get(), out);
}

void App::focusNext(bool backwards) {
  if (!root_) return;
  std::vector<Widget*> list;
  collectFocusable(root_.get(), list);
  if (list.empty()) return;
  int idx = -1;
  for (int i = 0; i < (int)list.size(); i++) if (list[i] == focus_) idx = i;
  int n = (int)list.size();
  int next = idx < 0 ? (backwards ? n - 1 : 0) : ((idx + (backwards ? n - 1 : 1)) % n);
  setFocus(list[next], true);
}

void App::applyCursor() {
  int kind = hovered_ ? hovered_->cursorKind() : 0;
  if (kind != d_->cursorKind) { d_->cursorKind = kind; d_->win->setCursor(kind == 1 ? plat::CursorShape::IBeam : kind == 2 ? plat::CursorShape::Hand : kind == 3 ? plat::CursorShape::ResizeH : kind == 4 ? plat::CursorShape::ResizeV : plat::CursorShape::Arrow); }
}

void App::keyEvent(const KeyEvent& e) {
  if (e.key == Key::Escape) {
    bool handled = false;
    for (auto it = overlays_.rbegin(); it != overlays_.rend() && !handled; ++it) handled = (*it)->onEscape();
    if (!handled && focus_) { setFocus(nullptr); handled = true; }
    if (!handled && escapeQuits_) quit_ = true;
    dirty_ = true;
    return;
  }
  for (auto it = overlays_.rbegin(); it != overlays_.rend(); ++it) if ((*it)->interactive()) { if ((*it)->onKey(e)) { dirty_ = true; return; } break; }
  if (focus_ && !focus_->focusVisible && e.key != Key::Escape) focus_->focusVisible = true;
  if (focus_ && focus_->onKey(e)) { dirty_ = true; return; }
  if (keyHook && keyHook(e)) { dirty_ = true; return; }
  if (e.key == Key::Tab) { focusNext(e.shift); dirty_ = true; }
}

void App::pointerMove(Vec2 p) {
  pointer_ = p;
  Widget* h = hitAt(p);
  if (h != hovered_) {
    if (hovered_) { PointerEvent e; e.type = PointerEvent::Leave; e.pos = p; hovered_->onPointer(e); }
    hovered_ = h;
    if (hovered_) { PointerEvent e; e.type = PointerEvent::Enter; e.pos = p; hovered_->onPointer(e); }
  }
  applyCursor();
  if (puller_) { puller_->onPull(p.y - pressStart_.y, false); dirty_ = true; return; }
  float dy = p.y - pressStart_.y;
  if (pullFrom_ && dy > 8 && dy > std::fabs(p.x - pressStart_.x)) {
    for (Widget* w = pullFrom_; w && w->scrollPos() <= 0.5f; w = w->parent)
      if (w->wantsPull()) { puller_ = w; break; }
    pullFrom_ = nullptr;   // decide once per drag
    if (puller_) {
      if (pressed_) {   // release the pressed widget without clicking it
        PointerEvent e; e.type = PointerEvent::Up; e.pos = {-1e6f, -1e6f};
        Widget* w = pressed_; pressed_ = nullptr;
        w->onPointer(e);
      }
      if (puller_) puller_->onPull(dy, false);
      dirty_ = true; return;
    }
  }
  if (pressed_) { PointerEvent e; e.type = PointerEvent::Move; e.pos = p; pressed_->onPointer(e); }
  else if (hovered_) { PointerEvent e; e.type = PointerEvent::Move; e.pos = p; hovered_->onPointer(e); }
  dirty_ = true;
}

void App::pointerButton(bool down, Vec2 p) {
  pointer_ = p;
  if (down) {
    pointerMove(p);
    pressed_ = hovered_;
    pressStart_ = p;
    bool onOverlay = false;
    for (Widget* ov : overlays_) if (ov->hitTest(p)) onOverlay = true;
    pullFrom_ = !onOverlay && root_ ? root_->hitAny(p) : nullptr;
    double now = nowS();
    if (now - lastClickT_ < 0.4 && std::fabs(p.x - lastClickPos_.x) < 6 && std::fabs(p.y - lastClickPos_.y) < 6) clickCount_++;
    else clickCount_ = 1;
    lastClickT_ = now; lastClickPos_ = p;
    Widget* f = pressed_;
    while (f && !f->focusable()) f = f->parent;
    setFocus(f);
    if (pressed_) { PointerEvent e; e.type = PointerEvent::Down; e.pos = p; e.clicks = clickCount_; pressed_->onPointer(e); }
  } else if (puller_) {
    Widget* w = puller_; puller_ = nullptr; pullFrom_ = nullptr;
    w->onPull(p.y - pressStart_.y, true);
  } else if (pressed_) {
    pullFrom_ = nullptr;
    PointerEvent e; e.type = PointerEvent::Up; e.pos = p;
    Widget* w = pressed_; pressed_ = nullptr;
    w->onPointer(e);
    pointerMove(p);
  }
  dirty_ = true;
}

void App::secondaryClick() {
  Widget* h = nullptr;
  for (auto it = overlays_.rbegin(); it != overlays_.rend() && !h; ++it) h = (*it)->hitAny(pointer_);
  if (!h && root_) h = root_->hitAny(pointer_);
  for (; h; h = h->parent) if (h->onContext(pointer_)) { dirty_ = true; break; }
}

void App::wakeIn(double seconds) {
  double t = nowS() + std::max(0.0, seconds);
  if (wakeAt_ <= 0 || t < wakeAt_) wakeAt_ = t;
}

void App::handleEvents(bool wait) {
  std::vector<plat::Event> evs;
  int timeout = 250;
  if (wakeAt_ > 0) timeout = std::max(0, std::min(250, (int)((wakeAt_ - nowS()) * 1000.0) + 1));
  d_->win->waitEvents(wait ? timeout : 0, evs);
  if (wakeAt_ > 0 && nowS() >= wakeAt_) { wakeAt_ = 0; dirty_ = true; }
  auto toDp = [&](float x, float y) { return Vec2{x / userScale_, y / userScale_}; };
  // A click or a key may change the application state. Widgets must be rebuilt from that state before the next
  // such event reaches them, or e.g. a field cleared by Enter gets its old text back from the following keystroke.
  bool unsynced = false;
  for (auto& e : evs) {
    bool discrete = e.type == plat::Event::PointerButton || e.type == plat::Event::Key || e.type == plat::Event::Text;
    if (discrete && unsynced && view_ && root_) { inFrame_ = true; frame(0.f); inFrame_ = false; }
    unsynced |= discrete;
    switch (e.type) {
      case plat::Event::Close: quit_ = true; break;
      case plat::Event::Resize: dirty_ = true; break;
      case plat::Event::Focus: dirty_ = true; if (!e.focused && focus_) { /* keep focus; caret just stops blinking visually */ } break;
      case plat::Event::PointerMove: pointerMove(toDp(e.x, e.y)); break;
      case plat::Event::PointerLeave:
        if (hovered_ && !pressed_) { PointerEvent pe; pe.type = PointerEvent::Leave; hovered_->onPointer(pe); hovered_ = nullptr; }
        dirty_ = true;
        break;
      case plat::Event::PointerButton:
        if (e.button == 1) pointerButton(e.down, pointer_);
        else if (e.down && e.button == 3) secondaryClick();
        break;
      case plat::Event::Scroll: scrollAt(pointer_, {e.dx / userScale_, e.dy / userScale_}); dirty_ = true; break;
      case plat::Event::Key: keyEvent(e.key); break;
      case plat::Event::Text:
        if (focus_) { focus_->onComposition(""); focus_->onText(e.text); dirty_ = true; }
        break;
      case plat::Event::Composition:
        if (focus_) { focus_->onComposition(e.text); dirty_ = true; }
        break;
    }
  }
}

void App::screenshot(const std::string& path) {
  if (!gfx::savePNG(pixmap_, path)) std::fprintf(stderr, "screenshot failed: %s\n", path.c_str());
}

void App::runScript() {
  if (d_->pauseUntil > 0) { if (nowS() < d_->pauseUntil) { wakeIn(0.05); return; } d_->pauseUntil = 0; }
  if (d_->waitFrames > 0) { d_->waitFrames--; dirty_ = true; return; }
  while (d_->sp < d_->script.size()) {
    std::stringstream ss(d_->script[d_->sp++]);
    std::string c; ss >> c;
    if (c == "move") { float x, y; ss >> x >> y; pointerMove({x, y}); }
    else if (c == "down") { pointerButton(true, pointer_); dirty_ = true; return; }
    else if (c == "up") { pointerButton(false, pointer_); dirty_ = true; return; }
    else if (c == "pause") { double sec = 0; ss >> sec; d_->pauseUntil = nowS() + sec; wakeIn(0.05); return; }   // real-time wait (seconds)
    else if (c == "wait") { ss >> d_->waitFrames; dirty_ = true; return; }
    else if (c == "scroll") { float dy; ss >> dy; scrollAt(pointer_, {0, dy}); dirty_ = true; }
    else if (c == "shot") { std::string p; ss >> p; screenshot(p); }
    else if (c == "text") { std::string t; std::getline(ss, t); if (!t.empty() && t[0] == ' ') t.erase(0, 1); if (focus_) focus_->onText(t); dirty_ = true; return; }
    else if (c == "rclick") { float x, y; ss >> x >> y; pointerMove({x, y}); secondaryClick(); }
    else if (c == "click") { float x, y; ss >> x >> y; pointerMove({x, y}); pointerButton(true, {x, y}); pointerButton(false, {x, y}); dirty_ = true; return; }
    else if (c == "key") {
      std::string n; ss >> n; KeyEvent k; std::string mod;
      while (ss >> mod) { if (mod == "ctrl") k.ctrl = true; else if (mod == "alt") k.alt = true; else if (mod == "shift") k.shift = true; }
      static const std::pair<const char*, Key> names[] = {{"left", Key::Left}, {"right", Key::Right}, {"up", Key::Up}, {"down", Key::Down},
        {"home", Key::Home}, {"end", Key::End}, {"backspace", Key::Backspace}, {"delete", Key::Delete}, {"enter", Key::Enter}, {"tab", Key::Tab},
        {"escape", Key::Escape}, {"space", Key::Space}, {"a", Key::A}, {"c", Key::C}, {"v", Key::V}, {"x", Key::X}, {"y", Key::Y}, {"z", Key::Z}};
      for (auto& p : names) if (n == p.first) k.key = p.second;
      if (k.key == Key::Other && n.size() == 1) k.key = keyFromChar(n[0]);
      if (k.key == Key::Other && n.size() >= 2 && n[0] == 'f' && std::isdigit((unsigned char)n[1])) k.key = (Key)((int)Key::F1 + std::atoi(n.c_str() + 1) - 1);
      keyEvent(k);
      dirty_ = true; return;     // one input per frame, like real typing
    }
    else if (c == "quit") { quit_ = true; return; }
    else if (scriptHook) { scriptHook(c, ss); dirty_ = true; }
  }
}

void App::frame(float dt) {
  double t0 = nowS();
  int lw, lh, pw, ph; float ws;
  d_->win->size(lw, lh, pw, ph, ws);
  if (pw <= 0 || ph <= 0) return;
  scale_ = ws * userScale_;
  winW_ = (float)pw / scale_;
  winH_ = (float)ph / scale_;
  if (pixmap_.w != pw || pixmap_.h != ph) pixmap_ = gfx::Pixmap(pw, ph);
  canvas_->begin(pixmap_, scale_);
  Element e = view_(*this);
  if (!root_ || root_->typeId != e.typeId) { root_ = instantiate(e, nullptr, this); }
  else reconcile(*root_, e, this);
  root_->measure(Constraints::tight(winW_, winH_));
  root_->place({0, 0, winW_, winH_});
  animating_ = root_->tickTree(dt) || animReq_;
  animReq_ = false;
  overlays_.clear();
  collectOverlays(root_.get());
  for (Widget* ov : overlays_) {
    Rect anchor = ov->parent ? ov->parent->bounds : Rect{0, 0, 0, 0};
    ov->layoutOverlay({0, 0, winW_, winH_}, anchor);
  }
  if (focus_ && focus_->wantsTextInput()) { Rect r = focus_->imeRect(); d_->win->setTextInput(true, r.x * userScale_, r.y * userScale_, r.w * userScale_, r.h * userScale_); }
  double t1 = nowS();
  root_->paintTree(*canvas_);
  for (Widget* ov : overlays_) { ov->paintOverlay(*canvas_); canvas_->setOpacity(1); }
  canvas_->end(theme().colors.surface);
  double t2 = nowS();
  const auto& dirty = canvas_->dirtyRects();
  bool full = d_->needFull || pw != d_->lastW || ph != d_->lastH;
  d_->needFull = false; d_->lastW = pw; d_->lastH = ph;
  if (!full && dirty.empty()) return;
  if (full) d_->win->present(pixmap_.row(0), pw, ph, nullptr, 0);
  else d_->win->present(pixmap_.row(0), pw, ph, dirty.data(), (int)dirty.size());
  if (std::getenv("M3_PROF")) {
    static double sum = 0, sb = 0, sp = 0, worst = 0; static int n = 0;
    double ms = (nowS() - t0) * 1000;
    sum += ms; n++; worst = std::max(worst, ms); sb += (t1 - t0) * 1000; sp += (t2 - t1) * 1000;
    if (n % 30 == 0) std::fprintf(stderr, "frame avg %.1f ms [build %.1f paint %.1f present %.1f] worst %.1f %dx%d\n", sum / 30, sb / 30, sp / 30, (sum - sb - sp) / 30, worst, pw, ph), sum = sb = sp = worst = 0;
  }
}

void App::wake() {
  wakeFlag_ = true;
  if (d_ && d_->win) d_->win->wake();
}

void App::run(std::function<Element(App&)> view) {
  view_ = std::move(view);
  double last = nowS();
  int idleFrames = 0;
  while (!quit_) {
    bool scripted = !d_->script.empty() && d_->sp <= d_->script.size();
    handleEvents(!dirty_ && !animating_ && !scripted && idleFrames <= 0);
    if (quit_) break;
    if (wakeFlag_.exchange(false)) dirty_ = true;
    double now = nowS();
    float dt = (float)std::min(0.1, now - last);
    last = now;
    if (scripted) dt = 1.f / 60.f;   // deterministic animation time for scripted runs
    if (scripted) runScript();
    if (quit_) break;
    if (dirty_ || animating_ || idleFrames > 0) {
      time_ += dt;
      dirty_ = false;
      frame(dt);
      idleFrames = (dirty_ || animating_) ? 2 : idleFrames - 1;
      if (animating_ && !scripted) {
        double el = nowS() - now;
        if (el < 0.0165) std::this_thread::sleep_for(std::chrono::duration<double>(0.0165 - el));
      }
    }
  }
}

}  // namespace m3
