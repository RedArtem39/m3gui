//! Torture test: huge lists, deep trees, hostile strings, churning structure, cross-thread messages.
//! Drive it with `M3_SCRIPT="wait 5;mode 1;..."`; `STRESS_REPORT=1` prints counters on exit.
use m3gui::*;
use std::rc::Rc;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;

struct State {
    mode: usize,
    frame: u64,
    text: String,
    received: usize,
    flood_started: bool,
}

#[derive(Clone)]
enum Msg {
    Mode(usize),
    Text(String),
    Tick(#[allow(dead_code)] usize),
    Flood,
    Panic,
    Quit,
    Nop,
}

static DROPPED: AtomicUsize = AtomicUsize::new(0);
struct CountDrop(#[allow(dead_code)] Arc<()>);
impl Drop for CountDrop {
    fn drop(&mut self) {
        DROPPED.fetch_add(1, Ordering::Relaxed);
    }
}

fn update(s: &mut State, m: Msg, ctx: &Ctx<Msg>) {
    s.frame += 1;
    match m {
        Msg::Mode(v) => s.mode = v,
        Msg::Text(t) => s.text = t,
        Msg::Tick(_) => s.received += 1,
        Msg::Flood => {
            if !s.flood_started {
                s.flood_started = true;
                for t in 0..4 {
                    let tx = ctx.sender();
                    std::thread::spawn(move || {
                        for i in 0..25_000 {
                            if !tx.send(Msg::Tick(t * i)) {
                                break;
                            }
                        }
                    });
                }
            }
        }
        Msg::Panic => panic!("deliberate panic from update"),
        Msg::Quit => ctx.quit(),
        Msg::Nop => {}
    }
}

fn deep(n: usize) -> Element<Msg> {
    if n == 0 {
        text("bottom").into()
    } else {
        col![deep(n - 1)].pad(1.0, 0.0, 0.0, 0.0)
    }
}

fn hostile() -> Vec<String> {
    vec![
        String::new(),
        "a".repeat(5000),
        "word ".repeat(2000),
        "Привіт, світ! Ґ є ї ’ «лапки» — тире".into(),
        "emoji 😀🎉 👨‍👩‍👧 flags 🇺🇦".into(),
        "RTL עברית العربية mixed".into(),
        "CJK 漢字かなカナ한글".into(),
        "zalgo Z̸̧͎a̵̢l̷g̶o̴".into(),
        "tabs\there\r\nand newlines\n\n\nend".into(),
        "nul\0inside".into(),
        "\u{202e}reversed\u{202c} \u{feff}bom \u{200b}zwsp".into(),
    ]
}

fn view(s: &State, _: &Ctx<Msg>) -> Element<Msg> {
    let body: Element<Msg> = match s.mode {
        // 1: a million rows, closures with owned data
        1 => {
            let guard = Rc::new(CountDrop(Arc::new(())));
            lazy_list(1_000_000, 40.0, move |i| {
                let _keep = guard.clone();
                button(format!("row {i}")).tonal().on_press(Msg::Nop)
            })
            .fill()
        }
        // 2: hostile strings everywhere
        2 => {
            let mut v: Vec<Element<Msg>> = Vec::new();
            for h in hostile() {
                v.push(text(h.clone()).into());
                v.push(button(h.clone()).on_press(Msg::Nop));
                v.push(filter_chip(&h, true, |_| Msg::Nop));
                v.push(text_field(&h, &h).on_input(Msg::Text).width(300.0));
            }
            scroll(column(v).spacing(4.0).fill_width()).fill()
        }
        // 3: deep nesting
        3 => scroll(deep(400)).fill(),
        // 4: thousands of live widgets
        4 => scroll(wrap(4.0, (0..5000).map(|i| switch(i % 2 == 0, |_| Msg::Nop)).collect())).fill(),
        // 5: tree shape changes every frame
        5 => {
            let k = (s.frame % 7) as usize;
            let v: Vec<Element<Msg>> = (0..50)
                .map(|i| match (i + k) % 5 {
                    0 => button("b").on_press(Msg::Nop),
                    1 => text("t").into(),
                    2 => checkbox(true, |_| Msg::Nop),
                    3 => text_field("f", &s.text).on_input(Msg::Text).width(120.0),
                    _ => linear_progress(None, true).width(80.0),
                })
                .collect();
            stack![wrap(4.0, v), dialog(k == 3, Msg::Nop, text("flash")), bottom_sheet(k == 5, Msg::Nop, text("sheet"))]
        }
        // 6: degenerate arguments
        6 => col![
            slider(f32::NAN, 0.0..=1.0, 0, |_| Msg::Nop),
            slider(5.0, 1.0..=1.0, 0, |_| Msg::Nop),
            range_slider((9.0, -9.0), 0.0..=1.0, 3, |_, _| Msg::Nop),
            linear_progress(Some(f32::INFINITY), true),
            circular_progress(Some(f32::NAN), true),
            spacer(-100.0, -100.0),
            text("negative padding").padding(-500.0),
            text("huge").width(1e9),
            text("zero").width(0.0),
            grid(0, 1.0, vec![text("grid0").into()]),
            lazy_list(10, 0.0, |_| text("x").into()).height(50.0),
            lazy_list(0, 40.0, |_| text("x").into()).height(20.0),
            tabs(&[], 3, |_| Msg::Nop),
            navigation_bar(&[], 0, |_| Msg::Nop),
            dropdown("d", "v", &[], true, |_| Msg::Nop, |_| Msg::Nop),
            canvas(1e7, |p, w, h| {
                p.rect(f32::NAN, 0.0, w, h, -5.0, Color::rgb(0xff0000));
                p.circle(10.0, 10.0, -3.0, Color::rgb(0xff0000));
                p.line(&[(0.0, 0.0), (f32::INFINITY, 10.0)], 1e6, Color::rgb(0x00ff00));
                p.polygon(&[], Color::rgb(0x00ff00));
                p.arc(5.0, 5.0, 1e9, 0.0, 1e9, 2.0, Color::rgb(0x0000ff));
                p.shape(Shape::Burst, 0.0, 0.0, 1e8, 1e8, Color::rgb(0x0000ff));
                p.text("x", 1e12, -1e12, 1e5, -1.0, Color::rgb(0));
            }),
            date_picker(Date { year: 0, month: 99, day: 99 }, |_| Msg::Nop),
            time_picker(99, 99, false, |_, _| Msg::Nop),
            image("/nonexistent.png", Fit::Cover, 8.0).size(40.0, 40.0),
            image("/etc/hostname", Fit::Cover, 8.0).size(40.0, 40.0),
        ]
        .fill(),
        _ => center(text(format!("received {}", s.received)).headline_medium()).fill(),
    };
    body
}

fn main() {
    let state = State { mode: 0, frame: 0, text: String::new(), received: 0, flood_started: false };
    App::new(state)
        .title("m3gui stress")
        .window(800, 700)
        .on_script(|cmd, arg| match cmd {
            "mode" => arg.parse().ok().map(Msg::Mode),
            "flood" => Some(Msg::Flood),
            "boom" => Some(Msg::Panic),
            "bye" => Some(Msg::Quit),
            "report" => {
                eprintln!("report: dropped={}", DROPPED.load(Ordering::Relaxed));
                None
            }
            _ => None,
        })
        .run(
            |s, m, c| {
                update(s, m, c);
                if s.received == 100_000 {
                    eprintln!("flood: all 100000 messages received");
                    s.received += 1;
                }
            },
            view,
        );
}
