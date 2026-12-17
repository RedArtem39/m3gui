# m3gui для Rust

## Как устроено

Три вещи: **состояние** (ваша структура), **сообщения** (ваш enum) и две функции.

- `view(&state, &ctx) -> Element<Msg>` описывает экран по состоянию. Вызывается на каждой перерисовке,
  поэтому должна быть дешёвой и без побочных эффектов.
- `update(&mut state, msg, &ctx)` меняет состояние, когда виджет прислал сообщение.

Фреймворк сам сравнивает новое дерево со старым и сохраняет у виджетов анимации, фокус, курсор и прокрутку.

```rust
App::new(State::default())
    .title("Заголовок")
    .app_id("my-app")          // Wayland app_id: по нему работают правила композитора и ярлыки
    .window(520, 720)          // стартовый размер; тайлинговый композитор может его не учесть
    .run(update, view);
```

`Msg` должен быть `Clone + 'static`. Своих `Rc<RefCell<…>>` и `unsafe` не нужно.

## Раскладка

| Функция | Что делает |
|---|---|
| `col![..]`, `column(vec)` | вертикально; `.spacing()`, `.cross(Align)`, `.arrange(Arrange)`, `.push()` |
| `row![..]`, `row(vec)` | горизонтально, те же методы |
| `stack![..]`, `aligned(vec, h, v)`, `center(e)` | друг поверх друга; сюда же кладут оверлеи |
| `scroll(e)`, `hscroll(e)` | прокрутка |
| `lazy_list(n, высота_строки, \|i\| …)` | виртуализированный список, проверен на миллионе строк |
| `wrap`, `grid`, `spacer`, `filler`, `expandable` | перенос, сетка, отступы, раскрывающийся блок |

Модификаторы есть у всего: `padding`, `pad`, `width`, `height`, `size`, `fill_width`, `fill_height`, `fill`,
`flex`, `align`, `key`.

> Сначала методы самого виджета (`.tonal()`, `.icon()`), потом модификаторы раскладки:
> модификатор превращает построитель в готовый `Element`.

`column!` занят стандартной библиотекой, поэтому макрос называется `col!`.

В `lazy_list` замыкание должно владеть тем, что захватывает (`'static`): большие данные передавайте через `Rc`.
Если строки добавляются, удаляются или меняются местами, задайте им `.key(id)`.

## Виджеты

- **Текст и графика:** `text` (стили `headline_medium()` и т. д., `emphasized()`, `color()`, `centered()`),
  `icon` (имена [Material Symbols](https://fonts.google.com/icons)), `image` (PNG), `shape` (все 35 фигур `MaterialShapes`), `avatar`,
  `divider`, `badged`, `list_item`, `list_subheader`.
- **Кнопки:** `button`, `toggle_button`, `icon_button`, `button_group`, `connected_group`, `split_button`, `fab`,
  `extended_fab`. Построитель завершается `.on_press(msg)` или `.on_toggle(|v| msg)`.
- **Выбор:** `switch`, `checkbox`, `tristate_checkbox`, `radio`, `slider`, `range_slider`, `assist_chip`,
  `filter_chip`, `input_chip`, `suggestion_chip`, `dropdown`, `tabs`, `scrollable_tabs`.
- **Навигация:** `navigation_bar`, `navigation_rail`, `top_app_bar`.
- **Ввод:** `text_field`, `text_area`. Поле **управляемое**: сохраняйте строку из `.on_input`, иначе она не изменится.
- **Прогресс:** `linear_progress`, `circular_progress`, `loading_indicator`.
- **Поверхности:** `surface` (`.color()`, `.corner()`, `.corners()`, `.on_press()`), `group_corners`, `card`, `clickable_card`.
- **Дата и время:** `date_picker`, `time_picker`.

## Оверлеи

Кладутся в `stack!` рядом с содержимым и включаются флагом из состояния:

```rust
stack![
    page,
    alert_dialog(s.confirm, "Удалить?", "Это необратимо.", "Удалить", Msg::Delete, "Отмена", Msg::Cancel),
    snackbar(s.saved, "Сохранено", None, Msg::HideSnack),
]
```

Есть `dialog`, `alert_dialog`, `bottom_sheet`, `snackbar`, `modal_drawer`, `side_sheet`.
`menu` и `tooltip` привязываются к родителю: `stack![button("Меню").on_press(..), menu(..)]`.

## Тема

```rust
ctx.set_dark(true);                               // базовая светлая/тёмная схема
ctx.set_color(Role::Primary, Color::rgb(0x755B00)); // свой цвет поверх неё
let c = ctx.color(Role::OnSurfaceVariant);
```

`set_dark` сбрасывает свои цвета: вызывайте `set_color` после него. За темой системы фреймворк не следит.

## Своя отрисовка

```rust
canvas(160.0, move |p, w, h| {
    p.rect(0.0, 0.0, w, h, 16.0, bg);
    p.line(&points, 3.0, ink);
})
.on_pointer(|kind, x, y| Msg::Draw(kind, x, y))
```

У `Painter` есть `rect`, `circle`, `line`, `polygon`, `arc`, `shape`, `text`, `text_width`.

## Фоновые потоки

```rust
let tx = ctx.sender();                 // Send + Clone
std::thread::spawn(move || {
    let data = load();
    tx.send(Msg::Loaded(data));        // будит окно; false, если оно уже закрыто
});
```

Запускать потоки из `update` или из `App::on_start(start, update, view)`. Блокирующие операции
в `update`/`view` замораживают окно.

## Ошибки и паники

- Паника в `update` или `view` закрывает окно и пробрасывается из `run`.
- Паника в замыканиях `lazy_list`, `canvas` и обработчиках завершает процесс (через C++ её пробросить нельзя).
- Нет оконной системы: процесс завершается с сообщением.
- Одно приложение на поток.

## Проверка без рук

Переменная `M3_SCRIPT` проигрывает ввод и снимает окно:

```sh
M3_SCRIPT="wait 10;click 100 40;text Привет;key enter;wait 10;shot /tmp/a.png;quit" cargo run --release --example todo
```

Команды: `wait N` (кадры), `move x y`, `click x y`, `rclick x y`, `down`, `up`, `scroll dy`,
`key имя [ctrl] [shift]`, `text строка`, `shot файл.png`, `quit`. Свои команды: `App::on_script`.
`M3_SCALE=1.5` меняет масштаб, `M3_PROF=1` печатает время кадра.

## Таблица, дерево и прочее
`table(&columns, rows, |row, col| ..)` (строки строятся только видимые), `tree(&nodes, &expanded, selected, ..)`, `accordion`,
`search_bar`, `carousel`, `floating_toolbar`, `docked_toolbar`, `bottom_app_bar`, `loading_progress`. Пример: вкладка Data в `kitchen`.

## Pull-to-refresh
`pull_to_refresh(refreshing, Msg::Refresh, list)`.
