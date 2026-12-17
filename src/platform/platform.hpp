#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "../core/input.hpp"
#include "../gfx/geom.hpp"

namespace m3::plat {

enum class CursorShape { Arrow, IBeam, Hand, ResizeH, ResizeV, ResizeNWSE, ResizeNESW, Move, NotAllowed };

// Everything a window system tells us, in platform-independent form. Coordinates are logical pixels.
struct Event {
  enum Type { Close, Resize, Focus, PointerMove, PointerButton, PointerLeave, Scroll, Key, Text, Composition } type = Close;
  float x = 0, y = 0;        // PointerMove / PointerButton
  float dx = 0, dy = 0;      // Scroll (already scaled: ~48 per wheel notch)
  int button = 0;            // 1 left, 2 middle, 3 right
  bool down = false;         // PointerButton / Key
  bool focused = false;      // Focus
  KeyEvent key;              // Key (down only; repeats have key.repeat = true)
  std::string text;          // Text (committed) / Composition (pre-edit, empty = cleared)
};

struct WindowConfig {
  std::string title = "m3gui";
  std::string appId = "m3gui";      // Wayland app_id / window class: what compositor rules and launchers match on
  int width = 900, height = 700;     // logical pixels
  bool resizable = true;
  bool decorated = true;             // ask the system for a title bar / frame
};

enum class Edge { Top, Bottom, Left, Right, TopLeft, TopRight, BottomLeft, BottomRight };

class Window {
 public:
  virtual ~Window() = default;
  static std::unique_ptr<Window> create(const WindowConfig& cfg);

  // Blocks up to timeoutMs (0 = just poll, <0 = forever) and appends events.
  virtual void waitEvents(int timeoutMs, std::vector<Event>& out) = 0;
  // Logical size and device-pixel size (pixels = logical * scale, scale may be fractional).
  virtual void size(int& logicalW, int& logicalH, int& pixelW, int& pixelH, float& scale) const = 0;
  // Copy `px` (premultiplied 0xAARRGGBB, pixelW x pixelH) to the window; only `dirty` rects changed (nullptr/0 = everything).
  virtual void present(const uint32_t* px, int w, int h, const gfx::IRect* dirty, int ndirty) = 0;

  virtual void setCursor(CursorShape c) = 0;
  virtual std::string clipboard() = 0;
  virtual void setClipboard(const std::string& text) = 0;
  // IME / on-screen keyboard: rect is the caret in logical pixels.
  virtual void setTextInput(bool on, float x, float y, float w, float h) = 0;
  virtual void setTitle(const std::string& t) = 0;
  // Called from inside OS modal loops (e.g. Windows live-resize) so the app can keep drawing while the loop owns the thread.
  // Thread-safe: makes a blocked waitEvents() return promptly.
  virtual void wake() {}
  virtual void setRedrawCallback(std::function<void()> cb) { (void)cb; }

  // client-side decoration helpers
  virtual bool needsClientDecorations() const { return false; }
  virtual void beginMove() {}
  virtual void beginResize(Edge) {}
  virtual void minimize() {}
  virtual void toggleMaximize() {}
};

}  // namespace m3::plat

namespace m3::plat {
// Opens a URL in the default browser (fire and forget). http(s) only.
void openUrl(const std::string& url);
}
