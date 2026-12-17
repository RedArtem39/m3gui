#pragma once
#include "bars.hpp"

namespace m3 {

// ---------- Localisation of calendar strings ----------
struct CalendarStrings {
  std::string months[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  std::string monthsShort[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  std::string weekdaysShort[7] = {"M", "T", "W", "T", "F", "S", "S"};          // starting Monday
  std::string weekdaysLong[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  std::string selectDate = "Select date", selectTime = "Select time", am = "AM", pm = "PM", ok = "OK", cancel = "Cancel";
  int firstDay = 0;                                                             // 0 = Monday, 6 = Sunday
};
CalendarStrings& calendarStrings();
void useRussianCalendar();

struct Date { int y = 2026, m = 1, d = 1; bool valid() const { return d > 0; } };
int daysInMonth(int y, int m);
int weekdayOf(int y, int m, int d);    // 0 = Monday

// ---------- Date picker (single date or range) ----------
struct DatePickerProps {
  Date selected{2026, 1, 1};
  Date rangeEnd{0, 0, 0};            // valid when range mode
  bool range = false;
  Date today{0, 0, 0};
  Date min{0, 0, 0}, max{0, 0, 0};
  std::function<void(Date)> onSelect;
  std::function<void(Date, Date)> onRange;
};
class DatePickerW : public PressableW {
 public:
  DatePickerProps p;
  void setProps(const DatePickerProps& v);
  void paint(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onKey(const KeyEvent& e) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return c.constrain({360, 400}); }
 private:
  Rect gridCell(int row, int col) const;
  bool hitDay(Vec2 pt, Date& out) const;
  bool outOfRange(const Date& d) const;
  int viewY_ = 2026, viewM_ = 1;
  bool yearMode_ = false, inited_ = false, pickingEnd_ = false;
  float yearScroll_ = 0;
  Date hover_{0, 0, 0}, cursor_{0, 0, 0};
  Spring slide_{0, motion::defaultSpatial, 0.002f};
  int slideDir_ = 0;
};
Element DatePicker(Date selected, std::function<void(Date)> onSelect);
Element DateRangePicker(Date start, Date end, std::function<void(Date, Date)> onRange);
// modal dialog wrapper with title/OK/Cancel
Element DatePickerDialog(bool open, Date selected, std::function<void(Date)> onSelect, std::function<void()> onDismiss, std::function<void(Date)> onConfirm);

// ---------- Time picker ----------
struct TimePickerProps { int hour = 12, minute = 0; bool is24h = false; std::function<void(int, int)> onChange; };
class TimePickerW : public PressableW {
 public:
  TimePickerProps p;
  void setProps(const TimePickerProps& v) { p = v; }
  void paint(Canvas& cv) override;
  void onPointer(const PointerEvent& e) override;
  bool onKey(const KeyEvent& e) override;
  bool tick(float dt) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return c.constrain({328, 440}); }
 private:
  bool minuteMode_ = false, dragging_ = false;
  Spring sel_{0, motion::fastSpatial, 0.0005f};
  bool inited_ = false;
  Rect hourBox() const; Rect minBox() const; Rect amBox() const; Rect pmBox() const; Vec2 dialCenter() const;
  void setFromPoint(Vec2 pt, bool commit);
};
Element TimePicker(int hour, int minute, std::function<void(int, int)> onChange, bool is24h = false);
Element TimePickerDialog(bool open, int hour, int minute, std::function<void(int, int)> onChange, std::function<void()> onDismiss, std::function<void(int, int)> onConfirm, bool is24h = false);

// ---------- Carousel ----------
enum class CarouselKind { MultiBrowse, Uncontained, Hero };
struct CarouselItem { std::string image, title, subtitle; Color color = {0, 0, 0, 0}; };
struct CarouselProps {
  std::vector<CarouselItem> items;
  CarouselKind kind = CarouselKind::MultiBrowse;
  float height = 200, large = 186, small = 56, gap = 8;
  std::function<void(int)> onClick;
};
class CarouselW : public Widget {
 public:
  CarouselProps p;
  void setProps(const CarouselProps& v);
  bool interactive() const override { return true; }
  bool focusable() const override { return true; }
  bool onScroll(Vec2 d) override;
  bool onKey(const KeyEvent& e) override;
  void onPointer(const PointerEvent& e) override;
  bool tick(float dt) override;
  void paint(Canvas& cv) override;
 protected:
  Vec2 onMeasure(const Constraints& c) override { return {c.maxW < INF ? c.maxW : 400, p.height}; }
 private:
  std::vector<float> slots(float W) const;
  void layout(float W, std::vector<float>& x, std::vector<float>& w) const;
  Spring pos_{0, SpringSpec{1.f, 400.f}, 0.0005f};
  float target_ = 0, downX_ = 0, downPos_ = 0; bool dragging_ = false, moved_ = false; std::vector<Image> imgs_;
};
Element Carousel(std::vector<CarouselItem> items, CarouselKind kind = CarouselKind::MultiBrowse, float height = 200, std::function<void(int)> onClick = nullptr);

}  // namespace m3
