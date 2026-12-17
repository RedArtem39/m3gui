#include "pickers.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

CalendarStrings& calendarStrings() { static CalendarStrings s; return s; }
void useRussianCalendar() {
  CalendarStrings& s = calendarStrings();
  const char* m[12] = {"Январь", "Февраль", "Март", "Апрель", "Май", "Июнь", "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"};
  const char* ms[12] = {"янв", "фев", "мар", "апр", "мая", "июн", "июл", "авг", "сен", "окт", "ноя", "дек"};
  const char* w[7] = {"П", "В", "С", "Ч", "П", "С", "В"};
  const char* wl[7] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
  for (int i = 0; i < 12; i++) { s.months[i] = m[i]; s.monthsShort[i] = ms[i]; }
  for (int i = 0; i < 7; i++) { s.weekdaysShort[i] = w[i]; s.weekdaysLong[i] = wl[i]; }
  s.selectDate = "Выберите дату"; s.selectTime = "Выберите время"; s.ok = "ОК"; s.cancel = "Отмена"; s.am = "AM"; s.pm = "PM";
}

int daysInMonth(int y, int m) {
  static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return d[(m - 1 + 12) % 12];
}
int weekdayOf(int y, int m, int d) {
  static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y--;
  int w = (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;   // 0 = Sunday
  return (w + 6) % 7;
}
static int cmpDate(const Date& a, const Date& b) { return a.y != b.y ? a.y - b.y : a.m != b.m ? a.m - b.m : a.d - b.d; }
static Date addDays(Date d, int n) {
  while (n > 0) { if (++d.d > daysInMonth(d.y, d.m)) { d.d = 1; if (++d.m > 12) { d.m = 1; d.y++; } } n--; }
  while (n < 0) { if (--d.d < 1) { if (--d.m < 1) { d.m = 12; d.y--; } d.d = daysInMonth(d.y, d.m); } n++; }
  return d;
}

// ================================================================ date picker
void DatePickerW::setProps(const DatePickerProps& v) {
  p = v;
  if (!inited_) { inited_ = true; viewY_ = p.selected.y; viewM_ = p.selected.m; cursor_ = p.selected; }
}
bool DatePickerW::tick(float dt) { return slide_.step(dt); }
Rect DatePickerW::gridCell(int row, int col) const {
  return {bounds.x + 12 + col * 48.f, bounds.y + 104 + row * 48.f, 48, 48};
}
bool DatePickerW::outOfRange(const Date& d) const {
  return (p.min.y && cmpDate(d, p.min) < 0) || (p.max.y && cmpDate(d, p.max) > 0);
}
bool DatePickerW::hitDay(Vec2 pt, Date& out) const {
  int first = (weekdayOf(viewY_, viewM_, 1) - calendarStrings().firstDay + 7) % 7;
  int n = daysInMonth(viewY_, viewM_);
  for (int d = 1; d <= n; d++) {
    int idx = first + d - 1;
    if (gridCell(idx / 7, idx % 7).contains(pt)) { out = {viewY_, viewM_, d}; return true; }
  }
  return false;
}
void DatePickerW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Move || e.type == PointerEvent::Enter) {
    Date d; hover_ = (!yearMode_ && hitDay(e.pos, d)) ? d : Date{0, 0, 0};
    return;
  }
  if (e.type == PointerEvent::Leave) { hover_ = {0, 0, 0}; return; }
  if (e.type != PointerEvent::Up) return;
  Rect head{bounds.x + 12, bounds.y, 220, 56};
  Rect prev{bounds.right() - 108, bounds.y + 4, 48, 48}, next{bounds.right() - 60, bounds.y + 4, 48, 48};
  if (head.contains(e.pos)) { yearMode_ = !yearMode_; if (yearMode_) yearScroll_ = std::max(0.f, (viewY_ - 1900 - 4) / 3 * 40.f); return; }
  if (yearMode_) {
    Rect list{bounds.x + 12, bounds.y + 56, bounds.w - 24, bounds.h - 56};
    if (list.contains(e.pos)) {
      int col = (int)((e.pos.x - list.x) / (list.w / 3)), row = (int)((e.pos.y - list.y + yearScroll_) / 40);
      int y = 1900 + row * 3 + col;
      if (y >= 1900 && y <= 2100) { viewY_ = y; yearMode_ = false; }
    }
    return;
  }
  auto go = [&](int dm) { viewM_ += dm; if (viewM_ < 1) { viewM_ = 12; viewY_--; } if (viewM_ > 12) { viewM_ = 1; viewY_++; } slideDir_ = dm; slide_.snap((float)dm); slide_.to(0); };
  if (prev.contains(e.pos)) { go(-1); return; }
  if (next.contains(e.pos)) { go(1); return; }
  Date d;
  if (hitDay(e.pos, d) && !outOfRange(d)) {
    cursor_ = d;
    if (p.range) {
      if (!pickingEnd_ || cmpDate(d, p.selected) < 0) { pickingEnd_ = true; if (p.onRange) p.onRange(d, Date{0, 0, 0}); }
      else { pickingEnd_ = false; if (p.onRange) p.onRange(p.selected, d); }
    } else if (p.onSelect) p.onSelect(d);
  }
}
bool DatePickerW::onKey(const KeyEvent& e) {
  if (yearMode_) return false;
  Date c = cursor_.y ? cursor_ : p.selected;
  int dd = 0;
  if (e.key == Key::Left) dd = -1; else if (e.key == Key::Right) dd = 1; else if (e.key == Key::Up) dd = -7; else if (e.key == Key::Down) dd = 7;
  else if (e.key == Key::Enter || e.key == Key::Space) { if (!outOfRange(c) && p.onSelect && !p.range) p.onSelect(c); return true; }
  else return false;
  c = addDays(c, dd);
  cursor_ = c; viewY_ = c.y; viewM_ = c.m;
  return true;
}
bool operator==(const Date& a, const Date& b) { return a.y == b.y && a.m == b.m && a.d == b.d; }
void DatePickerW::paint(Canvas& cv) {
  ColorScheme& c = C(); Typography& ty = theme().type; CalendarStrings& cs = calendarStrings();
  FontStyle tf = ty.titleSmall.font(), bf = ty.bodyLarge.font(), lf = ty.bodyLarge.font(); (void)lf;
  FontStyle icf; icf.font = FontId::Icons; icf.size = 24;
  auto center = [&](const FontStyle& f, const std::string& s, Rect r, Color col) {
    TextSize m = cv.measure(f, s); cv.text(f, s, r.x + (r.w - m.w) / 2, r.y + r.h / 2 + (m.ascent - m.descent) / 2, col);
  };
  // header
  std::string title = cs.months[viewM_ - 1] + " " + std::to_string(viewY_);
  TextSize tm = cv.measure(tf, title);
  cv.text(tf, title, bounds.x + 24, bounds.y + 28 + (tm.ascent - tm.descent) / 2, c.onSurfaceVariant);
  cv.text(icf, yearMode_ ? "arrow_drop_up" : "arrow_drop_down", bounds.x + 24 + tm.w + 4, bounds.y + 28 + 8, c.onSurfaceVariant);
  center(icf, "chevron_left", {bounds.right() - 108, bounds.y + 4, 48, 48}, c.onSurfaceVariant);
  center(icf, "chevron_right", {bounds.right() - 60, bounds.y + 4, 48, 48}, c.onSurfaceVariant);
  if (yearMode_) {
    Rect list{bounds.x + 12, bounds.y + 56, bounds.w - 24, bounds.h - 56};
    cv.pushClip(list);
    float cw = list.w / 3;
    for (int y = 1900; y <= 2100; y++) {
      int i = y - 1900, row = i / 3, col = i % 3;
      Rect r{list.x + col * cw + 8, list.y + row * 40.f - yearScroll_ + 2, cw - 16, 36};
      if (r.bottom() < list.y || r.y > list.bottom()) continue;
      bool sel = y == viewY_;
      if (sel) cv.rrect(r, Corners::all(18), c.primary);
      center(bf, std::to_string(y), r, sel ? c.onPrimary : (y == p.today.y ? c.primary : c.onSurfaceVariant));
    }
    cv.popClip();
    return;
  }
  // weekdays
  FontStyle wf = ty.bodyLarge.font();
  for (int i = 0; i < 7; i++) center(wf, cs.weekdaysShort[(i + cs.firstDay) % 7], {bounds.x + 12 + i * 48.f, bounds.y + 56, 48, 48}, c.onSurface);
  float so = slide_.value * 24.f, fade = 1.f - std::min(1.f, std::fabs(slide_.value));
  cv.setOpacity(fade);
  int first = (weekdayOf(viewY_, viewM_, 1) - cs.firstDay + 7) % 7;
  int n = daysInMonth(viewY_, viewM_);
  bool focusedNow = app && app->focused() == this && focusVisible;
  for (int d = 1; d <= n; d++) {
    int idx = first + d - 1;
    Rect cell = gridCell(idx / 7, idx % 7);
    cell.x += so;
    Rect circ{cell.x + 4, cell.y + 4, 40, 40};
    Date cur{viewY_, viewM_, d};
    bool sel = cur == p.selected || (p.range && p.rangeEnd.y && cur == p.rangeEnd);
    bool inRange = p.range && p.rangeEnd.y && cmpDate(cur, p.selected) > 0 && cmpDate(cur, p.rangeEnd) < 0;
    bool disabled = outOfRange(cur);
    if (inRange) cv.rrect({cell.x, cell.y + 4, 48, 40}, Corners::all(0), c.secondaryContainer);
    if (p.range && p.rangeEnd.y && sel) {
      bool isStart = cur == p.selected;
      cv.rrect({isStart ? cell.x + 24 : cell.x, cell.y + 4, 24, 40}, Corners::all(0), c.secondaryContainer);
    }
    if (sel) cv.rrect(circ, Corners::all(20), c.primary);
    else if (cur == p.today) { ShapeStyle st; st.border = c.outline; st.borderWidth = 1; cv.rrect(circ, Corners::all(20), st); }
    else if (cur == hover_ && !disabled) cv.rrect(circ, Corners::all(20), c.onSurface.alpha(0.08f));
    if (focusedNow && cur == cursor_) { ShapeStyle st; st.border = c.secondary; st.borderWidth = 3; cv.rrect({circ.x - 2, circ.y - 2, 44, 44}, Corners::all(22), st); }
    Color tc = disabled ? c.onSurface.alpha(0.38f) : sel ? c.onPrimary : (cur == p.today ? c.primary : c.onSurface);
    center(bf, std::to_string(d), circ, tc);
  }
  cv.setOpacity(1);
}
Element DatePicker(Date selected, std::function<void(Date)> onSelect) {
  DatePickerProps p; p.selected = selected; p.onSelect = std::move(onSelect);
  return makeElement<DatePickerW>(p);
}
Element DateRangePicker(Date start, Date end, std::function<void(Date, Date)> onRange) {
  DatePickerProps p; p.selected = start; p.rangeEnd = end; p.range = true; p.onRange = std::move(onRange);
  return makeElement<DatePickerW>(p);
}
Element DatePickerDialog(bool open, Date sel, std::function<void(Date)> onSelect, std::function<void()> onDismiss, std::function<void(Date)> onConfirm) {
  CalendarStrings& cs = calendarStrings();
  std::string head = cs.weekdaysLong[weekdayOf(sel.y, sel.m, sel.d)] + ", " + cs.monthsShort[sel.m - 1] + " " + std::to_string(sel.d);
  auto dismiss = onDismiss;
  Element content = Column({
    Text(cs.selectDate, theme().type.labelLarge, C().onSurfaceVariant).padding(Insets{24, 16, 24, 0}),
    Text(head, theme().type.headlineLarge, C().onSurface).padding(Insets{24, 36, 24, 12}),
    Divider(),
    DatePicker(sel, std::move(onSelect)).width(360).height(400),
    Row({Spacer().flex(1), Button(cs.cancel, dismiss, BtnVariant::Text), Button(cs.ok, [onConfirm, sel] { if (onConfirm) onConfirm(sel); }, BtnVariant::Text)}, 8).padding(Insets{16, 8, 16, 16}).fillWidth(),
  }, 0, Align::Start);
  return Dialog(open, std::move(onDismiss), std::move(content));
}

// ================================================================ time picker
Rect TimePickerW::hourBox() const { float x0 = bounds.x + (bounds.w - (p.is24h ? 216.f : 280.f)) / 2; return {x0, bounds.y + 8, 96, 80}; }
Rect TimePickerW::minBox() const { Rect h = hourBox(); return {h.x + 96 + 24, h.y, 96, 80}; }
Rect TimePickerW::amBox() const { Rect m = minBox(); return {m.right() + 12, m.y, 52, 40}; }
Rect TimePickerW::pmBox() const { Rect a = amBox(); return {a.x, a.y + 40, 52, 40}; }
Vec2 TimePickerW::dialCenter() const { return {bounds.x + bounds.w / 2, bounds.y + 8 + 80 + 36 + 128}; }
bool TimePickerW::tick(float dt) { return sel_.step(dt); }

static float selAngle(const TimePickerProps& p, bool minuteMode) {
  if (minuteMode) return p.minute * 6.f;
  return (p.hour % 12) * 30.f;
}
void TimePickerW::setFromPoint(Vec2 pt, bool commit) {
  Vec2 c = dialCenter();
  float dx = pt.x - c.x, dy = pt.y - c.y;
  float ang = std::atan2(dx, -dy) * 180.f / 3.14159265f;
  if (ang < 0) ang += 360.f;
  float dist = std::sqrt(dx * dx + dy * dy);
  int h = p.hour, m = p.minute;
  if (minuteMode_) m = ((int)std::lround(ang / 6.f)) % 60;
  else {
    int idx = ((int)std::lround(ang / 30.f)) % 12;
    if (p.is24h) h = dist < 84 ? (idx == 0 ? 0 : idx + 12) : (idx == 0 ? 12 : idx);
    else { bool pm = p.hour >= 12; int h12 = idx == 0 ? 12 : idx; h = h12 % 12 + (pm ? 12 : 0); }
  }
  if (h != p.hour || m != p.minute) { if (p.onChange) p.onChange(h, m); }
  if (commit && !minuteMode_) minuteMode_ = true;
}
void TimePickerW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Down) {
    if (hourBox().contains(e.pos)) { minuteMode_ = false; return; }
    if (minBox().contains(e.pos)) { minuteMode_ = true; return; }
    if (!p.is24h && amBox().contains(e.pos) && p.hour >= 12) { if (p.onChange) p.onChange(p.hour - 12, p.minute); return; }
    if (!p.is24h && pmBox().contains(e.pos) && p.hour < 12) { if (p.onChange) p.onChange(p.hour + 12, p.minute); return; }
    Vec2 c = dialCenter(); float dx = e.pos.x - c.x, dy = e.pos.y - c.y;
    if (dx * dx + dy * dy <= 128 * 128) { dragging_ = true; setFromPoint(e.pos, false); }
  } else if (e.type == PointerEvent::Move && dragging_) setFromPoint(e.pos, false);
  else if (e.type == PointerEvent::Up && dragging_) { dragging_ = false; setFromPoint(e.pos, true); }
}
bool TimePickerW::onKey(const KeyEvent& e) {
  int h = p.hour, m = p.minute;
  if (e.key == Key::Up || e.key == Key::Right) { if (minuteMode_) m = (m + 1) % 60; else h = (h + 1) % 24; }
  else if (e.key == Key::Down || e.key == Key::Left) { if (minuteMode_) m = (m + 59) % 60; else h = (h + 23) % 24; }
  else if (e.key == Key::Enter || e.key == Key::Space) { minuteMode_ = !minuteMode_; return true; }
  else return false;
  if (p.onChange) p.onChange(h, m);
  return true;
}
void TimePickerW::paint(Canvas& cv) {
  ColorScheme& c = C(); Typography& ty = theme().type;
  TextStyle disp = ty.displayLarge; disp.size = 57;
  FontStyle df = disp.font();
  auto center = [&](const FontStyle& f, const std::string& s, Rect r, Color col) {
    TextSize m = cv.measure(f, s); cv.text(f, s, r.x + (r.w - m.w) / 2, r.y + r.h / 2 + (m.ascent - m.descent) / 2, col);
  };
  int dispH = p.is24h ? p.hour : (p.hour % 12 == 0 ? 12 : p.hour % 12);
  char hb[8], mb[8]; std::snprintf(hb, sizeof hb, "%02d", dispH); std::snprintf(mb, sizeof mb, "%02d", p.minute);
  Rect hb_ = hourBox(), mb_ = minBox();
  cv.rrect(hb_, Corners::all(8), minuteMode_ ? c.surfaceContainerHighest : c.primaryContainer);
  cv.rrect(mb_, Corners::all(8), minuteMode_ ? c.primaryContainer : c.surfaceContainerHighest);
  center(df, hb, hb_, minuteMode_ ? c.onSurface : c.onPrimaryContainer);
  center(df, mb, mb_, minuteMode_ ? c.onPrimaryContainer : c.onSurface);
  center(df, ":", {hb_.right(), hb_.y, 24, 80}, c.onSurface);
  if (!p.is24h) {
    Rect a = amBox(), pm = pmBox();
    bool isPm = p.hour >= 12;
    ShapeStyle st; st.border = c.outline; st.borderWidth = 1;
    cv.rrect({a.x, a.y, 52, 80}, Corners::all(8), st);
    cv.rrect(a, Corners{8, 8, 0, 0}, !isPm ? c.tertiaryContainer : TRANSPARENT);
    cv.rrect(pm, Corners{0, 0, 8, 8}, isPm ? c.tertiaryContainer : TRANSPARENT);
    cv.rrect({a.x, a.y + 40, 52, 1}, Corners::all(0), c.outline);
    FontStyle tf = ty.titleMedium.font();
    center(tf, calendarStrings().am, a, !isPm ? c.onTertiaryContainer : c.onSurfaceVariant);
    center(tf, calendarStrings().pm, pm, isPm ? c.onTertiaryContainer : c.onSurfaceVariant);
  }
  // dial
  Vec2 ctr = dialCenter();
  cv.rrect({ctr.x - 128, ctr.y - 128, 256, 256}, Corners::all(128), c.surfaceContainerHighest);
  float target = selAngle(p, minuteMode_);
  float cur = sel_.value;
  if (!inited_) { inited_ = true; sel_.snap(target); cur = target; }
  // keep the spring on the shortest path
  float d = target - std::fmod(cur, 360.f); if (d > 180) d -= 360; if (d < -180) d += 360;
  if (std::fabs(sel_.target - (cur + d)) > 0.01f) sel_.to(cur + d);
  float rad = cur * 3.14159265f / 180.f;
  bool inner = p.is24h && !minuteMode_ && (p.hour == 0 || p.hour > 12);
  float R = inner ? 68.f : 101.f;
  Vec2 sp{ctr.x + R * std::sin(rad), ctr.y - R * std::cos(rad)};
  PathStyle ln; ln.stroke = c.primary; ln.strokeWidth = 2; ln.roundCap = false;
  gfx::Path line; line.moveTo(ctr.x, ctr.y); line.lineTo(sp.x, sp.y);
  cv.path(line, ln);
  cv.rrect({ctr.x - 4, ctr.y - 4, 8, 8}, Corners::all(4), c.primary);
  cv.rrect({sp.x - 24, sp.y - 24, 48, 48}, Corners::all(24), c.primary);
  FontStyle nf = ty.bodyLarge.font();
  for (int i = 0; i < 12; i++) {
    float a = i * 30.f * 3.14159265f / 180.f;
    std::string label; bool selected = false;
    if (minuteMode_) { int v = i * 5; label = std::to_string(v); selected = p.minute == v; }
    else { int v = p.is24h ? (i == 0 ? 12 : i) : (i == 0 ? 12 : i); label = std::to_string(v); selected = !inner && (p.hour % 12 == i % 12); }
    Vec2 q{ctr.x + 101 * std::sin(a), ctr.y - 101 * std::cos(a)};
    center(nf, label, {q.x - 24, q.y - 24, 48, 48}, selected ? c.onPrimary : c.onSurface);
    if (p.is24h && !minuteMode_) {
      int v = i == 0 ? 0 : i + 12; char b[8]; std::snprintf(b, sizeof b, "%02d", v);
      Vec2 q2{ctr.x + 68 * std::sin(a), ctr.y - 68 * std::cos(a)};
      center(ty.bodyMedium.font(), b, {q2.x - 20, q2.y - 20, 40, 40}, (inner && p.hour == v) ? c.onPrimary : c.onSurface);
    }
  }
  if (minuteMode_ && p.minute % 5 != 0) cv.rrect({sp.x - 2, sp.y - 2, 4, 4}, Corners::all(2), c.onPrimary);
}
Element TimePicker(int hour, int minute, std::function<void(int, int)> onChange, bool is24h) {
  TimePickerProps p; p.hour = hour; p.minute = minute; p.onChange = std::move(onChange); p.is24h = is24h;
  return makeElement<TimePickerW>(p);
}
Element TimePickerDialog(bool open, int hour, int minute, std::function<void(int, int)> onChange, std::function<void()> onDismiss, std::function<void(int, int)> onConfirm, bool is24h) {
  CalendarStrings& cs = calendarStrings();
  auto dismiss = onDismiss;
  Element content = Column({
    Text(cs.selectTime, theme().type.labelLarge, C().onSurfaceVariant).padding(Insets{24, 20, 24, 0}),
    TimePicker(hour, minute, std::move(onChange), is24h).width(328).height(376),
    Row({Spacer().flex(1), Button(cs.cancel, dismiss, BtnVariant::Text), Button(cs.ok, [onConfirm, hour, minute] { if (onConfirm) onConfirm(hour, minute); }, BtnVariant::Text)}, 8).padding(Insets{16, 8, 16, 16}).fillWidth(),
  }, 0, Align::Start);
  return Dialog(open, std::move(onDismiss), std::move(content));
}

// ================================================================ carousel
void CarouselW::setProps(const CarouselProps& v) {
  bool newItems = v.items.size() != p.items.size();
  p = v;
  if (newItems || imgs_.size() != p.items.size()) {
    imgs_.clear();
    for (auto& it : p.items) imgs_.push_back(it.image.empty() ? Image{} : Image::load(it.image));
  }
}
std::vector<float> CarouselW::slots(float W) const {
  float L = p.kind == CarouselKind::Hero ? std::max(p.large, W - p.small - p.gap) : p.large, S = p.small, g = p.gap;
  std::vector<float> s;
  if (p.kind == CarouselKind::Uncontained) { float x = 0; while (x < W + L) { s.push_back(L); x += L + g; } return s; }
  float used = 0;
  if (p.kind == CarouselKind::Hero) { s.push_back(L); used = L; }
  else {
    int nl = std::max(1, (int)std::floor((W - S - (S + L) / 2 - 2 * g) / (L + g)));
    for (int i = 0; i < nl; i++) { s.push_back(L); used += L + g; }
    float M = (L + S) / 2;
    if (used + M + g + S <= W + 0.5f) { s.push_back(M); used += M + g; }
  }
  float rest = W - used - g;
  if (rest > 4 && p.kind != CarouselKind::Hero) s.push_back(std::min(rest, S));
  else if (p.kind == CarouselKind::Hero && W - used - g > 4) s.push_back(std::min(S, W - used - g));
  return s;
}
void CarouselW::layout(float W, std::vector<float>& xs, std::vector<float>& ws) const {
  std::vector<float> sl = slots(W);
  int n = (int)p.items.size();
  float s = pos_.value; int base = (int)std::floor(s); float fr = s - base;
  xs.assign(n, 0); ws.assign(n, 0);
  auto slotw = [&](int r) -> float { return r < 0 || r >= (int)sl.size() ? 0.f : sl[r]; };
  float x = 0;
  for (int i = std::max(0, base - 1); i < n; i++) {
    int r = i - base;
    float w = r < 0 ? 0.f : lerpf(slotw(r), slotw(r - 1), fr);
    if (r == 0) w = lerpf(slotw(0), 0.f, fr);
    xs[i] = x; ws[i] = w;
    if (w > 0.5f) x += w + p.gap;
    if (x > W + 4) break;
  }
}
bool CarouselW::onScroll(Vec2 d) {
  float delta = d.x != 0 ? d.x : d.y;
  if (delta == 0) return false;
  float nt = clampf(std::round(target_ + (delta > 0 ? 1 : -1)), 0, std::max(0.f, (float)p.items.size() - 1));
  if (nt == target_) return false;
  target_ = nt; pos_.to(target_);
  return true;
}
bool CarouselW::onKey(const KeyEvent& e) {
  if (e.key == Key::Right) return onScroll({1, 0}) || true;
  if (e.key == Key::Left) return onScroll({-1, 0}) || true;
  return false;
}
void CarouselW::onPointer(const PointerEvent& e) {
  if (e.type == PointerEvent::Down) { dragging_ = true; moved_ = false; downX_ = e.pos.x; downPos_ = pos_.value; }
  else if (e.type == PointerEvent::Move && dragging_) {
    if (std::fabs(e.pos.x - downX_) > 6) moved_ = true;
    if (moved_) { float v = clampf(downPos_ - (e.pos.x - downX_) / std::max(40.f, p.large), 0, (float)p.items.size() - 1); pos_.snap(v); target_ = std::round(v); }
  } else if (e.type == PointerEvent::Up) {
    dragging_ = false;
    if (moved_) { pos_.to(target_); return; }
    std::vector<float> xs, ws; layout(bounds.w, xs, ws);
    for (int i = 0; i < (int)xs.size(); i++)
      if (ws[i] > 8 && e.pos.x >= bounds.x + xs[i] && e.pos.x < bounds.x + xs[i] + ws[i]) {
        if (p.onClick) p.onClick(i);
        if ((float)i != target_ && ws[i] < p.large * 0.9f) { target_ = (float)i; pos_.to(target_); }
      }
  }
}
bool CarouselW::tick(float dt) { return pos_.step(dt); }
void CarouselW::paint(Canvas& cv) {
  std::vector<float> xs, ws; layout(bounds.w, xs, ws);
  cv.pushClip(bounds);
  for (int i = 0; i < (int)p.items.size(); i++) {
    if (ws[i] < 1 || xs[i] > bounds.w) continue;
    Rect r{bounds.x + xs[i], bounds.y, ws[i], bounds.h};
    Corners cr = Corners::all(28);
    const CarouselItem& it = p.items[i];
    if (i < (int)imgs_.size() && imgs_[i]) cv.image(imgs_[i], r, cr, Fit::Cover);
    else cv.rrect(r, cr, it.color.a > 0 ? it.color : C().primaryContainer);
    if (!it.title.empty() && ws[i] > p.large * 0.6f) {
      float a = clampf((ws[i] - p.large * 0.6f) / (p.large * 0.3f), 0, 1);
      cv.pushClip(r);
      cv.rrect({r.x, r.bottom() - 72, r.w, 72}, Corners{0, 0, 28, 28}, Color{0, 0, 0, 0.35f * a});
      FontStyle tf = theme().type.titleMedium.font();
      TextSize tm = cv.measure(tf, it.title);
      cv.text(tf, it.title, r.x + 16, r.bottom() - 36 + (tm.ascent - tm.descent) / 2 - (it.subtitle.empty() ? 0.f : 8.f), Color{1, 1, 1, a});
      if (!it.subtitle.empty()) { FontStyle sf = theme().type.bodyMedium.font(); TextSize sm = cv.measure(sf, it.subtitle); cv.text(sf, it.subtitle, r.x + 16, r.bottom() - 18 + (sm.ascent - sm.descent) / 2, Color{1, 1, 1, 0.85f * a}); }
      cv.popClip();
    }
  }
  cv.popClip();
}
Element Carousel(std::vector<CarouselItem> items, CarouselKind kind, float height, std::function<void(int)> onClick) {
  CarouselProps p; p.items = std::move(items); p.kind = kind; p.height = height; p.onClick = std::move(onClick);
  return makeElement<CarouselW>(p).fillWidth();
}

}  // namespace m3
