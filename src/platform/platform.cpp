#include "platform.hpp"
#include <cstdlib>
#include <cstdio>

namespace m3::plat {

#if defined(__linux__)
std::unique_ptr<Window> createWaylandWindow(const WindowConfig& cfg);
#elif defined(_WIN32)
std::unique_ptr<Window> createWin32Window(const WindowConfig& cfg);
#endif

std::unique_ptr<Window> Window::create(const WindowConfig& cfg) {
#if defined(__linux__)
  if (std::getenv("WAYLAND_DISPLAY")) {
    if (auto w = createWaylandWindow(cfg)) return w;
    std::fprintf(stderr, "m3gui: Wayland connection failed\n");
  }
#endif
#if defined(_WIN32)
  if (auto w = createWin32Window(cfg)) return w;
#endif
  std::fprintf(stderr, "m3gui: no usable window system backend\n");
  return nullptr;
}

}  // namespace m3::plat

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
extern char** environ;
#endif
namespace m3::plat {
void openUrl(const std::string& url) {
  if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) return;
#if defined(_WIN32)
  std::wstring w(url.begin(), url.end());
  ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
  pid_t pid;
  const char* argv[] = {"xdg-open", url.c_str(), nullptr};
  posix_spawnp(&pid, "xdg-open", nullptr, nullptr, (char* const*)argv, environ);
#endif
}
}  // namespace m3::plat
