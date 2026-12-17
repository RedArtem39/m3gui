use m3gui::*;

#[derive(Clone)]
enum Msg {
    Add(i32),
}

fn main() {
    App::new(0i32).title("Counter").window(420, 320).run(
        |count, Msg::Add(n), _| *count += n,
        |count, _| {
            center(
                col![
                    text(format!("{count}")).display_large(),
                    row![button("-1").tonal().on_press(Msg::Add(-1)), button("+1").icon("add").on_press(Msg::Add(1))].spacing(8.0),
                ]
                .spacing(16.0)
                .cross(Align::Center),
            )
            .fill()
        },
    );
}
