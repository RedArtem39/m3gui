#include "m3/bars.hpp"
#include "m3/refresh.hpp"
using namespace m3;

  static float off = 0;
  static int sel = 3;
  static bool open = true, ddOpen = false, srchOpen = false, drawer = false, side = false;
  static int ddSel = 1; static std::string query; static ContextState ctx; static int nav = 0; static std::string ctxPicked = "-";
  static const char* fruits[] = {"Apple", "Banana", "Cherry", "Date"};
Element pageLists(App& app) {
  // a stand-in for a network refresh: 2.5 seconds, then one more "new" batch
  static float until = 0; static int fetched = 0;
  bool refreshing = until > 0;
  if (refreshing && app.time() >= until) { until = 0; fetched++; refreshing = false; }

    return Box({Row({
      Column({
        Text("Потяните список вниз · обновлено: " + std::to_string(fetched), theme().type.titleMedium).padding(16),
        PullToRefresh(refreshing, [&app] { until = app.time() + 2.5f; }, LazyList(10000, 72, [](int i) {
          ListItemProps p; p.headline = "Item " + std::to_string(i); p.supporting = "Supporting text for row " + std::to_string(i);
          p.selected = i == sel; p.onClick = [i] { sel = i; }; p.corner = 28;
          return ListItem(p, Avatar(std::string(1, 'A' + i % 26)), Badged(Icon("notifications"), i % 5 == 0 ? 3 : -1)).padding(Insets{8, 0, 8, 0});
        }, &off)).flex(1),
      }).width(380).fillHeight(),
      VDivider().fillHeight(),
      Column({
        Text("Selected: " + std::to_string(sel), theme().type.headlineMedium).padding(16),
        ImageView("/usr/share/icons/hicolor/48x48/apps/ark.png", Fit::Contain, 12).size(160, 160),
        Row({ImageView("/usr/share/icons/hicolor/48x48/apps/brave-desktop.png", Fit::Cover, 28).size(56, 56),
             Text("Rounded image, cover")}, 12).padding(16),
        Button(open ? "Collapse" : "Expand", [] { open = !open; }),
        Expandable(open, Column({Divider(), ListItem("First", "Expandable content", nullptr, AvatarIcon("star")), ListItem("Second", "", nullptr, AvatarIcon("favorite")), Divider()})),
        Text("after the expandable"),
        ExposedDropdown("Fruit", fruits[ddSel], {"Apple", "Banana", "Cherry", "Date"}, ddOpen, [](bool o) { ddOpen = o; }, [](int i) { ddSel = i; }, true, ddSel),
        DockedSearch({query, "Search items", "search", "", [](const std::string& q) { query = q; }}, srchOpen, [](bool o) { srchOpen = o; },
                     Column({ListItem("Result for " + query, "", [] { srchOpen = false; }, AvatarIcon("search")), ListItem("Another", "", nullptr, AvatarIcon("history"))})),
        ContextMenu(Surface(theme().colors.surfaceContainerHigh, 12, {Text("Right-click here: " + ctxPicked).padding(24)}), ctx,
                    {{"Copy", "content_copy", "Ctrl+C"}, {"Paste", "content_paste", "Ctrl+V"}, {"", "", "", true, true}, {"Delete", "delete"}}, [](int i) { static const char* n[] = {"copy", "paste", "", "delete"}; ctxPicked = n[i]; }),
        Row({Button("Drawer", [] { drawer = true; }), Button("Side sheet", [] { side = true; }),
             Box({Button("Hover me", [] {}, BtnVariant::Outlined), RichTooltip("Rich tooltip", "Supporting text explaining the thing under the pointer.", "Learn more")})}, 8),
      }, 8).flex(1).padding(16),
    }, 0, Align::Start).fill(),
      ModalDrawer(drawer, [] { drawer = false; }, DrawerContent({{{"inbox", "Inbox", "24"}, {"send", "Sent", ""}, {"", "", "", false, true}, {"", "Labels", "", true}, {"label", "Work", ""}}, nav, [](int i) { nav = i; drawer = false; }, "Mail"})),
      SideSheet(side, [] { side = false; }, Column({Text("Side sheet", theme().type.titleLarge).padding(24), Text("Detail content lives here.").padding(Insets{24, 0, 24, 0})}), true, 320),
    });
  
}
#ifndef M3_NO_MAIN
int main() {
  AppConfig cfg; cfg.title = "lists"; cfg.width = 900; cfg.height = 700;
  App app(cfg);
  
  app.run([](App& a) { return pageLists(a); });
}
#endif
