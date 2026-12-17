# m3gui

GUI-фреймворк с компонентами **Material 3 Expressive**. Ядро на C++20 без тулкитов: своё окно,
свой 2D-растеризатор, текст через FreeType + HarfBuzz. Есть безопасный API для Rust.

![Фигуры Material](docs/img/shapes.png)

| Платформа | Состояние |
|---|---|
| Linux, Wayland | работает |
| Windows 11 | бэкенд написан (`src/platform/win32.cpp`), **ни разу не собирался** |
| Linux, X11 | нет |

## Зависимости

CMake 3.16+, компилятор C++20, pkg-config, FreeType, HarfBuzz; на Linux ещё wayland-client,
wayland-cursor, wayland-protocols, xkbcommon. Шрифты лежат в `assets/fonts`.

Arch: `sudo pacman -S --needed cmake ninja freetype2 harfbuzz wayland wayland-protocols libxkbcommon`

## Быстрый старт: Rust

```toml
[dependencies]
m3gui = { git = "https://github.com/RedArtem39/m3gui" }
```

```rust
use m3gui::*;

#[derive(Clone)]
enum Msg { Plus }

fn main() {
    App::new(0u32).title("Counter").run(
        |count, Msg::Plus, _| *count += 1,
        |count, _| col![
            text(format!("Нажато {count} раз")).headline_small(),
            button("Нажми").on_press(Msg::Plus),
        ]
        .padding(24.0),
    );
}
```

`cargo run --release --example counter` (также `todo`, `kitchen`, `stress`). Подробно: [docs/rust.md](docs/rust.md).

## Быстрый старт: C++

```cpp
#include "core/app.hpp"
#include "m3/components.hpp"
using namespace m3;

int main() {
  int count = 0;
  App app({"Counter"});
  app.run([&](App&) {
    return Column({Text("Нажато " + std::to_string(count) + " раз", theme().type.headlineSmall),
                   Button("Нажми", [&] { count++; })}, 12).padding(24);
  });
}
```

`cmake -S . -B build && cmake --build build`, примеры в `examples/` (`./build/showcase`). Подробно: [docs/cpp.md](docs/cpp.md).

## Структура

```
src/gfx        растеризатор, градиенты, блюр, PNG
src/core       App, дерево виджетов, холст, шрифты, анимации
src/platform   окно и ввод (Wayland, Win32)
src/m3         компоненты Material 3
src/capi       C ABI для других языков
rust/          крейт (Cargo.toml в корне) и примеры
examples/      примеры на C++
```

## Известные ограничения

- Цветные эмодзи требуют установленного Noto Color Emoji или Twemoji.
- Нет раскладки справа налево (bidi) в редакторах и переносе строк.
- Нет поддержки экранных дикторов (accessibility).
- Из картинок только PNG.
- Рендер на процессоре: тысячи одновременно видимых виджетов дают около 30 кадров/с на старом ноутбуке.

## Лицензия

Apache 2.0, см. [LICENSE](LICENSE). Сторонние части и шрифты: [NOTICE](NOTICE).
