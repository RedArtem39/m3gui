# m3ml — declarative UI language for m3gui

`m3ml` is a QML-like language (not file-compatible with Qt) that runs on m3gui with its own
JavaScript engine, **m3js** (`src/js`, no dependencies). Build: `cmake --build build --target m3ml-run`,
run: `./build/m3ml examples/ml/todo.m3ml`.

```qml
Window {
    id: win
    title: "Counter"; width: 420; height: 360
    property int count: 0

    Column {
        anchors.centerIn: parent
        spacing: 16
        Text { text: "Clicked " + win.count + " times"; font.pixelSize: 24 }
        Button { text: "Add"; onClicked: win.count++ }
    }
}
```

## Language
- Objects `Type { ... }`, `id:`, property bindings (re-evaluated when anything they read changes),
  `onFoo:` handlers (expression or block), `property type name: value`, `readonly`, `default`, `property alias`,
  `signal`, `function`, `enum`, inline `component Name: Type {}`, `Behavior on x {}`, grouped (`anchors { }`) and dotted
  (`Layout.fillWidth`, `Component.onCompleted`) properties, `xChanged` signals.
- Your own types: `Foo.m3ml` (or `Foo.qml`) next to the document is available as `Foo {}`.
- JS (m3js): ES2022-ish — let/const, arrow functions, classes (private fields, static blocks), destructuring,
  spread, template/tagged literals, optional chaining, `??`, regex (lookbehind, named groups, `u`/`y`/`s` flags),
  Map/Set, JSON, Date, Reflect, Symbol, getters/setters. **Not supported:** generators, async/await, Promise,
  Proxy, modules.

## Types
Items: Item, Rectangle, Text/Label, Image, Icon, Row, Column, Grid, Flow, RowLayout, ColumnLayout, GridLayout, StackLayout,
Flickable/ScrollView, Repeater, Loader, ListView (virtualized: only visible delegates exist), GridView, MouseArea
(hover, press, click, drag, wheel), Window.
Controls (Material 3): Button, ToolButton, CheckBox, Switch, RadioButton, Slider, ProgressBar, BusyIndicator, TextField,
TextArea, Card, Divider, ComboBox, TabBar/TabButton, SpinBox, Chip, Fab, Menu/MenuItem/MenuSeparator, Dialog
(`standardButtons: Dialog.Ok | Dialog.Cancel`), Drawer, Popup, Snackbar.
Overlays (Menu, Dialog, Popup, Drawer, Snackbar) can be declared inside any item, `visible`/`opened` + `open()`/`close()`.
Non-visual: Timer, ListModel/ListElement, Connections, Component, plus globals `Qt.*` (rgba, lighter, darker,
formatDateTime, quit, openUrlExternally, createComponent, callLater…), `Easing` (31 curves), `Animation.Infinite`,
`setTimeout/setInterval`, `console`.

States and animations: `states: [State { name; when; PropertyChanges { target; x: 10 } }]`, `transitions: [Transition
{ from; to; reversible; NumberAnimation / ColorAnimation … }]`, `Behavior on x`, standalone NumberAnimation,
ColorAnimation, SpringAnimation, PauseAnimation, PropertyAction, SequentialAnimation, ParallelAnimation (`running`,
`loops`, `start()/stop()/restart()`, `finished`), and `NumberAnimation on x { }`. Animations in a Transition run in
parallel (sequencing inside a Transition is not honoured).

Anchors (`left/right/top/bottom/horizontalCenter/verticalCenter/fill/centerIn` + margins) and `Layout.*`
(fillWidth/Height, preferred/min/max sizes, alignment, margins) are supported. Colors: `#rgb`, `#rrggbb`,
`#aarrggbb`, CSS names, `rgb()/rgba()`, and Material 3 role names (`"primary"`, `"surfaceContainer"`, …).

## Known gaps
Rotation/scale transforms, Canvas/shaders/paths/gradients, drag-and-drop, DatePicker/TimePicker
bindings, `ScriptAction`, `fetch`/XHR and file access, Promise/async, ListView header/footer/sections, delegates of
variable height are measured once on creation, Qt modules beyond QtQuick-like basics.

## Quality
The test suite for the JS engine is `tests/js/basic.js`. Both engines were run under AddressSanitizer + UBSan,
including a mode that collects garbage every frame (`M3ML_GC_STRESS=1`), with no findings on the examples.

## Keyboard

```qml
Shortcut { sequence: "Ctrl+S"; onActivated: save() }       // also `sequences: ["F5", "Ctrl+R"]`, `enabled`
Item { focus: true
       Keys.onPressed: (event) => { if (event.key === Qt.Key_Q) event.accepted = true }
       Keys.onReturnPressed: submit() }                      // Escape/Tab/arrows/Space/Delete/Backspace/PageUp/PageDown too
```

`Keys.*` fire on the item with `focus: true` and on the window; `Shortcut` is global. Both run only for keys the
focused widget (e.g. a TextField) did not consume. `event` has `key`, `ctrl`, `shift`, `alt`, `modifiers`, `accepted`
(generic `onPressed` must set it; specific handlers are accepted automatically). `Qt.Key_*` covers A–Z, 0–9, F1–F12 and the usual navigation keys.
Expression handlers that evaluate to a function (`onFoo: (a) => {…}`) are now called with the signal arguments.

## Hot reload

`m3ml --watch app.m3ml` reloads the UI when the file (or any component file it imported) changes. Runtime state
is reset on reload; if the new source fails to parse, the previous UI stays and the error goes to stderr.
Scripts can use `pause <seconds>` for real-time waits (`wait` counts frames).
