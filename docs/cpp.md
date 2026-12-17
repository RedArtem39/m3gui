# m3gui на C++

## Модель

`App::run(view)` вызывает `view` на каждой перерисовке. `view` возвращает дерево `Element`; фреймворк
накладывает его на постоянные виджеты, поэтому анимации, фокус и курсор переживают перестроение.
Состояние храните у себя, меняйте в обработчиках.

Подключение из своего проекта:

```cmake
set(M3_BUILD_EXAMPLES OFF)
add_subdirectory(path/to/m3gui m3gui EXCLUDE_FROM_ALL)
target_link_libraries(myapp PRIVATE m3gui)
```

## Заголовки

| Заголовок | Содержимое |
|---|---|
| `core/app.hpp` | `App`, `AppConfig` (title, appId, width, height), `wake()`, буфер обмена |
| `m3/layout.hpp` | `Column`, `Row`, `Box`, `Scroll`, `HScroll`, `Spacer` |
| `m3/components.hpp` | `Text`, `Icon`, кнопки, switch/checkbox/radio, `Surface`, `ShapedSurface`, `Card` |
| `m3/components2.hpp`, `components3.hpp` | FAB, слайдеры, прогресс, чипы, табы, навигация |
| `m3/textfield.hpp`, `textarea.hpp` | поля ввода |
| `m3/overlays.hpp`, `overlays2.hpp` | диалоги, меню, шторки, снекбар, тултипы, поиск, dropdown, drawer |
| `m3/basic.hpp` | списки, аватары, бейджи, картинки, `LazyList`, `LazyGrid` |
| `m3/bars.hpp`, `pickers.hpp` | app bar, тулбары, range slider, loading, дата, время, карусель |
| `m3/containers.hpp` | splitter, grid, wrap, таблица, дерево, аккордеон, title bar |
| `m3/shapes.hpp` | `ShapeBox`, `materialShapePath` |
| `platform/platform.hpp` | `plat::openUrl` |

## Правила

- Один ввод за перестроение: если клик или клавиша изменили состояние, следующее событие получит
  уже обновлённые виджеты.
- Из чужого потока можно звать только `App::wake()`. Данные защищайте сами.
- Свой виджет: наследуйте `Widget`, реализуйте `onMeasure`, `paint`, `setProps(const Props&)`
  и создавайте через `makeElement<W>(props)`.

## Фигуры и морфинг
`m3/shapes.hpp`: все 35 `MaterialShapes`, `materialShapePath(shape, rect)`, `materialMorphPath(from, to, t, rect)` (порт `Morph` из
graphics-shapes), `LoadingIndicator(contained, size, progress)`. Эмодзи рисуются цветными, если стоит Noto Color Emoji.

## Pull-to-refresh
`m3/refresh.hpp`: `PullToRefresh(refreshing, onRefresh, list)`.
