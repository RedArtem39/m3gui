#include "basic.hpp"

namespace m3 {

static ColorScheme& C() { return theme().colors; }

// ---------------------------------------------------------------- Divider
Vec2 DividerW::onMeasure(const Constraints& c) {
  if (p.vertical) return {p.thickness, c.maxH < INF ? c.maxH : 24};
  return {c.maxW < INF ? c.maxW : 100, p.thickness};
}
void DividerW::paint(Canvas& cv) {
  Color col = p.color.a > 0 ? p.color : C().outlineVariant;
  if (p.vertical) cv.rrect({bounds.x, bounds.y + p.inset, p.thickness, bounds.h - 2 * p.inset}, {}, col);
  else cv.rrect({bounds.x + p.inset, bounds.y, bounds.w - 2 * p.inset, p.thickness}, {}, col);
}
Element Divider(float inset) { DividerProps p; p.inset = inset; return makeElement<DividerW>(p); }
Element VDivider() { DividerProps p; p.vertical = true; return makeElement<DividerW>(p); }

// ---------------------------------------------------------------- Badge
Vec2 BadgeW::onMeasure(const Constraints& c) {
  if (p.count < 0 && p.text.empty()) return {6, 6};
  std::string t = p.text.empty() ? (p.count > 999 ? "999+" : std::to_string(p.count)) : p.text;
  float w = app->canvas().measure(theme().type.labelSmall.font(), t).w;
  return {std::max(16.f, w + 8), 16};
}
void BadgeW::paint(Canvas& cv) {
  if (p.count < 0 && p.text.empty()) { cv.rrect(bounds, Corners::all(3), C().error); return; }
  cv.rrect(bounds, Corners::all(8), C().error);
  std::string t = p.text.empty() ? (p.count > 999 ? "999+" : std::to_string(p.count)) : p.text;
  FontStyle fs = theme().type.labelSmall.font();
  TextSize m = cv.measure(fs, t);
  cv.text(fs, t, bounds.x + (bounds.w - m.w) / 2, bounds.y + bounds.h / 2 + (m.ascent - m.descent) / 2, C().onError);
}
Element Badge(int count) { BadgeProps p; p.count = count; return makeElement<BadgeW>(p); }
Element BadgeText(std::string t) { BadgeProps p; p.text = std::move(t); return makeElement<BadgeW>(p); }

Vec2 BadgedW::onMeasure(const Constraints& c) {
  Vec2 s = kids[0]->measure(c.loosen());
  if (kids.size() > 1) kids[1]->measure(Constraints::loose(100, 100));
  return s;
}
void BadgedW::onPlace(Rect r) {
  kids[0]->place(r);
  if (kids.size() > 1) {
    Vec2 b = kids[1]->measure(Constraints::loose(100, 100));
    bool dotB = b.x <= 6;
    kids[1]->place({r.right() - (dotB ? 6.f : 12.f), r.y + (dotB ? 2.f : -2.f), b.x, b.y});
  }
}
Element Badged(Element child, int count) {
  std::vector<Element> k; k.push_back(std::move(child)); k.push_back(Badge(count));
  Element e; e.typeId = typeKey<BadgedW>(); e.make = [] { return std::unique_ptr<Widget>(new BadgedW()); };
  e.apply = [](Widget&) {}; e.kids = std::move(k);
  return e;
}

// ---------------------------------------------------------------- Image
void ImageW::setProps(const ImageProps& v) {
  p = v;
  img_ = v.img ? v.img : (v.path.empty() ? Image{} : Image::load(v.path));
}
Vec2 ImageW::onMeasure(const Constraints& c) {
  float iw = img_ ? (float)img_.width() : 0, ih = img_ ? (float)img_.height() : 0;
  if (iw <= 0) return c.constrain({0, 0});
  float w = iw, h = ih;
  if (c.maxW < INF && w > c.maxW) { h = h * c.maxW / w; w = c.maxW; }
  if (c.maxH < INF && h > c.maxH) { w = w * c.maxH / h; h = c.maxH; }
  return c.constrain({w, h});
}
void ImageW::paint(Canvas& cv) {
  if (img_) cv.image(img_, bounds, Corners::all(p.corner), p.fit, p.alpha);
  else cv.rrect(bounds, Corners::all(p.corner), C().surfaceContainerHighest);
}
Element ImageView(const std::string& path, Fit fit, float corner) { ImageProps p; p.path = path; p.fit = fit; p.corner = corner; return makeElement<ImageW>(p); }
Element ImageView(Image img, Fit fit, float corner) { ImageProps p; p.img = std::move(img); p.fit = fit; p.corner = corner; return makeElement<ImageW>(p); }

// ---------------------------------------------------------------- Expandable
Vec2 ExpandW::onMeasure(const Constraints& c) {
  Vec2 s = kids.empty() ? Vec2{0, 0} : kids[0]->measure({0, c.maxW, 0, INF});
  full_ = s.y;
  return {std::max(s.x, c.minW), full_ * clampf(f_.value, 0, 1.4f)};
}
void ExpandW::onPlace(Rect r) { if (!kids.empty()) kids[0]->place({r.x, r.y, r.w, full_}); }
Element Expandable(bool open, Element content) {
  std::vector<Element> k; k.push_back(std::move(content));
  return makeElement<ExpandW>(ExpandProps{open}, std::move(k));
}

Element Stack(std::vector<Element> kids, Align h, Align v) { return Box(std::move(kids), h, v); }

// ---------------------------------------------------------------- ListItem
Element Avatar(std::string text, float size) {
  TextStyle ts = theme().type.titleMedium;
  Element t = Text(std::move(text), ts, C().onPrimaryContainer);
  return Surface(C().primaryContainer, size / 2, {Box({std::move(t)}, Align::Center, Align::Center)}).size(size, size);
}
Element AvatarIcon(std::string icon, float size) {
  return Surface(C().primaryContainer, size / 2, {Box({Icon(std::move(icon), 24, C().onPrimaryContainer)}, Align::Center, Align::Center)}).size(size, size);
}
Element ListSubheader(std::string text) {
  return Text(std::move(text), theme().type.labelLarge, C().onSurfaceVariant).padding(Insets{16, 16, 16, 8});
}

Element ListItem(ListItemProps p, Element leading, Element trailing) {
  bool hasSup = !p.supporting.empty();
  int lines = p.lines ? p.lines : (hasSup ? (p.overline.empty() ? 2 : 3) : (p.overline.empty() ? 1 : 2));
  float minH = lines == 1 ? 56.f : lines == 2 ? 72.f : 88.f;
  Color cont = p.selected ? C().secondaryContainer : p.container;
  std::vector<Element> textCol;
  Color head = p.enabled ? (p.selected ? C().onSecondaryContainer : C().onSurface) : C().onSurface.alpha(0.38f);
  Color sup = p.enabled ? C().onSurfaceVariant : C().onSurface.alpha(0.38f);
  if (!p.overline.empty()) textCol.push_back(Text(p.overline, theme().type.labelSmall, sup));
  textCol.push_back(Text(p.headline, theme().type.bodyLarge, head));
  if (hasSup) textCol.push_back(Text(p.supporting, theme().type.bodyMedium, sup));
  std::vector<Element> row;
  bool hasLead = (bool)leading.typeId, hasTrail = (bool)trailing.typeId;
  if (hasLead) row.push_back(std::move(leading));
  row.push_back(Column(std::move(textCol), 0, Align::Start, Arrange::Center).flex(1));
  if (hasTrail) row.push_back(std::move(trailing));
  Element content = Row(std::move(row), 16, lines >= 3 ? Align::Start : Align::Center).padding(Insets{16, lines >= 3 ? 12.f : 8.f, 24, lines >= 3 ? 12.f : 8.f}).fillWidth();
  content.mod.minHeight = minH;
  SurfaceProps sp; sp.color = cont; sp.corner = p.corner; sp.clickable = p.enabled && (bool)p.onClick; sp.onClick = p.onClick;
  Element e = makeElement<SurfaceW>(sp, std::vector<Element>{std::move(content)});
  e.mod.fillW = true;
  if (p.divider) return Column({std::move(e), Divider(16)}).fillWidth();
  return e;
}
Element ListItem(std::string headline, std::string supporting, std::function<void()> onClick, Element leading, Element trailing) {
  ListItemProps p; p.headline = std::move(headline); p.supporting = std::move(supporting); p.onClick = std::move(onClick);
  return ListItem(std::move(p), std::move(leading), std::move(trailing));
}

// ---------------------------------------------------------------- Lazy list
void LazyW::buildVisible() {
  int n = p.cellW > 0 ? (int)start_.size() - 1 : p.count;      // number of rows in grid mode
  float off = off_.value;
  // first visible item by binary search on start_
  int lo = 0, hi = n;
  while (lo < hi) { int mid = (lo + hi) / 2; if (start_[mid + 1] <= off) lo = mid + 1; else hi = mid; }
  int first = std::max(0, lo - 1);
  int last = first;
  while (last < n && start_[last] < off + viewLen_ + 1) last++;
  last = std::min(n, last + 1);
  std::vector<std::unique_ptr<Widget>> next;
  std::vector<int> nextIdx;
  std::vector<bool> used(kids.size(), false);
  bool regen = gen_ != p.generation;
  int i0 = first, i1 = last;
  if (p.cellW > 0) { i0 = first * cols_; i1 = std::min(p.count, last * cols_); }
  for (int i = i0; i < i1; i++) {
    Element e = p.item(i);
    std::unique_ptr<Widget> w;
    for (size_t j = 0; j < kids.size(); j++)
      if (!used[j] && index_[j] == i && kids[j]->typeId == e.typeId) { w = std::move(kids[j]); used[j] = true; break; }
    if (w) reconcile(*w, e, app);
    else w = instantiate(e, this, app);
    next.push_back(std::move(w));
    nextIdx.push_back(i);
  }
  (void)regen;
  kids = std::move(next);
  index_ = std::move(nextIdx);
  gen_ = p.generation;
}

Vec2 LazyW::onMeasure(const Constraints& c) {
  int n = p.count;
  if (p.cellW > 0) {
    float W = (c.maxW < INF ? c.maxW : 300) - p.contentPadding.horiz();
    cols_ = std::max(1, (int)std::floor((W + p.spacing) / (p.cellW + p.spacing)));
    n = (p.count + cols_ - 1) / cols_;
  }
  start_.assign(n + 1, 0);
  float pos = p.horizontal ? p.contentPadding.l : p.contentPadding.t;
  for (int i = 0; i < n; i++) { start_[i] = pos; pos += (p.cellW > 0 ? p.heightOf(0) : p.heightOf(i)) + (i + 1 < n ? p.spacing : 0); }
  start_[n] = pos;
  contentLen_ = pos + (p.horizontal ? p.contentPadding.r : p.contentPadding.b);
  viewLen_ = p.horizontal ? (c.maxW < INF ? c.maxW : 400) : (c.maxH < INF ? c.maxH : 400);
  crossLen_ = p.horizontal ? (c.maxH < INF ? c.maxH : 100) : (c.maxW < INF ? c.maxW : 300);
  float maxOff = std::max(0.f, contentLen_ - viewLen_);
  target_ = clampf(target_, 0, maxOff);
  if (off_.value > maxOff) off_.snap(maxOff);
  if (p.offset) *p.offset = target_;
  buildVisible();
  float crossInner = crossLen_ - (p.horizontal ? p.contentPadding.vert() : p.contentPadding.horiz());
  for (size_t k = 0; k < kids.size(); k++) {
    if (p.cellW > 0) { kids[k]->measure(Constraints::tight(p.cellW, p.heightOf(0))); continue; }
    float len = p.heightOf(index_[k]);
    if (p.horizontal) kids[k]->measure(Constraints::tight(len, crossInner));
    else kids[k]->measure(Constraints::tight(crossInner, len));
  }
  return p.horizontal ? Vec2{viewLen_, std::max(crossLen_, c.minH)} : Vec2{std::max(crossLen_, c.minW), viewLen_};
}
void LazyW::onPlace(Rect r) {
  float off = off_.value;
  for (size_t k = 0; k < kids.size(); k++) {
    int i = index_[k];
    if (p.cellW > 0) {
      int row = i / cols_, col = i % cols_;
      float gx = r.x + p.contentPadding.l + col * (p.cellW + p.spacing);
      kids[k]->place({gx, r.y + start_[row] - off, p.cellW, p.heightOf(0)});
      continue;
    }
    float len = p.heightOf(i);
    if (p.horizontal) kids[k]->place({r.x + start_[i] - off, r.y + p.contentPadding.t, len, r.h - p.contentPadding.vert()});
    else kids[k]->place({r.x + p.contentPadding.l, r.y + start_[i] - off, r.w - p.contentPadding.horiz(), len});
  }
}
bool LazyW::onScroll(Vec2 d) {
  float maxOff = std::max(0.f, contentLen_ - viewLen_);
  if (maxOff <= 0) return false;
  float delta = p.horizontal ? (d.x != 0 ? d.x : d.y) : d.y;
  float nt = clampf(target_ + delta, 0, maxOff);
  if (nt == target_) return false;
  target_ = nt; off_.to(nt); lastT_ = app ? app->time() : 0;
  return true;
}
void LazyW::scrollToIndex(int i) {
  if (i < 0 || i >= p.count || start_.size() <= (size_t)i) return;
  float maxOff = std::max(0.f, contentLen_ - viewLen_);
  target_ = clampf(start_[i], 0, maxOff); off_.to(target_); lastT_ = app ? app->time() : 0;
}
void LazyW::revealChild(const Rect& r) {
  float maxOff = std::max(0.f, contentLen_ - viewLen_);
  if (maxOff <= 0) return;
  float lo = p.horizontal ? bounds.x : bounds.y, hi = p.horizontal ? bounds.right() : bounds.bottom();
  float rl = p.horizontal ? r.x : r.y, rh = p.horizontal ? r.right() : r.bottom();
  float t = target_;
  if (rl < lo) t -= lo - rl; else if (rh > hi) t += rh - hi;
  t = clampf(t, 0, maxOff);
  if (t != target_) { target_ = t; off_.to(t); lastT_ = app ? app->time() : 0; }
}
bool LazyW::tick(float dt) {
  bool m = off_.step(dt);
  float t = app ? app->time() : 0;
  float bt = (t - lastT_ < 0.9f) ? 1.f : 0.f;
  barAlpha_ += (bt - barAlpha_) * std::min(1.f, dt * (bt > barAlpha_ ? 25.f : 6.f));
  if (std::fabs(bt - barAlpha_) > 0.01f) m = true;
  return m;
}
void LazyW::paint(Canvas& cv) {
  float maxOff = std::max(0.f, contentLen_ - viewLen_);
  if (maxOff <= 0 || barAlpha_ < 0.02f) return;
  float th = std::max(32.f, viewLen_ * viewLen_ / contentLen_);
  float pos = (viewLen_ - th) * (off_.value / maxOff);
  Color c = C().onSurfaceVariant.alpha(0.5f * barAlpha_);
  if (p.horizontal) cv.rrect({bounds.x + pos, bounds.bottom() - 8, th, 4}, Corners::all(2), c);
  else cv.rrect({bounds.right() - 8, bounds.y + pos, 4, th}, Corners::all(2), c);
}
Element LazyListVar(int count, std::function<float(int)> heightOf, std::function<Element(int)> item, float* offset) {
  LazyProps p; p.count = count; p.heightOf = std::move(heightOf); p.item = std::move(item); p.offset = offset;
  return makeElement<LazyW>(p);
}
Element LazyGrid(int count, float cellW, float cellH, std::function<Element(int)> item, float spacing, float* offset) {
  LazyProps p; p.count = count; p.cellW = cellW; p.heightOf = [cellH](int) { return cellH; }; p.item = std::move(item); p.spacing = spacing; p.offset = offset;
  p.contentPadding = Insets::all(spacing);
  return makeElement<LazyW>(p);
}
Element LazyList(int count, float itemHeight, std::function<Element(int)> item, float* offset) {
  return LazyListVar(count, [itemHeight](int) { return itemHeight; }, std::move(item), offset);
}

}  // namespace m3
