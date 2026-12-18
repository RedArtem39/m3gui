// Native Windows 11 backend (Win32 + DIB section presentation). No DWM effects: opaque client area,
// only the immersive dark title bar and system rounded corners are requested.
#ifdef _WIN32
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <imm.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <cstdio>
#include <cstring>
#include <deque>
#include "platform.hpp"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

namespace m3::plat {

namespace {

std::string toUtf8(const wchar_t* w, int n) {
  if (n < 0) n = (int)wcslen(w);
  if (n == 0) return {};
  int len = WideCharToMultiByte(CP_UTF8, 0, w, n, nullptr, 0, nullptr, nullptr);
  std::string s((size_t)len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, n, s.data(), len, nullptr, nullptr);
  return s;
}
std::wstring toWide(const std::string& s) {
  if (s.empty()) return {};
  int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)len, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), len);
  return w;
}

Key mapVk(WPARAM vk) {
  switch (vk) {
    case VK_LEFT: return Key::Left;
    case VK_RIGHT: return Key::Right;
    case VK_UP: return Key::Up;
    case VK_DOWN: return Key::Down;
    case VK_HOME: return Key::Home;
    case VK_END: return Key::End;
    case VK_BACK: return Key::Backspace;
    case VK_DELETE: return Key::Delete;
    case VK_RETURN: return Key::Enter;
    case VK_ESCAPE: return Key::Escape;
    case VK_TAB: return Key::Tab;
    case VK_SPACE: return Key::Space;
    case VK_PRIOR: return Key::PageUp;
    case VK_NEXT: return Key::PageDown;
    case VK_INSERT: return Key::Insert;
    case VK_OEM_PLUS: case VK_ADD: return Key::Plus;
    case VK_OEM_MINUS: case VK_SUBTRACT: return Key::Minus;
    default:
      if (vk >= VK_F1 && vk <= VK_F12) return (Key)((int)Key::F1 + (vk - VK_F1));
      if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return keyFromChar((char)vk);
      return Key::Other;
  }
}

const wchar_t* kClass = L"m3gui_window";

}  // namespace

class Win32Window : public Window {
 public:
  explicit Win32Window(const WindowConfig& cfg);
  ~Win32Window() override;
  bool ok() const { return hwnd_ != nullptr; }

  void waitEvents(int timeoutMs, std::vector<Event>& out) override;
  void size(int& lw, int& lh, int& pw, int& ph, float& scale) const override {
    scale = dpi_ / 96.f; pw = pw_; ph = ph_;
    lw = (int)std::lround(pw_ / scale); lh = (int)std::lround(ph_ / scale);
  }
  void present(const uint32_t* px, int w, int h, const gfx::IRect* dirty, int n) override;
  void setCursor(CursorShape c) override;
  std::string clipboard() override;
  void setClipboard(const std::string& text) override;
  void setTextInput(bool on, float x, float y, float w, float h) override;
  void setTitle(const std::string& t) override { SetWindowTextW(hwnd_, toWide(t).c_str()); }
  void beginMove() override { ReleaseCapture(); SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0); }
  void beginResize(Edge e) override {
    static const int ht[] = {HTTOP, HTBOTTOM, HTLEFT, HTRIGHT, HTTOPLEFT, HTTOPRIGHT, HTBOTTOMLEFT, HTBOTTOMRIGHT};
    ReleaseCapture(); SendMessageW(hwnd_, WM_NCLBUTTONDOWN, ht[(int)e], 0);
  }
  void minimize() override { ShowWindow(hwnd_, SW_MINIMIZE); }
  void toggleMaximize() override { ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE); }
  void setRedrawCallback(std::function<void()> cb) override { redraw_ = std::move(cb); }
  void wake() override { PostMessageW(hwnd_, WM_APP, 0, 0); }

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
  void push(Event e) { queue_.push_back(std::move(e)); }
  void ensureDib(int w, int h);
  void updateSize();
  KeyEvent mods(bool repeat) const;
  void imeComposition(LPARAM lp);

  HWND hwnd_ = nullptr;
  HDC memDc_ = nullptr;
  HBITMAP dib_ = nullptr;
  uint32_t* dibPx_ = nullptr;
  int dibW_ = 0, dibH_ = 0;
  int pw_ = 0, ph_ = 0;
  UINT dpi_ = 96;
  std::deque<Event> queue_;
  std::function<void()> redraw_;
  bool inRedraw_ = false, tracking_ = false, imeOn_ = false;
  CursorShape cursor_ = CursorShape::Arrow;
  float imeX_ = 0, imeY_ = 0, imeH_ = 0;
  wchar_t highSurrogate_ = 0;
  int wheelRemainder_ = 0;
};

Win32Window::Win32Window(const WindowConfig& cfg) {
  // per-monitor v2 DPI awareness (Windows 10 1703+; we target Windows 11)
  if (HMODULE u = GetModuleHandleW(L"user32.dll")) {
    using Fn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (auto f = (Fn)GetProcAddress(u, "SetProcessDpiAwarenessContext")) f(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  }
  HINSTANCE inst = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof wc;
  wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
  wc.lpfnWndProc = &Win32Window::proc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);
  DWORD style = cfg.resizable ? WS_OVERLAPPEDWINDOW : (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
  if (!cfg.decorated) style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
  // initial DPI from the monitor under the cursor
  POINT pt; GetCursorPos(&pt);
  HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  UINT dx = 96, dy = 96;
  using GetDpiFn = HRESULT(WINAPI*)(HMONITOR, MONITOR_DPI_TYPE, UINT*, UINT*);
  if (HMODULE sh = LoadLibraryW(L"shcore.dll")) {
    if (auto f = (GetDpiFn)GetProcAddress(sh, "GetDpiForMonitor")) f(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
  }
  dpi_ = dx ? dx : 96;
  RECT r{0, 0, (LONG)std::lround(cfg.width * dpi_ / 96.0), (LONG)std::lround(cfg.height * dpi_ / 96.0)};

  {
    using AdjFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    AdjFn adj = nullptr;
    if (HMODULE u = GetModuleHandleW(L"user32.dll")) adj = (AdjFn)GetProcAddress(u, "AdjustWindowRectExForDpi");
    if (adj) adj(&r, style, FALSE, 0, dpi_); else AdjustWindowRectEx(&r, style, FALSE, 0);
  }
  hwnd_ = CreateWindowExW(0, kClass, toWide(cfg.title).c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                          nullptr, nullptr, inst, this);
  if (!hwnd_) return;
  BOOL dark = TRUE;                                   // dark title bar; the framework draws light/dark client content itself
  DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
  ShowWindow(hwnd_, SW_SHOWNORMAL);
  UpdateWindow(hwnd_);
  updateSize();
}

Win32Window::~Win32Window() {
  if (dib_) DeleteObject(dib_);
  if (memDc_) DeleteDC(memDc_);
  if (hwnd_) DestroyWindow(hwnd_);
}

void Win32Window::updateSize() {
  RECT cr; GetClientRect(hwnd_, &cr);
  pw_ = std::max<LONG>(1, cr.right - cr.left); ph_ = std::max<LONG>(1, cr.bottom - cr.top);
}

void Win32Window::ensureDib(int w, int h) {
  if (dib_ && dibW_ == w && dibH_ == h) return;
  if (dib_) { DeleteObject(dib_); dib_ = nullptr; }
  if (!memDc_) { HDC wdc = GetDC(hwnd_); memDc_ = CreateCompatibleDC(wdc); ReleaseDC(hwnd_, wdc); }
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;       // top-down
  bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
  dib_ = CreateDIBSection(memDc_, &bi, DIB_RGB_COLORS, (void**)&dibPx_, nullptr, 0);
  SelectObject(memDc_, dib_);
  dibW_ = w; dibH_ = h;
}

void Win32Window::present(const uint32_t* px, int w, int h, const gfx::IRect* dirty, int n) {
  if (!hwnd_ || w <= 0 || h <= 0) return;
  bool fresh = !dib_ || dibW_ != w || dibH_ != h;
  ensureDib(w, h);
  if (!dibPx_) return;
  HDC dc = GetDC(hwnd_);
  auto copy = [&](int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; y++) std::memcpy(dibPx_ + (size_t)y * w + x0, px + (size_t)y * w + x0, (size_t)(x1 - x0) * 4);
    BitBlt(dc, x0, y0, x1 - x0, y1 - y0, memDc_, x0, y0, SRCCOPY);
  };
  if (fresh || !dirty || n == 0) copy(0, 0, w, h);
  else for (int i = 0; i < n; i++) {
    gfx::IRect r = dirty[i].intersect({0, 0, w, h});
    if (!r.empty()) copy(r.x0, r.y0, r.x1, r.y1);
  }
  ReleaseDC(hwnd_, dc);
}

KeyEvent Win32Window::mods(bool repeat) const {
  KeyEvent k;
  k.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
  k.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
  k.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
  k.repeat = repeat;
  return k;
}

void Win32Window::imeComposition(LPARAM lp) {
  HIMC imc = ImmGetContext(hwnd_);
  if (!imc) return;
  auto get = [&](DWORD what) {
    LONG bytes = ImmGetCompositionStringW(imc, what, nullptr, 0);
    if (bytes <= 0) return std::string();
    std::wstring w((size_t)bytes / 2, L'\0');
    ImmGetCompositionStringW(imc, what, w.data(), (DWORD)bytes);
    return toUtf8(w.data(), (int)w.size());
  };
  if (lp & GCS_RESULTSTR) { Event t; t.type = Event::Text; t.text = get(GCS_RESULTSTR); push(t); }
  if (lp & GCS_COMPSTR) { Event c; c.type = Event::Composition; c.text = get(GCS_COMPSTR); push(c); }
  else if (lp & GCS_RESULTSTR) { Event c; c.type = Event::Composition; push(c); }
  ImmReleaseContext(hwnd_, imc);
}

void Win32Window::setTextInput(bool on, float x, float y, float w, float h) {
  (void)w;
  imeOn_ = on; imeX_ = x; imeY_ = y; imeH_ = h;
  if (on) {
    HIMC imc = ImmGetContext(hwnd_);
    if (imc) {
      float s = dpi_ / 96.f;
      COMPOSITIONFORM cf{}; cf.dwStyle = CFS_POINT; cf.ptCurrentPos = {(LONG)(x * s), (LONG)(y * s)};
      ImmSetCompositionWindow(imc, &cf);
      CANDIDATEFORM cand{}; cand.dwStyle = CFS_CANDIDATEPOS; cand.ptCurrentPos = {(LONG)(x * s), (LONG)((y + h) * s)};
      ImmSetCandidateWindow(imc, &cand);
      ImmReleaseContext(hwnd_, imc);
    }
  }
}

void Win32Window::setCursor(CursorShape c) {
  cursor_ = c;
  POINT p; GetCursorPos(&p);
  RECT cr; GetClientRect(hwnd_, &cr); ScreenToClient(hwnd_, &p);
  if (PtInRect(&cr, p)) {
    LPCWSTR id = IDC_ARROW;
    switch (c) {
      case CursorShape::IBeam: id = IDC_IBEAM; break;
      case CursorShape::Hand: id = IDC_HAND; break;
      case CursorShape::ResizeH: id = IDC_SIZEWE; break;
      case CursorShape::ResizeV: id = IDC_SIZENS; break;
      case CursorShape::ResizeNWSE: id = IDC_SIZENWSE; break;
      case CursorShape::ResizeNESW: id = IDC_SIZENESW; break;
      case CursorShape::Move: id = IDC_SIZEALL; break;
      case CursorShape::NotAllowed: id = IDC_NO; break;
      default: break;
    }
    SetCursor(LoadCursorW(nullptr, id));
  }
}

std::string Win32Window::clipboard() {
  std::string out;
  if (!OpenClipboard(hwnd_)) return out;
  if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
    if (auto* w = (const wchar_t*)GlobalLock(h)) { out = toUtf8(w, -1); GlobalUnlock(h); }
  }
  CloseClipboard();
  // Windows uses CRLF; the framework is LF-only
  std::string lf; lf.reserve(out.size());
  for (char ch : out) if (ch != '\r') lf += ch;
  return lf;
}

void Win32Window::setClipboard(const std::string& text) {
  std::wstring w;
  for (wchar_t c : toWide(text)) { if (c == L'\n') w += L'\r'; w += c; }
  if (!OpenClipboard(hwnd_)) return;
  EmptyClipboard();
  HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
  if (g) {
    if (void* p = GlobalLock(g)) { std::memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t)); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); }
    else GlobalFree(g);
  }
  CloseClipboard();
}

void Win32Window::waitEvents(int timeoutMs, std::vector<Event>& out) {
  auto pump = [&]() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      if (m.message == WM_QUIT) { Event e; e.type = Event::Close; push(e); continue; }
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
  };
  pump();
  if (queue_.empty() && timeoutMs != 0) {
    DWORD to = timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs;
    MsgWaitForMultipleObjectsEx(0, nullptr, to, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    pump();
  }
  while (!queue_.empty()) { out.push_back(std::move(queue_.front())); queue_.pop_front(); }
}

LRESULT CALLBACK Win32Window::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  Win32Window* self = nullptr;
  if (msg == WM_NCCREATE) {
    self = (Win32Window*)((CREATESTRUCTW*)lp)->lpCreateParams;
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    self->hwnd_ = h;
  } else self = (Win32Window*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!self) return DefWindowProcW(h, msg, wp, lp);
  return self->handle(msg, wp, lp);
}

LRESULT Win32Window::handle(UINT msg, WPARAM wp, LPARAM lp) {
  auto ptr = [&](Event::Type t) { Event e; e.type = t; e.x = (float)GET_X_LPARAM(lp) * 96.f / dpi_; e.y = (float)GET_Y_LPARAM(lp) * 96.f / dpi_; return e; };
  switch (msg) {
    case WM_CLOSE: { Event e; e.type = Event::Close; push(e); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: {
      if (wp == SIZE_MINIMIZED) return 0;
      updateSize();
      Event e; e.type = Event::Resize; push(e);
      if (redraw_ && !inRedraw_) { inRedraw_ = true; redraw_(); inRedraw_ = false; }
      return 0;
    }
    case WM_DPICHANGED: {
      dpi_ = HIWORD(wp);
      RECT* r = (RECT*)lp;
      SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      updateSize();
      Event e; e.type = Event::Resize; push(e);
      return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps);
      if (memDc_ && dib_) BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top, memDc_, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
      EndPaint(hwnd_, &ps);
      if (redraw_ && !inRedraw_) { inRedraw_ = true; redraw_(); inRedraw_ = false; }
      return 0;
    }
    case WM_SETFOCUS: { Event e; e.type = Event::Focus; e.focused = true; push(e); return 0; }
    case WM_KILLFOCUS: { Event e; e.type = Event::Focus; e.focused = false; push(e); return 0; }
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) { setCursor(cursor_); return TRUE; }
      break;
    case WM_MOUSEMOVE: {
      if (!tracking_) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0}; TrackMouseEvent(&t); tracking_ = true; }
      push(ptr(Event::PointerMove));
      return 0;
    }
    case WM_MOUSELEAVE: { tracking_ = false; Event e; e.type = Event::PointerLeave; push(e); return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_MBUTTONDOWN: {
      SetCapture(hwnd_);
      Event e = ptr(Event::PointerButton); e.down = true; e.button = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) ? 1 : (msg == WM_MBUTTONDOWN ? 2 : 3);
      push(e); return 0;
    }
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: {
      if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) ReleaseCapture();
      Event e = ptr(Event::PointerButton); e.down = false; e.button = msg == WM_LBUTTONUP ? 1 : (msg == WM_MBUTTONUP ? 2 : 3);
      push(e); return 0;
    }
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
      Event e; e.type = Event::Scroll;
      float d = -(float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 48.f;
      if (msg == WM_MOUSEWHEEL) e.dy = d; else e.dx = -d;
      push(e); return 0;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
      Key k = mapVk(wp);
      KeyEvent ke = mods((lp & (1 << 30)) != 0);
      ke.key = k;
      if (msg == WM_SYSKEYDOWN && k == Key::Other) break;       // let Alt+F4 / menu keys through
      Event e; e.type = Event::Key; e.down = true; e.key = ke; push(e);
      if (k == Key::Other && !ke.ctrl) return 0;
      if (ke.ctrl) return 0;                                    // no WM_CHAR junk for Ctrl combos
      break;                                                    // allow TranslateMessage to generate WM_CHAR
    }
    case WM_CHAR: {
      wchar_t c = (wchar_t)wp;
      if (c < 32 || c == 127) return 0;                         // controls come through WM_KEYDOWN
      std::wstring w;
      if (c >= 0xD800 && c <= 0xDBFF) { highSurrogate_ = c; return 0; }
      if (c >= 0xDC00 && c <= 0xDFFF) { if (!highSurrogate_) return 0; w += highSurrogate_; w += c; highSurrogate_ = 0; }
      else w += c;
      Event e; e.type = Event::Text; e.text = toUtf8(w.data(), (int)w.size()); push(e);
      return 0;
    }
    case WM_IME_STARTCOMPOSITION: return 0;                      // we draw the pre-edit text ourselves
    case WM_IME_COMPOSITION: imeComposition(lp); return 0;
    case WM_IME_ENDCOMPOSITION: { Event c; c.type = Event::Composition; push(c); return 0; }
    case WM_GETMINMAXINFO: {
      MINMAXINFO* mi = (MINMAXINFO*)lp; mi->ptMinTrackSize = {240, 160}; return 0;
    }
    default: break;
  }
  return DefWindowProcW(hwnd_, msg, wp, lp);
}

std::unique_ptr<Window> createWin32Window(const WindowConfig& cfg) {
  auto w = std::make_unique<Win32Window>(cfg);
  if (!w->ok()) return nullptr;
  return w;
}

}  // namespace m3::plat
#endif  // _WIN32
