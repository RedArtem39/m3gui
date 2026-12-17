#pragma once

namespace m3 {

// Platform-independent keyboard events (every platform backend maps into these).
enum class Key { Other, Left, Right, Up, Down, Home, End, Backspace, Delete, Enter, Escape, Tab, Space,
                 A, C, V, X, Y, Z };
struct KeyEvent {
  Key key = Key::Other;
  bool ctrl = false, shift = false, alt = false, repeat = false;
};

}  // namespace m3
