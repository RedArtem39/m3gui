#pragma once

namespace m3 {

// Platform-independent keyboard events (every platform backend maps into these).
enum class Key { Other, Left, Right, Up, Down, Home, End, Backspace, Delete, Enter, Escape, Tab, Space,
                 A, C, V, X, Y, Z,
                 B, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, W,
                 N0, N1, N2, N3, N4, N5, N6, N7, N8, N9,
                 F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
                 PageUp, PageDown, Insert, Plus, Minus };
// maps ASCII letters/digits onto the enum above (0 → Key::Other)
inline Key keyFromChar(char c) {
  static const Key L[26] = {Key::A,Key::B,Key::C,Key::D,Key::E,Key::F,Key::G,Key::H,Key::I,Key::J,Key::K,Key::L,Key::M,
    Key::N,Key::O,Key::P,Key::Q,Key::R,Key::S,Key::T,Key::U,Key::V,Key::W,Key::X,Key::Y,Key::Z};
  if (c >= 'a' && c <= 'z') return L[c - 'a'];
  if (c >= 'A' && c <= 'Z') return L[c - 'A'];
  if (c >= '0' && c <= '9') return (Key)((int)Key::N0 + (c - '0'));
  return Key::Other;
}
struct KeyEvent {
  Key key = Key::Other;
  bool ctrl = false, shift = false, alt = false, repeat = false;
};

}  // namespace m3
