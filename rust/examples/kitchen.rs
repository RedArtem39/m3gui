//! Every widget of the Rust API on one scrolling page per tab.
use m3gui::*;

struct State {
    tab: usize,
    count: u32,
    on: bool,
    check: bool,
    radio: usize,
    slider: f32,
    range: (f32, f32),
    chip: bool,
    name: String,
    pass: String,
    note: String,
    drop_open: bool,
    fruit: usize,
    dialog: bool,
    alert: bool,
    sheet: bool,
    snack: bool,
    menu: bool,
    drawer: bool,
    side: bool,
    expanded: bool,
    date: Date,
    time: (u32, u32),
    dots: Vec<(f32, f32)>,
    log: String,
    expanded_nodes: Vec<i32>,
    node: Option<i32>,
    row: Option<usize>,
    sort: (usize, bool),
    acc: bool,
    query: String,
}

#[derive(Clone)]
enum Msg {
    Tab(usize),
    Click,
    On(bool),
    Check(bool),
    Radio(usize),
    Slider(f32),
    Range(f32, f32),
    Chip(bool),
    Name(String),
    Pass(String),
    Note(String),
    DropOpen(bool),
    Fruit(usize),
    Dialog(bool),
    Alert(bool),
    Sheet(bool),
    Snack(bool),
    Menu(bool),
    Drawer(bool),
    Side(bool),
    Expand,
    Date(Date),
    Time(u32, u32),
    Canvas(Pointer, f32, f32),
    Log(String),
    Dark(bool),
    Node(i32),
    Toggle(i32),
    Row(usize),
    Sort(usize),
    Acc,
    Query(String),
}

const FRUITS: [&str; 3] = ["Apple", "Banana", "Cherry"];

fn update(s: &mut State, m: Msg, ctx: &Ctx<Msg>) {
    match m {
        Msg::Tab(t) => s.tab = t,
        Msg::Node(id) => s.node = Some(id),
        Msg::Toggle(id) => match s.expanded_nodes.iter().position(|&n| n == id) {
            Some(i) => drop(s.expanded_nodes.remove(i)),
            None => s.expanded_nodes.push(id),
        },
        Msg::Row(r) => s.row = Some(r),
        Msg::Sort(c) => s.sort = (c, s.sort.0 != c || !s.sort.1),
        Msg::Acc => s.acc = !s.acc,
        Msg::Query(q) => s.query = q,
        Msg::Click => s.count += 1,
        Msg::On(v) => s.on = v,
        Msg::Check(v) => s.check = v,
        Msg::Radio(i) => s.radio = i,
        Msg::Slider(v) => s.slider = v,
        Msg::Range(a, b) => s.range = (a, b),
        Msg::Chip(v) => s.chip = v,
        Msg::Name(v) => s.name = v,
        Msg::Pass(v) => s.pass = v,
        Msg::Note(v) => s.note = v,
        Msg::DropOpen(v) => s.drop_open = v,
        Msg::Fruit(i) => {
            s.fruit = i;
            s.drop_open = false;
        }
        Msg::Dialog(v) => s.dialog = v,
        Msg::Alert(v) => s.alert = v,
        Msg::Sheet(v) => s.sheet = v,
        Msg::Snack(v) => s.snack = v,
        Msg::Menu(v) => s.menu = v,
        Msg::Drawer(v) => s.drawer = v,
        Msg::Side(v) => s.side = v,
        Msg::Expand => s.expanded = !s.expanded,
        Msg::Date(d) => s.date = d,
        Msg::Time(h, m) => s.time = (h, m),
        Msg::Canvas(kind, x, y) => {
            if kind != Pointer::Up {
                s.dots.push((x, y));
            }
        }
        Msg::Log(t) => s.log = t,
        Msg::Dark(v) => ctx.set_dark(v),
    }
}

fn section(title: &str, ctx: &Ctx<Msg>) -> Element<Msg> {
    text(title).title_medium().emphasized().color(ctx.color(Role::Primary)).pad(0.0, 10.0, 0.0, 0.0)
}

fn actions(s: &State, ctx: &Ctx<Msg>) -> Vec<Element<Msg>> {
    vec![
        section("Buttons", ctx),
        wrap(8.0, vec![
            button(format!("Filled {}", s.count)).on_press(Msg::Click),
            button("Tonal").tonal().on_press(Msg::Click),
            button("Outlined").outlined().on_press(Msg::Click),
            button("Text").text_style().on_press(Msg::Click),
            button("Disabled").enabled(false).on_press(Msg::Click),
            button("Two lines").sublabel("second").button_size(Size::M).on_press(Msg::Click),
            toggle_button("Toggle", s.on).tonal().on_toggle(Msg::On),
            icon_button("favorite").tonal().on_press(Msg::Click),
            icon_button("star").on_toggle(s.on, Msg::On),
        ]),
        connected_group(vec![
            toggle_button("Day", s.radio == 0).tonal().on_toggle(|_| Msg::Radio(0)),
            toggle_button("Week", s.radio == 1).tonal().on_toggle(|_| Msg::Radio(1)),
            toggle_button("Month", s.radio == 2).tonal().on_toggle(|_| Msg::Radio(2)),
        ]),
        button_group(vec![button("One").tonal().on_press(Msg::Click), button("Two").tonal().on_press(Msg::Click)]),
        row![
            split_button("Save", "save", s.menu, Msg::Click, Msg::Menu(!s.menu)),
            fab("edit", FabSize::Medium, FabColor::Primary, Msg::Click),
            extended_fab("add", "Compose", true, Msg::Click),
        ]
        .spacing(16.0)
        .into(),
        stack![
            button("Menu").outlined().on_press(Msg::Menu(true)),
            menu(s.menu, &[MenuItem::new("Save", "save"), MenuItem::divider(), MenuItem::new("Delete", "delete")],
                |i| Msg::Log(format!("menu {i}")), Msg::Menu(false)),
        ],
        section("Selection", ctx),
        row![
            switch(s.on, Msg::On),
            checkbox(s.check, Msg::Check),
            tristate_checkbox(false, true, Msg::Check),
            radio(s.radio == 0, Msg::Radio(0)),
            radio(s.radio == 1, Msg::Radio(1)),
        ]
        .spacing(12.0)
        .into(),
        slider(s.slider, 0.0..=1.0, 0, Msg::Slider).fill_width(),
        slider(s.slider, 0.0..=1.0, 5, Msg::Slider).fill_width(),
        range_slider(s.range, 0.0..=100.0, 0, Msg::Range).fill_width(),
        wrap(8.0, vec![
            assist_chip("Assist", "event", Msg::Click),
            filter_chip("Filter", s.chip, Msg::Chip),
            input_chip("Input", "person", Msg::Click),
            suggestion_chip("Suggestion", Msg::Click),
        ]),
    ]
}

fn inputs(s: &State, ctx: &Ctx<Msg>) -> Vec<Element<Msg>> {
    vec![
        section("Text", ctx),
        text_field("Name", &s.name).leading_icon("person").on_input(Msg::Name).fill_width(),
        text_field("Password", &s.pass).password(true).supporting("at least 8 characters")
            .error(!s.pass.is_empty() && s.pass.chars().count() < 8).on_input(Msg::Pass).fill_width(),
        text_area("Note", &s.note, 4).on_input(Msg::Note).fill_width(),
        dropdown("Fruit", FRUITS[s.fruit], &FRUITS, s.drop_open, Msg::DropOpen, Msg::Fruit).width(260.0),
        section("Date and time", ctx),
        text(format!("{}-{:02}-{:02}  {:02}:{:02}", s.date.year, s.date.month, s.date.day, s.time.0, s.time.1)).into(),
        date_picker(s.date, Msg::Date),
        time_picker(s.time.0, s.time.1, true, Msg::Time),
    ]
}

fn display(s: &State, ctx: &Ctx<Msg>) -> Vec<Element<Msg>> {
    let primary = ctx.color(Role::Primary);
    let ink = ctx.color(Role::OnSurface);
    let box_color = ctx.color(Role::SurfaceContainerHigh);
    let dots = s.dots.clone();
    vec![
        section("Shapes", ctx),
        wrap(10.0, Shape::ALL.iter().map(|&sh| shape(sh, 52.0, primary, None)).collect()),
        shape(Shape::Cookie9, 88.0, primary, Some(icon("bolt", 40.0, ctx.color(Role::OnPrimary)))),
        section("Progress", ctx),
        linear_progress(Some(s.slider), true).fill_width(),
        linear_progress(None, false).fill_width(),
        row![circular_progress(Some(s.slider), true), circular_progress(None, false), loading_indicator(false, 48.0),
             loading_indicator(true, 64.0)]
        .spacing(16.0)
        .into(),
        section("Containers", ctx),
        card(CardKind::Elevated, col![text("Elevated card").title_medium(), text("Shadow level 1")].padding(16.0)),
        clickable_card(CardKind::Outlined, text("Clickable outlined card").padding(16.0), Msg::Click),
        list_item("List item").supporting("with avatar and badge").leading(avatar("AB", 40.0))
            .trailing(badged(icon("notifications", 24.0, Color::DEFAULT), Some(7))).on_press(Msg::Click).fill_width(),
        divider(),
        grid(3, 8.0, (1..=6).map(|i| surface(text(format!("cell {i}")).centered().padding(12.0)).color(box_color).into()).collect())
            .fill_width(),
        button(if s.expanded { "Collapse" } else { "Expand" }).tonal().on_press(Msg::Expand),
        expandable(s.expanded, text("Hidden content that animates in.").padding(8.0)),
        scrollable_tabs(&[("First", ""), ("Second", ""), ("Third", ""), ("Fourth", ""), ("Fifth", "")], 1, |i| Msg::Log(format!("tab {i}")))
            .fill_width(),
        section("Custom drawing (drag here)", ctx),
        canvas(140.0, move |p, w, h| {
            p.rect(0.0, 0.0, w, h, 16.0, box_color);
            p.line(&dots, 3.0, primary);
            p.circle(w - 30.0, 30.0, 14.0, primary);
            p.arc(w - 70.0, 30.0, 14.0, 0.0, 4.5, 4.0, primary);
            p.polygon(&[(20.0, h - 20.0), (60.0, h - 20.0), (40.0, h - 55.0)], primary);
            p.shape(Shape::Sunny, 80.0, h - 60.0, 44.0, 44.0, primary);
            p.text("canvas", 140.0, h - 30.0, 18.0, 600.0, ink);
        })
        .on_pointer(Msg::Canvas),
        section("Overlays", ctx),
        wrap(8.0, vec![
            button("Dialog").tonal().on_press(Msg::Dialog(true)),
            button("Alert").tonal().on_press(Msg::Alert(true)),
            button("Sheet").tonal().on_press(Msg::Sheet(true)),
            button("Snackbar").tonal().on_press(Msg::Snack(true)),
            button("Drawer").tonal().on_press(Msg::Drawer(true)),
            button("Side sheet").tonal().on_press(Msg::Side(true)),
            stack![icon_button("info").outlined().on_press(Msg::Click), tooltip("A tooltip")],
        ]),
    ]
}

fn data(s: &State) -> Vec<Element<Msg>> {
    let node = |id, depth, label: &str, icon: &str| TreeNode { id, depth, label: label.into(), icon: icon.into() };
    let mut nodes = vec![node(1, 0, "src", "folder")];
    // list every node: the tree hides the children of collapsed ones itself
    nodes.extend([node(2, 1, "lib.rs", "description"), node(3, 1, "widgets.rs", "description")]);
    let (col, asc) = s.sort;
    let columns = [table_column("Name"), table_column("Group").width(100.0), table_column("Value").width(80.0).numeric()];
    vec![
        search_bar(&s.query, "Search", Msg::Query, Msg::Log("search".into())),
        tree(&nodes, &s.expanded_nodes, s.node, Msg::Node, Msg::Toggle).height(130.0).fill_width(),
        table(&columns, 100_000, move |r, c| {
            let r = if asc { r } else { 99_999 - r };
            match c {
                0 => format!("Item {r}"),
                1 => ["Alpha", "Beta", "Gamma"][r % 3].into(),
                _ => format!("{}", r * 37 % 100),
            }
        }, s.row, Some((col, asc)), Msg::Row, Msg::Sort).height(240.0).fill_width(),
        accordion("Accordion", s.acc, Msg::Acc, text("Hidden content").padding(16.0)),
        carousel(&[("", "One", "first", 0x6750a4ff), ("", "Two", "second", 0x7d5260ff), ("", "Three", "third", 0x625b71ff)],
                 CarouselKind::MultiBrowse, 140.0, |i| Msg::Log(format!("carousel {i}"))),
        floating_toolbar(vec![icon_button("edit").on_press(Msg::Click), icon_button("share").on_press(Msg::Click)], true, false),
        loading_progress(true, 56.0, s.slider),
        bottom_app_bar(&["menu", "search"], |i| Msg::Log(format!("action {i}")), None),
    ]
}

fn view(s: &State, ctx: &Ctx<Msg>) -> Element<Msg> {
    let body = match s.tab {
        0 => actions(s, ctx),
        1 => inputs(s, ctx),
        2 => display(s, ctx),
        _ => data(s),
    };
    let page = col![
        top_app_bar("Kitchen sink", &s.log, BarKind::Small, Some(("menu", Msg::Drawer(true))),
            &[("dark_mode", Msg::Dark(!ctx.is_dark()))]).fill_width(),
        tabs(&[("Actions", "touch_app"), ("Inputs", "edit"), ("Display", "visibility"), ("Data", "table")], s.tab, Msg::Tab).fill_width(),
        scroll(column(body).spacing(12.0).padding(20.0).fill_width()).fill_width().flex(1.0),
    ]
    .fill();
    stack![
        page,
        dialog(s.dialog, Msg::Dialog(false), col![text("Custom dialog").headline_small(),
            button("Close").on_press(Msg::Dialog(false))].spacing(16.0)),
        alert_dialog(s.alert, "Discard?", "Changes will be lost.", "Discard", Msg::Alert(false), "Cancel", Msg::Alert(false)),
        bottom_sheet(s.sheet, Msg::Sheet(false), col![text("Bottom sheet").title_large(),
            button("Close").on_press(Msg::Sheet(false))].spacing(12.0)),
        snackbar(s.snack, "Saved", Some(("Undo", Msg::Click)), Msg::Snack(false)),
        modal_drawer(s.drawer, Msg::Drawer(false), col![text("Drawer").title_large(),
            button("Close").on_press(Msg::Drawer(false))].spacing(12.0).padding(20.0)),
        side_sheet(s.side, Msg::Side(false), col![text("Side sheet").title_large(),
            button("Close").on_press(Msg::Side(false))].spacing(12.0).padding(20.0)),
    ]
    .fill()
}

fn main() {
    let state = State {
        tab: 0, count: 0, on: true, check: false, radio: 0, slider: 0.4, range: (20.0, 70.0), chip: true,
        name: String::new(), pass: String::new(), note: "Multi-line\ntext".into(), drop_open: false, fruit: 1,
        dialog: false, alert: false, sheet: false, snack: false, menu: false, drawer: false, side: false,
        expanded: false, date: Date { year: 2026, month: 12, day: 17 }, time: (14, 30),
        dots: vec![(20.0, 40.0), (90.0, 70.0), (160.0, 30.0), (240.0, 80.0)], log: String::new(),
        expanded_nodes: vec![1], node: None, row: None, sort: (0, true), acc: true, query: String::new(),
    };
    App::new(state)
        .title("m3gui kitchen sink")
        .window(720, 900)
        .on_script(|cmd, arg| match cmd {
            "tab" => arg.parse().ok().map(Msg::Tab),
            "dark" => Some(Msg::Dark(arg == "1")),
            "open" => Some(match arg {
                "dialog" => Msg::Dialog(true),
                "alert" => Msg::Alert(true),
                "sheet" => Msg::Sheet(true),
                "snack" => Msg::Snack(true),
                "menu" => Msg::Menu(true),
                "drawer" => Msg::Drawer(true),
                _ => Msg::Side(true),
            }),
            _ => None,
        })
        .run(update, view);
}
