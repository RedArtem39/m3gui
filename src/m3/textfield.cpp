#include "textfield.hpp"
#include "../core/utf8.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ---------------------------------------------------------------- utf8 helpers
static bool isCont(unsigned char c) { return (c & 0xC0) == 0x80; }
static int cpCount(const std::string& s) { int n = 0; for (unsigned char c : s) if (!isCont(c)) n++; return n; }

int TextFieldW::prevCp(int i) const { return utf8::prevCluster(text_, i); }
int TextFieldW::nextCp(int i) const { return utf8::nextCluster(text_, i); }
static int cls(char c) { if (c == ' ' || c == '\t') return 0; if (std::isalnum((unsigned char)c) || (unsigned char)c >= 0x80 || c == '_') return 1; return 2; }
int TextFieldW::prevWord(int i) const {
  while (i > 0 && cls(text_[i - 1]) == 0) i--;
  if (i == 0) return 0;
  int c = cls(text_[i - 1]);
  while (i > 0 && cls(text_[i - 1]) == c) i--;
  return i;
}
int TextFieldW::nextWord(int i) const {
  int n = (int)text_.size();
  while (i < n && cls(text_[i]) == 0) i++;
  if (i >= n) return n;
  int c = cls(text_[i]);
  while (i < n && cls(text_[i]) == c) i++;
  return i;
}

// ---------------------------------------------------------------- props / geometry
void TextFieldW::setProps(const TextFieldProps& v) {
  p = v;
  text_ = v.value;   // the app owns the truth
  int n = (int)text_.size();
  caret_ = std::clamp(caret_, 0, n); anchor_ = std::clamp(anchor_, 0, n);
  while (caret_ > 0 && caret_ < n && isCont((unsigned char)text_[caret_])) caret_--;
  while (anchor_ > 0 && anchor_ < n && isCont((unsigned char)text_[anchor_])) anchor_--;
  if (!p.enabled) focused_ = false;
  if (!inited_) {
    inited_ = true;
    float_.snap(!text_.empty() ? 1.f : 0.f);
    ColorScheme& c = C();
    label_ = AnimColor(c.onSurfaceVariant, motion::defaultEffects);
    indicator_ = AnimColor(c.onSurfaceVariant, motion::defaultEffects);
    border_ = AnimColor(c.outline, motion::defaultEffects);
  }
}

Vec2 TextFieldW::onMeasure(const Constraints& c) {
  float w = c.maxW < INF ? c.maxW : 240;
  float h = 56 + (p.supporting.empty() ? 0.f : 20.f);
  return {std::max(w, c.minW), h};
}
Rect TextFieldW::container() const {
  return {bounds.x + mod.padding.l, bounds.y + mod.padding.t, bounds.w - mod.padding.horiz(), 56};
}
Rect TextFieldW::leadingRect() const { Rect c = container(); return {c.x + 12, c.y + 16, 24, 24}; }
Rect TextFieldW::trailingRect() const { Rect c = container(); return {c.right() - 12 - 24, c.y + 16, 24, 24}; }
float TextFieldW::textLeft() const { return container().x + (p.bare ? 0.f : (p.leadingIcon.empty() ? 16.f : 52.f)); }
float TextFieldW::textRight() const { return container().right() - (p.bare ? 0.f : (p.trailingIcon.empty() ? 16.f : 52.f)); }
Rect TextFieldW::imeRect() const {
  Rect c = container();
  float x = textLeft() - scrollX_;
  if (app) x += xAt(app->canvas(), caret_);
  return {x, c.y + 8, 2, 40};
}

std::string TextFieldW::display(const std::string& s) const {
  if (!p.password) return s;
  std::string out;
  for (int i = 0, n = cpCount(s); i < n; i++) out += "\xE2\x80\xA2";
  return out;
}
std::string TextFieldW::shown() const {
  return display(text_.substr(0, caret_)) + preedit_ + display(text_.substr(caret_));
}
float TextFieldW::xAt(Canvas& cv, int idx) const {
  std::string pre = display(text_.substr(0, idx));
  if (idx >= caret_ && !preedit_.empty()) pre += preedit_;
  return cv.measure(inputFont(), pre).w;
}
int TextFieldW::indexAt(Canvas& cv, float x) const {
  int best = 0; float bd = 1e9f;
  for (int i = 0;; i = nextCp(i)) {
    float d = std::fabs(xAt(cv, i) - x);
    if (d < bd) { bd = d; best = i; }
    if (i >= (int)text_.size()) break;
  }
  return best;
}

// ---------------------------------------------------------------- editing
void TextFieldW::pushUndo() {
  if (undo_.empty() || undo_.back().text != text_) undo_.push_back({text_, caret_});
  if (undo_.size() > 200) undo_.erase(undo_.begin());
  redo_.clear();
}
void TextFieldW::commit(const std::string& nt, int newCaret) {
  pushUndo();
  text_ = nt; caret_ = anchor_ = newCaret;
  blinkStart_ = now();
  if (p.onChange) p.onChange(nt);
}
void TextFieldW::insert(const std::string& s0) {
  if (p.readOnly) return;
  std::string s;
  for (char c : s0) { if (c == '\n' || c == '\r') continue; if ((unsigned char)c < 32 && c != '\t') continue; s += c; }
  if (s.empty()) return;
  int a = selStart(), b = selEnd();
  commit(text_.substr(0, a) + s + text_.substr(b), a + (int)s.size());
}
void TextFieldW::move(int to, bool extend) {
  caret_ = to;
  if (!extend) anchor_ = to;
  blinkStart_ = now();
}

void TextFieldW::onText(const std::string& s) { insert(s); }
void TextFieldW::onFocus(bool f) { focused_ = f; blinkStart_ = now(); if (!f) { preedit_.clear(); dragging_ = false; } }

bool TextFieldW::onKey(const KeyEvent& e) {
  int n = (int)text_.size();
  if (p.readOnly && (e.key == Key::Backspace || e.key == Key::Delete || e.key == Key::X || e.key == Key::V || e.key == Key::Z || e.key == Key::Y)) {
    if (e.key == Key::Backspace || e.key == Key::Delete) return true;
  }
  if (p.readOnly && e.key == Key::Enter) { if (p.onPress) p.onPress(); return true; }
  if (p.readOnly && e.key == Key::Space) { if (p.onPress) p.onPress(); return true; }
  if (p.readOnly && e.key == Key::Down) { if (p.onPress) p.onPress(); return true; }
  switch (e.key) {
    case Key::Left:
      if (hasSel() && !e.shift) move(selStart(), false);
      else move(e.ctrl ? prevWord(caret_) : prevCp(caret_), e.shift);
      return true;
    case Key::Right:
      if (hasSel() && !e.shift) move(selEnd(), false);
      else move(e.ctrl ? nextWord(caret_) : nextCp(caret_), e.shift);
      return true;
    case Key::Home: move(0, e.shift); return true;
    case Key::End: move(n, e.shift); return true;
    case Key::Backspace:
      if (hasSel()) commit(text_.substr(0, selStart()) + text_.substr(selEnd()), selStart());
      else if (caret_ > 0) { int a = e.ctrl ? prevWord(caret_) : prevCp(caret_); commit(text_.substr(0, a) + text_.substr(caret_), a); }
      return true;
    case Key::Delete:
      if (hasSel()) commit(text_.substr(0, selStart()) + text_.substr(selEnd()), selStart());
      else if (caret_ < n) { int b = e.ctrl ? nextWord(caret_) : nextCp(caret_); commit(text_.substr(0, caret_) + text_.substr(b), caret_); }
      return true;
    case Key::Enter: if (p.onSubmit) p.onSubmit(); return true;
    case Key::A: if (e.ctrl) { anchor_ = 0; caret_ = n; return true; } return false;
    case Key::C:
      if (e.ctrl) { if (hasSel() && !p.password && app) app->setClipboardText(text_.substr(selStart(), selEnd() - selStart())); return true; }
      return false;
    case Key::X:
      if (e.ctrl) {
        if (hasSel() && !p.password && app) { app->setClipboardText(text_.substr(selStart(), selEnd() - selStart())); commit(text_.substr(0, selStart()) + text_.substr(selEnd()), selStart()); }
        return true;
      }
      return false;
    case Key::V: if (e.ctrl) { if (app) insert(app->clipboardText()); return true; } return false;
    case Key::Z:
      if (e.ctrl && !e.shift) {
        if (!undo_.empty()) { redo_.push_back({text_, caret_}); Snap s = undo_.back(); undo_.pop_back(); text_ = s.text; caret_ = anchor_ = s.caret; if (p.onChange) p.onChange(text_); }
        return true;
      }
      if (e.ctrl && e.shift) goto redo;
      return false;
    case Key::Y:
    redo:
      if (e.ctrl) {
        if (!redo_.empty()) { undo_.push_back({text_, caret_}); Snap s = redo_.back(); redo_.pop_back(); text_ = s.text; caret_ = anchor_ = s.caret; if (p.onChange) p.onChange(text_); }
        return true;
      }
      return false;
    default: return false;
  }
}

void TextFieldW::onPointer(const PointerEvent& e) {
  Canvas& cv = app->canvas();
  switch (e.type) {
    case PointerEvent::Enter: hover_ = true; break;
    case PointerEvent::Leave: hover_ = false; break;
    case PointerEvent::Down: {
      downOnTrailing_ = !p.trailingIcon.empty() && trailingRect().contains(e.pos);
      if (downOnTrailing_) break;
      if (p.readOnly) { if (p.onPress) p.onPress(); break; }
      int idx = indexAt(cv, e.pos.x - textLeft() + scrollX_);
      if (e.clicks >= 3) { anchor_ = 0; caret_ = (int)text_.size(); }
      else if (e.clicks == 2) {
        int a = idx, b = idx;
        if (!text_.empty()) { a = prevWord(nextWord(idx)); if (a > idx) a = prevWord(idx); b = nextWord(a); }
        anchor_ = a; caret_ = b;
      } else { caret_ = anchor_ = idx; }
      dragging_ = true; blinkStart_ = now();
      break;
    }
    case PointerEvent::Move:
      if (dragging_) { caret_ = indexAt(cv, e.pos.x - textLeft() + scrollX_); blinkStart_ = now(); }
      break;
    case PointerEvent::Up:
      dragging_ = false;
      if (downOnTrailing_ && trailingRect().contains(e.pos) && p.onTrailingClick) p.onTrailingClick();
      downOnTrailing_ = false;
      break;
    default: break;
  }
}

// ---------------------------------------------------------------- animation & painting
bool TextFieldW::tick(float dt) {
  ColorScheme& c = C();
  bool up = focused_ || !text_.empty() || !preedit_.empty();
  float_.to(up ? 1.f : 0.f);
  ind_.to(focused_ ? 2.f : 1.f);
  hoverA_.to(hover_ && p.enabled ? 1.f : 0.f);
  Color lab = focused_ ? c.primary : c.onSurfaceVariant;
  Color ind = focused_ ? c.primary : (hover_ ? c.onSurface : c.onSurfaceVariant);
  Color bor = focused_ ? c.primary : (hover_ ? c.onSurface : c.outline);
  if (p.error) { lab = c.error; ind = c.error; bor = c.error; if (hover_ && !focused_) { lab = c.onErrorContainer; ind = c.onErrorContainer; bor = c.onErrorContainer; } }
  if (!p.enabled) { lab = c.onSurface.alpha(0.38f); ind = c.onSurface.alpha(0.38f); bor = c.onSurface.alpha(0.12f); }
  label_.to(lab); indicator_.to(ind); border_.to(bor);
  bool m = float_.step(dt);
  m |= ind_.step(dt); m |= hoverA_.step(dt);
  m |= label_.step(dt); m |= indicator_.step(dt); m |= border_.step(dt);
  return m || focused_;
}

void TextFieldW::paint(Canvas& cv) {
  ColorScheme& c = C();
  Rect box = container();
  if (p.bare) {
    FontStyle f = inputFont();
    float tl = textLeft(), vw = std::max(1.f, textRight() - tl), cy = box.y + box.h / 2;
    std::string sh = shown();
    float caretX = xAt(cv, caret_), totalW = cv.measure(f, sh).w;
    if (caretX - scrollX_ > vw - 2) scrollX_ = caretX - vw + 2;
    if (caretX - scrollX_ < 0) scrollX_ = caretX;
    scrollX_ = clampf(scrollX_, 0, std::max(0.f, totalW - vw + 2));
    TextSize sm = cv.measure(f, sh.empty() ? "Ag" : sh);
    float base = cy + (sm.ascent - sm.descent) / 2;
    cv.pushClip({tl, box.y, vw, box.h});
    if (focused_ && hasSel()) { float a = xAt(cv, selStart()), b = xAt(cv, selEnd()); cv.rrect({tl + a - scrollX_, cy - 12, b - a, 24}, Corners::all(2), c.primary.alpha(0.30f)); }
    if (sh.empty()) cv.text(f, p.placeholder.empty() ? p.label : p.placeholder, tl, base, c.onSurfaceVariant);
    else cv.text(f, sh, tl - scrollX_, base, p.enabled ? c.onSurface : c.onSurface.alpha(0.38f));
    if (focused_ && !hasSel() && std::fmod(now() - blinkStart_, 1.06f) < 0.53f) cv.rrect({tl + caretX - scrollX_, cy - 12, 1.5f, 24}, Corners::all(0), c.primary);
    cv.popClip();
    return;
  }
  float t = clampf(float_.value, 0, 1);
  bool hasLabel = !p.label.empty();
  FontStyle inFs = inputFont();
  TextStyle small = theme().type.bodySmall, big = theme().type.bodyLarge;
  // ---- container
  if (!p.outlined) {
    ShapeStyle s;
    s.fill = p.enabled ? c.surfaceContainerHighest : c.onSurface.alpha(0.04f);
    if (hoverA_.value > 0.004f) s.fill = over(s.fill, c.onSurface.alpha(0.08f * hoverA_.value));
    Corners top{shape::extraSmall, shape::extraSmall, 0, 0};
    cv.rrect(box, top, s);
    float ih = ind_.value;
    cv.rrect({box.x, box.bottom() - ih, box.w, ih}, Corners::all(0), indicator_.get());
  } else {
    ShapeStyle s; s.border = border_.get(); s.borderWidth = ind_.value;
    cv.rrect(box, Corners::all(shape::extraSmall), s);
  }
  // ---- label
  float labelSize = lerpf(big.size, small.size, t);
  float labelCy = p.outlined ? lerpf(28.f, 0.f, t) : (hasLabel ? lerpf(28.f, 16.f, t) : 28.f);
  float tl = textLeft();
  if (hasLabel) {
    FontStyle lf = big.font(); lf.size = labelSize;
    TextSize lm = cv.measure(lf, p.label);
    float lx = p.outlined ? lerpf(tl, box.x + 16, t) : tl;
    float ly = box.y + labelCy + (lm.ascent - lm.descent) / 2;
    if (p.outlined && t > 0.01f) {
      Color bg = p.background.a > 0 ? p.background : c.surface;
      cv.rrect({lx - 4, box.y - 3, lm.w + 8, 7 + ind_.value}, Corners::all(0), bg.withMul(t));
    }
    cv.text(lf, p.label, lx, ly, label_.get());
  }
  // ---- icons
  FontStyle ifs; ifs.font = FontId::Icons; ifs.size = 24;
  Color ic = p.error ? c.error : c.onSurfaceVariant;
  if (!p.enabled) ic = c.onSurface.alpha(0.38f);
  auto drawIcon = [&](const std::string& n, Rect r) {
    TextSize m = cv.measure(ifs, n);
    cv.text(ifs, n, r.x + (r.w - m.w) / 2, r.y + r.h / 2 + (m.ascent - m.descent) / 2, ic);
  };
  if (!p.leadingIcon.empty()) drawIcon(p.leadingIcon, leadingRect());
  if (!p.trailingIcon.empty()) drawIcon(p.trailingIcon, trailingRect());
  // ---- text area
  float tr = textRight();
  float viewW = std::max(1.f, tr - tl);
  float textCy = (!p.outlined && hasLabel) ? lerpf(28.f, 36.f, t) : 28.f;
  std::string sh = shown();
  TextSize sm = cv.measure(inFs, sh.empty() ? "Ag" : sh);
  float base = box.y + textCy + (sm.ascent - sm.descent) / 2;
  float caretX = xAt(cv, caret_);
  float totalW = cv.measure(inFs, sh).w;
  if (caretX - scrollX_ > viewW - 2) scrollX_ = caretX - viewW + 2;
  if (caretX - scrollX_ < 0) scrollX_ = caretX;
  scrollX_ = clampf(scrollX_, 0, std::max(0.f, totalW - viewW + 2));
  cv.pushClip({tl, box.y, viewW, box.h});
  if (focused_ && hasSel()) {
    float a = xAt(cv, selStart()), b = xAt(cv, selEnd());
    cv.rrect({tl + a - scrollX_, box.y + textCy - 12, b - a, 24}, Corners::all(2), c.primary.alpha(0.30f));
  }
  Color tc = p.enabled ? c.onSurface : c.onSurface.alpha(0.38f);
  if (sh.empty() && !p.placeholder.empty() && (focused_ || !hasLabel)) {
    cv.text(inFs, p.placeholder, tl, base, c.onSurfaceVariant.alpha(p.enabled ? (hasLabel ? t : 1.f) : 0.38f));
  } else {
    cv.text(inFs, sh, tl - scrollX_, base, tc);
  }
  if (focused_ && !hasSel() && !p.readOnly) {
    float ph = std::fmod(now() - blinkStart_, 1.06f);
    if (ph < 0.53f) cv.rrect({tl + caretX - scrollX_, box.y + textCy - 12, 1.5f, 24}, Corners::all(0), p.error ? c.error : c.primary);
  }
  cv.popClip();
  // ---- supporting text
  if (!p.supporting.empty()) {
    FontStyle sf = small.font();
    TextSize m = cv.measure(sf, p.supporting);
    Color sc = p.error ? c.error : c.onSurfaceVariant;
    if (!p.enabled) sc = c.onSurface.alpha(0.38f);
    cv.text(sf, p.supporting, box.x + 16, box.bottom() + 4 + 8 + (m.ascent - m.descent) / 2, sc);
  }
}

Element TextField(std::string value, std::function<void(const std::string&)> onChange, std::string label, bool outlined) {
  TextFieldProps p; p.value = std::move(value); p.onChange = std::move(onChange); p.label = std::move(label); p.outlined = outlined;
  return makeElement<TextFieldW>(p);
}
Element Styled(Element e, const std::function<void(TextFieldProps&)>& f) {
  auto base = e.apply;
  e.apply = [base, f](Widget& w) {
    auto& t = static_cast<TextFieldW&>(w);
    TextFieldProps np = static_cast<TextFieldW&>(w).p;
    base(w);
    np = t.p;
    f(np);
    t.setProps(np);
  };
  return e;
}

}  // namespace m3
