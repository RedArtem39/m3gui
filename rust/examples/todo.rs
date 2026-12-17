use m3gui::*;
use std::rc::Rc;

#[derive(Default)]
struct State {
    draft: String,
    items: Vec<(u64, String, bool)>,
    next: u64,
    filter: usize,
}

#[derive(Clone)]
enum Msg {
    Draft(String),
    Add,
    Toggle(u64, bool),
    Remove(u64),
    Filter(usize),
    ClearDone,
}

fn update(s: &mut State, m: Msg, _: &Ctx<Msg>) {
    match m {
        Msg::Draft(v) => s.draft = v,
        Msg::Add => {
            let t = s.draft.trim().to_string();
            if !t.is_empty() {
                s.next += 1;
                s.items.push((s.next, t, false));
                s.draft.clear();
            }
        }
        Msg::Toggle(id, v) => {
            if let Some(i) = s.items.iter_mut().find(|i| i.0 == id) {
                i.2 = v;
            }
        }
        Msg::Remove(id) => s.items.retain(|i| i.0 != id),
        Msg::Filter(f) => s.filter = f,
        Msg::ClearDone => s.items.retain(|i| !i.2),
    }
}

fn view(s: &State, ctx: &Ctx<Msg>) -> Element<Msg> {
    let shown: Rc<Vec<(u64, String, bool)>> = Rc::new(
        s.items.iter().filter(|i| match s.filter {
            1 => !i.2,
            2 => i.2,
            _ => true,
        }).cloned().collect(),
    );
    let n = shown.len();
    let muted = ctx.color(Role::OnSurfaceVariant);
    let list: Element<Msg> = if n == 0 {
        center(text("Nothing here yet").color(muted)).fill_width().flex(1.0)
    } else {
        lazy_list(n, 58.0, move |i| {
            let (id, ref title, done) = shown[i];
            surface(
                row![
                    checkbox(done, move |v| Msg::Toggle(id, v)),
                    text(title.clone()).color(if done { muted } else { Color::DEFAULT }).flex(1.0),
                    icon_button("delete").on_press(Msg::Remove(id)),
                ]
                .spacing(8.0)
                .pad(8.0, 8.0, 8.0, 8.0)
                .fill_width(),
            )
            .corners(group_corners(i, n))
            .pad(0.0, 1.0, 0.0, 1.0)
            .key(id.to_string())
        })
        .flex(1.0)
    };
    col![
        text("Todo").headline_medium().emphasized(),
        row![
            text_field("New task", &s.draft).on_input(Msg::Draft).on_submit(Msg::Add).flex(1.0),
            button("Add").icon("add").on_press(Msg::Add),
        ]
        .spacing(8.0)
        .fill_width(),
        tabs(&[("All", ""), ("Active", ""), ("Done", "")], s.filter, Msg::Filter).fill_width(),
        list,
        row![
            text(format!("{} left", s.items.iter().filter(|i| !i.2).count())).color(muted).flex(1.0),
            button("Clear done").text_style().on_press(Msg::ClearDone),
        ]
        .fill_width(),
    ]
    .spacing(12.0)
    .padding(20.0)
    .fill()
}

fn main() {
    App::new(State::default()).title("Todo").app_id("m3gui-todo").window(520, 720).run(update, view);
}
