#define M3_NO_MAIN
#include "m3/containers.hpp"
#include "m3/refresh.hpp"
namespace pg1 {
#include "gallery.cpp"
}
namespace pg2 {
#include "lists.cpp"
}
namespace pg3 {
#include "bars_demo.cpp"
}
namespace pg4 {
#include "containers_demo.cpp"
}
#include "shapes_demo.cpp"
using namespace m3;

int main() {
  AppConfig cfg; cfg.title = "m3gui showcase"; cfg.width = 1180; cfg.height = 860;
  App app(cfg);
  static int page = 0; static bool dark = false;
  app.scriptHook = [](const std::string& c, std::istream& in) {
    if (c == "page") in >> page;
    if (c == "dark") { int v; in >> v; dark = v; theme().setDark(dark); }
  };
  app.run([](App& a) -> Element {
    std::vector<NavItem> items = {{"widgets", "Basics"}, {"list_alt", "Lists"}, {"view_agenda", "Bars"}, {"account_tree", "Layout"}, {"category", "Shapes"}};
    Element content = page == 0 ? pg1::pageBasics(a) : page == 1 ? pg2::pageLists(a) : page == 2 ? pg3::pageBars(a) : page == 3 ? pg4::pageContainers(a) : pg5::pageShapes(a);
    return Row({
      NavigationRail(items, page, [](int i) { page = i; }),
      VDivider().fillHeight(),
      Box({std::move(content)}).flex(1).fillHeight(),
    }, 0, Align::Stretch).fill();
  });
}
