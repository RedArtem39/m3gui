#include "core/app.hpp"
#include "m3/basic.hpp"
using namespace m3;

  static bool dark = false, sw1 = true, sw2 = false, cb1 = true, cb2 = false, t1 = false, t2 = true;
  static int radio = 0, count = 0;
  static float scroll = 0, sv = 0.4f, sv2 = 0.7f, pv = 0.6f; static bool fabExp = true, chipA = true, chipB = false, menuOpen = false; static int tab = 0, nav = 0, seg = 1; static bool dlg = false, snack = false, sheet = false, fabm = false, dmenu = false; static std::string picked = "", tfName = "Jane Doe", tfMail = "", tfPass = "secret"; static bool showPass = false;
Element pageBasics(App& a) {

    auto& T = theme().type;
    auto& c = theme().colors;
    auto section = [&](const char* title) { return Text(title, Typography::emphasized(T.titleMedium), c.primary).padding(Insets{0, 12, 0, 0}); };
    return Box({
      Scroll(
        Column({
          Text("Material 3 Expressive", Typography::emphasized(T.displaySmall)),
          Text("Native C++/OpenGL GUI framework", T.bodyLarge, c.onSurfaceVariant),
          section("Buttons"),
          Row({Button("Filled", [] { count++; }), Button("Tonal", [] { count++; }, BtnVariant::Tonal),
               Button("Elevated", [] { count++; }, BtnVariant::Elevated), Button("Outlined", [] { count++; }, BtnVariant::Outlined),
               Button("Text", [] { count++; }, BtnVariant::Text)}, 8),
          Row({Button("With icon", [] { count++; }, BtnVariant::Filled, BtnSize::S, "add"),
               Button("Medium", [] { count++; }, BtnVariant::Tonal, BtnSize::M, "favorite"),
               Button("XS", [] { count++; }, BtnVariant::Filled, BtnSize::XS)}, 8),
          Row({Button("Large " + std::to_string(count), [] { count++; }, BtnVariant::Filled, BtnSize::L)}, 8),
          section("Button group"),
          ButtonGroup({Button("One", [] {}, BtnVariant::Tonal), Button("Two", [] {}, BtnVariant::Tonal), Button("Three", [] {}, BtnVariant::Tonal)}),
          section("Connected group, split button"),
          Row({ConnectedButtonGroup({ToggleButton("Day", seg == 0, [](bool) { seg = 0; }, BtnVariant::Tonal),
                                     ToggleButton("Week", seg == 1, [](bool) { seg = 1; }, BtnVariant::Tonal),
                                     ToggleButton("Month", seg == 2, [](bool) { seg = 2; }, BtnVariant::Tonal)}),
               Box({SplitButton("Save", "save", menuOpen, [] { count++; }, [] { menuOpen = !menuOpen; }),
                    Menu(menuOpen, {{"Save", "save", "Ctrl+S"}, {"Save as...", "save_as", ""}, {"", "", "", true, true}, {"Export", "ios_share", ""}, {"Delete", "delete", "", false}},
                         [](int i) { picked = std::to_string(i); snack = true; }, [] { menuOpen = false; })})}, 24),
          section("Chips"),
          Row({AssistChip("Assist", [] {}, "event"), FilterChip("Filter", chipA, [](bool v) { chipA = v; }),
               FilterChip("Filter", chipB, [](bool v) { chipB = v; }, "star"), InputChip("Input", [] {}), SuggestionChip("Suggestion", [] {})}, 8),
          section("Tabs"),
          TabRow({{"Flights", ""}, {"Trips", ""}, {"Explore", ""}}, tab, [](int i) { tab = i; }).width(420),
          TabRow({{"Flights", "flight"}, {"Trips", "luggage"}, {"Explore", "explore"}}, tab, [](int i) { tab = i; }, true).width(420),
          section("Navigation"),
          NavigationBar({{"home", "Home"}, {"search", "Search"}, {"favorite", "Saved"}, {"person", "Profile"}}, nav, [](int i) { nav = i; }).width(420),
          section("Text fields"),
          Row({TextField(tfName, [](const std::string& v) { tfName = v; }, "Name").width(260),
               Styled(TextField(tfMail, [](const std::string& v) { tfMail = v; }, "Email", true), [](TextFieldProps& p) {
                 p.supporting = tfMail.find('@') == std::string::npos && !tfMail.empty() ? "Enter a valid address" : "We never share it";
                 p.error = tfMail.find('@') == std::string::npos && !tfMail.empty(); p.leadingIcon = "mail"; }).width(260),
               Styled(TextField(tfPass, [](const std::string& v) { tfPass = v; }, "Password", true), [](TextFieldProps& p) {
                 p.password = !showPass; p.trailingIcon = showPass ? "visibility_off" : "visibility"; p.onTrailingClick = [] { showPass = !showPass; }; }).width(260)}, 16, Align::Start),
          section("Dialogs and overlays"),
          Row({Button("Dialog", [] { dlg = true; }, BtnVariant::Tonal), Button("Snackbar", [] { snack = true; }, BtnVariant::Tonal),
               Button("Bottom sheet", [] { sheet = true; }, BtnVariant::Tonal),
               Box({IconButton("info", [] {}, BtnVariant::Outlined), Tooltip("Hover tooltip")})}, 8),
          section("FAB"),
          Row({Fab("edit", [] {}, FabSize::Small), Fab("edit", [] {}), Fab("edit", [] {}, FabSize::Large, FabColor::Tertiary),
               ExtendedFab("add", "Compose", [] { fabExp = !fabExp; }, fabExp)}, 12),
          section("Sliders and progress"),
          Slider(sv, [](float v) { sv = v; }).width(360),
          Slider(sv2, [](float v) { sv2 = v; }, 0, 1, 10, BtnSize::M).width(360),
          LinearProgress(sv).width(360),
          Row({CircularProgress(sv, true, 48), CircularProgress(-1, true, 48), CircularProgress(-1, false, 40), LinearProgress(-1, true).width(200)}, 16),
          section("Toggle buttons"),
          Row({ToggleButton("Toggle", t1, [](bool v) { t1 = v; }), ToggleButton("Tonal", t2, [](bool v) { t2 = v; }, BtnVariant::Tonal),
               ToggleButton("Outlined", t1, [](bool v) { t1 = v; }, BtnVariant::Outlined)}, 8),
          section("Icon buttons"),
          Row({IconButton("favorite", [] {}, BtnVariant::Filled), IconButton("share", [] {}, BtnVariant::Tonal),
               IconButton("settings", [] {}, BtnVariant::Outlined), IconButton("more_vert", [] {}),
               IconToggleButton("star", t1, [](bool v) { t1 = v; }, BtnVariant::Filled)}, 8),
          section("Selection"),
          Row({Switch(sw1, [](bool v) { sw1 = v; }), Switch(sw2, [](bool v) { sw2 = v; }),
               Checkbox(cb1, [](bool v) { cb1 = v; }), Checkbox(cb2, [](bool v) { cb2 = v; }),
               RadioButton(radio == 0, [] { radio = 0; }), RadioButton(radio == 1, [] { radio = 1; })}, 12),
          section("Cards"),
          Row({Card(CardKind::Filled, {Column({Text("Filled card", T.titleMedium), Text("Clickable surface", T.bodyMedium, c.onSurfaceVariant)}, 4).padding(16)}, [] { count++; }).width(200),
               Card(CardKind::Elevated, {Column({Text("Elevated", T.titleMedium), Text("Shadow level 1", T.bodyMedium, c.onSurfaceVariant)}, 4).padding(16)}, [] { count++; }).width(200),
               Card(CardKind::Outlined, {Column({Text("Outlined", T.titleMedium), Text("1dp outline", T.bodyMedium, c.onSurfaceVariant)}, 4).padding(16)}, [] { count++; }).width(200)}, 12),
          Row({Text("Dark theme"), Switch(dark, [](bool v) { dark = v; theme().setDark(v); }, false)}, 12),
        }, 12).padding(24),
        &scroll).fill(),
      AlertDialog(dlg, "Discard draft?", "Your unsaved changes will be lost. This action cannot be undone.", "Discard", "Cancel",
                  [] { dlg = false; snack = true; }, [] { dlg = false; }, "delete"),
      Snackbar(snack, picked.empty() ? "Action done" : "Menu item " + picked + " selected", "Undo", [] {}, [] { snack = false; picked = ""; }),
      BottomSheet(sheet, [] { sheet = false; }, Column({Text("Bottom sheet", Typography::emphasized(theme().type.titleLarge)),
                  Text("Modal sheet with a drag handle and scrim.", theme().type.bodyMedium, theme().colors.onSurfaceVariant),
                  Button("Close", [] { sheet = false; }, BtnVariant::Filled)}, 12).padding(Insets{8, 0, 8, 16})),
      Box({Box({Fab("add", [] { fabm = !fabm; }, FabSize::Medium, FabColor::Filled), FabMenu(fabm, {{"mail", "Mail"}, {"photo_camera", "Photo"}, {"edit", "Note"}}, [](int) {}, [] { fabm = false; })})},
          Align::End, Align::End).padding(24).fill(),
    });
  
}
#ifndef M3_NO_MAIN
int main() {
  AppConfig cfg; cfg.title = "m3gui gallery"; cfg.width = 900; cfg.height = 760;
  App app(cfg);
  app.scriptHook = [](const std::string& c, std::istream& in) {
    if (c == "dark") { int v; in >> v; dark = v; theme().setDark(dark); }
    if (c == "open") { std::string w; in >> w; if (w == "dlg") dlg = true; if (w == "menu") menuOpen = true; if (w == "snack") snack = true; if (w == "sheet") sheet = true; if (w == "fab") fabm = true; }
  };
  app.run([](App& a) { return pageBasics(a); });
}
#endif
