#include "m3/textarea.hpp"
using namespace m3;

  static float scroll = 0, lo = 0.25f, hi = 0.7f, prog = 0.6f;
  static int tab = 1; static bool cb = false, dd = false, td = false; static std::string note = "Hello\nMulti-line text area with word wrapping. The quick brown fox jumps over the lazy dog. Привіт, світе!\n\nThird paragraph."; static Date date{2026, 12, 11}, d2{2026, 12, 14}, d3{2026, 12, 20}; static int hh = 14, mm = 35;
Element pageBars(App&) {

    auto& T = theme().type; auto& c = theme().colors;
    auto sec = [&](const char* t) { return Text(t, T.titleMedium, c.primary).padding(Insets{16, 12, 0, 0}); };
    return Box({Scroll(Column({
      TopAppBar({"Small", "", BarKind::Small, "arrow_back", [] {}, {{"search", [] {}}, {"more_vert", [] {}}}, 0}),
      TopAppBar({"Center-aligned", "", BarKind::CenterAligned, "menu", [] {}, {{"favorite", [] {}}}, 0}),
      TopAppBar({"Medium expanded", "", BarKind::Medium, "arrow_back", [] {}, {{"search", [] {}}}, 0}),
      TopAppBar({"Large expanded", "", BarKind::Large, "arrow_back", [] {}, {{"search", [] {}}}, 0}),
      TopAppBar({"Large half collapsed", "", BarKind::Large, "arrow_back", [] {}, {{"search", [] {}}}, 44}),
      sec("Toolbars"),
      Row({FloatingToolbar({IconButton("edit", [] {}), IconButton("share", [] {}), IconButton("delete", [] {}), IconButton("more_vert", [] {})}),
           FloatingToolbar({IconButton("edit", [] {}), IconButton("share", [] {})}, true),
           FloatingToolbar({IconButton("format_bold", [] {}), IconButton("format_italic", [] {}), IconButton("link", [] {})}, false, true)}, 16, Align::Start).padding(16),
      DockedToolbar({IconButton("home", [] {}), IconButton("search", [] {}), IconButton("settings", [] {})}),
      BottomAppBar({{"menu", [] {}}, {"search", [] {}}, {"favorite", [] {}}}, Fab("add", [] {}, FabSize::Medium)),
      sec("Range slider, tri-state checkbox, scrollable tabs"),
      RangeSlider(lo, hi, [](float a, float b) { lo = a; hi = b; }).padding(16),
      RangeSlider(lo, hi, [](float a, float b) { lo = a; hi = b; }, 0, 1, 10, BtnSize::M).padding(16),
      Row({TriStateCheckbox(cb, true, [](bool v) { cb = v; }), TriStateCheckbox(true, false, [](bool) {}), Text("indeterminate / checked")}, 8).padding(16),
      ScrollableTabs({{"Overview", ""}, {"Specifications", ""}, {"Reviews", ""}, {"Related products", ""}, {"Support", ""}, {"Warranty", ""}, {"Community", ""}}, tab, [](int i) { tab = i; }),
      sec("Text area"),
      TextArea(note, [](const std::string& v) { note = v; }, "Notes", 5).width(420).padding(16),
      sec("Pickers and carousel"),
      Carousel({{"", "Mountains", "Hero image", Color::hex(0x6750A4)}, {"", "Forest", "Green", Color::hex(0x386A20)}, {"", "Ocean", "Blue", Color::hex(0x00639B)}, {"", "Desert", "Warm", Color::hex(0x8F4C00)}, {"", "Night", "Dark", Color::hex(0x3F3F50)}}, CarouselKind::MultiBrowse, 200).padding(16),
      Row({DatePicker(date, [](Date d) { date = d; }).width(360).height(400), DateRangePicker(d2, d3, [](Date a, Date b) { d2 = a; d3 = b; }).width(360).height(400)}, 16).padding(16),
      Row({TimePicker(hh, mm, [](int h, int m) { hh = h; mm = m; }).width(328).height(376), TimePicker(hh, mm, [](int h, int m) { hh = h; mm = m; }, true).width(328).height(376)}, 16).padding(16),
      Row({Button("Date dialog", [] { dd = true; }), Button("Time dialog", [] { td = true; })}, 8).padding(16),
      sec("Progress and loading"),
      Row({LinearProgress(prog, true).width(240), LinearProgress(-1, true).width(240), CircularProgress(-1, true), CircularProgress(0.7f, false)}, 24).padding(16),
      Row({LoadingIndicator(false, 48), LoadingIndicator(true, 48), LoadingIndicator(true, 96)}, 24).padding(16),
    }, 0)).fill(),
      DatePickerDialog(dd, date, [](Date d) { date = d; }, [] { dd = false; }, [](Date) { dd = false; }),
      TimePickerDialog(td, hh, mm, [](int h, int m) { hh = h; mm = m; }, [] { td = false; }, [](int, int) { td = false; }),
    });
  
}
#ifndef M3_NO_MAIN
int main() {
  AppConfig cfg; cfg.title = "bars"; cfg.width = 900; cfg.height = 900;
  App app(cfg);
  app.scriptHook = [](const std::string& c, std::istream& in) { if (c == "scrollto") in >> scroll; if (c == "open") { std::string w; in >> w; if (w == "dd") dd = true; if (w == "td") td = true; } };
  app.run([](App& a) { return pageBars(a); });
}
#endif
