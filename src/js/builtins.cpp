#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <random>
#include "internal.hpp"

namespace js {

using Args = Value*;
#define FN [](Interp& I, const Value& th, Value* a, int n) -> Value
#define FNC [=](Interp& I, const Value& th, Value* a, int n) -> Value
#define ARG(i) (i < n ? a[i] : Value())

namespace {

Value num(double d) { return Value::num(d); }
Value boolean(bool b) { return Value::boolean(b); }

bool isFunc(const Value& v) { return v.isObj() && v.o->kind == Kind::Func; }

void needFn(Interp& I, const Value& f, const char* what = "callback") {
  if (!isFunc(f)) I.throwError("TypeError", I.inspect(f, 0) + " is not a function");
  (void)what;
}

// ---------------------------------------------------------------- iterators
struct IterObj : Obj {
  std::function<bool(Value&)> next;
  IterObj() { cls = "Iterator"; }
};
Value makeIter(Interp& I, std::function<bool(Value&)> f) {
  IterObj* it = I.make<IterObj>(); it->proto = I.IteratorProto; it->next = std::move(f);
  return Value::obj(it);
}
Value iterResult(Interp& I, bool done, const Value& v) {
  Obj* o = I.newObject();
  I.defineData(o, "value", v); I.defineData(o, "done", boolean(done));
  return Value::obj(o);
}

// ---------------------------------------------------------------- array helpers
ArrayObj* arrOf(Interp& I, const Value& th) {
  if (th.isObj() && th.o->kind == Kind::Array) return static_cast<ArrayObj*>(th.o);
  if (th.isObj() && th.o->kind != Kind::Func) {   // array-like → temporary copy (read-only methods)
    ArrayObj* t = I.newArray();
    double len = I.toNumber(I.get(th, "length")); if (std::isnan(len) || len < 0) len = 0;
    for (size_t i = 0; i < (size_t)len; i++) t->el.push_back(I.get(th, std::to_string(i)));
    return t;
  }
  if (th.isStr()) { ArrayObj* t = I.newArray(); I.iterate(th, [&](const Value& v) { t->el.push_back(v); return true; }); return t; }
  I.throwError("TypeError", "Array.prototype method called on incompatible receiver");
}
ArrayObj* mutArr(Interp& I, const Value& th) {
  if (th.isObj() && th.o->kind == Kind::Array) { if (th.o->frozen) I.throwError("TypeError", "Cannot modify a frozen array"); I.mutationEpoch++; return static_cast<ArrayObj*>(th.o); }
  I.throwError("TypeError", "Array method requires an array");
}
double relIdx(Interp& I, const Value& v, double len, double dflt) {
  if (v.isUndef()) return dflt;
  double r = toInteger(I, v);
  if (r < 0) return std::max(0.0, len + r);
  return std::min(r, len);
}

void mergeSort(Interp& I, std::vector<Value>& v, const std::function<bool(const Value&, const Value&)>& le) {
  if (v.size() < 2) return;
  std::vector<Value> tmp(v.size());
  std::function<void(size_t, size_t)> rec = [&](size_t lo, size_t hi) {
    if (hi - lo < 2) return;
    size_t mid = (lo + hi) / 2; rec(lo, mid); rec(mid, hi);
    size_t i = lo, j = mid, k = lo;
    while (i < mid && j < hi) tmp[k++] = le(v[i], v[j]) ? v[i++] : v[j++];
    while (i < mid) tmp[k++] = v[i++];
    while (j < hi) tmp[k++] = v[j++];
    for (size_t x = lo; x < hi; x++) v[x] = tmp[x];
  };
  rec(0, v.size()); (void)I;
}

void flatten(Interp& I, ArrayObj* src, double depth, std::vector<Value>& out) {
  for (auto& v : src->el) {
    if (depth >= 1 && v.isObj() && v.o->kind == Kind::Array) flatten(I, static_cast<ArrayObj*>(v.o), depth - 1, out);
    else out.push_back(v);
  }
}

// ---------------------------------------------------------------- unicode case
uint32_t cpUpper(uint32_t c) {
  if (c < 128) return (c >= 'a' && c <= 'z') ? c - 32 : c;
  if (c == 0xB5) return 0x39C;
  if ((c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 32;
  if (c == 0xFF) return 0x178;
  if (c >= 0x100 && c <= 0x17F) {
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c : c - 1;
    if (c == 0x131 || c == 0x138 || c == 0x149 || c == 0x17F) return c == 0x17F ? 'S' : c == 0x131 ? 'I' : c;
    return (c & 1) ? c - 1 : c;
  }
  if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) return c - 32;
  if (c == 0x3C2) return 0x3A3;
  if (c >= 0x3AC && c <= 0x3AF) return c == 0x3AC ? 0x386 : c - 37;
  if (c >= 0x430 && c <= 0x44F) return c - 32;
  if (c >= 0x450 && c <= 0x45F) return c - 80;
  if (c >= 0x460 && c <= 0x4FF && c != 0x482 && !(c >= 0x483 && c <= 0x489)) { if (c >= 0x4C1 && c <= 0x4CE) return (c & 1) ? c : c - 1; if (c == 0x4CF) return 0x4C0; return (c & 1) ? c - 1 : c; }
  if (c >= 0x561 && c <= 0x586) return c - 48;
  if (c >= 0x1E00 && c <= 0x1EFF) return (c & 1) ? c - 1 : c;
  return c;
}
uint32_t cpLower(uint32_t c) {
  if (c < 128) return (c >= 'A' && c <= 'Z') ? c + 32 : c;
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
  if (c == 0x178) return 0xFF;
  if (c >= 0x100 && c <= 0x17F) {
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c + 1 : c;
    if (c == 0x130) return 'i';
    if (c == 0x131 || c == 0x138 || c == 0x149 || c == 0x17F) return c;
    return (c & 1) ? c : c + 1;
  }
  if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return c + 32;
  if (c == 0x386) return 0x3AC;
  if (c >= 0x388 && c <= 0x38A) return c + 37;
  if (c >= 0x410 && c <= 0x42F) return c + 32;
  if (c >= 0x400 && c <= 0x40F) return c + 80;
  if (c >= 0x460 && c <= 0x4FF && c != 0x482 && !(c >= 0x483 && c <= 0x489)) { if (c == 0x4C0) return 0x4CF; if (c >= 0x4C1 && c <= 0x4CE) return (c & 1) ? c + 1 : c; return (c & 1) ? c : c + 1; }
  if (c >= 0x531 && c <= 0x556) return c + 48;
  if (c >= 0x1E00 && c <= 0x1EFF) return (c & 1) ? c : c + 1;
  return c;
}
std::string mapCase(const std::string& s, bool up) {
  std::u16string u = toU16(s);
  for (auto& c : u) {
    if (c == 0xDF && up) continue;
    c = (char16_t)(up ? cpUpper(c) : cpLower(c));
  }
  std::string r = fromU16(u);
  if (up) { size_t p = 0; while ((p = r.find("\xC3\x9F", p)) != std::string::npos) { r.replace(p, 2, "SS"); p += 2; } }
  return r;
}

bool isWs16(char16_t c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0xA0 || c == 0xFEFF || c == 0x2028 || c == 0x2029 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000; }
std::string trimStr(const std::string& s, bool start, bool end) {
  std::u16string u = toU16(s); size_t a = 0, b = u.size();
  if (start) while (a < b && isWs16(u[a])) a++;
  if (end) while (b > a && isWs16(u[b - 1])) b--;
  return fromU16(u.substr(a, b - a));
}

// ---------------------------------------------------------------- inspect
std::string quoteStr(const std::string& s) {
  char q = s.find('\'') == std::string::npos ? '\'' : (s.find('"') == std::string::npos ? '"' : '`');
  std::string o(1, q);
  for (char c : s) {
    if (c == q) { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n"; else if (c == '\t') o += "\\t"; else if (c == '\r') o += "\\r"; else if (c == '\\') o += "\\\\";
    else o += c;
  }
  return o + q;
}
bool isIdentName(const std::string& k) {
  if (k.empty() || std::isdigit((unsigned char)k[0])) return false;
  for (unsigned char c : k) if (!(std::isalnum(c) || c == '_' || c == '$' || c >= 0x80)) return false;
  return true;
}

std::string inspectImpl(Interp& I, const Value& v, int depth, int level, std::vector<Obj*>& seen, bool top);

std::string fmtItems(const std::vector<std::string>& items, const std::string& open, const std::string& close, int level, bool allowSingle = true) {
  if (items.empty()) return open + close;
  size_t total = open.size() + close.size() + 2;
  bool multi = false;
  for (auto& s : items) { total += s.size() + 2; if (s.find('\n') != std::string::npos) multi = true; }
  if (allowSingle && !multi && total <= 72) {
    std::string o = open + " ";
    for (size_t i = 0; i < items.size(); i++) { if (i) o += ", "; o += items[i]; }
    return o + " " + close;
  }
  std::string ind((level + 1) * 2, ' '), o = open + "\n";
  for (size_t i = 0; i < items.size(); i++) { o += ind + items[i] + (i + 1 < items.size() ? ",\n" : "\n"); }
  return o + std::string(level * 2, ' ') + close;
}

std::string inspectImpl(Interp& I, const Value& v, int depth, int level, std::vector<Obj*>& seen, bool top) {
  switch (v.t) {
    case Value::Undef: return "undefined";
    case Value::Null: return "null";
    case Value::Bool: return v.b ? "true" : "false";
    case Value::Num: return (v.n == 0 && std::signbit(v.n)) ? "-0" : Interp::numToString(v.n);
    case Value::String: return top ? v.s->s : quoteStr(v.s->s);
    case Value::Sym: return "Symbol(" + v.s->s.substr(1) + ")";
    default: break;
  }
  Obj* o = v.o;
  if (std::find(seen.begin(), seen.end(), o) != seen.end()) return "[Circular *1]";
  if (o->kind == Kind::Func) {
    auto* f = static_cast<FuncObj*>(o);
    std::string nm = f->fname.empty() && f->node && f->node->name ? *f->node->name : f->fname;
    if (f->isClass) return "[class " + (nm.empty() ? "(anonymous)" : nm) + (f->isDerived && f->proto ? " extends " + static_cast<FuncObj*>(f->proto)->fname : "") + "]";
    return std::string("[Function") + (nm.empty() ? " (anonymous)" : ": " + nm) + "]";
  }
  if (o->kind == Kind::Error) { Value st = I.get(v, "stack"); if (st.isStr()) return level == 0 ? st.s->s : "[" + st.s->s.substr(0, st.s->s.find('\n')) + "]"; }
  if (o->kind == Kind::Date) { return I.toString(I.protoCall(I.DateProto, "toISOString", v, {})); }
  if (o->kind == Kind::RegExp) return I.toString(I.protoCall(I.RegExpProto, "toString", v, {}));
  if (o->kind == Kind::Boxed) { auto* b = static_cast<BoxedObj*>(o); return "[" + o->cls + ": " + inspectImpl(I, b->prim, 0, 0, seen, false) + "]"; }
  if (depth < 0) return o->kind == Kind::Array ? "[Array]" : "[Object]";
  seen.push_back(o);
  std::vector<std::string> items;
  std::string result;
  if (o->kind == Kind::Array) {
    auto* a = static_cast<ArrayObj*>(o);
    size_t shown = 0;
    for (auto& e : a->el) { if (shown++ >= 100) { items.push_back("... " + std::to_string(a->el.size() - 100) + " more items"); break; } items.push_back(inspectImpl(I, e, depth - 1, level + 1, seen, false)); }
    for (auto& p : o->props.all()) if ((p.flags & P_ENUM) && p.key[0] != '\x01') items.push_back(p.key + ": " + inspectImpl(I, p.v, depth - 1, level + 1, seen, false));
    std::string pre = o->cls == "Arguments" ? "[Arguments] " : "";
    result = pre + fmtItems(items, "[", "]", level);
  } else if (o->kind == Kind::Map) {
    auto* m = static_cast<MapObj*>(o);
    for (auto& e : m->ents) if (!e.dead) items.push_back(m->isSet ? inspectImpl(I, e.k, depth - 1, level + 1, seen, false) : inspectImpl(I, e.k, depth - 1, level + 1, seen, false) + " => " + inspectImpl(I, e.v, depth - 1, level + 1, seen, false));
    result = std::string(m->isSet ? "Set(" : "Map(") + std::to_string(m->live) + ") " + fmtItems(items, "{", "}", level);
  } else {
    std::vector<std::string> keys; o->ownKeys(I, keys, true);
    for (auto& k : keys) {
      std::string ks = isIdentName(k) ? k : quoteStr(k);
      Prop* p = o->props.find(k);
      std::string vs;
      if (p && p->accessor()) vs = p->getter && p->setter ? "[Getter/Setter]" : p->getter ? "[Getter]" : "[Setter]";
      else if (o->kind == Kind::Host) { Value pv; try { pv = I.get(v, k); } catch (...) {} vs = inspectImpl(I, pv, depth - 1, level + 1, seen, false); }
      else vs = inspectImpl(I, p ? p->v : Value(), depth - 1, level + 1, seen, false);
      items.push_back(ks + ": " + vs);
    }
    std::string pre;
    if (o->proto && o->proto != I.ObjectProto) {
      Value ctor = I.getFrom(o->proto, "constructor", v);
      if (ctor.isObj() && ctor.o->kind == Kind::Func && !static_cast<FuncObj*>(ctor.o)->fname.empty()) pre = static_cast<FuncObj*>(ctor.o)->fname + " ";
    } else if (!o->proto) pre = "[Object: null prototype] ";
    if (o->kind == Kind::Host && o->cls != "Object") pre = o->cls + " ";
    result = pre + fmtItems(items, "{", "}", level);
  }
  seen.pop_back();
  return result;
}

}  // namespace

std::string Interp::inspect(const Value& v, int depthLimit) {
  std::vector<Obj*> seen;
  return inspectImpl(*this, v, depthLimit, 0, seen, false);
}

// ---------------------------------------------------------------- Map / Set support
size_t ValueHash::operator()(const Value& v) const {
  switch (v.t) {
    case Value::Num: { double d = v.n == 0 ? 0 : v.n; if (std::isnan(d)) return 0x7ff8; return std::hash<double>()(d); }
    case Value::String: return std::hash<std::string>()(v.s->s);
    case Value::Bool: return v.b ? 3 : 2;
    case Value::Undef: return 1; case Value::Null: return 4;
    case Value::Sym: return std::hash<void*>()(v.s);
    default: return std::hash<void*>()(v.o);
  }
}
MapObj* newMap(Interp& I, bool isSet) {
  MapObj* m = I.make<MapObj>(); m->isSet = isSet; m->cls = isSet ? "Set" : "Map"; m->proto = isSet ? I.SetProto : I.MapProto; return m;
}
static int mapFind(Interp& I, MapObj* m, const Value& k) {
  size_t h = ValueHash()(k);
  auto r = m->idx.equal_range(h);
  for (auto it = r.first; it != r.second; ++it) { auto& e = m->ents[it->second]; if (!e.dead && I.sameValueZero(e.k, k)) return (int)it->second; }
  return -1;
}
void mapSet(Interp& I, MapObj* m, const Value& k, const Value& v) {
  int ix = mapFind(I, m, k);
  if (ix >= 0) { m->ents[ix].v = v; return; }
  Value key = k; if (key.t == Value::Num && key.n == 0) key.n = 0;
  m->ents.push_back({key, v, false});
  m->idx.emplace(ValueHash()(k), (uint32_t)m->ents.size() - 1);
  m->live++; I.mutationEpoch++;
}

// ---------------------------------------------------------------- Date support
namespace {
const double kMsDay = 86400000.0;
int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t)doe - 719468;
}
void civilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = (int64_t)yoe + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y += m <= 2;
}
struct Parts { double y, mo, d, h, mi, s, ms, wd; };
Parts splitTime(double t) {
  double days = std::floor(t / kMsDay), rem = t - days * kMsDay;
  int64_t y; unsigned m, d; civilFromDays((int64_t)days, y, m, d);
  Parts p; p.y = (double)y; p.mo = m - 1; p.d = d;
  p.h = std::floor(rem / 3600000); p.mi = std::floor(std::fmod(rem, 3600000) / 60000); p.s = std::floor(std::fmod(rem, 60000) / 1000); p.ms = std::fmod(rem, 1000);
  p.wd = std::fmod(std::fmod(days + 4, 7) + 7, 7);
  return p;
}
double makeTime(double y, double mo, double d, double h, double mi, double s, double ms) {
  if (!std::isfinite(y + mo + d + h + mi + s + ms)) return NAN;
  double ym = y + std::floor(mo / 12), mn = std::fmod(mo, 12); if (mn < 0) mn += 12;
  double days = (double)daysFromCivil((int64_t)ym, (unsigned)mn + 1, 1) + (d - 1);
  return days * kMsDay + h * 3600000 + mi * 60000 + s * 1000 + ms;
}
double tzOffsetMs(double utcMs) {   // local - UTC
  time_t t = (time_t)std::floor(utcMs / 1000);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &t);
  long off = 0; { struct tm g; gmtime_s(&g, &t); g.tm_isdst = tmv.tm_isdst; off = (long)(difftime(mktime(&tmv), mktime(&g))); }
  return off * 1000.0;
#else
  localtime_r(&t, &tmv);
  return tmv.tm_gmtoff * 1000.0;
#endif
}
double localToUtc(double localMs) {
  double off = tzOffsetMs(localMs);
  off = tzOffsetMs(localMs - off);
  return localMs - off;
}
double nowMs() { return (double)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double timeClip(double t) { return (std::isfinite(t) && std::fabs(t) <= 8.64e15) ? std::trunc(t) + 0.0 : NAN; }

const char* kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

double parseDate(const std::string& s) {
  int y = 0, mo = 1, d = 1, h = 0, mi = 0, sec = 0, ms = 0; char tzs = 0; int tzh = 0, tzm = 0;
  const char* p = s.c_str(); int nread = 0;
  int sign = 1; if (*p == '+' || *p == '-') { sign = *p == '-' ? -1 : 1; p++; }
  if (std::sscanf(p, "%4d%n", &y, &nread) == 1 && nread >= 4) {
    y *= sign; p += nread;
    bool dateOnly = true;
    if (*p == '-') { if (std::sscanf(p, "-%2d%n", &mo, &nread) != 1) return NAN; p += nread; if (*p == '-') { if (std::sscanf(p, "-%2d%n", &d, &nread) != 1) return NAN; p += nread; } }
    if (*p == 'T' || *p == ' ') {
      dateOnly = false; p++;
      if (std::sscanf(p, "%2d:%2d%n", &h, &mi, &nread) != 2) return NAN; p += nread;
      if (*p == ':') { if (std::sscanf(p, ":%2d%n", &sec, &nread) != 1) return NAN; p += nread; if (*p == '.') { p++; int digits = 0; double frac = 0, scale = 100; while (std::isdigit((unsigned char)*p)) { if (digits < 3) { frac += (*p - '0') * scale; scale /= 10; } digits++; p++; } ms = (int)frac; } }
      if (*p == 'Z') { tzs = 'Z'; p++; }
      else if (*p == '+' || *p == '-') { tzs = *p; p++; if (std::sscanf(p, "%2d%n", &tzh, &nread) != 1) return NAN; p += nread; if (*p == ':') p++; if (std::isdigit((unsigned char)*p)) { std::sscanf(p, "%2d%n", &tzm, &nread); p += nread; } }
    }
    if (*p) return NAN;
    double t = makeTime(y, mo - 1, d, h, mi, sec, ms);
    if (dateOnly || tzs == 'Z') return t;
    if (tzs) return t - (tzs == '-' ? -1 : 1) * (tzh * 60 + tzm) * 60000.0;
    return localToUtc(t);
  }
  // "Mon Jan 02 2006 15:04:05", "Jan 2, 2006", "2 Jan 2006 15:04:05 GMT"
  std::string t = s; for (auto& c : t) if (c == ',') c = ' ';
  int mon = -1, day = -1, year = -1; bool gmt = false; int th = 0, tm = 0, ts = 0;
  size_t i = 0; std::vector<std::string> toks;
  while (i < t.size()) { while (i < t.size() && t[i] == ' ') i++; size_t j = i; while (j < t.size() && t[j] != ' ') j++; if (j > i) toks.push_back(t.substr(i, j - i)); i = j; }
  for (auto& tk : toks) {
    bool mfound = false;
    for (int k = 0; k < 12; k++) if (tk.size() >= 3 && strncasecmp(tk.c_str(), kMonths[k], 3) == 0) { mon = k; mfound = true; }
    if (mfound) continue;
    if (tk.find(':') != std::string::npos) { std::sscanf(tk.c_str(), "%d:%d:%d", &th, &tm, &ts); continue; }
    if (tk == "GMT" || tk == "UTC" || tk == "Z") { gmt = true; continue; }
    if (std::isdigit((unsigned char)tk[0])) { int v = std::atoi(tk.c_str()); if (tk.size() >= 3 || v > 31) year = v; else day = v; }
  }
  if (mon < 0 || day < 0 || year < 0) return NAN;
  double r = makeTime(year, mon, day, th, tm, ts, 0);
  return gmt ? r : localToUtc(r);
}

DateObj* thisDate(Interp& I, const Value& th) {
  if (th.isObj() && th.o->kind == Kind::Date) return static_cast<DateObj*>(th.o);
  I.throwError("TypeError", "this is not a Date object.");
}

std::string pad(int v, int w) { char b[16]; std::snprintf(b, sizeof b, "%0*d", w, v); return b; }
std::string isoString(double t) {
  Parts p = splitTime(t);
  int y = (int)p.y;
  std::string ys = (y >= 0 && y <= 9999) ? pad(y, 4) : (y < 0 ? "-" : "+") + pad(std::abs(y), 6);
  return ys + "-" + pad((int)p.mo + 1, 2) + "-" + pad((int)p.d, 2) + "T" + pad((int)p.h, 2) + ":" + pad((int)p.mi, 2) + ":" + pad((int)p.s, 2) + "." + pad((int)p.ms, 3) + "Z";
}
}  // namespace

Value dateFromMs(Interp& I, double ms) {
  DateObj* d = I.make<DateObj>(); d->proto = I.DateProto; d->t = timeClip(ms); return Value::obj(d);
}

// ---------------------------------------------------------------- number formatting
std::string numberToFixed(double d, int digits) {
  if (!std::isfinite(d)) return Interp::numToString(d);
  if (std::fabs(d) >= 1e21) return Interp::numToString(d);
  bool neg = d < 0; if (neg) d = -d;
  char buf[512];
  std::snprintf(buf, sizeof buf, "%.*f", digits + 30 > 340 ? 340 : digits + 30, d);
  std::string full = buf;
  size_t dot = full.find('.');
  std::string ip = full.substr(0, dot), fp = full.substr(dot + 1);
  std::string keep = fp.substr(0, digits), rest = fp.substr(digits);
  bool up = !rest.empty() && rest[0] >= '5';
  std::string all = ip + keep;
  if (up) {
    int i = (int)all.size() - 1;
    while (i >= 0) { if (all[i] == '9') { all[i] = '0'; i--; } else { all[i]++; break; } }
    if (i < 0) all = "1" + all;
  }
  std::string r = all.substr(0, all.size() - digits);
  if (digits > 0) r += "." + all.substr(all.size() - digits);
  bool zero = true; for (char c : r) if (c != '0' && c != '.') zero = false;
  return (neg && !zero ? "-" : "") + r;
}

// ---------------------------------------------------------------- JSON
namespace {
struct JsonParser {
  Interp& I; const std::string& s; size_t p = 0;
  JsonParser(Interp& i, const std::string& str) : I(i), s(str) {}
  [[noreturn]] void fail() {
    if (p >= s.size()) I.throwError("SyntaxError", "Unexpected end of JSON input");
    I.throwError("SyntaxError", std::string("Unexpected token ") + s[p] + " in JSON at position " + std::to_string(p));
  }
  void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) p++; }
  Value parse() {
    ws();
    if (p >= s.size()) fail();
    char c = s[p];
    if (c == '{') {
      p++; Obj* o = I.newObject(); Value ov = Value::obj(o); ws();
      if (p < s.size() && s[p] == '}') { p++; return ov; }
      for (;;) {
        ws(); if (p >= s.size() || s[p] != '"') fail();
        std::string k = str(); ws();
        if (p >= s.size() || s[p] != ':') fail();
        p++; Value v = parse(); I.defineData(o, k, v); ws();
        if (p < s.size() && s[p] == ',') { p++; continue; }
        if (p < s.size() && s[p] == '}') { p++; return ov; }
        fail();
      }
    }
    if (c == '[') {
      p++; ArrayObj* a = I.newArray(); Value av = Value::obj(a); ws();
      if (p < s.size() && s[p] == ']') { p++; return av; }
      for (;;) {
        a->el.push_back(parse()); ws();
        if (p < s.size() && s[p] == ',') { p++; continue; }
        if (p < s.size() && s[p] == ']') { p++; return av; }
        fail();
      }
    }
    if (c == '"') return I.str(str());
    if (s.compare(p, 4, "true") == 0) { p += 4; return boolean(true); }
    if (s.compare(p, 5, "false") == 0) { p += 5; return boolean(false); }
    if (s.compare(p, 4, "null") == 0) { p += 4; return Value::null(); }
    if (c == '-' || std::isdigit((unsigned char)c)) {
      size_t st = p; if (s[p] == '-') p++;
      if (p >= s.size() || !std::isdigit((unsigned char)s[p])) fail();
      if (s[p] == '0' && p + 1 < s.size() && std::isdigit((unsigned char)s[p + 1])) { p++; fail(); }
      while (p < s.size() && std::isdigit((unsigned char)s[p])) p++;
      if (p < s.size() && s[p] == '.') { p++; if (p >= s.size() || !std::isdigit((unsigned char)s[p])) fail(); while (p < s.size() && std::isdigit((unsigned char)s[p])) p++; }
      if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) { p++; if (p < s.size() && (s[p] == '+' || s[p] == '-')) p++; if (p >= s.size() || !std::isdigit((unsigned char)s[p])) fail(); while (p < s.size() && std::isdigit((unsigned char)s[p])) p++; }
      return num(std::strtod(s.substr(st, p - st).c_str(), nullptr));
    }
    fail();
  }
  std::string str() {
    p++; std::string o;
    while (p < s.size() && s[p] != '"') {
      unsigned char c = s[p];
      if (c < 0x20) fail();
      if (c == '\\') {
        p++; if (p >= s.size()) fail();
        char e = s[p++];
        switch (e) {
          case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break; case 'b': o += '\b'; break; case 'f': o += '\f'; break;
          case '/': o += '/'; break; case '\\': o += '\\'; break; case '"': o += '"'; break;
          case 'u': {
            auto hex4 = [&](uint32_t& cp) { cp = 0; for (int i = 0; i < 4; i++) { if (p >= s.size()) fail(); char h = s[p++]; int v = std::isdigit((unsigned char)h) ? h - '0' : (h | 32) >= 'a' && (h | 32) <= 'f' ? (h | 32) - 'a' + 10 : -1; if (v < 0) { p--; fail(); } cp = cp * 16 + v; } };
            uint32_t cp; hex4(cp);
            std::u16string u; u += (char16_t)cp;
            if (cp >= 0xD800 && cp < 0xDC00 && p + 1 < s.size() && s[p] == '\\' && s[p + 1] == 'u') { p += 2; uint32_t lo; hex4(lo); u += (char16_t)lo; }
            o += fromU16(u); break;
          }
          default: p--; fail();
        }
      } else { o += (char)c; p++; }
    }
    if (p >= s.size()) fail();
    p++; return o;
  }
};

std::string quoteJSONImpl(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break; case '\b': o += "\\b"; break; case '\f': o += "\\f"; break;
      default: if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += (char)c;
    }
  }
  return o + "\"";
}

struct JsonWriter {
  Interp& I; std::string gap; Value replacerFn; std::vector<std::string> allow; bool hasAllow = false; std::vector<Obj*> stack;
  bool write(const Value& holder, const std::string& key, Value v, const std::string& indent, std::string& out) {
    if (v.isObj()) { Value tj = I.get(v, "toJSON"); if (isFunc(tj)) v = I.call(tj, v, {I.str(key)}); }
    if (isFunc(replacerFn)) v = I.call(replacerFn, holder, {I.str(key), v});
    if (v.isObj() && v.o->kind == Kind::Boxed) v = static_cast<BoxedObj*>(v.o)->prim;
    switch (v.t) {
      case Value::Null: out += "null"; return true;
      case Value::Bool: out += v.b ? "true" : "false"; return true;
      case Value::Num: out += std::isfinite(v.n) ? Interp::numToString(v.n) : "null"; return true;
      case Value::String: out += quoteJSONImpl(v.s->s); return true;
      case Value::Object: break;
      default: return false;
    }
    if (v.o->kind == Kind::Func) return false;
    if (std::find(stack.begin(), stack.end(), v.o) != stack.end()) I.throwError("TypeError", "Converting circular structure to JSON");
    stack.push_back(v.o);
    std::string inner = indent + gap;
    if (v.o->kind == Kind::Array) {
      auto* a = static_cast<ArrayObj*>(v.o);
      if (a->el.empty()) out += "[]";
      else {
        out += "[";
        for (size_t i = 0; i < a->el.size(); i++) {
          if (i) out += ",";
          if (!gap.empty()) out += "\n" + inner;
          if (!write(v, std::to_string(i), a->el[i], inner, out)) out += "null";
        }
        if (!gap.empty()) out += "\n" + indent;
        out += "]";
      }
    } else {
      std::vector<std::string> keys = hasAllow ? allow : I.keysOf(v.o);
      bool any = false; out += "{";
      for (auto& k : keys) {
        if (hasAllow && !I.hasProperty(v.o, k)) continue;
        std::string tmp;
        Value pv = I.get(v, k);
        if (!write(v, k, pv, inner, tmp)) continue;
        if (any) out += ",";
        any = true;
        if (!gap.empty()) out += "\n" + inner;
        out += quoteJSONImpl(k) + (gap.empty() ? ":" : ": ") + tmp;
      }
      if (any && !gap.empty()) out += "\n" + indent;
      out += "}";
    }
    stack.pop_back();
    return true;
  }
};

Value reviveJSON(Interp& I, const Value& holder, const std::string& key, const Value& reviver) {
  Value val = I.get(holder, key);
  if (val.isObj()) {
    if (val.o->kind == Kind::Array) {
      auto* a = static_cast<ArrayObj*>(val.o);
      for (size_t i = 0; i < a->el.size(); i++) a->el[i] = reviveJSON(I, val, std::to_string(i), reviver);
    } else {
      for (auto& k : I.keysOf(val.o)) {
        Value nv = reviveJSON(I, val, k, reviver);
        if (nv.isUndef()) val.o->delOwn(I, k); else I.defineData(val.o, k, nv);
      }
    }
  }
  return I.call(reviver, holder, {I.str(key), val});
}
}  // namespace

std::string quoteJSON(const std::string& s) { return quoteJSONImpl(s); }

// ---------------------------------------------------------------- setup
static Value makeCtor(Interp& I, const std::string& name, int len, Obj* proto, NativeFn fn) {
  FuncObj* c = I.newNative(name, len, std::move(fn), true);
  I.defineData(c, "prototype", Value::obj(proto), 0);
  I.defineData(proto, "constructor", Value::obj(c), P_HIDDEN);
  I.defineData(I.global, name, Value::obj(c), P_HIDDEN);
  I.d->keep.push_back(c);
  return Value::obj(c);
}
static Obj* protoFor(Interp& I, Obj* dflt) {
  if (I.newTarget) { Value p = I.get(Value::obj(I.newTarget), "prototype"); if (p.isObj()) return p.o; }
  return dflt;
}
Value* const kNoArgs = nullptr;

void setupBuiltins(Interp& I) {
  Obj* G = I.global;
  I.defineData(G, "globalThis", Value::obj(G), P_HIDDEN);
  I.defineData(G, "NaN", num(NAN), 0);
  I.defineData(G, "Infinity", num(INFINITY), 0);
  I.defineData(G, "undefined", Value(), 0);

  // ---- Object
  {
    Value O = makeCtor(I, "Object", 1, I.ObjectProto, FN {
      if (I.newTarget && I.newTarget != I.get(Value::obj(I.global), "Object").o) { Obj* o = I.newObject(); o->proto = protoFor(I, I.ObjectProto); return Value::obj(o); }
      Value v = ARG(0);
      if (v.isNullish()) return Value::obj(I.newObject());
      return Value::obj(I.toObject(v));
    });
    Obj* C = O.o;
    I.defineFn(C, "keys", 1, FN { Value v = ARG(0); if (v.isNullish()) I.throwError("TypeError", "Cannot convert undefined or null to object"); ArrayObj* r = I.newArray(); if (v.isStr()) { size_t l = strLength(v.s); for (size_t i = 0; i < l; i++) r->el.push_back(I.str(std::to_string(i))); return Value::obj(r); } if (!v.isObj()) return Value::obj(r); for (auto& k : I.keysOf(v.o)) r->el.push_back(I.str(k)); return Value::obj(r); });
    I.defineFn(C, "values", 1, FN { Value v = ARG(0); if (v.isNullish()) I.throwError("TypeError", "Cannot convert undefined or null to object"); ArrayObj* r = I.newArray(); if (!v.isObj()) return Value::obj(r); for (auto& k : I.keysOf(v.o)) r->el.push_back(I.get(v, k)); return Value::obj(r); });
    I.defineFn(C, "entries", 1, FN { Value v = ARG(0); if (v.isNullish()) I.throwError("TypeError", "Cannot convert undefined or null to object"); ArrayObj* r = I.newArray(); if (!v.isObj()) return Value::obj(r); for (auto& k : I.keysOf(v.o)) r->el.push_back(Value::obj(I.newArray({I.str(k), I.get(v, k)}))); return Value::obj(r); });
    I.defineFn(C, "assign", 2, FN { Value t = ARG(0); if (!t.isObj()) I.throwError("TypeError", "Cannot convert undefined or null to object"); for (int i = 1; i < n; i++) if (a[i].isObj()) for (auto& k : I.keysOf(a[i].o)) I.put(t, k, I.get(a[i], k)); return t; });
    I.defineFn(C, "freeze", 1, FN { if (ARG(0).isObj()) { ARG(0).o->frozen = true; ARG(0).o->noExt = true; } return ARG(0); });
    I.defineFn(C, "isFrozen", 1, FN { return boolean(!ARG(0).isObj() || ARG(0).o->frozen); });
    I.defineFn(C, "seal", 1, FN { if (ARG(0).isObj()) { ARG(0).o->sealed = true; ARG(0).o->noExt = true; } return ARG(0); });
    I.defineFn(C, "isSealed", 1, FN { return boolean(!ARG(0).isObj() || ARG(0).o->sealed || ARG(0).o->frozen); });
    I.defineFn(C, "preventExtensions", 1, FN { if (ARG(0).isObj()) ARG(0).o->noExt = true; return ARG(0); });
    I.defineFn(C, "isExtensible", 1, FN { return boolean(ARG(0).isObj() && !ARG(0).o->noExt); });
    I.defineFn(C, "create", 2, FN {
      Value p = ARG(0); if (!p.isObj() && !p.isNull()) I.throwError("TypeError", "Object prototype may only be an Object or null");
      Obj* o = I.newObject(); o->proto = p.isObj() ? p.o : nullptr;
      if (ARG(1).isObj()) for (auto& k : I.keysOf(ARG(1).o)) I.call(I.get(Value::obj(I.global), "Object").isObj() ? I.get(I.get(Value::obj(I.global), "Object"), "defineProperty") : Value(), Value(), {Value::obj(o), I.str(k), I.get(ARG(1), k)});
      return Value::obj(o);
    });
    I.defineFn(C, "getPrototypeOf", 1, FN { Value v = ARG(0); if (v.isObj()) return v.o->proto ? Value::obj(v.o->proto) : Value::null(); if (v.isStr()) return Value::obj(I.StringProto); if (v.t == Value::Num) return Value::obj(I.NumberProto); if (v.t == Value::Bool) return Value::obj(I.BooleanProto); I.throwError("TypeError", "Cannot convert undefined or null to object"); });
    I.defineFn(C, "setPrototypeOf", 2, FN { if (ARG(0).isObj()) ARG(0).o->proto = ARG(1).isObj() ? ARG(1).o : nullptr; return ARG(0); });
    I.defineFn(C, "defineProperty", 3, FN {
      Value t = ARG(0), d = ARG(2);
      if (!t.isObj()) I.throwError("TypeError", "Object.defineProperty called on non-object");
      if (!d.isObj()) I.throwError("TypeError", "Property description must be an object");
      std::string key = I.toKey(ARG(1));
      Value g = I.get(d, "get"), s = I.get(d, "set");
      Prop* existing = t.o->props.find(key);
      uint8_t fl = existing ? existing->flags : 0;
      auto flag = [&](const char* nm, uint8_t bit) { if (I.hasProperty(d.o, nm)) { if (I.truthy(I.get(d, nm))) fl |= bit; else fl &= ~bit; } };
      flag("enumerable", P_ENUM); flag("configurable", P_CONF);
      if (isFunc(g) || isFunc(s)) {
        if (existing && !(existing->flags & P_CONF) && existing->accessor() == false) I.throwError("TypeError", "Cannot redefine property: " + key);
        I.defineAccessor(t.o, key, isFunc(g) ? g.o : nullptr, isFunc(s) ? s.o : nullptr, fl & ~P_WRITE);
      } else {
        flag("writable", P_WRITE);
        if (existing && !(existing->flags & P_CONF) && !(existing->flags & P_WRITE)) I.throwError("TypeError", "Cannot redefine property: " + key);
        Value v = I.hasProperty(d.o, "value") ? I.get(d, "value") : (existing ? existing->v : Value());
        if (t.o->kind == Kind::Array || t.o->kind == Kind::Host) { if (t.o->setOwn(I, key, v, t)) return t; }
        I.defineData(t.o, key, v, fl);
      }
      return t;
    });
    I.defineFn(C, "defineProperties", 2, FN { Value dp = I.get(I.get(Value::obj(I.global), "Object"), "defineProperty"); if (ARG(1).isObj()) for (auto& k : I.keysOf(ARG(1).o)) I.call(dp, Value(), {ARG(0), I.str(k), I.get(ARG(1), k)}); return ARG(0); });
    I.defineFn(C, "getOwnPropertyNames", 1, FN { ArrayObj* r = I.newArray(); if (ARG(0).isObj()) for (auto& k : I.keysOf(ARG(0).o, false)) r->el.push_back(I.str(k)); return Value::obj(r); });
    I.defineFn(C, "getOwnPropertySymbols", 1, FN { ArrayObj* r = I.newArray(); if (ARG(0).isObj()) for (auto& p : ARG(0).o->props.all()) if (!p.key.empty() && p.key[0] == '\x01') { Str* s = I.make<Str>(); s->s = p.key; r->el.push_back(Value::sym(s)); } return Value::obj(r); });
    I.defineFn(C, "getOwnPropertyDescriptor", 2, FN {
      Value t = ARG(0); if (!t.isObj()) return Value();
      std::string key = I.toKey(ARG(1));
      if (!t.o->hasOwn(I, key)) return Value();
      Obj* d = I.newObject();
      Prop* p = t.o->props.find(key);
      if (p && p->accessor()) { I.defineData(d, "get", p->getter ? Value::obj(p->getter) : Value()); I.defineData(d, "set", p->setter ? Value::obj(p->setter) : Value()); }
      else { Value out; t.o->getOwn(I, key, out, t); I.defineData(d, "value", out); I.defineData(d, "writable", boolean(!t.o->frozen && (!p || (p->flags & P_WRITE)))); }
      I.defineData(d, "enumerable", boolean(p ? (p->flags & P_ENUM) : (t.o->kind == Kind::Array && key != "length") || t.o->kind == Kind::Host));
      I.defineData(d, "configurable", boolean(!t.o->frozen && (!p || (p->flags & P_CONF))));
      return Value::obj(d);
    });
    I.defineFn(C, "fromEntries", 1, FN { Obj* o = I.newObject(); I.iterate(ARG(0), [&](const Value& e) { I.defineData(o, I.toKey(I.getIdx(e, 0)), I.getIdx(e, 1)); return true; }); return Value::obj(o); });
    I.defineFn(C, "is", 2, FN { Value x = ARG(0), y = ARG(1); if (x.t == Value::Num && y.t == Value::Num) { if (std::isnan(x.n) && std::isnan(y.n)) return boolean(true); if (x.n == 0 && y.n == 0) return boolean(std::signbit(x.n) == std::signbit(y.n)); } return boolean(I.strictEquals(x, y)); });
    I.defineFn(C, "hasOwn", 2, FN { return boolean(I.toObject(ARG(0))->hasOwn(I, I.toKey(ARG(1)))); });

    Obj* P = I.ObjectProto;
    I.defineFn(P, "hasOwnProperty", 1, FN { return boolean(I.toObject(th)->hasOwn(I, I.toKey(ARG(0)))); });
    I.defineFn(P, "isPrototypeOf", 1, FN { if (!ARG(0).isObj() || !th.isObj()) return boolean(false); for (Obj* p = ARG(0).o->proto; p; p = p->proto) if (p == th.o) return boolean(true); return boolean(false); });
    I.defineFn(P, "propertyIsEnumerable", 1, FN { std::string k = I.toKey(ARG(0)); Obj* o = I.toObject(th); Prop* p = o->props.find(k); if (p) return boolean(p->flags & P_ENUM); return boolean(o->hasOwn(I, k) && o->kind == Kind::Array); });
    I.defineFn(P, "toString", 0, FN {
      if (th.isUndef()) return I.str("[object Undefined]"); if (th.isNull()) return I.str("[object Null]");
      std::string c = th.isObj() ? (th.o->kind == Kind::Func ? "Function" : th.o->cls) : th.isStr() ? "String" : th.t == Value::Num ? "Number" : th.t == Value::Bool ? "Boolean" : "Symbol";
      return I.str("[object " + c + "]");
    });
    I.defineFn(P, "toLocaleString", 0, FN { return I.call(I.get(th, "toString"), th); });
    I.defineFn(P, "valueOf", 0, FN { return th.isObj() ? th : Value::obj(I.toObject(th)); });
    FuncObj* getProto = I.newNative("__proto__", 0, FN { if (!th.isObj()) return Value(); return th.o->proto ? Value::obj(th.o->proto) : Value::null(); });
    FuncObj* setProto = I.newNative("__proto__", 1, FN { if (th.isObj()) th.o->proto = ARG(0).isObj() ? ARG(0).o : (ARG(0).isNull() ? nullptr : th.o->proto); return Value(); });
    I.defineAccessor(P, "__proto__", getProto, setProto, P_CONF);
  }

  // ---- Function
  {
    Value F = makeCtor(I, "Function", 1, I.FunctionProto, FN {
      std::string params, body;
      for (int i = 0; i < n - 1; i++) { if (i) params += ","; params += I.toString(a[i]); }
      if (n > 0) body = I.toString(a[n - 1]);
      std::string src = "(function anonymous(" + params + "\n) {\n" + body + "\n})";
      try { return I.run(src, "<Function>"); } catch (SyntaxErr& e) { I.throwError("SyntaxError", e.msg); }
    });
    (void)F;
    Obj* P = I.FunctionProto;
    I.defineFn(P, "call", 1, FN { return I.callv(th, ARG(0), n > 1 ? a + 1 : nullptr, n > 1 ? n - 1 : 0); });
    I.defineFn(P, "apply", 2, FN {
      std::vector<Value> args;
      if (ARG(1).isObj()) { ArrayObj* arr = arrOf(I, ARG(1)); args = arr->el; }
      return I.callv(th, ARG(0), args.data(), (int)args.size());
    });
    I.defineFn(P, "bind", 1, FN {
      if (!isFunc(th)) I.throwError("TypeError", "Bind must be called on a function");
      FuncObj* b = I.make<FuncObj>(); b->proto = I.FunctionProto; b->boundTarget = th.o; b->boundThis = ARG(0);
      for (int i = 1; i < n; i++) b->boundArgs.push_back(a[i]);
      b->isCtor = static_cast<FuncObj*>(th.o)->isCtor;
      b->fname = "bound " + I.toString(I.get(th, "name"));
      b->flen = std::max(0, (int)I.toNumber(I.get(th, "length")) - std::max(0, n - 1));
      return Value::obj(b);
    });
    I.defineFn(P, "toString", 0, FN {
      if (!isFunc(th)) I.throwError("TypeError", "Function.prototype.toString requires that 'this' be a Function");
      auto* f = static_cast<FuncObj*>(th.o);
      if (f->node && !f->node->src.empty()) return I.str(f->node->src);
      return I.str("function " + f->fname + "() { [native code] }");
    });
    I.defineData(P, I.symHasInstance.s->s, Value(), P_HIDDEN);
    P->props.erase(I.symHasInstance.s->s);
  }

  // ---- Symbol
  {
    FuncObj* S = I.newNative("Symbol", 0, FN {
      if (I.newTarget) I.throwError("TypeError", "Symbol is not a constructor");
      Str* s = I.make<Str>(); I.d->symCounter++;
      s->s = std::string("\x01") + (ARG(0).isUndef() ? "" : I.toString(ARG(0))) + "\x02" + std::to_string(I.d->symCounter);
      return Value::sym(s);
    }, false);
    I.defineData(S, "prototype", Value::obj(I.SymbolProto), 0);
    I.defineData(I.SymbolProto, "constructor", Value::obj(S), P_HIDDEN);
    I.defineData(I.global, "Symbol", Value::obj(S), P_HIDDEN);
    I.d->keep.push_back(S);
    I.defineData(S, "iterator", I.symIterator, 0); I.defineData(S, "hasInstance", I.symHasInstance, 0);
    I.defineData(S, "toPrimitive", I.symToPrimitive, 0); I.defineData(S, "asyncIterator", I.symAsyncIterator, 0);
    // Symbol.for needs Str storage; keep a simple Str-based registry via a hidden object
    Obj* reg = I.newObject(); I.d->keep.push_back(reg);
    I.defineFn(S, "for", 1, [reg](Interp& I, const Value&, Value* a, int n) -> Value {
      std::string k = "\x01" + I.toString(ARG(0));
      Prop* p = reg->props.find(k);
      if (p) return p->v;
      Str* s = I.make<Str>(); s->s = k; Value v = Value::sym(s);
      I.defineData(reg, k, v, 0); return v;
    });
    I.defineFn(S, "keyFor", 1, FN { if (ARG(0).t != Value::Sym) return Value(); std::string s = ARG(0).s->s; if (s.find('\x02') != std::string::npos) return Value(); return I.str(s.substr(1)); });
    I.defineFn(I.SymbolProto, "toString", 0, FN { Value s = th.isObj() && th.o->kind == Kind::Boxed ? static_cast<BoxedObj*>(th.o)->prim : th; std::string d = s.s->s.substr(1); size_t p = d.find('\x02'); if (p != std::string::npos) d = d.substr(0, p); return I.str("Symbol(" + d + ")"); });
    FuncObj* descG = I.newNative("description", 0, FN { Value s = th.isObj() && th.o->kind == Kind::Boxed ? static_cast<BoxedObj*>(th.o)->prim : th; std::string d = s.s->s.substr(1); size_t p = d.find('\x02'); if (p != std::string::npos) d = d.substr(0, p); return I.str(d); });
    I.defineAccessor(I.SymbolProto, "description", descG, nullptr, P_CONF);
    I.defineFn(I.SymbolProto, "valueOf", 0, FN { return th.isObj() && th.o->kind == Kind::Boxed ? static_cast<BoxedObj*>(th.o)->prim : th; });
  }

  // ---- Error types
  {
    auto errCtor = [&](const std::string& name, Obj* proto, Obj* parentCtor) {
      Value c = makeCtor(I, name, 1, proto, [proto](Interp& I, const Value&, Value* a, int n) -> Value {
        Obj* pr = protoFor(I, proto);
        Obj* e = makeErrorObj(I, pr, ARG(0).isUndef() ? "" : I.toString(ARG(0)));
        if (ARG(1).isObj() && I.hasProperty(ARG(1).o, "cause")) I.defineData(e, "cause", I.get(ARG(1), "cause"), P_HIDDEN);
        return Value::obj(e);
      });
      if (parentCtor) c.o->proto = parentCtor;
      I.defineData(proto, "name", I.str(name), P_HIDDEN);
      I.defineData(proto, "message", I.str(""), P_HIDDEN);
      return c;
    };
    Value E = errCtor("Error", I.ErrorProto, nullptr);
    I.defineFn(I.ErrorProto, "toString", 0, FN {
      std::string name = "Error", msg;
      Value nv = I.get(th, "name"); if (!nv.isUndef()) name = I.toString(nv);
      Value mv = I.get(th, "message"); if (!mv.isUndef()) msg = I.toString(mv);
      if (msg.empty()) return I.str(name); if (name.empty()) return I.str(msg);
      return I.str(name + ": " + msg);
    });
    I.defineFn(E.o, "captureStackTrace", 1, FN { return Value(); });
    for (const char* nm : {"TypeError", "RangeError", "SyntaxError", "ReferenceError", "EvalError", "URIError"}) {
      Obj* p = I.newObject(); p->proto = I.ErrorProto;
      errCtor(nm, p, E.o);
    }
  }

  // ---- iterator protos
  {
    I.defineFn(I.IteratorProto, "next", 0, FN {
      IterObj* it = dynamic_cast<IterObj*>(th.isObj() ? th.o : nullptr);
      if (!it) I.throwError("TypeError", "next method called on incompatible receiver");
      Value v;
      if (!it->next) return iterResult(I, true, Value());
      if (it->next(v)) return iterResult(I, false, v);
      it->next = nullptr; return iterResult(I, true, Value());
    });
    I.defineData(I.IteratorProto, I.symIterator.s->s, Value::obj(I.newNative("[Symbol.iterator]", 0, FN { return th; })), P_HIDDEN);
    // iterator helper methods (ES2025 style) on every iterator
    I.defineFn(I.IteratorProto, "toArray", 0, FN { ArrayObj* r = I.newArray(); I.iterate(th, [&](const Value& v) { r->el.push_back(v); return true; }); return Value::obj(r); });
  }

  // ---- Array
  {
    Value A = makeCtor(I, "Array", 1, I.ArrayProto, FN {
      ArrayObj* r = I.newArray(); r->proto = protoFor(I, I.ArrayProto);
      if (n == 1 && a[0].t == Value::Num) {
        if (a[0].n < 0 || a[0].n != std::floor(a[0].n) || a[0].n > 50000000) I.throwError("RangeError", "Invalid array length");
        r->el.resize((size_t)a[0].n);
      } else for (int i = 0; i < n; i++) r->el.push_back(a[i]);
      return Value::obj(r);
    });
    Obj* C = A.o;
    I.defineFn(C, "isArray", 1, FN { return boolean(ARG(0).isObj() && ARG(0).o->kind == Kind::Array); });
    I.defineFn(C, "of", 0, FN { return Value::obj(I.newArray(std::vector<Value>(a, a + n))); });
    I.defineFn(C, "from", 1, FN {
      ArrayObj* r = I.newArray(); Value src = ARG(0), fn = ARG(1);
      if (src.isNullish()) I.throwError("TypeError", "undefined is not iterable");
      auto push = [&](const Value& v) { r->el.push_back(isFunc(fn) ? I.call(fn, ARG(2), {v, num((double)r->el.size())}) : v); };
      bool iterable = src.isStr() || (src.isObj() && isFunc(I.get(src, I.symIterator.s->s)));
      if (iterable) I.iterate(src, [&](const Value& v) { push(v); return true; });
      else if (src.isObj()) { double len = I.toNumber(I.get(src, "length")); if (std::isnan(len)) len = 0; for (size_t i = 0; i < (size_t)len; i++) push(I.get(src, std::to_string(i))); }
      return Value::obj(r);
    });
    Obj* P = I.ArrayProto;
    I.defineFn(P, "push", 1, FN { ArrayObj* r = mutArr(I, th); for (int i = 0; i < n; i++) r->el.push_back(a[i]); return num((double)r->el.size()); });
    I.defineFn(P, "pop", 0, FN { ArrayObj* r = mutArr(I, th); if (r->el.empty()) return Value(); Value v = r->el.back(); r->el.pop_back(); return v; });
    I.defineFn(P, "shift", 0, FN { ArrayObj* r = mutArr(I, th); if (r->el.empty()) return Value(); Value v = r->el.front(); r->el.erase(r->el.begin()); return v; });
    I.defineFn(P, "unshift", 1, FN { ArrayObj* r = mutArr(I, th); r->el.insert(r->el.begin(), a, a + n); return num((double)r->el.size()); });
    I.defineFn(P, "slice", 2, FN { ArrayObj* r = arrOf(I, th); double len = (double)r->el.size(), s = relIdx(I, ARG(0), len, 0), e = relIdx(I, ARG(1), len, len); ArrayObj* o = I.newArray(); for (double i = s; i < e; i++) o->el.push_back(r->el[(size_t)i]); return Value::obj(o); });
    I.defineFn(P, "splice", 2, FN {
      ArrayObj* r = mutArr(I, th); double len = (double)r->el.size();
      double s = relIdx(I, ARG(0), len, 0);
      double dc = n == 0 ? 0 : n == 1 ? len - s : std::min(std::max(toInteger(I, ARG(1)), 0.0), len - s);
      ArrayObj* removed = I.newArray(std::vector<Value>(r->el.begin() + (size_t)s, r->el.begin() + (size_t)(s + dc)));
      r->el.erase(r->el.begin() + (size_t)s, r->el.begin() + (size_t)(s + dc));
      if (n > 2) r->el.insert(r->el.begin() + (size_t)s, a + 2, a + n);
      return Value::obj(removed);
    });
    I.defineFn(P, "concat", 1, FN {
      ArrayObj* r = arrOf(I, th); ArrayObj* o = I.newArray(r->el);
      for (int i = 0; i < n; i++) { if (a[i].isObj() && a[i].o->kind == Kind::Array) { auto* x = static_cast<ArrayObj*>(a[i].o); o->el.insert(o->el.end(), x->el.begin(), x->el.end()); } else o->el.push_back(a[i]); }
      return Value::obj(o);
    });
    I.defineFn(P, "join", 1, FN {
      ArrayObj* r = arrOf(I, th); std::string sep = ARG(0).isUndef() ? "," : I.toString(ARG(0)), o;
      for (size_t i = 0; i < r->el.size(); i++) { if (i) o += sep; if (!r->el[i].isNullish()) o += I.toString(r->el[i]); }
      return I.str(o);
    });
    I.defineFn(P, "toString", 0, FN { return I.call(I.get(th, "join"), th); });
    I.defineFn(P, "reverse", 0, FN { ArrayObj* r = mutArr(I, th); std::reverse(r->el.begin(), r->el.end()); return th; });
    I.defineFn(P, "indexOf", 1, FN { ArrayObj* r = arrOf(I, th); double s = relIdx(I, ARG(1), (double)r->el.size(), 0); for (size_t i = (size_t)s; i < r->el.size(); i++) if (I.strictEquals(r->el[i], ARG(0))) return num((double)i); return num(-1); });
    I.defineFn(P, "lastIndexOf", 1, FN { ArrayObj* r = arrOf(I, th); for (int i = (int)r->el.size() - 1; i >= 0; i--) if (I.strictEquals(r->el[i], ARG(0))) return num(i); return num(-1); });
    I.defineFn(P, "includes", 1, FN { ArrayObj* r = arrOf(I, th); for (auto& v : r->el) if (I.sameValueZero(v, ARG(0))) return boolean(true); return boolean(false); });
    I.defineFn(P, "at", 1, FN { ArrayObj* r = arrOf(I, th); double i = toInteger(I, ARG(0)); if (i < 0) i += (double)r->el.size(); return (i >= 0 && i < (double)r->el.size()) ? r->el[(size_t)i] : Value(); });
    I.defineFn(P, "fill", 1, FN { ArrayObj* r = mutArr(I, th); double len = (double)r->el.size(), s = relIdx(I, ARG(1), len, 0), e = relIdx(I, ARG(2), len, len); for (double i = s; i < e; i++) r->el[(size_t)i] = ARG(0); return th; });
    I.defineFn(P, "flat", 0, FN { ArrayObj* r = arrOf(I, th); std::vector<Value> out; flatten(I, r, ARG(0).isUndef() ? 1 : I.toNumber(ARG(0)), out); return Value::obj(I.newArray(out)); });
    I.defineFn(P, "forEach", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (size_t i = 0; i < r->el.size(); i++) I.call(ARG(0), ARG(1), {r->el[i], num((double)i), th}); return Value(); });
    I.defineFn(P, "map", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); ArrayObj* o = I.newArray(); o->el.reserve(r->el.size()); for (size_t i = 0; i < r->el.size(); i++) o->el.push_back(I.call(ARG(0), ARG(1), {r->el[i], num((double)i), th})); return Value::obj(o); });
    I.defineFn(P, "flatMap", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); ArrayObj* o = I.newArray(); for (size_t i = 0; i < r->el.size(); i++) { Value v = I.call(ARG(0), ARG(1), {r->el[i], num((double)i), th}); if (v.isObj() && v.o->kind == Kind::Array) { auto* x = static_cast<ArrayObj*>(v.o); o->el.insert(o->el.end(), x->el.begin(), x->el.end()); } else o->el.push_back(v); } return Value::obj(o); });
    I.defineFn(P, "filter", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); ArrayObj* o = I.newArray(); for (size_t i = 0; i < r->el.size(); i++) { Value v = r->el[i]; if (I.truthy(I.call(ARG(0), ARG(1), {v, num((double)i), th}))) o->el.push_back(v); } return Value::obj(o); });
    I.defineFn(P, "some", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (size_t i = 0; i < r->el.size(); i++) if (I.truthy(I.call(ARG(0), ARG(1), {r->el[i], num((double)i), th}))) return boolean(true); return boolean(false); });
    I.defineFn(P, "every", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (size_t i = 0; i < r->el.size(); i++) if (!I.truthy(I.call(ARG(0), ARG(1), {r->el[i], num((double)i), th}))) return boolean(false); return boolean(true); });
    I.defineFn(P, "find", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (size_t i = 0; i < r->el.size(); i++) { Value v = r->el[i]; if (I.truthy(I.call(ARG(0), ARG(1), {v, num((double)i), th}))) return v; } return Value(); });
    I.defineFn(P, "findIndex", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (size_t i = 0; i < r->el.size(); i++) if (I.truthy(I.call(ARG(0), ARG(1), {r->el[i], num((double)i), th}))) return num((double)i); return num(-1); });
    I.defineFn(P, "findLast", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (int i = (int)r->el.size() - 1; i >= 0; i--) { Value v = r->el[i]; if (I.truthy(I.call(ARG(0), ARG(1), {v, num(i), th}))) return v; } return Value(); });
    I.defineFn(P, "findLastIndex", 1, FN { ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); for (int i = (int)r->el.size() - 1; i >= 0; i--) if (I.truthy(I.call(ARG(0), ARG(1), {r->el[i], num(i), th}))) return num(i); return num(-1); });
    I.defineFn(P, "reduce", 1, FN {
      ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); size_t i = 0; Value acc;
      if (n >= 2) acc = a[1]; else { if (r->el.empty()) I.throwError("TypeError", "Reduce of empty array with no initial value"); acc = r->el[i++]; }
      for (; i < r->el.size(); i++) acc = I.call(ARG(0), Value(), {acc, r->el[i], num((double)i), th});
      return acc;
    });
    I.defineFn(P, "reduceRight", 1, FN {
      ArrayObj* r = arrOf(I, th); needFn(I, ARG(0)); int i = (int)r->el.size() - 1; Value acc;
      if (n >= 2) acc = a[1]; else { if (r->el.empty()) I.throwError("TypeError", "Reduce of empty array with no initial value"); acc = r->el[i--]; }
      for (; i >= 0; i--) acc = I.call(ARG(0), Value(), {acc, r->el[i], num(i), th});
      return acc;
    });
    I.defineFn(P, "sort", 1, FN {
      ArrayObj* r = mutArr(I, th); Value cmp = ARG(0);
      if (!cmp.isUndef() && !isFunc(cmp)) I.throwError("TypeError", "The comparison function must be either a function or undefined");
      std::vector<Value> defined, undefs;
      for (auto& v : r->el) (v.isUndef() ? undefs : defined).push_back(v);
      auto le = [&](const Value& x, const Value& y) -> bool {
        if (isFunc(cmp)) { double d = I.toNumber(I.call(cmp, Value(), {x, y})); return !(d > 0); }
        if (x.t == Value::Num && y.t == Value::Num && false) return x.n <= y.n;
        return I.toString(x) <= I.toString(y);
      };
      mergeSort(I, defined, le);
      r->el = defined; r->el.insert(r->el.end(), undefs.begin(), undefs.end());
      return th;
    });
    I.defineFn(P, "toSorted", 1, FN { ArrayObj* c = I.newArray(arrOf(I, th)->el); return I.call(I.get(Value::obj(I.ArrayProto), "sort"), Value::obj(c), {ARG(0)}); });
    I.defineFn(P, "toReversed", 0, FN { std::vector<Value> v = arrOf(I, th)->el; std::reverse(v.begin(), v.end()); return Value::obj(I.newArray(v)); });
    I.defineFn(P, "with", 2, FN { std::vector<Value> v = arrOf(I, th)->el; double i = toInteger(I, ARG(0)); if (i < 0) i += (double)v.size(); if (i < 0 || i >= (double)v.size()) I.throwError("RangeError", "Invalid index"); v[(size_t)i] = ARG(1); return Value::obj(I.newArray(v)); });
    I.defineFn(P, "keys", 0, FN { ArrayObj* r = arrOf(I, th); size_t i = 0; return makeIter(I, [r, i](Value& out) mutable { if (i >= r->el.size()) return false; out = num((double)i++); return true; }); });
    FuncObj* values = I.newNative("values", 0, FN { Value hold = th; ArrayObj* r = th.isObj() && th.o->kind == Kind::Array ? static_cast<ArrayObj*>(th.o) : arrOf(I, th); size_t i = 0; return makeIter(I, [r, i, hold](Value& out) mutable { if (i >= r->el.size()) return false; out = r->el[i++]; return true; }); });
    I.defineData(P, "values", Value::obj(values), P_HIDDEN);
    I.defineData(P, I.symIterator.s->s, Value::obj(values), P_HIDDEN);
    I.defineFn(P, "entries", 0, FN { ArrayObj* r = arrOf(I, th); size_t i = 0; return makeIter(I, [&I, r, i](Value& out) mutable { if (i >= r->el.size()) return false; out = Value::obj(I.newArray({num((double)i), r->el[i]})); i++; return true; }); });
  }

  // ---- String
  {
    Value S = makeCtor(I, "String", 1, I.StringProto, FN {
      std::string s = n == 0 ? "" : (ARG(0).t == Value::Sym ? I.toString(I.protoCall(I.SymbolProto, "toString", ARG(0), {})) : I.toString(a[0]));
      if (I.newTarget) { Value b = makeBoxed(I, I.str(s)); b.o->proto = protoFor(I, I.StringProto); return b; }
      return I.str(s);
    });
    Obj* C = S.o;
    I.defineFn(C, "fromCharCode", 1, FN { std::u16string u; for (int i = 0; i < n; i++) u += (char16_t)toUint32(I.toNumber(a[i])); return I.str(fromU16(u)); });
    I.defineFn(C, "fromCodePoint", 1, FN { std::u16string u; for (int i = 0; i < n; i++) { double c = I.toNumber(a[i]); if (c < 0 || c > 0x10FFFF || c != std::floor(c)) I.throwError("RangeError", "Invalid code point " + I.toString(a[i])); uint32_t cp = (uint32_t)c; if (cp >= 0x10000) { cp -= 0x10000; u += (char16_t)(0xD800 + (cp >> 10)); u += (char16_t)(0xDC00 + (cp & 0x3FF)); } else u += (char16_t)cp; } return I.str(fromU16(u)); });
    I.defineFn(C, "raw", 1, FN { Value raw = I.get(ARG(0), "raw"); std::string o; size_t len = (size_t)I.toNumber(I.get(raw, "length")); for (size_t i = 0; i < len; i++) { o += I.toString(I.get(raw, std::to_string(i))); if (i + 1 < len && (int)i + 1 < n) o += I.toString(a[i + 1]); } return I.str(o); });
    Obj* P = I.StringProto;
    auto thisStr = [](Interp& I, const Value& th) -> Str* {
      if (th.isStr()) return th.s;
      if (th.isObj() && th.o->kind == Kind::Boxed && static_cast<BoxedObj*>(th.o)->prim.isStr()) return static_cast<BoxedObj*>(th.o)->prim.s;
      if (th.isNullish()) I.throwError("TypeError", "String.prototype method called on null or undefined");
      return I.str(I.toString(th)).s;
    };
#define SELF Str* self = thisStr(I, th)
    static auto T = thisStr;
    (void)T;
    I.defineFn(P, "toString", 0, FNC { return Value::str(thisStr(I, th)); });
    I.defineFn(P, "valueOf", 0, FNC { return Value::str(thisStr(I, th)); });
    I.defineFn(P, "charAt", 1, FNC { SELF; double i = toInteger(I, ARG(0)); return I.str(i < 0 ? "" : strSlice(self, (size_t)i, (size_t)i + 1)); });
    I.defineFn(P, "charCodeAt", 1, FNC { SELF; double i = toInteger(I, ARG(0)); if (isAscii(self)) return (i >= 0 && i < (double)self->s.size()) ? num((unsigned char)self->s[(size_t)i]) : num(NAN); std::u16string u = toU16(self->s); return (i >= 0 && i < (double)u.size()) ? num(u[(size_t)i]) : num(NAN); });
    I.defineFn(P, "codePointAt", 1, FNC { SELF; double i = toInteger(I, ARG(0)); std::u16string u = toU16(self->s); if (i < 0 || i >= (double)u.size()) return Value(); uint32_t c = u[(size_t)i]; if (c >= 0xD800 && c < 0xDC00 && (size_t)i + 1 < u.size() && u[(size_t)i + 1] >= 0xDC00 && u[(size_t)i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (u[(size_t)i + 1] - 0xDC00); return num(c); });
    I.defineFn(P, "at", 1, FNC { SELF; double i = toInteger(I, ARG(0)); double len = (double)strLength(self); if (i < 0) i += len; if (i < 0 || i >= len) return Value(); return I.str(strSlice(self, (size_t)i, (size_t)i + 1)); });
    I.defineFn(P, "indexOf", 1, FNC {
      SELF; std::string sub = I.toString(ARG(0));
      if (isAscii(self)) { double from = std::min(std::max(toInteger(I, ARG(1)), 0.0), (double)self->s.size()); size_t p = self->s.find(sub, (size_t)from); return num(p == std::string::npos ? -1 : (double)p); }
      std::u16string u = toU16(self->s), s2 = toU16(sub); size_t from = (size_t)std::min(std::max(toInteger(I, ARG(1)), 0.0), (double)u.size()); size_t p = u.find(s2, from); return num(p == std::u16string::npos ? -1 : (double)p);
    });
    I.defineFn(P, "lastIndexOf", 1, FNC { SELF; std::u16string u = toU16(self->s), s2 = toU16(I.toString(ARG(0))); size_t p = u.rfind(s2); return num(p == std::u16string::npos ? -1 : (double)p); });
    I.defineFn(P, "includes", 1, FNC { SELF; if (ARG(0).isObj() && ARG(0).o->kind == Kind::RegExp) I.throwError("TypeError", "First argument to String.prototype.includes must not be a regular expression"); std::u16string u = toU16(self->s), s2 = toU16(I.toString(ARG(0))); size_t from = (size_t)std::min(std::max(toInteger(I, ARG(1)), 0.0), (double)u.size()); return boolean(u.find(s2, from) != std::u16string::npos); });
    I.defineFn(P, "startsWith", 1, FNC { SELF; std::u16string u = toU16(self->s), s2 = toU16(I.toString(ARG(0))); size_t from = (size_t)std::min(std::max(toInteger(I, ARG(1)), 0.0), (double)u.size()); return boolean(u.compare(from, s2.size(), s2) == 0 && from + s2.size() <= u.size()); });
    I.defineFn(P, "endsWith", 1, FNC { SELF; std::u16string u = toU16(self->s), s2 = toU16(I.toString(ARG(0))); size_t end = ARG(1).isUndef() ? u.size() : (size_t)std::min(std::max(toInteger(I, ARG(1)), 0.0), (double)u.size()); if (s2.size() > end) return boolean(false); return boolean(u.compare(end - s2.size(), s2.size(), s2) == 0); });
    I.defineFn(P, "slice", 2, FNC { SELF; double len = (double)strLength(self), s = relIdx(I, ARG(0), len, 0), e = relIdx(I, ARG(1), len, len); return I.str(strSlice(self, (size_t)s, (size_t)std::max(s, e))); });
    I.defineFn(P, "substring", 2, FNC { SELF; double len = (double)strLength(self); double s = std::min(std::max(toInteger(I, ARG(0)), 0.0), len), e = ARG(1).isUndef() ? len : std::min(std::max(toInteger(I, ARG(1)), 0.0), len); if (s > e) std::swap(s, e); return I.str(strSlice(self, (size_t)s, (size_t)e)); });
    I.defineFn(P, "substr", 2, FNC { SELF; double len = (double)strLength(self), s = relIdx(I, ARG(0), len, 0), l = ARG(1).isUndef() ? len - s : std::min(std::max(toInteger(I, ARG(1)), 0.0), len - s); return I.str(strSlice(self, (size_t)s, (size_t)(s + l))); });
    I.defineFn(P, "toUpperCase", 0, FNC { SELF; return I.str(mapCase(self->s, true)); });
    I.defineFn(P, "toLowerCase", 0, FNC { SELF; return I.str(mapCase(self->s, false)); });
    I.defineFn(P, "toLocaleUpperCase", 0, FNC { SELF; return I.str(mapCase(self->s, true)); });
    I.defineFn(P, "toLocaleLowerCase", 0, FNC { SELF; return I.str(mapCase(self->s, false)); });
    I.defineFn(P, "trim", 0, FNC { SELF; return I.str(trimStr(self->s, true, true)); });
    I.defineFn(P, "trimStart", 0, FNC { SELF; return I.str(trimStr(self->s, true, false)); });
    I.defineFn(P, "trimEnd", 0, FNC { SELF; return I.str(trimStr(self->s, false, true)); });
    I.defineFn(P, "padStart", 2, FNC { SELF; double t = toInteger(I, ARG(0)); std::u16string u = toU16(self->s), f = ARG(1).isUndef() ? u" " : toU16(I.toString(ARG(1))); if (t <= (double)u.size() || f.empty()) return Value::str(self); std::u16string p; while (p.size() < (size_t)t - u.size()) p += f; p.resize((size_t)t - u.size()); return I.str(fromU16(p + u)); });
    I.defineFn(P, "padEnd", 2, FNC { SELF; double t = toInteger(I, ARG(0)); std::u16string u = toU16(self->s), f = ARG(1).isUndef() ? u" " : toU16(I.toString(ARG(1))); if (t <= (double)u.size() || f.empty()) return Value::str(self); std::u16string p; while (p.size() < (size_t)t - u.size()) p += f; p.resize((size_t)t - u.size()); return I.str(fromU16(u + p)); });
    I.defineFn(P, "repeat", 1, FNC { SELF; double c = toInteger(I, ARG(0)); if (c < 0 || std::isinf(c) || c * (double)self->s.size() > 5e8) I.throwError("RangeError", "Invalid count value: " + I.toString(ARG(0))); std::string o; o.reserve(self->s.size() * (size_t)c); for (int i = 0; i < (int)c; i++) o += self->s; return I.str(o); });
    I.defineFn(P, "concat", 1, FNC { SELF; std::string o = self->s; for (int i = 0; i < n; i++) o += I.toString(a[i]); return I.str(o); });
    I.defineFn(P, "localeCompare", 1, FNC {
      SELF; std::string x = self->s, y = I.toString(ARG(0));
      std::string lx = mapCase(x, false), ly = mapCase(y, false);
      int c = lx.compare(ly); if (c == 0) c = -x.compare(y);   // lowercase sorts before uppercase
      return num(c < 0 ? -1 : c > 0 ? 1 : 0);
    });
    I.defineFn(P, "normalize", 0, FNC { SELF; return Value::str(self); });
    I.defineFn(P, "toWellFormed", 0, FNC { SELF; return Value::str(self); });
    FuncObj* sit = I.newNative("[Symbol.iterator]", 0, FNC { SELF; Value hold = Value::str(self); std::u16string u = toU16(self->s); size_t i = 0; return makeIter(I, [&I, u, i, hold](Value& out) mutable { if (i >= u.size()) return false; size_t k = (u[i] >= 0xD800 && u[i] < 0xDC00 && i + 1 < u.size()) ? 2 : 1; out = I.str(fromU16(u.substr(i, k))); i += k; return true; }); });
    I.defineData(P, I.symIterator.s->s, Value::obj(sit), P_HIDDEN);
    // split/replace/match are in regex.cpp (they accept RegExp arguments)
  }

  // ---- Number / Boolean
  {
    Value N = makeCtor(I, "Number", 1, I.NumberProto, FN {
      double d = n == 0 ? 0 : I.toNumber(a[0]);
      if (I.newTarget) { Value b = makeBoxed(I, num(d)); b.o->proto = protoFor(I, I.NumberProto); return b; }
      return num(d);
    });
    Obj* C = N.o;
    I.defineData(C, "MAX_SAFE_INTEGER", num(9007199254740991.0), 0); I.defineData(C, "MIN_SAFE_INTEGER", num(-9007199254740991.0), 0);
    I.defineData(C, "MAX_VALUE", num(1.7976931348623157e308), 0); I.defineData(C, "MIN_VALUE", num(5e-324), 0);
    I.defineData(C, "EPSILON", num(2.220446049250313e-16), 0); I.defineData(C, "NaN", num(NAN), 0);
    I.defineData(C, "POSITIVE_INFINITY", num(INFINITY), 0); I.defineData(C, "NEGATIVE_INFINITY", num(-INFINITY), 0);
    I.defineFn(C, "isInteger", 1, FN { return boolean(ARG(0).t == Value::Num && std::isfinite(ARG(0).n) && ARG(0).n == std::floor(ARG(0).n)); });
    I.defineFn(C, "isSafeInteger", 1, FN { return boolean(ARG(0).t == Value::Num && std::isfinite(ARG(0).n) && ARG(0).n == std::floor(ARG(0).n) && std::fabs(ARG(0).n) <= 9007199254740991.0); });
    I.defineFn(C, "isFinite", 1, FN { return boolean(ARG(0).t == Value::Num && std::isfinite(ARG(0).n)); });
    I.defineFn(C, "isNaN", 1, FN { return boolean(ARG(0).t == Value::Num && std::isnan(ARG(0).n)); });
    FuncObj* pf = I.newNative("parseFloat", 1, FN {
      std::string s = trimStr(I.toString(ARG(0)), true, false);
      if (s.compare(0, 8, "Infinity") == 0 || s.compare(0, 9, "+Infinity") == 0) return num(INFINITY);
      if (s.compare(0, 9, "-Infinity") == 0) return num(-INFINITY);
      size_t i = 0; if (i < s.size() && (s[i] == '+' || s[i] == '-')) i++;
      size_t ds = i; while (i < s.size() && std::isdigit((unsigned char)s[i])) i++;
      if (i < s.size() && s[i] == '.') { i++; while (i < s.size() && std::isdigit((unsigned char)s[i])) i++; }
      if (i == ds || (i == ds + 1 && s[ds] == '.')) return num(NAN);
      if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) { size_t j = i + 1; if (j < s.size() && (s[j] == '+' || s[j] == '-')) j++; if (j < s.size() && std::isdigit((unsigned char)s[j])) { while (j < s.size() && std::isdigit((unsigned char)s[j])) j++; i = j; } }
      return num(std::strtod(s.substr(0, i).c_str(), nullptr));
    });
    FuncObj* pi = I.newNative("parseInt", 2, FN {
      std::string s = trimStr(I.toString(ARG(0)), true, false); int radix = (int)toInt32(I.toNumber(ARG(1)));
      size_t i = 0; bool neg = false;
      if (i < s.size() && (s[i] == '+' || s[i] == '-')) { neg = s[i] == '-'; i++; }
      if (radix == 0) radix = 10; else if (radix < 2 || radix > 36) return num(NAN);
      if ((ARG(1).isUndef() || radix == 16) && i + 1 < s.size() && s[i] == '0' && (s[i + 1] | 32) == 'x') { radix = 16; i += 2; }
      double v = 0; bool any = false;
      for (; i < s.size(); i++) { int dg = std::isdigit((unsigned char)s[i]) ? s[i] - '0' : std::isalpha((unsigned char)s[i]) ? (s[i] | 32) - 'a' + 10 : 99; if (dg >= radix) break; v = v * radix + dg; any = true; }
      return any ? num(neg ? -v : v) : num(NAN);
    });
    I.defineData(C, "parseFloat", Value::obj(pf), P_HIDDEN); I.defineData(C, "parseInt", Value::obj(pi), P_HIDDEN);
    I.defineData(G, "parseFloat", Value::obj(pf), P_HIDDEN); I.defineData(G, "parseInt", Value::obj(pi), P_HIDDEN);
    I.defineFn(G, "isNaN", 1, FN { return boolean(std::isnan(I.toNumber(ARG(0)))); });
    I.defineFn(G, "isFinite", 1, FN { return boolean(std::isfinite(I.toNumber(ARG(0)))); });
    Obj* P = I.NumberProto;
    auto thisNum = [](Interp& I, const Value& th) -> double {
      if (th.t == Value::Num) return th.n;
      if (th.isObj() && th.o->kind == Kind::Boxed && static_cast<BoxedObj*>(th.o)->prim.t == Value::Num) return static_cast<BoxedObj*>(th.o)->prim.n;
      I.throwError("TypeError", "Number.prototype method called on incompatible receiver");
    };
    I.defineFn(P, "toString", 1, FNC { double d = thisNum(I, th); int r = ARG(0).isUndef() ? 10 : (int)toInteger(I, ARG(0)); if (r < 2 || r > 36) I.throwError("RangeError", "toString() radix must be between 2 and 36"); return I.str(Interp::numToString(d, r)); });
    I.defineFn(P, "toLocaleString", 0, FNC {
      double d = thisNum(I, th); if (!std::isfinite(d)) return I.str(Interp::numToString(d));
      int maxFrac = 3, minFrac = 0;
      if (ARG(1).isObj()) { Value mx = I.get(ARG(1), "maximumFractionDigits"), mn = I.get(ARG(1), "minimumFractionDigits"); if (!mx.isUndef()) maxFrac = (int)I.toNumber(mx); if (!mn.isUndef()) { minFrac = (int)I.toNumber(mn); maxFrac = std::max(maxFrac, minFrac); } }
      std::string s = numberToFixed(std::fabs(d), maxFrac);
      size_t dot = s.find('.'); std::string ip = dot == std::string::npos ? s : s.substr(0, dot), fp = dot == std::string::npos ? "" : s.substr(dot + 1);
      while ((int)fp.size() > minFrac && !fp.empty() && fp.back() == '0') fp.pop_back();
      std::string g; for (size_t i = 0; i < ip.size(); i++) { if (i && (ip.size() - i) % 3 == 0) g += ','; g += ip[i]; }
      return I.str((d < 0 ? "-" : "") + g + (fp.empty() ? "" : "." + fp));
    });
    I.defineFn(P, "valueOf", 0, FNC { return num(thisNum(I, th)); });
    I.defineFn(P, "toFixed", 1, FNC { double d = thisNum(I, th); double f = toInteger(I, ARG(0)); if (f < 0 || f > 100) I.throwError("RangeError", "toFixed() digits argument must be between 0 and 100"); return I.str(numberToFixed(d, (int)f)); });
    I.defineFn(P, "toPrecision", 1, FNC {
      double d = thisNum(I, th); if (ARG(0).isUndef() || !std::isfinite(d)) return I.str(Interp::numToString(d));
      int p = (int)toInteger(I, ARG(0)); if (p < 1 || p > 100) I.throwError("RangeError", "toPrecision() argument must be between 1 and 100");
      if (d == 0) return I.str(p > 1 ? "0." + std::string(p - 1, '0') : "0");
      int e = (int)std::floor(std::log10(std::fabs(d)));
      char buf[160]; std::snprintf(buf, sizeof buf, "%.*e", p - 1, d);
      e = std::atoi(std::strchr(buf, 'e') + 1);
      if (e < -6 || e >= p) { std::string m(buf, std::strchr(buf, 'e')); return I.str(m + "e" + (e < 0 ? "-" : "+") + std::to_string(std::abs(e))); }
      return I.str(numberToFixed(d, std::max(0, p - 1 - e)));
    });
    I.defineFn(P, "toExponential", 1, FNC {
      double d = thisNum(I, th); if (!std::isfinite(d)) return I.str(Interp::numToString(d));
      char buf[160]; int f = ARG(0).isUndef() ? 16 : (int)toInteger(I, ARG(0));
      if (ARG(0).isUndef()) { std::string s = Interp::numToString(std::fabs(d)); std::snprintf(buf, sizeof buf, "%.16e", d); }
      else std::snprintf(buf, sizeof buf, "%.*e", f, d);
      std::string m(buf, std::strchr(buf, 'e')); int e = std::atoi(std::strchr(buf, 'e') + 1);
      if (ARG(0).isUndef() && m.find('.') != std::string::npos) { while (m.back() == '0') m.pop_back(); if (m.back() == '.') m.pop_back(); }
      return I.str(m + "e" + (e < 0 ? "-" : "+") + std::to_string(std::abs(e)));
    });

    Value B = makeCtor(I, "Boolean", 1, I.BooleanProto, FN {
      bool b = I.truthy(ARG(0));
      if (I.newTarget) { Value x = makeBoxed(I, boolean(b)); x.o->proto = protoFor(I, I.BooleanProto); return x; }
      return boolean(b);
    });
    (void)B;
    auto thisBool = [](Interp& I, const Value& th) -> bool {
      if (th.t == Value::Bool) return th.b;
      if (th.isObj() && th.o->kind == Kind::Boxed) return static_cast<BoxedObj*>(th.o)->prim.b;
      I.throwError("TypeError", "Boolean.prototype method called on incompatible receiver");
    };
    I.defineFn(I.BooleanProto, "toString", 0, FNC { return I.str(thisBool(I, th) ? "true" : "false"); });
    I.defineFn(I.BooleanProto, "valueOf", 0, FNC { return boolean(thisBool(I, th)); });
  }

  // ---- Math
  {
    Obj* M = I.newObject(); I.defineData(G, "Math", Value::obj(M), P_HIDDEN);
    I.defineData(M, "PI", num(M_PI), 0); I.defineData(M, "E", num(M_E), 0); I.defineData(M, "LN2", num(M_LN2), 0); I.defineData(M, "LN10", num(M_LN10), 0);
    I.defineData(M, "LOG2E", num(M_LOG2E), 0); I.defineData(M, "LOG10E", num(M_LOG10E), 0); I.defineData(M, "SQRT2", num(M_SQRT2), 0); I.defineData(M, "SQRT1_2", num(M_SQRT1_2), 0);
#define M1(name, expr) I.defineFn(M, name, 1, FN { double x = I.toNumber(ARG(0)); (void)x; return num(expr); })
    M1("abs", std::fabs(x)); M1("floor", std::floor(x)); M1("ceil", std::ceil(x)); M1("trunc", std::trunc(x)); M1("sqrt", std::sqrt(x)); M1("cbrt", std::cbrt(x));
    M1("sin", std::sin(x)); M1("cos", std::cos(x)); M1("tan", std::tan(x)); M1("asin", std::asin(x)); M1("acos", std::acos(x)); M1("atan", std::atan(x));
    M1("sinh", std::sinh(x)); M1("cosh", std::cosh(x)); M1("tanh", std::tanh(x)); M1("asinh", std::asinh(x)); M1("acosh", std::acosh(x)); M1("atanh", std::atanh(x));
    M1("exp", std::exp(x)); M1("expm1", std::expm1(x)); M1("log", std::log(x)); M1("log2", std::log2(x)); M1("log10", std::log10(x)); M1("log1p", std::log1p(x));
    M1("sign", std::isnan(x) ? NAN : x > 0 ? 1 : x < 0 ? -1 : x); M1("fround", (double)(float)x);
    M1("round", (std::isfinite(x) ? std::floor(x + 0.5) : x));
    M1("clz32", toUint32(x) == 0 ? 32 : __builtin_clz(toUint32(x)));
    I.defineFn(M, "atan2", 2, FN { return num(std::atan2(I.toNumber(ARG(0)), I.toNumber(ARG(1)))); });
    I.defineFn(M, "pow", 2, FN { double x = I.toNumber(ARG(0)), y = I.toNumber(ARG(1)); if (std::isnan(y)) return num(NAN); if (y == 0) return num(1); if (std::fabs(x) == 1 && std::isinf(y)) return num(NAN); return num(std::pow(x, y)); });
    I.defineFn(M, "imul", 2, FN { return num((int32_t)((uint32_t)toInt32(I.toNumber(ARG(0))) * (uint32_t)toInt32(I.toNumber(ARG(1))))); });
    I.defineFn(M, "max", 2, FN { double r = -INFINITY; for (int i = 0; i < n; i++) { double x = I.toNumber(a[i]); if (std::isnan(x)) return num(NAN); if (x > r || (x == 0 && r == 0 && !std::signbit(x))) r = x; } return num(r); });
    I.defineFn(M, "min", 2, FN { double r = INFINITY; for (int i = 0; i < n; i++) { double x = I.toNumber(a[i]); if (std::isnan(x)) return num(NAN); if (x < r || (x == 0 && r == 0 && std::signbit(x))) r = x; } return num(r); });
    I.defineFn(M, "hypot", 2, FN { double s = 0; for (int i = 0; i < n; i++) { double x = I.toNumber(a[i]); s += x * x; } return num(std::sqrt(s)); });
    static std::mt19937_64 rng((uint64_t)std::chrono::steady_clock::now().time_since_epoch().count());
    I.defineFn(M, "random", 0, FN { return num((double)(rng() >> 11) / 9007199254740992.0); });
  }

  // ---- JSON
  {
    Obj* J = I.newObject(); I.defineData(G, "JSON", Value::obj(J), P_HIDDEN);
    I.defineFn(J, "parse", 2, FN {
      std::string s = I.toString(ARG(0)); JsonParser p(I, s);
      Value v = p.parse(); p.ws(); if (p.p < s.size()) p.fail();
      if (isFunc(ARG(1))) { Obj* h = I.newObject(); I.defineData(h, "", v); return reviveJSON(I, Value::obj(h), "", ARG(1)); }
      return v;
    });
    I.defineFn(J, "stringify", 3, FN {
      JsonWriter w{I}; Value rep = ARG(1), sp = ARG(2);
      if (isFunc(rep)) w.replacerFn = rep;
      else if (rep.isObj() && rep.o->kind == Kind::Array) { w.hasAllow = true; for (auto& v : static_cast<ArrayObj*>(rep.o)->el) w.allow.push_back(I.toString(v)); }
      if (sp.isObj() && sp.o->kind == Kind::Boxed) sp = static_cast<BoxedObj*>(sp.o)->prim;
      if (sp.t == Value::Num) w.gap = std::string((size_t)std::min(10.0, std::max(0.0, sp.n)), ' ');
      else if (sp.isStr()) w.gap = sp.s->s.substr(0, 10);
      Obj* h = I.newObject(); I.defineData(h, "", ARG(0));
      std::string out;
      if (!w.write(Value::obj(h), "", ARG(0), "", out)) return Value();
      return I.str(out);
    });
  }

  // ---- Map / Set
  {
    for (int pass = 0; pass < 2; pass++) {
      bool isSet = pass == 1; Obj* P = isSet ? I.SetProto : I.MapProto;
      makeCtor(I, isSet ? "Set" : "Map", 0, P, [isSet](Interp& I, const Value&, Value* a, int n) -> Value {
        if (!I.newTarget) I.throwError("TypeError", std::string("Constructor ") + (isSet ? "Set" : "Map") + " requires 'new'");
        MapObj* m = newMap(I, isSet); m->proto = protoFor(I, isSet ? I.SetProto : I.MapProto);
        if (!ARG(0).isNullish()) I.iterate(ARG(0), [&](const Value& e) { if (isSet) mapSet(I, m, e, e); else { if (!e.isObj()) I.throwError("TypeError", "Iterator value " + I.toString(e) + " is not an entry object"); mapSet(I, m, I.getIdx(e, 0), I.getIdx(e, 1)); } return true; });
        return Value::obj(m);
      });
      I.defineData(I.global, isSet ? "WeakSet" : "WeakMap", I.get(Value::obj(I.global), isSet ? "Set" : "Map"), P_HIDDEN);
      auto self = [](Interp& I, const Value& th) -> MapObj* { if (th.isObj() && th.o->kind == Kind::Map) return static_cast<MapObj*>(th.o); I.throwError("TypeError", "Method called on incompatible receiver"); };
      static auto S = self; (void)S;
      I.defineFn(P, "has", 1, FNC { MapObj* m = self(I, th); return boolean(mapFind(I, m, ARG(0)) >= 0); });
      I.defineFn(P, "delete", 1, FNC { MapObj* m = self(I, th); int ix = mapFind(I, m, ARG(0)); if (ix < 0) return boolean(false); m->ents[ix].dead = true; m->ents[ix].k = Value(); m->ents[ix].v = Value(); m->live--; I.mutationEpoch++; return boolean(true); });
      I.defineFn(P, "clear", 0, FNC { MapObj* m = self(I, th); for (auto& e : m->ents) e.dead = true; m->live = 0; m->idx.clear(); I.mutationEpoch++; return Value(); });
      FuncObj* sz = I.newNative("size", 0, FNC { return num((double)self(I, th)->live); });
      I.defineAccessor(P, "size", sz, nullptr, P_CONF);
      I.defineFn(P, "forEach", 1, FNC { MapObj* m = self(I, th); needFn(I, ARG(0)); for (size_t i = 0; i < m->ents.size(); i++) { if (m->ents[i].dead) continue; Value k = m->ents[i].k, v = m->ents[i].v; I.call(ARG(0), ARG(1), {m->isSet ? k : v, k, th}); } return Value(); });
      auto iter = [](int kind) {   // 0 keys 1 values 2 entries
        return [kind](Interp& I, const Value& th, Value*, int) -> Value {
          MapObj* m = nullptr; if (th.isObj() && th.o->kind == Kind::Map) m = static_cast<MapObj*>(th.o); else I.throwError("TypeError", "Method called on incompatible receiver");
          size_t i = 0;
          return makeIter(I, [&I, m, i, kind](Value& out) mutable {
            while (i < m->ents.size() && m->ents[i].dead) i++;
            if (i >= m->ents.size()) return false;
            auto& e = m->ents[i++];
            if (kind == 0) out = e.k; else if (kind == 1) out = m->isSet ? e.k : e.v; else out = Value::obj(I.newArray({e.k, m->isSet ? e.k : e.v}));
            return true;
          });
        };
      };
      FuncObj* ent = I.newNative("entries", 0, iter(2)); I.defineData(P, "entries", Value::obj(ent), P_HIDDEN);
      FuncObj* keys = I.newNative("keys", 0, iter(isSet ? 1 : 0)); I.defineData(P, "keys", Value::obj(keys), P_HIDDEN);
      FuncObj* vals = I.newNative("values", 0, iter(1)); I.defineData(P, "values", Value::obj(vals), P_HIDDEN);
      I.defineData(P, I.symIterator.s->s, Value::obj(isSet ? vals : ent), P_HIDDEN);
      if (isSet) I.defineFn(P, "add", 1, FNC { MapObj* m = self(I, th); mapSet(I, m, ARG(0), ARG(0)); return th; });
      else {
        I.defineFn(P, "get", 1, FNC { MapObj* m = self(I, th); int ix = mapFind(I, m, ARG(0)); return ix < 0 ? Value() : m->ents[ix].v; });
        I.defineFn(P, "set", 2, FNC { MapObj* m = self(I, th); mapSet(I, m, ARG(0), ARG(1)); return th; });
        I.defineFn(I.get(Value::obj(I.global), "Map").o, "groupBy", 2, FN { MapObj* m = newMap(I, false); size_t i = 0; I.iterate(ARG(0), [&](const Value& v) { Value k = I.call(ARG(1), Value(), {v, num((double)i++)}); int ix = mapFind(I, m, k); if (ix < 0) { mapSet(I, m, k, Value::obj(I.newArray({v}))); } else static_cast<ArrayObj*>(m->ents[ix].v.o)->el.push_back(v); return true; }); return Value::obj(m); });
      }
    }
    I.defineFn(I.get(Value::obj(I.global), "Object").o, "groupBy", 2, FN { Obj* o = I.newObject(); o->proto = nullptr; size_t i = 0; I.iterate(ARG(0), [&](const Value& v) { std::string k = I.toKey(I.call(ARG(1), Value(), {v, num((double)i++)})); Prop* p = o->props.find(k); if (!p) { I.defineData(o, k, Value::obj(I.newArray({v}))); } else static_cast<ArrayObj*>(p->v.o)->el.push_back(v); return true; }); return Value::obj(o); });
  }

  // ---- Date
  {
    Value D = makeCtor(I, "Date", 7, I.DateProto, FN {
      if (!I.newTarget) { return I.str(I.toString(I.protoCall(I.DateProto, "toString", dateFromMs(I, nowMs()), {}))); }
      double t;
      if (n == 0) t = nowMs();
      else if (n == 1) {
        Value v = a[0];
        if (v.isObj() && v.o->kind == Kind::Date) t = static_cast<DateObj*>(v.o)->t;
        else { v = I.toPrimitive(v, false); t = v.isStr() ? parseDate(v.s->s) : I.toNumber(v); }
      } else {
        double f[7] = {0, 0, 1, 0, 0, 0, 0};
        for (int i = 0; i < 7 && i < n; i++) f[i] = I.toNumber(a[i]);
        if (f[0] >= 0 && f[0] <= 99) f[0] += 1900;
        t = localToUtc(makeTime(f[0], f[1], f[2], f[3], f[4], f[5], f[6]));
      }
      Value d = dateFromMs(I, t); d.o->proto = protoFor(I, I.DateProto); return d;
    });
    Obj* C = D.o;
    I.defineFn(C, "now", 0, FN { return num(nowMs()); });
    I.defineFn(C, "parse", 1, FN { return num(parseDate(I.toString(ARG(0)))); });
    I.defineFn(C, "UTC", 7, FN { double f[7] = {0, 0, 1, 0, 0, 0, 0}; for (int i = 0; i < 7 && i < n; i++) f[i] = I.toNumber(a[i]); if (f[0] >= 0 && f[0] <= 99) f[0] += 1900; return num(timeClip(makeTime(f[0], f[1], f[2], f[3], f[4], f[5], f[6]))); });
    Obj* P = I.DateProto;
    I.defineFn(P, "getTime", 0, FN { return num(thisDate(I, th)->t); });
    I.defineFn(P, "valueOf", 0, FN { return num(thisDate(I, th)->t); });
    I.defineFn(P, "getTimezoneOffset", 0, FN { double t = thisDate(I, th)->t; return std::isnan(t) ? num(NAN) : num(-tzOffsetMs(t) / 60000); });
    static const char* fields[] = {"FullYear", "Month", "Date", "Hours", "Minutes", "Seconds", "Milliseconds", "Day"};
    for (int f = 0; f < 8; f++) for (int utc = 0; utc < 2; utc++) {
      std::string nm = std::string("get") + (utc ? "UTC" : "") + fields[f];
      I.defineFn(P, nm, 0, [f, utc](Interp& I, const Value& th, Value*, int) -> Value {
        double t = thisDate(I, th)->t; if (std::isnan(t)) return num(NAN);
        if (!utc) t += tzOffsetMs(t);
        Parts p = splitTime(t);
        double v[8] = {p.y, p.mo, p.d, p.h, p.mi, p.s, p.ms, p.wd};
        return num(v[f]);
      });
      if (f == 7) continue;
      std::string sn = std::string("set") + (utc ? "UTC" : "") + fields[f];
      I.defineFn(P, sn, 1, [f, utc](Interp& I, const Value& th, Value* a, int n) -> Value {
        DateObj* d = thisDate(I, th); double t = d->t; if (std::isnan(t)) t = 0;
        double lt = utc ? t : t + tzOffsetMs(t);
        Parts p = splitTime(lt);
        double v[7] = {p.y, p.mo, p.d, p.h, p.mi, p.s, p.ms};
        for (int i = 0; i < n && f + i < 7; i++) { if (f == 0 && i > 2) break; if (f == 1 && i > 1) break; if (f == 2 && i > 0) break; if (f == 3 && i > 3) break; if (f == 4 && i > 2) break; if (f == 5 && i > 1) break; v[f + i] = I.toNumber(a[i]); }
        double nt = makeTime(v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
        d->t = timeClip(utc ? nt : localToUtc(nt)); I.mutationEpoch++;
        return num(d->t);
      });
    }
    I.defineFn(P, "setTime", 1, FN { DateObj* d = thisDate(I, th); d->t = timeClip(I.toNumber(ARG(0))); I.mutationEpoch++; return num(d->t); });
    I.defineFn(P, "toISOString", 0, FN { double t = thisDate(I, th)->t; if (std::isnan(t)) I.throwError("RangeError", "Invalid time value"); return I.str(isoString(t)); });
    I.defineFn(P, "toJSON", 1, FN { double t = thisDate(I, th)->t; return std::isnan(t) ? Value::null() : I.str(isoString(t)); });
    auto fmtDate = [](double t) { Parts p = splitTime(t + tzOffsetMs(t)); return std::string(kDays[(int)p.wd]) + " " + kMonths[(int)p.mo] + " " + pad((int)p.d, 2) + " " + pad((int)p.y, 4); };
    auto fmtTime = [](double t) { double off = tzOffsetMs(t); Parts p = splitTime(t + off); int om = (int)(std::fabs(off) / 60000); return pad((int)p.h, 2) + ":" + pad((int)p.mi, 2) + ":" + pad((int)p.s, 2) + " GMT" + (off < 0 ? "-" : "+") + pad(om / 60, 2) + pad(om % 60, 2); };
    I.defineFn(P, "toDateString", 0, FNC { double t = thisDate(I, th)->t; return I.str(std::isnan(t) ? "Invalid Date" : fmtDate(t)); });
    I.defineFn(P, "toTimeString", 0, FNC { double t = thisDate(I, th)->t; return I.str(std::isnan(t) ? "Invalid Date" : fmtTime(t)); });
    I.defineFn(P, "toString", 0, FNC { double t = thisDate(I, th)->t; return I.str(std::isnan(t) ? "Invalid Date" : fmtDate(t) + " " + fmtTime(t)); });
    I.defineFn(P, "toUTCString", 0, FN { double t = thisDate(I, th)->t; if (std::isnan(t)) return I.str("Invalid Date"); Parts p = splitTime(t); return I.str(std::string(kDays[(int)p.wd]) + ", " + pad((int)p.d, 2) + " " + kMonths[(int)p.mo] + " " + pad((int)p.y, 4) + " " + pad((int)p.h, 2) + ":" + pad((int)p.mi, 2) + ":" + pad((int)p.s, 2) + " GMT"); });
    auto locDate = [](double t) { Parts p = splitTime(t + tzOffsetMs(t)); return std::to_string((int)p.mo + 1) + "/" + std::to_string((int)p.d) + "/" + std::to_string((int)p.y); };
    auto locTime = [](double t) { Parts p = splitTime(t + tzOffsetMs(t)); int h = (int)p.h % 12; if (!h) h = 12; return std::to_string(h) + ":" + pad((int)p.mi, 2) + ":" + pad((int)p.s, 2) + ((int)p.h < 12 ? " AM" : " PM"); };
    I.defineFn(P, "toLocaleDateString", 0, FNC { double t = thisDate(I, th)->t; return I.str(std::isnan(t) ? "Invalid Date" : locDate(t)); });
    I.defineFn(P, "toLocaleTimeString", 0, FNC { double t = thisDate(I, th)->t; return I.str(std::isnan(t) ? "Invalid Date" : locTime(t)); });
    I.defineFn(P, "toLocaleString", 0, FNC { double t = thisDate(I, th)->t; return I.str(std::isnan(t) ? "Invalid Date" : locDate(t) + ", " + locTime(t)); });
    I.defineData(P, I.symToPrimitive.s->s, Value::obj(I.newNative("[Symbol.toPrimitive]", 1, FN {
      std::string hint = I.toString(ARG(0));
      if (hint == "number") return num(thisDate(I, th)->t);
      return I.protoCall(I.DateProto, "toString", th, {});
    })), P_HIDDEN);
  }

  // ---- Reflect
  {
    Obj* R = I.newObject(); I.defineData(G, "Reflect", Value::obj(R), P_HIDDEN);
    I.defineFn(R, "ownKeys", 1, FN { ArrayObj* r = I.newArray(); if (ARG(0).isObj()) for (auto& k : I.keysOf(ARG(0).o, false)) r->el.push_back(I.str(k)); return Value::obj(r); });
    I.defineFn(R, "has", 2, FN { return boolean(ARG(0).isObj() && I.hasProperty(ARG(0).o, I.toKey(ARG(1)))); });
    I.defineFn(R, "get", 2, FN { return I.get(ARG(0), I.toKey(ARG(1))); });
    I.defineFn(R, "set", 3, FN { I.put(ARG(0), I.toKey(ARG(1)), ARG(2)); return boolean(true); });
    I.defineFn(R, "getPrototypeOf", 1, FN { return ARG(0).isObj() && ARG(0).o->proto ? Value::obj(ARG(0).o->proto) : Value::null(); });
    I.defineFn(R, "apply", 3, FN { std::vector<Value> args; if (ARG(2).isObj()) args = arrOf(I, ARG(2))->el; return I.callv(ARG(0), ARG(1), args.data(), (int)args.size()); });
    I.defineFn(R, "construct", 2, FN { std::vector<Value> args; if (ARG(1).isObj()) args = arrOf(I, ARG(1))->el; return I.construct(ARG(0), args, ARG(2).isObj() ? ARG(2).o : nullptr); });
    I.defineFn(R, "deleteProperty", 2, FN { return boolean(ARG(0).isObj() && ARG(0).o->delOwn(I, I.toKey(ARG(1)))); });
    I.defineFn(R, "defineProperty", 3, FN { I.call(I.get(I.get(Value::obj(I.global), "Object"), "defineProperty"), Value(), {ARG(0), ARG(1), ARG(2)}); return boolean(true); });
  }

  // ---- console + misc globals
  {
    Obj* con = I.newObject(); I.defineData(G, "console", Value::obj(con), P_HIDDEN);
    auto logger = [](const char* prefix) {
      return [prefix](Interp& I, const Value&, Value* a, int n) -> Value {
        std::string line = prefix;
        for (int i = 0; i < n; i++) {
          if (i) line += " ";
          if (a[i].isStr()) line += a[i].s->s; else line += I.inspect(a[i], 3);
        }
        if (I.printHook) I.printHook(line); else std::fprintf(stdout, "%s\n", line.c_str());
        return Value();
      };
    };
    I.defineFn(con, "log", 0, logger("")); I.defineFn(con, "info", 0, logger("")); I.defineFn(con, "debug", 0, logger(""));
    I.defineFn(con, "warn", 0, logger("warn: ")); I.defineFn(con, "error", 0, logger("error: "));
    I.defineFn(con, "assert", 1, FN { if (!I.truthy(ARG(0))) { std::string m = "Assertion failed"; if (n > 1) m += ": " + I.toString(a[1]); if (I.printHook) I.printHook(m); else std::fprintf(stdout, "%s\n", m.c_str()); } return Value(); });
    I.defineFn(G, "structuredClone", 1, FN {
      std::function<Value(const Value&)> cl = [&](const Value& v) -> Value {
        if (!v.isObj()) return v;
        if (v.o->kind == Kind::Array) { ArrayObj* r = I.newArray(); for (auto& e : static_cast<ArrayObj*>(v.o)->el) r->el.push_back(cl(e)); return Value::obj(r); }
        if (v.o->kind == Kind::Date) return dateFromMs(I, static_cast<DateObj*>(v.o)->t);
        if (v.o->kind == Kind::Map) { auto* m = static_cast<MapObj*>(v.o); MapObj* r = newMap(I, m->isSet); for (auto& e : m->ents) if (!e.dead) mapSet(I, r, cl(e.k), cl(e.v)); return Value::obj(r); }
        if (v.o->kind == Kind::Func) I.throwError("DataCloneError", "function could not be cloned");
        Obj* r = I.newObject(); for (auto& k : I.keysOf(v.o)) I.defineData(r, k, cl(I.get(v, k))); return Value::obj(r);
      };
      return cl(ARG(0));
    });
    auto enc = [](bool component) {
      return [component](Interp& I, const Value&, Value* a, int n) -> Value {
        std::string s = I.toString(ARG(0)), o; const char* keep = component ? "-_.!~*'()" : "-_.!~*'();/?:@&=+$,#";
        for (unsigned char c : s) { if (std::isalnum(c) || std::strchr(keep, c)) o += (char)c; else { char b[4]; std::snprintf(b, sizeof b, "%%%02X", c); o += b; } }
        return I.str(o);
      };
    };
    I.defineFn(G, "encodeURIComponent", 1, enc(true)); I.defineFn(G, "encodeURI", 1, enc(false));
    auto dec = [](Interp& I, const Value&, Value* a, int n) -> Value {
      std::string s = I.toString(ARG(0)), o;
      for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%') { if (i + 2 >= s.size() + 0 && i + 2 > s.size() - 0) I.throwError("URIError", "URI malformed"); int h = std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2]) ? (int)std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16) : -1; if (h < 0) I.throwError("URIError", "URI malformed"); o += (char)h; i += 2; }
        else o += s[i];
      }
      return I.str(o);
    };
    I.defineFn(G, "decodeURIComponent", 1, dec); I.defineFn(G, "decodeURI", 1, dec);
  }
}

uint32_t jsCpLower(uint32_t c) { return cpLower(c); }
uint32_t jsCpUpper(uint32_t c) { return cpUpper(c); }

}  // namespace js
