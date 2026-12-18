// m3ml runner: m3ml app.m3ml   (M3_SCRIPT works as with any m3gui app)
#include <cstdio>
#include <string>
#include "ml/runtime.hpp"
#include "ml/view.hpp"

int main(int argc, char** argv) {
  bool watch = false; int ai = 1;
  if (argc > 1 && std::string(argv[1]) == "--watch") { watch = true; ai = 2; }
  m3ml::Runtime rt; rt.hotReload = watch;
  if (argc <= ai) { std::fprintf(stderr, "usage: m3ml [--watch] file.m3ml\n"); return 2; }
  if (!rt.load(argv[ai])) { std::fprintf(stderr, "%s\n", rt.error.c_str()); return 1; }
  m3::AppConfig cfg; cfg.title = "m3ml"; cfg.appId = "m3ml";
  if (m3ml::MObj* r = rt.root()) {
    if (r->isSet("title")) cfg.title = r->str("title");
    if (r->isSet("width")) cfg.width = (int)r->num("width");
    if (r->isSet("height")) cfg.height = (int)r->num("height");
  }
  m3::App app(cfg);
  app.run([&](m3::App& a) { return rt.buildRoot(a); });
  return 0;
}
