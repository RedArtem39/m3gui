// Native Wayland backend: xdg-shell window, wl_shm double-buffered presentation with damage,
// pointer / keyboard (xkbcommon) / clipboard (wl_data_device) / IME (text-input-v3),
// fractional scaling (wp_fractional_scale + wp_viewporter), cursor-shape.
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include "platform.hpp"
#include "cursor-shape-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

namespace m3::plat {

namespace {

double nowSec() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

struct Buf {
  wl_buffer* buf = nullptr;
  uint32_t* data = nullptr;
  size_t bytes = 0;
  int w = 0, h = 0;
  bool busy = false;
  std::vector<gfx::IRect> pending;   // regions that differ from the latest frame
  void* owner = nullptr;
};

int createShm(size_t size) {
  int fd = memfd_create("m3gui-shm", MFD_CLOEXEC);
  if (fd < 0) return -1;
  if (ftruncate(fd, (off_t)size) < 0) { close(fd); return -1; }
  return fd;
}

}  // namespace

class WaylandWindow : public Window {
 public:
  explicit WaylandWindow(const WindowConfig& cfg);
  ~WaylandWindow() override;
  void wake() override { uint64_t one = 1; if (wakeFd_ >= 0) { ssize_t r = write(wakeFd_, &one, sizeof one); (void)r; } }
  bool ok() const { return ok_; }

  void waitEvents(int timeoutMs, std::vector<Event>& out) override;
  void size(int& lw, int& lh, int& pw, int& ph, float& scale) const override {
    lw = lw_; lh = lh_; scale = scale_;
    pw = (int)std::lround(lw_ * scale_); ph = (int)std::lround(lh_ * scale_);
  }
  void present(const uint32_t* px, int w, int h, const gfx::IRect* dirty, int n) override;
  void setCursor(CursorShape c) override { cursor_ = c; applyCursor(); }
  std::string clipboard() override;
  void setClipboard(const std::string& text) override;
  void setTextInput(bool on, float x, float y, float w, float h) override;
  void setTitle(const std::string& t) override { if (top_) xdg_toplevel_set_title(top_, t.c_str()); }
  bool needsClientDecorations() const override { return !serverDeco_; }
  void beginMove() override { if (top_ && seat_) xdg_toplevel_move(top_, seat_, lastSerial_); }
  void beginResize(Edge e) override;
  void minimize() override { if (top_) xdg_toplevel_set_minimized(top_); }
  void toggleMaximize() override { if (!top_) return; if (maximized_) xdg_toplevel_unset_maximized(top_); else xdg_toplevel_set_maximized(top_); }

 private:
  friend struct WlCallbacks;
  void push(Event e) { queue_.push_back(std::move(e)); }
  void applyCursor();
  void recreateBuffers(int pw, int ph);
  void destroyBuffers();
  void applyConfigure();
  void keyPress(uint32_t code, bool down);
  void releaseOffer();

  bool ok_ = false;
  int wakeFd_ = -1;
  WindowConfig cfg_;
  std::deque<Event> queue_;
  // globals
  wl_display* dpy_ = nullptr;
  wl_registry* reg_ = nullptr;
  wl_compositor* comp_ = nullptr;
  wl_shm* shm_ = nullptr;
  xdg_wm_base* wm_ = nullptr;
  wl_seat* seat_ = nullptr;
  wl_data_device_manager* ddm_ = nullptr;
  zxdg_decoration_manager_v1* decoMgr_ = nullptr;
  wp_viewporter* viewporter_ = nullptr;
  wp_fractional_scale_manager_v1* fracMgr_ = nullptr;
  wp_cursor_shape_manager_v1* cursorMgr_ = nullptr;
  zwp_text_input_manager_v3* tiMgr_ = nullptr;
  // window
  wl_surface* surf_ = nullptr;
  xdg_surface* xsurf_ = nullptr;
  xdg_toplevel* top_ = nullptr;
  zxdg_toplevel_decoration_v1* deco_ = nullptr;
  wp_viewport* viewport_ = nullptr;
  wp_fractional_scale_v1* frac_ = nullptr;
  bool configured_ = false, serverDeco_ = false, maximized_ = false, activated_ = false;
  int lw_ = 0, lh_ = 0;          // logical size
  int pendW_ = 0, pendH_ = 0;    // from the last toplevel.configure
  uint32_t pendSerial_ = 0;
  bool havePending_ = false;
  float scale_ = 1.f;
  Buf bufs_[2];
  int bw_ = 0, bh_ = 0;
  // input
  wl_pointer* ptr_ = nullptr;
  wl_keyboard* kbd_ = nullptr;
  wp_cursor_shape_device_v1* cursorDev_ = nullptr;
  wl_cursor_theme* theme_ = nullptr;
  wl_surface* cursorSurf_ = nullptr;
  uint32_t enterSerial_ = 0, lastSerial_ = 0;
  CursorShape cursor_ = CursorShape::Arrow;
  bool pointerIn_ = false;
  float scrollX_ = 0, scrollY_ = 0; bool have120_ = false;
  xkb_context* xkb_ = nullptr;
  xkb_keymap* keymap_ = nullptr;
  xkb_state* xstate_ = nullptr;
  int repeatRate_ = 25, repeatDelay_ = 400;
  uint32_t repeatKey_ = 0; double nextRepeat_ = 0;
  // clipboard
  wl_data_device* dataDev_ = nullptr;
  wl_data_offer* selOffer_ = nullptr;
  wl_data_offer* newOffer_ = nullptr;
  std::vector<std::string> offerMimes_, newMimes_;
  wl_data_source* source_ = nullptr;
  std::string ownText_;
  // IME
  zwp_text_input_v3* ti_ = nullptr;
  bool tiWanted_ = false, tiEntered_ = false;
  float imeX_ = 0, imeY_ = 0, imeW_ = 0, imeH_ = 0;
  std::string pendPreedit_, pendCommit_; uint32_t tiSerial_ = 0;
};

// ---------------------------------------------------------------- listeners
struct WlCallbacks {
  // registry
  static void global(void* d, wl_registry* r, uint32_t name, const char* iface, uint32_t ver) {
    auto* w = (WaylandWindow*)d;
    auto is = [&](const wl_interface& i) { return std::strcmp(iface, i.name) == 0; };
    if (is(wl_compositor_interface)) w->comp_ = (wl_compositor*)wl_registry_bind(r, name, &wl_compositor_interface, std::min(ver, 4u));
    else if (is(wl_shm_interface)) w->shm_ = (wl_shm*)wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (is(xdg_wm_base_interface)) w->wm_ = (xdg_wm_base*)wl_registry_bind(r, name, &xdg_wm_base_interface, std::min(ver, 5u));
    else if (is(wl_seat_interface)) w->seat_ = (wl_seat*)wl_registry_bind(r, name, &wl_seat_interface, std::min(ver, 8u));
    else if (is(wl_data_device_manager_interface)) w->ddm_ = (wl_data_device_manager*)wl_registry_bind(r, name, &wl_data_device_manager_interface, std::min(ver, 3u));
    else if (is(zxdg_decoration_manager_v1_interface)) w->decoMgr_ = (zxdg_decoration_manager_v1*)wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
    else if (is(wp_viewporter_interface)) w->viewporter_ = (wp_viewporter*)wl_registry_bind(r, name, &wp_viewporter_interface, 1);
    else if (is(wp_fractional_scale_manager_v1_interface)) w->fracMgr_ = (wp_fractional_scale_manager_v1*)wl_registry_bind(r, name, &wp_fractional_scale_manager_v1_interface, 1);
    else if (is(wp_cursor_shape_manager_v1_interface)) w->cursorMgr_ = (wp_cursor_shape_manager_v1*)wl_registry_bind(r, name, &wp_cursor_shape_manager_v1_interface, 1);
    else if (is(zwp_text_input_manager_v3_interface)) w->tiMgr_ = (zwp_text_input_manager_v3*)wl_registry_bind(r, name, &zwp_text_input_manager_v3_interface, 1);
  }
  static void globalRemove(void*, wl_registry*, uint32_t) {}

  static void wmPing(void*, xdg_wm_base* b, uint32_t serial) { xdg_wm_base_pong(b, serial); }

  static void xsConfigure(void* d, xdg_surface* s, uint32_t serial) {
    auto* w = (WaylandWindow*)d;
    xdg_surface_ack_configure(s, serial);
    w->configured_ = true;
    w->applyConfigure();
  }
  static void topConfigure(void* d, xdg_toplevel*, int32_t width, int32_t height, wl_array* states) {
    auto* w = (WaylandWindow*)d;
    w->pendW_ = width; w->pendH_ = height; w->havePending_ = true;
    w->maximized_ = false; w->activated_ = false;
    for (size_t i = 0; i + 4 <= states->size; i += 4) {
      uint32_t st = *(uint32_t*)((char*)states->data + i);
      if (st == XDG_TOPLEVEL_STATE_MAXIMIZED) w->maximized_ = true;
      if (st == XDG_TOPLEVEL_STATE_ACTIVATED) w->activated_ = true;
    }
  }
  static void topClose(void* d, xdg_toplevel*) { Event e; e.type = Event::Close; ((WaylandWindow*)d)->push(e); }
  static void topBounds(void*, xdg_toplevel*, int32_t, int32_t) {}
  static void topCaps(void*, xdg_toplevel*, wl_array*) {}

  static void decoConfigure(void* d, zxdg_toplevel_decoration_v1*, uint32_t mode) {
    ((WaylandWindow*)d)->serverDeco_ = mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
  }
  static void fracScale(void* d, wp_fractional_scale_v1*, uint32_t s) {
    auto* w = (WaylandWindow*)d;
    float ns = s / 120.f;
    if (ns != w->scale_) { w->scale_ = ns; Event e; e.type = Event::Resize; w->push(e); }
  }

  // ---- pointer
  static void pEnter(void* d, wl_pointer*, uint32_t serial, wl_surface*, wl_fixed_t x, wl_fixed_t y) {
    auto* w = (WaylandWindow*)d;
    w->enterSerial_ = w->lastSerial_ = serial; w->pointerIn_ = true;
    w->applyCursor();
    Event e; e.type = Event::PointerMove; e.x = (float)wl_fixed_to_double(x); e.y = (float)wl_fixed_to_double(y); w->push(e);
  }
  static void pLeave(void* d, wl_pointer*, uint32_t, wl_surface*) {
    auto* w = (WaylandWindow*)d; w->pointerIn_ = false;
    Event e; e.type = Event::PointerLeave; w->push(e);
  }
  static void pMotion(void* d, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    Event e; e.type = Event::PointerMove; e.x = (float)wl_fixed_to_double(x); e.y = (float)wl_fixed_to_double(y);
    ((WaylandWindow*)d)->push(e);
  }
  static void pButton(void* d, wl_pointer*, uint32_t serial, uint32_t, uint32_t button, uint32_t state) {
    auto* w = (WaylandWindow*)d;
    w->lastSerial_ = serial;
    Event e; e.type = Event::PointerButton; e.down = state == WL_POINTER_BUTTON_STATE_PRESSED;
    e.button = button == 0x110 ? 1 : button == 0x111 ? 3 : button == 0x112 ? 2 : 0;
    if (e.button) w->push(e);
  }
  static void pAxis(void* d, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t v) {
    auto* w = (WaylandWindow*)d;
    if (w->have120_) return;
    float x = (float)wl_fixed_to_double(v) * 3.2f;
    (axis == WL_POINTER_AXIS_VERTICAL_SCROLL ? w->scrollY_ : w->scrollX_) += x;
  }
  static void pFrame(void* d, wl_pointer*) {
    auto* w = (WaylandWindow*)d;
    if (w->scrollX_ != 0 || w->scrollY_ != 0) {
      Event e; e.type = Event::Scroll; e.dx = w->scrollX_; e.dy = w->scrollY_; w->push(e);
    }
    w->scrollX_ = w->scrollY_ = 0; w->have120_ = false;
  }
  static void pAxis120(void* d, wl_pointer*, uint32_t axis, int32_t v) {
    auto* w = (WaylandWindow*)d;
    w->have120_ = true;
    (axis == WL_POINTER_AXIS_VERTICAL_SCROLL ? w->scrollY_ : w->scrollX_) += v / 120.f * 48.f;
  }
  static void pNop1(void*, wl_pointer*, uint32_t) {}
  static void pNop2(void*, wl_pointer*, uint32_t, uint32_t) {}
  static void pNop3(void*, wl_pointer*, uint32_t, int32_t) {}
  static void pNop4(void*, wl_pointer*, uint32_t, uint32_t, int32_t) {}

  // ---- keyboard
  static void kKeymap(void* d, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    auto* w = (WaylandWindow*)d;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    char* map = (char*)mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    xkb_keymap* km = xkb_keymap_new_from_string(w->xkb_, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, size);
    if (!km) return;
    if (w->xstate_) xkb_state_unref(w->xstate_);
    if (w->keymap_) xkb_keymap_unref(w->keymap_);
    w->keymap_ = km;
    w->xstate_ = xkb_state_new(km);
  }
  static void kEnter(void* d, wl_keyboard*, uint32_t serial, wl_surface*, wl_array*) {
    auto* w = (WaylandWindow*)d; w->lastSerial_ = serial;
    Event e; e.type = Event::Focus; e.focused = true; w->push(e);
  }
  static void kLeave(void* d, wl_keyboard*, uint32_t, wl_surface*) {
    auto* w = (WaylandWindow*)d; w->repeatKey_ = 0;
    Event e; e.type = Event::Focus; e.focused = false; w->push(e);
  }
  static void kKey(void* d, wl_keyboard*, uint32_t serial, uint32_t, uint32_t key, uint32_t state) {
    auto* w = (WaylandWindow*)d; w->lastSerial_ = serial;
    w->keyPress(key + 8, state == WL_KEYBOARD_KEY_STATE_PRESSED);
  }
  static void kMods(void* d, wl_keyboard*, uint32_t, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) {
    auto* w = (WaylandWindow*)d;
    if (w->xstate_) xkb_state_update_mask(w->xstate_, dep, lat, lock, 0, 0, group);
  }
  static void kRepeat(void* d, wl_keyboard*, int32_t rate, int32_t delay) {
    auto* w = (WaylandWindow*)d; w->repeatRate_ = rate; w->repeatDelay_ = delay;
  }

  // ---- seat
  static void sCaps(void* d, wl_seat* seat, uint32_t caps) {
    auto* w = (WaylandWindow*)d;
    static const wl_pointer_listener pl = {pEnter, pLeave, pMotion, pButton, pAxis, pFrame, pNop1, pNop2, pNop3, pAxis120, pNop2};
    static const wl_keyboard_listener kl = {kKeymap, kEnter, kLeave, kKey, kMods, kRepeat};
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !w->ptr_) {
      w->ptr_ = wl_seat_get_pointer(seat);
      wl_pointer_add_listener(w->ptr_, &pl, w);
      if (w->cursorMgr_) w->cursorDev_ = wp_cursor_shape_manager_v1_get_pointer(w->cursorMgr_, w->ptr_);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !w->kbd_) {
      w->kbd_ = wl_seat_get_keyboard(seat);
      wl_keyboard_add_listener(w->kbd_, &kl, w);
    }
  }
  static void sName(void*, wl_seat*, const char*) {}

  // ---- clipboard
  static void offerMime(void* d, wl_data_offer*, const char* mime) { ((WaylandWindow*)d)->newMimes_.push_back(mime); }
  static void offerSrcActions(void*, wl_data_offer*, uint32_t) {}
  static void offerAction(void*, wl_data_offer*, uint32_t) {}
  static void ddOffer(void* d, wl_data_device*, wl_data_offer* o) {
    auto* w = (WaylandWindow*)d;
    static const wl_data_offer_listener ol = {offerMime, offerSrcActions, offerAction};
    w->newOffer_ = o; w->newMimes_.clear();
    wl_data_offer_add_listener(o, &ol, w);
  }
  static void ddSelection(void* d, wl_data_device*, wl_data_offer* o) {
    auto* w = (WaylandWindow*)d;
    if (w->selOffer_) wl_data_offer_destroy(w->selOffer_);
    w->selOffer_ = o;
    w->offerMimes_ = o ? w->newMimes_ : std::vector<std::string>{};
  }
  static void ddEnter(void*, wl_data_device*, uint32_t, wl_surface*, wl_fixed_t, wl_fixed_t, wl_data_offer*) {}
  static void ddLeave(void*, wl_data_device*) {}
  static void ddMotion(void*, wl_data_device*, uint32_t, wl_fixed_t, wl_fixed_t) {}
  static void ddDrop(void*, wl_data_device*) {}
  static void srcTarget(void*, wl_data_source*, const char*) {}
  static void srcSend(void* d, wl_data_source*, const char*, int32_t fd) {
    auto* w = (WaylandWindow*)d;
    size_t off = 0;
    while (off < w->ownText_.size()) {
      ssize_t n = write(fd, w->ownText_.data() + off, w->ownText_.size() - off);
      if (n <= 0) break;
      off += (size_t)n;
    }
    close(fd);
  }
  static void srcCancelled(void* d, wl_data_source* s) {
    auto* w = (WaylandWindow*)d;
    wl_data_source_destroy(s);
    if (w->source_ == s) w->source_ = nullptr;
  }
  static void srcDnd1(void*, wl_data_source*) {}
  static void srcDnd2(void*, wl_data_source*, uint32_t) {}

  // ---- text input v3
  static void tiEnter(void* d, zwp_text_input_v3*, wl_surface*) { auto* w = (WaylandWindow*)d; w->tiEntered_ = true; w->setTextInput(w->tiWanted_, w->imeX_, w->imeY_, w->imeW_, w->imeH_); }
  static void tiLeave(void* d, zwp_text_input_v3*, wl_surface*) { ((WaylandWindow*)d)->tiEntered_ = false; }
  static void tiPreedit(void* d, zwp_text_input_v3*, const char* t, int32_t, int32_t) { ((WaylandWindow*)d)->pendPreedit_ = t ? t : ""; }
  static void tiCommit(void* d, zwp_text_input_v3*, const char* t) { ((WaylandWindow*)d)->pendCommit_ = t ? t : ""; }
  static void tiDelete(void*, zwp_text_input_v3*, uint32_t, uint32_t) {}
  static void tiDone(void* d, zwp_text_input_v3*, uint32_t serial) {
    auto* w = (WaylandWindow*)d;
    w->tiSerial_ = serial;
    Event c; c.type = Event::Composition; c.text = w->pendPreedit_; w->push(c);
    if (!w->pendCommit_.empty()) { Event t; t.type = Event::Text; t.text = w->pendCommit_; w->push(t); }
    w->pendPreedit_.clear(); w->pendCommit_.clear();
  }
};

// ---------------------------------------------------------------- construction
WaylandWindow::WaylandWindow(const WindowConfig& cfg) : cfg_(cfg) {
  wakeFd_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  dpy_ = wl_display_connect(nullptr);
  if (!dpy_) return;
  xkb_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  reg_ = wl_display_get_registry(dpy_);
  static const wl_registry_listener rl = {WlCallbacks::global, WlCallbacks::globalRemove};
  wl_registry_add_listener(reg_, &rl, this);
  wl_display_roundtrip(dpy_);
  if (!comp_ || !shm_ || !wm_) { std::fprintf(stderr, "wayland: compositor lacks wl_compositor/wl_shm/xdg_wm_base\n"); return; }

  static const xdg_wm_base_listener wl = {WlCallbacks::wmPing};
  xdg_wm_base_add_listener(wm_, &wl, this);
  if (seat_) {
    static const wl_seat_listener sl = {WlCallbacks::sCaps, WlCallbacks::sName};
    wl_seat_add_listener(seat_, &sl, this);
  }
  surf_ = wl_compositor_create_surface(comp_);
  xsurf_ = xdg_wm_base_get_xdg_surface(wm_, surf_);
  static const xdg_surface_listener xl = {WlCallbacks::xsConfigure};
  xdg_surface_add_listener(xsurf_, &xl, this);
  top_ = xdg_surface_get_toplevel(xsurf_);
  static const xdg_toplevel_listener tl = {WlCallbacks::topConfigure, WlCallbacks::topClose, WlCallbacks::topBounds, WlCallbacks::topCaps};
  xdg_toplevel_add_listener(top_, &tl, this);
  xdg_toplevel_set_title(top_, cfg.title.c_str());
  xdg_toplevel_set_app_id(top_, cfg.appId.c_str());
  if (!cfg.resizable) { xdg_toplevel_set_min_size(top_, cfg.width, cfg.height); xdg_toplevel_set_max_size(top_, cfg.width, cfg.height); }
  if (decoMgr_ && cfg.decorated) {
    deco_ = zxdg_decoration_manager_v1_get_toplevel_decoration(decoMgr_, top_);
    static const zxdg_toplevel_decoration_v1_listener dl = {WlCallbacks::decoConfigure};
    zxdg_toplevel_decoration_v1_add_listener(deco_, &dl, this);
    zxdg_toplevel_decoration_v1_set_mode(deco_, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
  }
  if (viewporter_) viewport_ = wp_viewporter_get_viewport(viewporter_, surf_);
  if (fracMgr_) {
    frac_ = wp_fractional_scale_manager_v1_get_fractional_scale(fracMgr_, surf_);
    static const wp_fractional_scale_v1_listener fl = {WlCallbacks::fracScale};
    wp_fractional_scale_v1_add_listener(frac_, &fl, this);
  }
  if (ddm_ && seat_) {
    dataDev_ = wl_data_device_manager_get_data_device(ddm_, seat_);
    static const wl_data_device_listener dl = {WlCallbacks::ddOffer, WlCallbacks::ddEnter, WlCallbacks::ddLeave, WlCallbacks::ddMotion, WlCallbacks::ddDrop, WlCallbacks::ddSelection};
    wl_data_device_add_listener(dataDev_, &dl, this);
  }
  if (tiMgr_ && seat_) {
    ti_ = zwp_text_input_manager_v3_get_text_input(tiMgr_, seat_);
    static const zwp_text_input_v3_listener til = {WlCallbacks::tiEnter, WlCallbacks::tiLeave, WlCallbacks::tiPreedit, WlCallbacks::tiCommit, WlCallbacks::tiDelete, WlCallbacks::tiDone};
    zwp_text_input_v3_add_listener(ti_, &til, this);
  }
  if (!cursorMgr_) {
    theme_ = wl_cursor_theme_load(nullptr, 24, shm_);
    cursorSurf_ = wl_compositor_create_surface(comp_);
  }
  lw_ = cfg.width; lh_ = cfg.height;
  wl_surface_commit(surf_);
  // wait for the first configure so we know the size/scale before the first frame
  for (int i = 0; i < 50 && !configured_; i++) wl_display_roundtrip(dpy_);
  wl_display_roundtrip(dpy_);   // let seat capabilities + preferred scale arrive
  ok_ = configured_;
}

WaylandWindow::~WaylandWindow() {
  if (wakeFd_ >= 0) close(wakeFd_);
  destroyBuffers();
  if (dpy_) { wl_display_flush(dpy_); wl_display_disconnect(dpy_); }
}

void WaylandWindow::applyConfigure() {
  int w = pendW_ > 0 ? pendW_ : (lw_ > 0 ? lw_ : cfg_.width);
  int h = pendH_ > 0 ? pendH_ : (lh_ > 0 ? lh_ : cfg_.height);
  if (w != lw_ || h != lh_) {
    lw_ = w; lh_ = h;
    Event e; e.type = Event::Resize; push(e);
  }
}

void WaylandWindow::destroyBuffers() {
  for (auto& b : bufs_) {
    if (b.buf) wl_buffer_destroy(b.buf);
    if (b.data) munmap(b.data, b.bytes);
    b = Buf{};
  }
}

static void bufRelease(void* d, wl_buffer*) { ((Buf*)d)->busy = false; }

void WaylandWindow::recreateBuffers(int pw, int ph) {
  destroyBuffers();
  bw_ = pw; bh_ = ph;
  for (auto& b : bufs_) {
    b.w = pw; b.h = ph; b.bytes = (size_t)pw * ph * 4;
    int fd = createShm(b.bytes);
    if (fd < 0) return;
    b.data = (uint32_t*)mmap(nullptr, b.bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    wl_shm_pool* pool = wl_shm_create_pool(shm_, fd, (int32_t)b.bytes);
    b.buf = wl_shm_pool_create_buffer(pool, 0, pw, ph, pw * 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    static const wl_buffer_listener bl = {bufRelease};
    wl_buffer_add_listener(b.buf, &bl, &b);
    b.pending = {{0, 0, pw, ph}};
  }
}

void WaylandWindow::present(const uint32_t* px, int w, int h, const gfx::IRect* dirty, int n) {
  if (!ok_ || w <= 0 || h <= 0) return;
  if (w != bw_ || h != bh_ || !bufs_[0].buf) { recreateBuffers(w, h); dirty = nullptr; n = 0; }
  // pick a free buffer; if the compositor still holds both, wait for a release
  Buf* b = nullptr;
  for (int tries = 0; tries < 200 && !b; tries++) {
    for (auto& c : bufs_) if (!c.busy) { b = &c; break; }
    if (!b) {
      wl_display_flush(dpy_);
      pollfd pf{wl_display_get_fd(dpy_), POLLIN, 0};
      if (wl_display_prepare_read(dpy_) != 0) { wl_display_dispatch_pending(dpy_); continue; }
      if (poll(&pf, 1, 10) > 0) wl_display_read_events(dpy_); else wl_display_cancel_read(dpy_);
      wl_display_dispatch_pending(dpy_);
    }
  }
  if (!b || !b->data) return;
  // both buffers must learn about this frame's damage; this one is brought up to date right now
  for (auto& c : bufs_) {
    if (!dirty || n == 0) c.pending = {{0, 0, w, h}};
    else for (int i = 0; i < n; i++) c.pending.push_back(dirty[i]);
  }
  for (const auto& r0 : b->pending) {
    gfx::IRect r = r0.intersect({0, 0, w, h});
    if (r.empty()) continue;
    for (int y = r.y0; y < r.y1; y++)
      std::memcpy(b->data + (size_t)y * w + r.x0, px + (size_t)y * w + r.x0, (size_t)(r.x1 - r.x0) * 4);
    wl_surface_damage_buffer(surf_, r.x0, r.y0, r.w(), r.h());
  }
  b->pending.clear();
  b->busy = true;
  if (viewport_) wp_viewport_set_destination(viewport_, lw_, lh_);
  wl_surface_attach(surf_, b->buf, 0, 0);
  wl_surface_commit(surf_);
  wl_display_flush(dpy_);
}

// ---------------------------------------------------------------- events
static Key mapSym(xkb_keysym_t s) {
  switch (s) {
    case XKB_KEY_Left: return Key::Left;
    case XKB_KEY_Right: return Key::Right;
    case XKB_KEY_Up: return Key::Up;
    case XKB_KEY_Down: return Key::Down;
    case XKB_KEY_Home: return Key::Home;
    case XKB_KEY_End: return Key::End;
    case XKB_KEY_BackSpace: return Key::Backspace;
    case XKB_KEY_Delete: return Key::Delete;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: return Key::Enter;
    case XKB_KEY_Escape: return Key::Escape;
    case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: return Key::Tab;
    case XKB_KEY_space: return Key::Space;
    case XKB_KEY_Page_Up: return Key::PageUp;
    case XKB_KEY_Page_Down: return Key::PageDown;
    case XKB_KEY_Insert: return Key::Insert;
    case XKB_KEY_plus: case XKB_KEY_KP_Add: case XKB_KEY_equal: return Key::Plus;
    case XKB_KEY_minus: case XKB_KEY_KP_Subtract: return Key::Minus;
    default:
      if (s >= XKB_KEY_F1 && s <= XKB_KEY_F12) return (Key)((int)Key::F1 + (s - XKB_KEY_F1));
      if (s < 128) return keyFromChar((char)s);
      return Key::Other;
  }
}

void WaylandWindow::keyPress(uint32_t code, bool down) {
  if (!xstate_ || !keymap_) return;
  if (!down) { if (repeatKey_ == code) repeatKey_ = 0; return; }
  // shortcuts use the layout-independent (first layout) symbol so Ctrl+C works on a Cyrillic layout too
  const xkb_keysym_t* base = nullptr;
  int nb = xkb_keymap_key_get_syms_by_level(keymap_, code, 0, 0, &base);
  xkb_keysym_t sym = xkb_state_key_get_one_sym(xstate_, code);
  Key k = mapSym(sym);
  if (k == Key::Other && nb > 0) k = mapSym(base[0]);
  if (k >= Key::A && nb > 0) { Key bk = mapSym(base[0]); if (bk != Key::Other) k = bk; }
  Event e; e.type = Event::Key; e.down = true;
  e.key.key = k;
  e.key.ctrl = xkb_state_mod_name_is_active(xstate_, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
  e.key.shift = xkb_state_mod_name_is_active(xstate_, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
  e.key.alt = xkb_state_mod_name_is_active(xstate_, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
  push(e);
  if (!e.key.ctrl && !e.key.alt) {
    char buf[16];
    int n = xkb_state_key_get_utf8(xstate_, code, buf, sizeof buf);
    if (n > 0 && (unsigned char)buf[0] >= 32 && (unsigned char)buf[0] != 127) {
      Event t; t.type = Event::Text; t.text.assign(buf, n); push(t);
    }
  }
  if (xkb_keymap_key_repeats(keymap_, code) && repeatRate_ > 0) { repeatKey_ = code; nextRepeat_ = nowSec() + repeatDelay_ / 1000.0; }
}

void WaylandWindow::waitEvents(int timeoutMs, std::vector<Event>& out) {
  if (!ok_) return;
  auto drain = [&]() { while (!queue_.empty()) { out.push_back(std::move(queue_.front())); queue_.pop_front(); } };
  wl_display_dispatch_pending(dpy_);
  if (queue_.empty()) {
    wl_display_flush(dpy_);
    int to = timeoutMs;
    if (repeatKey_) {
      int until = (int)std::max(0.0, (nextRepeat_ - nowSec()) * 1000.0);
      to = to < 0 ? until : std::min(to, until);
    }
    if (wl_display_prepare_read(dpy_) == 0) {
      pollfd pf[2] = {{wl_display_get_fd(dpy_), POLLIN, 0}, {wakeFd_, POLLIN, 0}};
      if (poll(pf, 2, to) > 0 && (pf[0].revents & POLLIN)) wl_display_read_events(dpy_); else wl_display_cancel_read(dpy_);
      if (pf[1].revents & POLLIN) { uint64_t v; ssize_t r = read(wakeFd_, &v, sizeof v); (void)r; }
    }
    wl_display_dispatch_pending(dpy_);
  }
  // synthesize key repeat
  if (repeatKey_ && nowSec() >= nextRepeat_) {
    uint32_t code = repeatKey_;
    keyPress(code, true);
    for (auto& e : queue_) if (e.type == Event::Key) e.key.repeat = true;
    nextRepeat_ = nowSec() + 1.0 / std::max(1, repeatRate_);
  }
  drain();
}

// ---------------------------------------------------------------- cursor / clipboard / IME
void WaylandWindow::applyCursor() {
  if (!pointerIn_) return;
  if (cursorDev_) {
    uint32_t shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    switch (cursor_) {
      case CursorShape::IBeam: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT; break;
      case CursorShape::Hand: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER; break;
      case CursorShape::ResizeH: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE; break;
      case CursorShape::ResizeV: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE; break;
      case CursorShape::ResizeNWSE: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE; break;
      case CursorShape::ResizeNESW: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE; break;
      case CursorShape::Move: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE; break;
      case CursorShape::NotAllowed: shape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED; break;
      default: break;
    }
    wp_cursor_shape_device_v1_set_shape(cursorDev_, enterSerial_, shape);
  } else if (theme_ && cursorSurf_ && ptr_) {
    const char* name = cursor_ == CursorShape::IBeam ? "xterm" : cursor_ == CursorShape::Hand ? "hand2" : "left_ptr";
    wl_cursor* c = wl_cursor_theme_get_cursor(theme_, name);
    if (!c) c = wl_cursor_theme_get_cursor(theme_, "left_ptr");
    if (!c || c->image_count == 0) return;
    wl_cursor_image* img = c->images[0];
    wl_surface_attach(cursorSurf_, wl_cursor_image_get_buffer(img), 0, 0);
    wl_surface_damage(cursorSurf_, 0, 0, img->width, img->height);
    wl_surface_commit(cursorSurf_);
    wl_pointer_set_cursor(ptr_, enterSerial_, cursorSurf_, img->hotspot_x, img->hotspot_y);
  }
}

void WaylandWindow::beginResize(Edge e) {
  if (!top_ || !seat_) return;
  uint32_t edge = XDG_TOPLEVEL_RESIZE_EDGE_NONE;
  switch (e) {
    case Edge::Top: edge = XDG_TOPLEVEL_RESIZE_EDGE_TOP; break;
    case Edge::Bottom: edge = XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM; break;
    case Edge::Left: edge = XDG_TOPLEVEL_RESIZE_EDGE_LEFT; break;
    case Edge::Right: edge = XDG_TOPLEVEL_RESIZE_EDGE_RIGHT; break;
    case Edge::TopLeft: edge = XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT; break;
    case Edge::TopRight: edge = XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT; break;
    case Edge::BottomLeft: edge = XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT; break;
    case Edge::BottomRight: edge = XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT; break;
  }
  xdg_toplevel_resize(top_, seat_, lastSerial_, edge);
}

std::string WaylandWindow::clipboard() {
  if (source_) return ownText_;             // we own the selection
  if (!selOffer_) return "";
  const char* want = nullptr;
  for (auto& m : offerMimes_) if (m == "text/plain;charset=utf-8") want = "text/plain;charset=utf-8";
  if (!want) for (auto& m : offerMimes_) if (m == "UTF8_STRING" || m == "text/plain") want = m.c_str();
  if (!want) return "";
  int fds[2];
  if (pipe(fds) != 0) return "";
  wl_data_offer_receive(selOffer_, want, fds[1]);
  close(fds[1]);
  wl_display_flush(dpy_);
  std::string out;
  char buf[4096];
  double deadline = nowSec() + 1.0;
  for (;;) {
    pollfd pf{fds[0], POLLIN, 0};
    int r = poll(&pf, 1, 100);
    if (r > 0) { ssize_t n = read(fds[0], buf, sizeof buf); if (n <= 0) break; out.append(buf, (size_t)n); }
    if (nowSec() > deadline) break;
  }
  close(fds[0]);
  return out;
}

void WaylandWindow::setClipboard(const std::string& text) {
  if (!ddm_ || !dataDev_) return;
  ownText_ = text;
  if (source_) { wl_data_source_destroy(source_); source_ = nullptr; }
  source_ = wl_data_device_manager_create_data_source(ddm_);
  static const wl_data_source_listener sl = {WlCallbacks::srcTarget, WlCallbacks::srcSend, WlCallbacks::srcCancelled, WlCallbacks::srcDnd1, WlCallbacks::srcDnd1, WlCallbacks::srcDnd2};
  wl_data_source_add_listener(source_, &sl, this);
  wl_data_source_offer(source_, "text/plain;charset=utf-8");
  wl_data_source_offer(source_, "UTF8_STRING");
  wl_data_source_offer(source_, "text/plain");
  wl_data_device_set_selection(dataDev_, source_, lastSerial_);
  wl_display_flush(dpy_);
}

void WaylandWindow::setTextInput(bool on, float x, float y, float w, float h) {
  tiWanted_ = on; imeX_ = x; imeY_ = y; imeW_ = w; imeH_ = h;
  if (!ti_ || !tiEntered_) return;
  if (on) {
    zwp_text_input_v3_enable(ti_);
    zwp_text_input_v3_set_content_type(ti_, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
    zwp_text_input_v3_set_cursor_rectangle(ti_, (int)x, (int)y, std::max(1, (int)w), std::max(1, (int)h));
  } else zwp_text_input_v3_disable(ti_);
  zwp_text_input_v3_commit(ti_);
}

std::unique_ptr<Window> createWaylandWindow(const WindowConfig& cfg) {
  auto w = std::make_unique<WaylandWindow>(cfg);
  if (!w->ok()) return nullptr;
  return w;
}

}  // namespace m3::plat
