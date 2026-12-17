#include "m3/containers.hpp"
using namespace m3;

static std::vector<TreeNode> tree() {
  return {{1, "src", "folder", {{2, "core", "folder", {{3, "app.cpp", "description", {}}, {4, "widget.cpp", "description", {}}}}, {5, "m3", "folder", {{6, "theme.cpp", "description", {}}}}}},
          {7, "examples", "folder", {{8, "gallery.cpp", "description", {}}}}, {9, "CMakeLists.txt", "description", {}}};
}

  static float ratio = 0.3f, ratio2 = 0.5f, off = 0, toff = 0;
  static TreeState ts; static bool init = false;
  static int sel = 2, sortCol = 0; static bool asc = true, acc1 = true, acc2 = false, cb = true, sw = false; static int radio = 1;
  static std::vector<std::vector<std::string>> data;
Element pageContainers(App& a) {
    if (!init) { init = true; ts.expanded = {1, 2}; ts.selected = 3; }
    if (data.empty()) for (int i = 0; i < 200; i++) data.push_back({"Item " + std::to_string(i), i % 3 == 0 ? "Alpha" : i % 3 == 1 ? "Beta" : "Gamma", std::to_string(i * 37 % 101) + ".5"});

    static auto roots = tree();
    TableProps tp; tp.cols = {{"Name", 200}, {"Group", -1}, {"Value", 120, true}}; tp.rows = (int)data.size();
    tp.cell = [](int r, int c) { return data[r][c]; }; tp.selected = sel; tp.onSelect = [](int r) { sel = r; };
    tp.sortCol = sortCol; tp.sortAsc = asc; tp.onSort = [](int c) { if (sortCol == c) asc = !asc; else { sortCol = c; asc = true; } };
    tp.offset = &toff;
    return Column({
      TitleBar("Containers demo", a),
      Splitter(
        Column({Text("Tree", theme().type.titleMedium).padding(12), TreeView(roots, ts, nullptr, &off).flex(1)}),
        Splitter(
          Column({Text("Table", theme().type.titleMedium).padding(12), DataTable(tp).flex(1)}),
          Column({
            Accordion("Accordion one", acc1, [] { acc1 = !acc1; }, Column({Text("Hidden content A"), Text("More content")}, 4).padding(16)),
            Accordion("Accordion two", acc2, [] { acc2 = !acc2; }, Text("Hidden content B").padding(16)),
            CheckboxRow("Check me", cb, [](bool v) { cb = v; }), SwitchRow("Switch me", sw, [](bool v) { sw = v; }),
            RadioRow("Radio 1", radio == 0, [] { radio = 0; }), RadioRow("Radio 2", radio == 1, [] { radio = 1; }),
            Wrap({AssistChip("one", [] {}), AssistChip("two", [] {}), AssistChip("three", [] {}), AssistChip("four", [] {}), AssistChip("five", [] {}), AssistChip("six", [] {}), AssistChip("seven", [] {})}).padding(12),
            LazyGrid(500, 72, 56, [](int i) { return Surface(theme().colors.secondaryContainer, 12, {Box({Text(std::to_string(i))}, Align::Center, Align::Center)}); }).flex(1),
          }, 0).padding(Insets{8, 0, 8, 0}).fill(),
          &ratio2, false).fill(),
        &ratio, false).flex(1).fill(),
    });
  
}
#ifndef M3_NO_MAIN
int main() {
  AppConfig cfg; cfg.title = "containers"; cfg.width = 1000; cfg.height = 800;
  App app(cfg);
  
  app.run([](App& a) { return pageContainers(a); });
}
#endif
