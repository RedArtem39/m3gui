#include "textarea.hpp"
#include "../core/utf8.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }
static bool isCont(unsigned char c) { return (c & 0xC0) == 0x80; }
static int cls(char c) { if (c == ' ' || c == '\t') return 0; if (c == '\n') return 3; if (std::isalnum((unsigned char)c) || (unsigned char)c >= 0x80 || c == '_') return 1; return 2; }

int TextAreaW::prevCp(int i) const { return utf8::prevCluster(text_, i); }
int TextAreaW::nextCp(int i) const { return utf8::nextCluster(text_, i); }
int TextAreaW::prevWord(int i) const {
  while (i > 0 && cls(text_[i - 1]) == 0) i--;
  if (i == 0) return 0;
  if (text_[i - 1] == '\n') return i - 1;
  int c = cls(text_[i - 1]);
  while (i > 0 && cls(text_[i - 1]) == c) i--;
  return i;
}
int TextAreaW::nextWord(int i) const {
  int n = (int)text_.size();
  while (i < n && cls(text_[i]) == 0) i++;
  if (i >= n) return n;
  if (text_[i] == '\n') return i + 1;
  int c = cls(text_[i]);
  while (i < n && cls(text_[i]) == c) i++;
  return i;
}

FontStyle TextAreaW::font() const { FontStyle f = theme().type.bodyLarge.font(); return f; }

void TextAreaW::setProps(const TextAreaProps& v) {
  p = v;
  text_ = v.value;
  int n = (int)text_.size();
  caret_ = std::clamp(caret_, 0, n); anchor_ = std::clamp(anchor_, 0, n);
  while (caret_ > 0 && caret_ < n && isCont((unsigned char)text_[caret_])) caret_--;
  while (anchor_ > 0 && anchor_ < n && isCont((unsigned char)text_[anchor_])) anchor_--;
  if (!p.enabled) focused_ = false;
  if (!inited_) {
    inited_ = true;
    float_.snap(!text_.empty() ? 1.f : 0.f);
    label_ = AnimColor(C().onSurfaceVariant, motion::defaultEffects);
    border_ = AnimColor(C().outline, motion::defaultEffects);
  }
}

float TextAreaW::boxHeight() const {
  int rows = p.rows;
  if (p.maxRows > 0) rows = std::clamp((int)lines_.size(), p.rows, p.maxRows);
  return rows * lineH() + 32.f + (p.label.empty() ? 0.f : 8.f);
}
Vec2 TextAreaW::onMeasure(const Constraints& c) {
  float w = c.maxW < INF ? c.maxW : 320;
  cachedWidth_ = w;
  if (app) relayout(app->canvas(), w - 32);
  return {std::max(w, c.minW), boxHeight() + (p.supporting.empty() ? 0.f : 20.f)};
}
Rect TextAreaW::inner() const {
  float top = bounds.y + mod.padding.t + 16 + (p.label.empty() ? 0.f : 8.f);
  return {bounds.x + mod.padding.l + 16, top, bounds.w - mod.padding.horiz() - 32, boxHeight() - 32 - (p.label.empty() ? 0.f : 8.f)};
}

// ---- layout (wrapping)
void TextAreaW::relayout(Canvas& cv, float width) {
  std::string fk = std::to_string(font().size) + "/" + std::to_string(font().weight);
  if (text_ == laidText_ && width == laidW_ && fk == laidFont_ && !lines_.empty()) return;
  laidText_ = text_; laidW_ = width; laidFont_ = fk;
  lines_.clear();
  FontStyle f = font();
  int n = (int)text_.size(), s = 0;
  while (s <= n) {
    int e = s;
    while (e < n && text_[e] != '\n') e++;
    // [s,e) is a hard line: wrap it
    int ls = s;
    if (!p.wrap || width <= 8) lines_.push_back({s, e});
    else {
      while (true) {
        if (cv.measure(f, text_.substr(ls, e - ls)).w <= width) { lines_.push_back({ls, e}); break; }
        // largest code-point boundary such that [ls,end) fits (binary search over boundaries)
        std::vector<int> bnd;
        for (int k = ls; k <= e; k = (k < e ? nextCp(k) : e + 1)) bnd.push_back(k);
        int lo = 0, hi = (int)bnd.size() - 1;               // bnd[lo] fits, bnd[hi] (= e) does not
        while (hi - lo > 1) {
          int mid = (lo + hi) / 2;
          if (cv.measure(f, text_.substr(ls, bnd[mid] - ls)).w <= width) lo = mid; else hi = mid;
        }
        int brk = bnd[std::max(lo, 1)];                      // at least one character per line
        if (brk >= e) brk = e;
        // prefer breaking after a space
        int sp = brk;
        while (sp > ls && text_[sp - 1] != ' ') sp--;
        if (sp > ls && brk < e) brk = sp;
        lines_.push_back({ls, brk});
        ls = brk;
        if (ls >= e) { break; }
      }
    }
    if (e >= n) break;
    s = e + 1;
    if (s == n) { lines_.push_back({n, n}); break; }
  }
  if (lines_.empty()) lines_.push_back({0, 0});
}
int TextAreaW::lineOf(int idx) const {
  for (int i = 0; i < (int)lines_.size(); i++) {
    const Line& l = lines_[i];
    bool lastOfPara = (l.e >= (int)text_.size()) || text_[l.e] == '\n';
    if (idx >= l.s && (idx < l.e || (idx == l.e && lastOfPara))) return i;
  }
  return (int)lines_.size() - 1;
}
Vec2 TextAreaW::posOf(Canvas& cv, int idx) const {
  int li = lineOf(idx);
  const Line& l = lines_[li];
  std::string pre = text_.substr(l.s, std::max(0, idx - l.s));
  if (idx >= caret_ && !preedit_.empty() && li == lineOf(caret_)) pre.insert(std::min<size_t>(pre.size(), std::max(0, caret_ - l.s)), preedit_);
  return {cv.measure(font(), pre).w, li * lineH()};
}
int TextAreaW::indexAt(Canvas& cv, float x, float y) const {
  int li = std::clamp((int)std::floor(y / lineH()), 0, (int)lines_.size() - 1);
  const Line& l = lines_[li];
  int best = l.s; float bd = 1e9f;
  for (int i = l.s;; i = nextCp(i)) {
    float d = std::fabs(cv.measure(font(), text_.substr(l.s, i - l.s)).w - x);
    if (d < bd) { bd = d; best = i; }
    if (i >= l.e) break;
  }
  return best;
}
Rect TextAreaW::imeRect() const {
  Rect r = inner();
  Vec2 c = app ? posOf(app->canvas(), caret_) : Vec2{0, 0};
  return {r.x + c.x, r.y + c.y - scrollY_, 2, lineH()};
}

// ---- editing
void TextAreaW::pushUndo() {
  if (undo_.empty() || undo_.back().text != text_) undo_.push_back({text_, caret_});
  if (undo_.size() > 200) undo_.erase(undo_.begin());
  redo_.clear();
}
void TextAreaW::commit(const std::string& nt, int caret) {
  pushUndo();
  text_ = nt; caret_ = anchor_ = caret; blink_ = now(); wantX_ = -1;
  if (p.onChange) p.onChange(nt);
}
void TextAreaW::insert(const std::string& s0) {
  if (p.readOnly) return;
  std::string s;
  for (char c : s0) { if (c == '\r') continue; if ((unsigned char)c < 32 && c != '\n' && c != '\t') continue; s += c; }
  if (s.empty()) return;
  int a = selStart(), b = selEnd();
  commit(text_.substr(0, a) + s + text_.substr(b), a + (int)s.size());
}
void TextAreaW::onText(const std::string& s) { insert(s); }
void TextAreaW::move(int to, bool extend, bool keepX) {
  caret_ = to; if (!extend) anchor_ = to; blink_ = now();
  if (!keepX) wantX_ = -1;
}
bool TextAreaW::onKey(const KeyEvent& e) {
  int n = (int)text_.size();
  Canvas& cv = app->canvas();
  auto vertical = [&](int dir) {
    int li = lineOf(caret_);
    if (wantX_ < 0) wantX_ = posOf(cv, caret_).x;
    int nl = li + dir;
    if (nl < 0) { move(0, e.shift, true); return; }
    if (nl >= (int)lines_.size()) { move(n, e.shift, true); return; }
    move(indexAt(cv, wantX_, nl * lineH() + 1), e.shift, true);
  };
  switch (e.key) {
    case Key::Left: if (hasSel() && !e.shift) move(selStart(), false); else move(e.ctrl ? prevWord(caret_) : prevCp(caret_), e.shift); return true;
    case Key::Right: if (hasSel() && !e.shift) move(selEnd(), false); else move(e.ctrl ? nextWord(caret_) : nextCp(caret_), e.shift); return true;
    case Key::Up: vertical(-1); return true;
    case Key::Down: vertical(1); return true;
    case Key::Home: move(e.ctrl ? 0 : lines_[lineOf(caret_)].s, e.shift); return true;
    case Key::End: move(e.ctrl ? n : lines_[lineOf(caret_)].e, e.shift); return true;
    case Key::Enter: insert("\n"); return true;
    case Key::Backspace:
      if (p.readOnly) return true;
      if (hasSel()) commit(text_.substr(0, selStart()) + text_.substr(selEnd()), selStart());
      else if (caret_ > 0) { int a = e.ctrl ? prevWord(caret_) : prevCp(caret_); commit(text_.substr(0, a) + text_.substr(caret_), a); }
      return true;
    case Key::Delete:
      if (p.readOnly) return true;
      if (hasSel()) commit(text_.substr(0, selStart()) + text_.substr(selEnd()), selStart());
      else if (caret_ < n) { int b = e.ctrl ? nextWord(caret_) : nextCp(caret_); commit(text_.substr(0, caret_) + text_.substr(b), caret_); }
      return true;
    case Key::A: if (e.ctrl) { anchor_ = 0; caret_ = n; return true; } return false;
    case Key::C: if (e.ctrl) { if (hasSel() && app) app->setClipboardText(text_.substr(selStart(), selEnd() - selStart())); return true; } return false;
    case Key::X:
      if (e.ctrl) { if (hasSel() && app && !p.readOnly) { app->setClipboardText(text_.substr(selStart(), selEnd() - selStart())); commit(text_.substr(0, selStart()) + text_.substr(selEnd()), selStart()); } return true; }
      return false;
    case Key::V: if (e.ctrl) { if (app) insert(app->clipboardText()); return true; } return false;
    case Key::Z:
      if (e.ctrl && !e.shift) { if (!undo_.empty() && !p.readOnly) { redo_.push_back({text_, caret_}); Snap s = undo_.back(); undo_.pop_back(); text_ = s.text; caret_ = anchor_ = s.caret; if (p.onChange) p.onChange(text_); } return true; }
      if (e.ctrl && e.shift) { if (!redo_.empty() && !p.readOnly) { undo_.push_back({text_, caret_}); Snap s = redo_.back(); redo_.pop_back(); text_ = s.text; caret_ = anchor_ = s.caret; if (p.onChange) p.onChange(text_); } return true; }
      return false;
    case Key::Y:
      if (e.ctrl) { if (!redo_.empty() && !p.readOnly) { undo_.push_back({text_, caret_}); Snap s = redo_.back(); redo_.pop_back(); text_ = s.text; caret_ = anchor_ = s.caret; if (p.onChange) p.onChange(text_); } return true; }
      return false;
    default: return false;
  }
}
void TextAreaW::onPointer(const PointerEvent& e) {
  Canvas& cv = app->canvas();
  Rect r = inner();
  auto idx = [&](Vec2 pt) { return indexAt(cv, pt.x - r.x, pt.y - r.y + scrollY_); };
  switch (e.type) {
    case PointerEvent::Enter: hover_ = true; break;
    case PointerEvent::Leave: hover_ = false; break;
    case PointerEvent::Down: {
      int i = idx(e.pos);
      if (e.clicks >= 3) { int li = lineOf(i); anchor_ = lines_[li].s; caret_ = lines_[li].e; }
      else if (e.clicks == 2) { int a = prevWord(nextWord(i)); if (a > i) a = prevWord(i); anchor_ = a; caret_ = nextWord(a); }
      else caret_ = anchor_ = i;
      dragging_ = true; blink_ = now(); wantX_ = -1;
      break;
    }
    case PointerEvent::Move: if (dragging_) { caret_ = idx(e.pos); blink_ = now(); } break;
    case PointerEvent::Up: dragging_ = false; break;
    default: break;
  }
}
bool TextAreaW::onScroll(Vec2 d) {
  float content = lines_.size() * lineH(), view = inner().h;
  float maxS = std::max(0.f, content - view);
  if (maxS <= 0) return false;
  float ns = clampf(scrollY_ + d.y, 0, maxS);
  if (ns == scrollY_) return false;
  scrollY_ = ns;
  return true;
}

bool TextAreaW::tick(float dt) {
  ColorScheme& c = C();
  bool up = focused_ || !text_.empty() || !preedit_.empty();
  float_.to(up ? 1.f : 0.f);
  Color lab = focused_ ? c.primary : c.onSurfaceVariant, bor = focused_ ? c.primary : (hover_ ? c.onSurface : c.outline);
  if (p.error) { lab = c.error; bor = c.error; }
  if (!p.enabled) { lab = c.onSurface.alpha(0.38f); bor = c.onSurface.alpha(0.12f); }
  label_.to(lab); border_.to(bor);
  bool m = float_.step(dt);
  m |= label_.step(dt); m |= border_.step(dt);
  return m || focused_;
}

void TextAreaW::paint(Canvas& cv) {
  ColorScheme& c = C();
  float bh = boxHeight();
  Rect box{bounds.x + mod.padding.l, bounds.y + mod.padding.t, bounds.w - mod.padding.horiz(), bh};
  bool hasLabel = !p.label.empty();
  float t = clampf(float_.value, 0, 1);
  if (p.outlined) {
    ShapeStyle s; s.border = border_.get(); s.borderWidth = focused_ ? 2.f : 1.f;
    cv.rrect(box, Corners::all(shape::extraSmall), s);
  } else {
    cv.rrect(box, Corners{shape::extraSmall, shape::extraSmall, 0, 0}, p.enabled ? c.surfaceContainerHighest : c.onSurface.alpha(0.04f));
    cv.rrect({box.x, box.bottom() - (focused_ ? 2.f : 1.f), box.w, focused_ ? 2.f : 1.f}, Corners::all(0), border_.get());
  }
  TextStyle small = theme().type.bodySmall, big = theme().type.bodyLarge;
  if (hasLabel) {
    FontStyle lf = big.font(); lf.size = lerpf(big.size, small.size, t);
    TextSize lm = cv.measure(lf, p.label);
    float cy = p.outlined ? lerpf(28.f, 0.f, t) : lerpf(28.f, 14.f, t);
    float lx = p.outlined ? lerpf(box.x + 16, box.x + 16, t) : box.x + 16;
    if (p.outlined && t > 0.01f) cv.rrect({lx - 4, box.y - 3, lm.w + 8, 7}, Corners::all(0), (p.background.a > 0 ? p.background : c.surface).withMul(t));
    cv.text(lf, p.label, lx, box.y + cy + (lm.ascent - lm.descent) / 2, label_.get());
  }
  Rect r = inner();
  r.y = box.y + 16 + (hasLabel ? 8.f : 0.f);
  r.h = bh - 32 - (hasLabel ? 8.f : 0.f);
  relayout(cv, r.w);
  float content = lines_.size() * lineH();
  float maxS = std::max(0.f, content - r.h);
  Vec2 cp = posOf(cv, caret_);
  if (focused_) { if (cp.y < scrollY_) scrollY_ = cp.y; if (cp.y + lineH() > scrollY_ + r.h) scrollY_ = cp.y + lineH() - r.h; }
  scrollY_ = clampf(scrollY_, 0, maxS);
  FontStyle f = font();
  Color tc = p.enabled ? c.onSurface : c.onSurface.alpha(0.38f);
  cv.pushClip({box.x + 1, r.y - 4, box.w - 2, r.h + 8});
  if (text_.empty() && !p.placeholder.empty() && (focused_ || !hasLabel)) {
    TextSize m = cv.measure(f, p.placeholder);
    cv.text(f, p.placeholder, r.x, r.y + lineH() / 2 + (m.ascent - m.descent) / 2, c.onSurfaceVariant);
  }
  int first = std::max(0, (int)std::floor(scrollY_ / lineH())), last = std::min((int)lines_.size(), (int)std::ceil((scrollY_ + r.h) / lineH()) + 1);
  int cl = lineOf(caret_);
  for (int i = first; i < last; i++) {
    const Line& l = lines_[i];
    float y = r.y + i * lineH() - scrollY_;
    if (focused_ && hasSel()) {
      int a = std::max(selStart(), l.s), b = std::min(selEnd(), l.e);
      bool nl = selEnd() > l.e && selStart() <= l.e && l.e < (int)text_.size() && text_[l.e] == '\n';
      if (a <= b && (a < b || nl)) {
        float x0 = cv.measure(f, text_.substr(l.s, a - l.s)).w, x1 = cv.measure(f, text_.substr(l.s, b - l.s)).w + (nl ? 6.f : 0.f);
        cv.rrect({r.x + x0, y, x1 - x0, lineH()}, Corners::all(2), c.primary.alpha(0.30f));
      }
    }
    std::string ls = text_.substr(l.s, l.e - l.s);
    if (i == cl && !preedit_.empty()) ls.insert(std::min<size_t>(ls.size(), std::max(0, caret_ - l.s)), preedit_);
    if (!ls.empty()) {
      TextSize m = cv.measure(f, ls);
      cv.text(f, ls, r.x, y + lineH() / 2 + (m.ascent - m.descent) / 2, tc);
    }
  }
  if (focused_ && !hasSel() && !p.readOnly && std::fmod(now() - blink_, 1.06f) < 0.53f)
    cv.rrect({r.x + cp.x, r.y + cp.y - scrollY_ + 1, 1.5f, lineH() - 2}, Corners::all(0), p.error ? c.error : c.primary);
  cv.popClip();
  if (maxS > 0) {
    float th = std::max(24.f, r.h * r.h / content);
    cv.rrect({box.right() - 6, r.y + (r.h - th) * (scrollY_ / maxS), 3, th}, Corners::all(1.5f), c.onSurfaceVariant.alpha(0.4f));
  }
  if (!p.supporting.empty()) {
    FontStyle sf = small.font(); TextSize m = cv.measure(sf, p.supporting);
    cv.text(sf, p.supporting, box.x + 16, box.bottom() + 12 + (m.ascent - m.descent) / 2, p.error ? c.error : c.onSurfaceVariant);
  }
}

Element TextArea(std::string value, std::function<void(const std::string&)> onChange, std::string label, int rows) {
  TextAreaProps p; p.value = std::move(value); p.onChange = std::move(onChange); p.label = std::move(label); p.rows = rows;
  return makeElement<TextAreaW>(p);
}
Element Styled(Element e, const std::function<void(TextAreaProps&)>& f) {
  auto base = e.apply;
  e.apply = [base, f](Widget& w) {
    auto& t = static_cast<TextAreaW&>(w);
    base(w);
    TextAreaProps np = t.p;
    f(np);
    t.setProps(np);
  };
  return e;
}

}  // namespace m3
