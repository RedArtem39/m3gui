#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include "internal.hpp"

namespace js {

namespace {
enum class C { Normal, Break, Continue, Return };
constexpr int kMaxDepth = 900;

struct DepthGuard {
  Interp& I;
  explicit DepthGuard(Interp& i) : I(i) { ++I.depth; }
  ~DepthGuard() { --I.depth; }
};
struct FrameGuard {
  Interp::Impl* d; int savedLine;
  FrameGuard(Interp::Impl* dd, FuncNode* fn) : d(dd), savedLine(dd->curLine) { d->frames.push_back({fn, d->curLine}); }
  ~FrameGuard() { d->frames.pop_back(); d->curLine = savedLine; }
};
}  // namespace

// ------------------------------------------------------------------ strings / utf
std::u16string toU16(const std::string& s) {
  std::u16string o; o.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i]; uint32_t cp; int n;
    if (c < 0x80) { cp = c; n = 1; }
    else if ((c >> 5) == 6 && i + 1 < s.size()) { cp = ((c & 31) << 6) | (s[i + 1] & 63); n = 2; }
    else if ((c >> 4) == 14 && i + 2 < s.size()) { cp = ((c & 15) << 12) | ((s[i + 1] & 63) << 6) | (s[i + 2] & 63); n = 3; }
    else if ((c >> 3) == 30 && i + 3 < s.size()) { cp = ((c & 7) << 18) | ((s[i + 1] & 63) << 12) | ((s[i + 2] & 63) << 6) | (s[i + 3] & 63); n = 4; }
    else { cp = 0xFFFD; n = 1; }
    i += n;
    if (cp >= 0x10000) { cp -= 0x10000; o += (char16_t)(0xD800 + (cp >> 10)); o += (char16_t)(0xDC00 + (cp & 0x3FF)); }
    else o += (char16_t)cp;
  }
  return o;
}
std::string fromU16(const std::u16string& s) {
  std::string o; o.reserve(s.size());
  auto put = [&](uint32_t cp) {
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
    else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 63)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
  };
  for (size_t i = 0; i < s.size(); i++) {
    uint32_t c = s[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) { put(0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00)); i++; }
    else put(c);
  }
  return o;
}
bool isAscii(Str* s) {
  if (s->ascii < 0) { s->ascii = 1; for (unsigned char c : s->s) if (c >= 0x80) { s->ascii = 0; break; } }
  return s->ascii == 1;
}
size_t strLength(Str* s) { return isAscii(s) ? s->s.size() : toU16(s->s).size(); }
std::string strSlice(Str* s, size_t from, size_t to) {
  if (isAscii(s)) { from = std::min(from, s->s.size()); to = std::min(to, s->s.size()); return from < to ? s->s.substr(from, to - from) : ""; }
  std::u16string u = toU16(s->s);
  from = std::min(from, u.size()); to = std::min(to, u.size());
  return from < to ? fromU16(u.substr(from, to - from)) : "";
}
bool parseIndex(const std::string& k, uint32_t& out) {
  if (k.empty() || k.size() > 10) return false;
  if (k[0] == '0' && k.size() > 1) return false;
  uint64_t v = 0;
  for (char c : k) { if (c < '0' || c > '9') return false; v = v * 10 + (c - '0'); }
  if (v >= 0xFFFFFFFFull) return false;
  out = (uint32_t)v; return true;
}
int32_t toInt32(double d) {
  if (!std::isfinite(d)) return 0;
  if (d >= -2147483648.0 && d <= 2147483647.0) return (int32_t)d;
  double m = std::fmod(std::trunc(d), 4294967296.0);
  if (m < 0) m += 4294967296.0;
  return (int32_t)(uint32_t)m;
}
uint32_t toUint32(double d) { return (uint32_t)toInt32(d); }
double toInteger(Interp& I, const Value& v) {
  double d = I.toNumber(v);
  if (std::isnan(d)) return 0;
  return std::trunc(d);
}

// ------------------------------------------------------------------ number formatting
std::string Interp::numToString(double d, int radix) {
  if (std::isnan(d)) return "NaN";
  if (d == 0) return "0";
  if (std::isinf(d)) return d < 0 ? "-Infinity" : "Infinity";
  if (radix != 10) {
    bool neg = d < 0; if (neg) d = -d;
    double ip = std::floor(d), fp = d - ip;
    std::string s;
    if (ip == 0) s = "0";
    while (ip > 0) { int dg = (int)std::fmod(ip, radix); s += "0123456789abcdefghijklmnopqrstuvwxyz"[dg]; ip = std::floor(ip / radix); }
    std::reverse(s.begin(), s.end());
    if (fp > 0) {
      s += '.';
      for (int i = 0; i < 52 && fp > 0; i++) { fp *= radix; int dg = (int)fp; s += "0123456789abcdefghijklmnopqrstuvwxyz"[dg]; fp -= dg; }
    }
    return neg ? "-" + s : s;
  }
  char buf[64];
  auto r = std::to_chars(buf, buf + sizeof buf, d, std::chars_format::scientific);
  std::string sci(buf, r.ptr);   // d.ddde[+-]XX
  bool neg = false; size_t p = 0;
  if (sci[0] == '-') { neg = true; p = 1; }
  size_t epos = sci.find('e');
  std::string mant = sci.substr(p, epos - p), digits;
  for (char c : mant) if (c != '.') digits += c;
  int e10 = std::atoi(sci.c_str() + epos + 1);
  int k = (int)digits.size(), n = e10 + 1;
  std::string o;
  if (k <= n && n <= 21) { o = digits + std::string(n - k, '0'); }
  else if (0 < n && n <= 21) { o = digits.substr(0, n) + "." + digits.substr(n); }
  else if (-6 < n && n <= 0) { o = "0." + std::string(-n, '0') + digits; }
  else {
    int ex = n - 1;
    o = digits.substr(0, 1);
    if (k > 1) o += "." + digits.substr(1);
    o += std::string("e") + (ex < 0 ? "-" : "+") + std::to_string(std::abs(ex));
  }
  return neg ? "-" + o : o;
}

// ------------------------------------------------------------------ PropMap
Prop* PropMap::find(const std::string& k) {
  if (v_.size() <= 8) { for (auto& p : v_) if (p.key == k) return &p; return nullptr; }
  if (idx_.empty()) reindex();
  auto it = idx_.find(k);
  return it == idx_.end() ? nullptr : &v_[it->second];
}
void PropMap::reindex() { idx_.clear(); for (uint32_t i = 0; i < v_.size(); i++) idx_[v_[i].key] = i; }
Prop& PropMap::add(const std::string& k) {
  v_.emplace_back(); v_.back().key = k;
  if (v_.size() > 8) { if (idx_.empty()) reindex(); else idx_[k] = (uint32_t)v_.size() - 1; }
  return v_.back();
}
bool PropMap::erase(const std::string& k) {
  for (size_t i = 0; i < v_.size(); i++) if (v_[i].key == k) { v_.erase(v_.begin() + i); idx_.clear(); if (v_.size() > 8) reindex(); return true; }
  return false;
}

// ------------------------------------------------------------------ Obj virtuals / GC
void Obj::trace(Marker& m) {
  m.mark(proto);
  for (auto& p : props.all()) { m.mark(p.v); m.mark(p.getter); m.mark(p.setter); }
  traceExtra(m);
}
void FuncObj::traceExtra(Marker& m) {
  m.mark(env); m.mark(home); m.mark(boundThis); m.mark(boundTarget); for (auto& a : boundArgs) m.mark(a); m.mark(fieldEnv);
}
void Scope::trace(Marker& m) {
  m.mark(parent); for (auto& b : vars) m.mark(b.v); m.mark(thisv); m.mark(func); m.mark(newTarget); if (host) host->trace(m);
}

bool Obj::getOwn(Interp& I, const std::string& key, Value& out, const Value& recv) {
  Prop* p = props.find(key);
  if (!p) return false;
  if (I.trackReads) I.readPlain = true;
  if (p->accessor()) { out = p->getter ? I.call(Value::obj(p->getter), recv) : Value(); return true; }
  out = p->v; return true;
}
bool Obj::hasOwn(Interp&, const std::string& key) { return props.find(key) != nullptr; }
bool Obj::delOwn(Interp& I, const std::string& key) {
  if (frozen || sealed) return false;
  Prop* p = props.find(key);
  if (!p) return true;
  if (!(p->flags & P_CONF)) return false;
  props.erase(key); I.mutationEpoch++; return true;
}
void Obj::ownKeys(Interp&, std::vector<std::string>& out, bool onlyEnum) {
  std::vector<std::pair<uint32_t, std::string>> ints; std::vector<std::string> strs;
  for (auto& p : props.all()) {
    if (onlyEnum && !(p.flags & P_ENUM)) continue;
    if (!p.key.empty() && (p.key[0] == '\x01' || p.key[0] == '#')) continue;
    uint32_t ix; if (parseIndex(p.key, ix)) ints.push_back({ix, p.key}); else strs.push_back(p.key);
  }
  std::sort(ints.begin(), ints.end());
  for (auto& i : ints) out.push_back(i.second);
  for (auto& s : strs) out.push_back(s);
}

bool FuncObj::getOwn(Interp& I, const std::string& key, Value& out, const Value& recv) {
  if (Obj::getOwn(I, key, out, recv)) return true;
  if (key == "prototype" && isCtor && !isArrow && !boundTarget && (node || isClass)) {
    Obj* p = I.newObject();
    I.defineData(p, "constructor", Value::obj(this), P_HIDDEN);
    I.defineData(this, "prototype", Value::obj(p), P_WRITE);
    out = Value::obj(p); return true;
  }
  if (key == "name") { out = I.str(fname.empty() && node && node->name ? *node->name : fname); return true; }
  if (key == "length") { out = Value::num(node ? node->length : flen); return true; }
  return false;
}
bool FuncObj::hasOwn(Interp& I, const std::string& key) {
  if (Obj::hasOwn(I, key)) return true;
  return key == "name" || key == "length" || (key == "prototype" && isCtor && !isArrow && (node || isClass));
}

bool ArrayObj::getOwn(Interp& I, const std::string& key, Value& out, const Value& recv) {
  if (I.trackReads) I.readPlain = true;
  if (key == "length") { out = Value::num((double)el.size()); return true; }
  uint32_t ix;
  if (parseIndex(key, ix)) { if (ix < el.size()) { out = el[ix]; return true; } return false; }
  return Obj::getOwn(I, key, out, recv);
}
bool ArrayObj::setOwn(Interp& I, const std::string& key, const Value& v, const Value&) {
  if (frozen) return true;
  if (key == "length") {
    double d = I.toNumber(v);
    if (d < 0 || d != std::floor(d) || d > 4294967295.0) I.throwError("RangeError", "Invalid array length");
    if (d > 50000000) I.throwError("RangeError", "Invalid array length");
    el.resize((size_t)d); I.mutationEpoch++; return true;
  }
  uint32_t ix;
  if (parseIndex(key, ix)) {
    if (ix >= el.size()) { if (noExt) return true; if (ix > 50000000) I.throwError("RangeError", "Invalid array length"); el.resize(ix + 1); }
    el[ix] = v; I.mutationEpoch++; return true;
  }
  return false;
}
bool ArrayObj::hasOwn(Interp& I, const std::string& key) {
  uint32_t ix;
  if (key == "length") return true;
  if (parseIndex(key, ix)) return ix < el.size();
  return Obj::hasOwn(I, key);
}
bool ArrayObj::delOwn(Interp& I, const std::string& key) {
  uint32_t ix;
  if (parseIndex(key, ix)) { if (frozen) return false; if (ix < el.size()) { el[ix] = Value(); I.mutationEpoch++; } return true; }
  return Obj::delOwn(I, key);
}
void ArrayObj::ownKeys(Interp& I, std::vector<std::string>& out, bool onlyEnum) {
  for (size_t i = 0; i < el.size(); i++) out.push_back(std::to_string(i));
  if (!onlyEnum) out.push_back("length");
  Obj::ownKeys(I, out, onlyEnum);
}

// ------------------------------------------------------------------ Interp basics
Interp::Interp() {
  d = new Impl();
  ObjectProto = FunctionProto = ArrayProto = StringProto = NumberProto = BooleanProto = SymbolProto = ErrorProto = DateProto = RegExpProto =
      MapProto = SetProto = IteratorProto = nullptr;
  ObjectProto = make<Obj>();
  FunctionProto = make<Obj>(); FunctionProto->proto = ObjectProto;
  global = make<Obj>(); global->proto = ObjectProto;
  d->top = newScope(nullptr);
  auto mkProto = [&](Obj*& slot) { slot = make<Obj>(); slot->proto = ObjectProto; };
  ArrayProto = make<ArrayObj>(); ArrayProto->proto = ObjectProto;
  mkProto(StringProto); mkProto(NumberProto); mkProto(BooleanProto); mkProto(SymbolProto); mkProto(ErrorProto);
  mkProto(DateProto); mkProto(RegExpProto); mkProto(MapProto); mkProto(SetProto); mkProto(IteratorProto);
  auto mkSym = [&](const char* desc) { Str* s = make<Str>(); s->s = std::string("\x01") + desc; return Value::sym(s); };
  symIterator = mkSym("Symbol.iterator"); symHasInstance = mkSym("Symbol.hasInstance"); symToPrimitive = mkSym("Symbol.toPrimitive");
  symAsyncIterator = mkSym("Symbol.asyncIterator");
  rootTracers.push_back([this](Marker& m) {
    m.mark(ObjectProto); m.mark(FunctionProto); m.mark(ArrayProto); m.mark(StringProto); m.mark(NumberProto); m.mark(BooleanProto);
    m.mark(SymbolProto); m.mark(ErrorProto); m.mark(DateProto); m.mark(RegExpProto); m.mark(MapProto); m.mark(SetProto); m.mark(IteratorProto);
    m.mark(global); m.mark(d->top); for (auto* s : d->lits) m.mark(s); m.mark(symIterator); m.mark(symHasInstance); m.mark(symToPrimitive);
    m.mark(symAsyncIterator); m.mark(newTarget); m.mark(d->ret); m.mark(d->lastValue);
    for (auto* o : d->keep) m.mark(o);
    for (auto& kv : d->symbols) m.mark(kv.second);
    for (auto& v : pins) m.mark(v);
  });
  setupBuiltins(*this);
  setupRegExp(*this);
}
Interp::~Interp() {
  GcBase* g = heap.head;
  while (g) { GcBase* n = g->gcNext; delete g; g = n; }
  delete d;
}

void Interp::collect() {
  Marker m;
  for (auto& f : rootTracers) f(m);
  while (!m.work.empty()) { GcBase* g = m.work.back(); m.work.pop_back(); g->trace(m); }
  GcBase** pp = &heap.head; size_t live = 0;
  while (*pp) {
    GcBase* g = *pp;
    if (g->marked) { g->marked = false; pp = &g->gcNext; live++; }
    else { *pp = g->gcNext; delete g; }
  }
  heap.count = live;
  heap.threshold = std::max<size_t>(200000, live * 2);
}

Scope* Interp::newScope(Scope* parent) { Scope* s = make<Scope>(); s->parent = parent; return s; }
Value Interp::str(const std::string& s) { Str* x = make<Str>(); x->s = s; return Value::str(x); }
Obj* Interp::newObject() { Obj* o = make<Obj>(); o->proto = ObjectProto; return o; }
ArrayObj* Interp::newArray(std::vector<Value> el) { ArrayObj* a = make<ArrayObj>(); a->proto = ArrayProto; a->el = std::move(el); return a; }
FuncObj* Interp::newNative(const std::string& name, int length, NativeFn f, bool ctor) {
  FuncObj* fo = make<FuncObj>(); fo->proto = FunctionProto; fo->native = std::move(f); fo->fname = name; fo->flen = length; fo->isCtor = ctor; return fo;
}
void Interp::defineFn(Obj* o, const std::string& name, int len, NativeFn f) {
  FuncObj* fo = newNative(name, len, std::move(f));
  defineData(o, name, Value::obj(fo), P_HIDDEN);
}
void Interp::defineData(Obj* o, const std::string& key, const Value& v, uint8_t flags) {
  uint32_t ix;
  if (o->kind == Kind::Array && (parseIndex(key, ix) || key == "length")) { o->setOwn(*this, key, v, Value::obj(o)); return; }
  Prop* p = o->props.find(key);
  if (!p) p = &o->props.add(key);
  p->v = v; p->getter = p->setter = nullptr; p->flags = flags; mutationEpoch++;
}
void Interp::defineAccessor(Obj* o, const std::string& key, Obj* getter, Obj* setter, uint8_t flags) {
  Prop* p = o->props.find(key);
  if (!p) p = &o->props.add(key);
  else if (!p->accessor()) { p->v = Value(); }
  if (getter) p->getter = getter;
  if (setter) p->setter = setter;
  p->flags = flags;
}

Value Interp::makeError(const std::string& type, const std::string& msg) {
  Value ctor = getFrom(global, type, Value::obj(global));
  Obj* proto = ErrorProto;
  if (ctor.isObj()) { Value p = get(ctor, "prototype"); if (p.isObj()) proto = p.o; }
  return Value::obj(makeErrorObj(*this, proto, msg));
}
void Interp::throwError(const std::string& type, const std::string& msg) { throw JSThrow{makeError(type, msg)}; }

Obj* makeErrorObj(Interp& I, Obj* proto, const std::string& msg) {
  ErrorObj* e = I.make<ErrorObj>(); e->proto = proto;
  std::string name = "Error";
  Value n = I.getFrom(proto, "name", Value::obj(e)); if (n.isStr()) name = n.s->s;
  I.defineData(e, "message", I.str(msg), P_HIDDEN);
  std::string st = name + (msg.empty() ? "" : ": " + msg);
  auto* d = I.d;
  for (int i = (int)d->frames.size() - 1, shown = 0; i >= 0 && shown < 12; i--, shown++) {
    FuncNode* fn = d->frames[i].fn;
    int line = (i == (int)d->frames.size() - 1) ? d->curLine : d->frames[i + 1].callLine;
    st += "\n    at " + (fn->name && !fn->name->empty() ? *fn->name : std::string("<anonymous>")) + " (" + (fn->file ? *fn->file : "?") + ":" + std::to_string(line) + ")";
  }
  I.defineData(e, "stack", I.str(st), P_HIDDEN);
  return e;
}

std::string Interp::describe(const Value& err) {
  if (err.isObj()) {
    Value st = get(err, "stack");
    if (st.isStr()) return st.s->s;
    Value m = get(err, "message");
    Value n = get(err, "name");
    if (m.isStr()) return (n.isStr() ? n.s->s : std::string("Error")) + ": " + m.s->s;
  }
  try { return "Uncaught " + inspect(err); } catch (...) { return "Uncaught exception"; }
}

// ------------------------------------------------------------------ conversions
bool Interp::truthy(const Value& v) {
  switch (v.t) {
    case Value::Undef: case Value::Null: return false;
    case Value::Bool: return v.b;
    case Value::Num: return !(v.n == 0 || std::isnan(v.n));
    case Value::String: return !v.s->s.empty();
    default: return true;
  }
}

static double parseNumber(const std::string& in) {
  size_t a = 0, b = in.size();
  auto ws = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == 0xA0; };
  while (a < b && ws(in[a])) a++;
  while (b > a && ws(in[b - 1])) b--;
  if (a == b) return 0;
  std::string s = in.substr(a, b - a);
  if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X' || s[1] == 'o' || s[1] == 'O' || s[1] == 'b' || s[1] == 'B')) {
    int base = (s[1] | 32) == 'x' ? 16 : (s[1] | 32) == 'o' ? 8 : 2; double v = 0;
    for (size_t i = 2; i < s.size(); i++) {
      int h = std::isdigit((unsigned char)s[i]) ? s[i] - '0' : std::isalpha((unsigned char)s[i]) ? (s[i] | 32) - 'a' + 10 : 99;
      if (h >= base) return NAN;
      v = v * base + h;
    }
    return v;
  }
  if (s == "Infinity" || s == "+Infinity") return INFINITY;
  if (s == "-Infinity") return -INFINITY;
  for (char c : s) if (!(std::isdigit((unsigned char)c) || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')) return NAN;
  char* end; double v = std::strtod(s.c_str(), &end);
  if (*end != 0) return NAN;
  return v;
}

double Interp::toNumber(const Value& v) {
  switch (v.t) {
    case Value::Undef: return NAN;
    case Value::Null: return 0;
    case Value::Bool: return v.b ? 1 : 0;
    case Value::Num: return v.n;
    case Value::String: return parseNumber(v.s->s);
    case Value::Sym: throwError("TypeError", "Cannot convert a Symbol value to a number");
    default: return toNumber(toPrimitive(v, false));
  }
}

std::string Interp::toString(const Value& v) {
  switch (v.t) {
    case Value::Undef: return "undefined";
    case Value::Null: return "null";
    case Value::Bool: return v.b ? "true" : "false";
    case Value::Num: return numToString(v.n);
    case Value::String: return v.s->s;
    case Value::Sym: throwError("TypeError", "Cannot convert a Symbol value to a string");
    default: return toString(toPrimitive(v, true));
  }
}

Value Interp::toPrimitive(const Value& v, bool preferString) {
  if (!v.isObj()) return v;
  Value ex = get(v, symToPrimitive.s->s);
  if (ex.isObj() && ex.o->kind == Kind::Func) {
    Value r = call(ex, v, {str(preferString ? "string" : "number")});
    if (!r.isObj()) return r;
    throwError("TypeError", "Cannot convert object to primitive value");
  }
  const char* order[2] = {preferString ? "toString" : "valueOf", preferString ? "valueOf" : "toString"};
  for (auto* name : order) {
    Value f = get(v, name);
    if (f.isObj() && f.o->kind == Kind::Func) {
      Value r = call(f, v);
      if (!r.isObj()) return r;
    }
  }
  throwError("TypeError", "Cannot convert object to primitive value");
}

Value makeBoxed(Interp& I, const Value& prim) {
  BoxedObj* b = I.make<BoxedObj>(); b->prim = prim;
  switch (prim.t) {
    case Value::String: b->proto = I.StringProto; b->cls = "String"; break;
    case Value::Num: b->proto = I.NumberProto; b->cls = "Number"; break;
    case Value::Bool: b->proto = I.BooleanProto; b->cls = "Boolean"; break;
    default: b->proto = I.SymbolProto; b->cls = "Symbol";
  }
  return Value::obj(b);
}
Obj* Interp::toObject(const Value& v) {
  if (v.isObj()) return v.o;
  if (v.isNullish()) throwError("TypeError", "Cannot convert undefined or null to object");
  return makeBoxed(*this, v).o;
}
std::string Interp::toKey(const Value& v) {
  if (v.t == Value::String || v.t == Value::Sym) return v.s->s;
  if (v.t == Value::Num) return numToString(v.n);
  if (v.t == Value::Object) { Value p = toPrimitive(v, true); return toKey(p); }
  return toString(v);
}
std::string Interp::typeOf(const Value& v) {
  switch (v.t) {
    case Value::Undef: return "undefined"; case Value::Null: return "object"; case Value::Bool: return "boolean";
    case Value::Num: return "number"; case Value::String: return "string"; case Value::Sym: return "symbol";
    default: return v.o->kind == Kind::Func ? "function" : "object";
  }
}

bool Interp::strictEquals(const Value& a, const Value& b) {
  if (a.t != b.t) return false;
  switch (a.t) {
    case Value::Undef: case Value::Null: return true;
    case Value::Bool: return a.b == b.b;
    case Value::Num: return a.n == b.n;
    case Value::String: return a.s == b.s || a.s->s == b.s->s;
    case Value::Sym: return a.s == b.s;
    default: return a.o == b.o;
  }
}
bool Interp::sameValueZero(const Value& a, const Value& b) {
  if (a.t == Value::Num && b.t == Value::Num && std::isnan(a.n) && std::isnan(b.n)) return true;
  return strictEquals(a, b);
}
bool Interp::looseEquals(const Value& a, const Value& b) {
  if (a.t == b.t) return strictEquals(a, b);
  if (a.isNullish() && b.isNullish()) return true;
  if (a.isNullish() || b.isNullish()) return false;
  if (a.t == Value::Num && b.t == Value::String) return a.n == toNumber(b);
  if (a.t == Value::String && b.t == Value::Num) return toNumber(a) == b.n;
  if (a.t == Value::Bool) return looseEquals(Value::num(a.b ? 1 : 0), b);
  if (b.t == Value::Bool) return looseEquals(a, Value::num(b.b ? 1 : 0));
  if (a.isObj() && !b.isObj()) return looseEquals(toPrimitive(a, false), b);
  if (b.isObj() && !a.isObj()) return looseEquals(a, toPrimitive(b, false));
  return false;
}

// ------------------------------------------------------------------ property access
Value Interp::getFrom(Obj* o, const std::string& key, const Value& recv) {
  for (Obj* p = o; p; p = p->proto) {
    Value out;
    if (p->getOwn(*this, key, out, recv)) return out;
  }
  return Value();
}

Value Interp::get(const Value& base, const std::string& key) {
  switch (base.t) {
    case Value::Object: return getFrom(base.o, key, base);
    case Value::String: {
      if (key == "length") return Value::num((double)strLength(base.s));
      uint32_t ix;
      if (parseIndex(key, ix)) { size_t n = strLength(base.s); if (ix < n) return str(strSlice(base.s, ix, ix + 1)); return Value(); }
      return getFrom(StringProto, key, base);
    }
    case Value::Num: return getFrom(NumberProto, key, base);
    case Value::Bool: return getFrom(BooleanProto, key, base);
    case Value::Sym: if (key == "description") return str(base.s->s.substr(1)); return getFrom(SymbolProto, key, base);
    default: throwError("TypeError", "Cannot read properties of " + std::string(base.t == Value::Null ? "null" : "undefined") + " (reading '" + key + "')");
  }
}

Value Interp::getIdx(const Value& base, double idx) {
  if (base.t == Value::Object && base.o->kind == Kind::Array) {
    auto* a = static_cast<ArrayObj*>(base.o);
    if (trackReads) readPlain = true;
    if (idx >= 0 && idx < (double)a->el.size() && idx == std::floor(idx)) return a->el[(size_t)idx];
  } else if (base.t == Value::String && isAscii(base.s)) {
    if (idx >= 0 && idx < (double)base.s->s.size() && idx == std::floor(idx)) return str(std::string(1, base.s->s[(size_t)idx]));
    if (idx == std::floor(idx)) return Value();
  }
  return get(base, numToString(idx));
}

void Interp::setOn(Obj* o, const std::string& key, const Value& v, const Value& recv) {
  if (o->frozen) return;
  if (o->setOwn(*this, key, v, recv)) return;
  Prop* p = o->props.find(key);
  if (p) {
    if (p->accessor()) { if (p->setter) call(Value::obj(p->setter), recv, {v}); return; }
    if (!(p->flags & P_WRITE)) return;
    p->v = v; mutationEpoch++; return;
  }
  for (Obj* q = o->proto; q; q = q->proto) {
    if (q->kind == Kind::Host) {   // host objects may own the property (setter semantics)
      if (q->hasOwn(*this, key)) { if (q->setOwn(*this, key, v, recv)) return; }
      continue;
    }
    Prop* qp = q->props.find(key);
    if (qp) {
      if (qp->accessor()) { if (qp->setter) call(Value::obj(qp->setter), recv, {v}); return; }
      if (!(qp->flags & P_WRITE)) return;
      break;
    }
  }
  if (o->noExt || o->sealed) return;
  Prop& np = o->props.add(key); np.v = v; np.flags = P_ALL; mutationEpoch++;
}

void Interp::put(const Value& base, const std::string& key, const Value& v) {
  if (base.isObj()) { setOn(base.o, key, v, base); return; }
  if (base.isNullish()) throwError("TypeError", "Cannot set properties of " + std::string(base.t == Value::Null ? "null" : "undefined") + " (setting '" + key + "')");
}
void Interp::putIdx(const Value& base, double idx, const Value& v) {
  if (base.t == Value::Object && base.o->kind == Kind::Array && !base.o->frozen) {
    auto* a = static_cast<ArrayObj*>(base.o);
    if (idx >= 0 && idx < (double)a->el.size() && idx == std::floor(idx)) { a->el[(size_t)idx] = v; mutationEpoch++; return; }
  }
  put(base, numToString(idx), v);
}

bool Interp::hasProperty(Obj* o, const std::string& key) {
  for (Obj* p = o; p; p = p->proto) if (p->hasOwn(*this, key)) return true;
  return false;
}

std::vector<std::string> Interp::keysOf(Obj* o, bool onlyEnum, bool inherited) {
  std::vector<std::string> out;
  if (!inherited) { o->ownKeys(*this, out, onlyEnum); return out; }
  for (Obj* p = o; p; p = p->proto) {
    std::vector<std::string> k; p->ownKeys(*this, k, onlyEnum);
    for (auto& s : k) if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
  }
  return out;
}

bool Interp::instanceOf(const Value& v, const Value& ctor) {
  if (!ctor.isObj()) throwError("TypeError", "Right-hand side of 'instanceof' is not callable");
  Value hi = get(ctor, symHasInstance.s->s);
  if (hi.isObj() && hi.o->kind == Kind::Func) return truthy(call(hi, ctor, {v}));
  if (ctor.o->kind != Kind::Func) throwError("TypeError", "Right-hand side of 'instanceof' is not callable");
  FuncObj* f = static_cast<FuncObj*>(ctor.o);
  if (f->boundTarget) return instanceOf(v, Value::obj(f->boundTarget));
  if (!v.isObj()) return false;
  Value pr = get(ctor, "prototype");
  if (!pr.isObj()) return false;
  for (Obj* p = v.o->proto; p; p = p->proto) if (p == pr.o) return true;
  return false;
}

// ------------------------------------------------------------------ iteration
void Interp::iterate(const Value& it, const std::function<bool(const Value&)>& f) {
  if (it.isObj() && it.o->kind == Kind::Array) {
    Value m = getFrom(it.o, symIterator.s->s, it);
    if (m.isObj() && static_cast<FuncObj*>(m.o)->native == nullptr) {} else {   // untouched native iterator: fast path
      auto* a = static_cast<ArrayObj*>(it.o);
      for (size_t i = 0; i < a->el.size(); i++) if (!f(a->el[i])) return;
      return;
    }
  }
  if (it.isStr()) {
    std::u16string u = toU16(it.s->s);
    for (size_t i = 0; i < u.size(); i++) {
      size_t n = (u[i] >= 0xD800 && u[i] < 0xDC00 && i + 1 < u.size()) ? 2 : 1;
      if (!f(str(fromU16(u.substr(i, n))))) return;
      i += n - 1;
    }
    return;
  }
  if (it.isNullish()) throwError("TypeError", std::string(it.t == Value::Null ? "null" : "undefined") + " is not iterable");
  Value m = get(it, symIterator.s->s);
  if (!m.isObj() || m.o->kind != Kind::Func) throwError("TypeError", inspect(it, 0) + " is not iterable");
  Value iter = call(m, it);
  Value nextFn = get(iter, "next");
  for (;;) {
    Value r = call(nextFn, iter);
    if (!r.isObj()) throwError("TypeError", "Iterator result is not an object");
    if (truthy(get(r, "done"))) return;
    bool cont;
    try { cont = f(get(r, "value")); }
    catch (...) { Value ret = get(iter, "return"); if (ret.isObj()) { try { call(ret, iter); } catch (...) {} } throw; }
    if (!cont) { Value ret = get(iter, "return"); if (ret.isObj()) call(ret, iter); return; }
  }
}

// ------------------------------------------------------------------ evaluation core
namespace {

struct Ev {
  Interp& I;
  Interp::Impl* d;
  explicit Ev(Interp& i) : I(i), d(i.d) {}

  [[noreturn]] void err(const char* type, const std::string& m) { I.throwError(type, m); }

  // ---- identifier access
  bool lookup(const std::string* name, Scope* sc, Value& out) {
    for (Scope* s = sc; s; s = s->parent) {
      if (Binding* b = s->find(name)) {
        if (b->flags & 2) err("ReferenceError", "Cannot access '" + *name + "' before initialization");
        out = b->v; return true;
      }
      if (s->host && s->host->lookup(I, *name, out)) return true;
    }
    if (I.hasProperty(I.global, *name)) { out = I.getFrom(I.global, *name, Value::obj(I.global)); return true; }
    return false;
  }
  void assignIdent(const std::string* name, Scope* sc, const Value& v) {
    for (Scope* s = sc; s; s = s->parent) {
      if (Binding* b = s->find(name)) {
        if (b->flags & 2) err("ReferenceError", "Cannot access '" + *name + "' before initialization");
        if (b->flags & 1) err("TypeError", "Assignment to constant variable.");
        b->v = v; return;
      }
      if (s->host && s->host->assign(I, *name, v)) return;
    }
    I.put(Value::obj(I.global), *name, v);
  }
  void initBinding(Scope* sc, const std::string* name, const Value& v) {
    Binding* b = sc->find(name);
    if (!b) { sc->vars.push_back({name, v, 0}); return; }
    b->v = v; b->flags &= ~2;
  }
  void declare(Scope* sc, const std::string* name, const Value& v, uint8_t flags) {
    if (Binding* b = sc->find(name)) { b->v = v; b->flags = flags; return; }
    sc->vars.push_back({name, v, flags});
  }

  Value thisOf(Scope* sc) {
    for (Scope* s = sc; s; s = s->parent) if (s->hasThis) {
      if (s->thisUninit) err("ReferenceError", "Must call super constructor in derived class before accessing 'this'");
      return s->thisv;
    }
    return Value();
  }
  Scope* funcScope(Scope* sc) {
    for (Scope* s = sc; s; s = s->parent) if (s->hasThis) return s;
    return nullptr;
  }

  // ---- hoisting
  void hoist(Node* blk, Scope* sc) {
    for (size_t i = 0; i < blk->lex.size(); i++) declare(sc, blk->lex[i], Value(), (blk->lexConst[i] ? 1 : 0) | 2);
    for (Node* f : blk->funcs) declare(sc, f->name, Value::obj(makeFunc(f->fn, sc)), 0);
  }
  void hoistNames(const std::vector<const std::string*>& lex, const std::vector<uint8_t>& cn, Scope* sc) {
    for (size_t i = 0; i < lex.size(); i++) declare(sc, lex[i], Value(), (cn[i] ? 1 : 0) | 2);
  }

  FuncObj* makeFunc(FuncNode* fn, Scope* sc) {
    FuncObj* f = I.make<FuncObj>();
    f->proto = I.FunctionProto; f->node = fn; f->env = sc; f->isArrow = fn->arrow;
    f->isCtor = !fn->arrow && !fn->isMethod;
    if (fn->name) f->fname = *fn->name;
    return f;
  }

  const char* nodeText(Node* n, std::string& buf) {
    if (n->k == NK::Ident) { buf = *n->name; return buf.c_str(); }
    if (n->k == NK::This) { buf = "this"; return buf.c_str(); }
    if (n->k == NK::Member) {
      std::string l; nodeText(n->a, l);
      buf = l + (n->op == 1 ? "[...]" : "." + *n->name); return buf.c_str();
    }
    if (n->k == NK::Call) { std::string l; nodeText(n->a, l); buf = l + "(...)"; return buf.c_str(); }
    buf = "expression"; return buf.c_str();
  }

  // ---- expressions
  Value strLit(Node* n) {
    if (!n->extra) { Str* s = I.make<Str>(); s->s = n->str; d->lits.push_back(s); n->extra = s; }
    return Value::str((Str*)n->extra);
  }

  Value ev(Node* n, Scope* sc) {
    switch (n->k) {
      case NK::Num: return Value::num(n->num);
      case NK::Str: return strLit(n);
      case NK::True: return Value::boolean(true);
      case NK::False: return Value::boolean(false);
      case NK::Null: return Value::null();
      case NK::Undef: return Value();
      case NK::Paren: return ev(n->a, sc);
      case NK::Ident: {
        Value out;
        if (!lookup(n->name, sc, out)) err("ReferenceError", *n->name + " is not defined");
        return out;
      }
      case NK::This: return thisOf(sc);
      case NK::NewTarget: { Scope* fs = funcScope(sc); return fs && fs->newTarget ? Value::obj(fs->newTarget) : Value(); }
      case NK::Template: {
        std::string out;
        for (size_t i = 0; i < n->list.size(); i++) {
          Node* p = n->list[i];
          if (i % 2 == 0) out += p->str;
          else { Value v = ev(p, sc); if (v.t == Value::Sym) err("TypeError", "Cannot convert a Symbol value to a string"); out += I.toString(v); }
        }
        return I.str(out);
      }
      case NK::Tagged: return evTagged(n, sc);
      case NK::Array: {
        ArrayObj* a = I.newArray();
        for (Node* e : n->list) {
          if (e->k == NK::Hole) a->el.push_back(Value());
          else if (e->k == NK::Spread) { Value it = ev(e->a, sc); I.iterate(it, [&](const Value& v) { a->el.push_back(v); return true; }); }
          else a->el.push_back(ev(e, sc));
        }
        return Value::obj(a);
      }
      case NK::Object: return evObject(n, sc);
      case NK::Func: {
        FuncObj* f = makeFunc(n->fn, sc);
        return Value::obj(f);
      }
      case NK::Class: return evClass(n, sc);
      case NK::Regex: {
        Value ctor = I.getFrom(I.global, "RegExp", Value::obj(I.global));
        return I.construct(ctor, {I.str(n->str), I.str(n->str2)});
      }
      case NK::Unary: return evUnary(n, sc);
      case NK::Update: return evUpdate(n, sc);
      case NK::Binary: {
        Value a = ev(n->a, sc);
        Value b = ev(n->b, sc);
        return binop(n->op, a, b);
      }
      case NK::Logical: {
        Value a = ev(n->a, sc);
        switch (n->op) {
          case OP_LAND: return I.truthy(a) ? ev(n->b, sc) : a;
          case OP_LOR: return I.truthy(a) ? a : ev(n->b, sc);
          default: return a.isNullish() ? ev(n->b, sc) : a;
        }
      }
      case NK::Cond: return I.truthy(ev(n->a, sc)) ? ev(n->b, sc) : ev(n->c, sc);
      case NK::Seq: { Value v; for (Node* e : n->list) v = ev(e, sc); return v; }
      case NK::Assign: return evAssign(n, sc);
      case NK::Member: { Value r = evMember(n, sc); if (n->flag2) d->chainShort = false; return r; }
      case NK::Call: { Value r = evCall(n, sc); if (n->flag2) d->chainShort = false; return r; }
      case NK::New: return evNew(n, sc);
      case NK::ObjDef:
        if (!I.objDefHook) err("SyntaxError", "Object definitions are not available here");
        return I.objDefHook(I, n, sc);
      case NK::Spread: err("SyntaxError", "Unexpected spread");
      case NK::Super: err("SyntaxError", "'super' keyword unexpected here");
      default: err("SyntaxError", "Cannot evaluate node");
    }
  }

  Value evTagged(Node* n, Scope* sc) {
    Value fnv, thisv;
    if (n->a->k == NK::Member) { thisv = ev(n->a->a, sc); fnv = n->a->op == 1 ? I.get(thisv, I.toKey(ev(n->a->b, sc))) : I.get(thisv, *n->a->name); }
    else fnv = ev(n->a, sc);
    ArrayObj* strs = I.newArray(); ArrayObj* raw = I.newArray();
    std::vector<Value> args; args.push_back(Value::obj(strs));
    for (size_t i = 0; i < n->b->list.size(); i++) {
      if (i % 2 == 0) { strs->el.push_back(I.str(n->b->list[i]->str)); raw->el.push_back(I.str(n->b->list[i]->str)); }
      else args.push_back(ev(n->b->list[i], sc));
    }
    I.defineData(strs, "raw", Value::obj(raw), P_HIDDEN);
    return I.callv(fnv, thisv, args.data(), (int)args.size());
  }

  void nameAnon(Node* rhs, const Value& v, const std::string* nm) {
    if (!nm || !v.isObj() || v.o->kind != Kind::Func) return;
    if ((rhs->k == NK::Func && !rhs->fn->name) || (rhs->k == NK::Class && !rhs->name)) {
      FuncObj* f = static_cast<FuncObj*>(v.o);
      if (f->fname.empty()) f->fname = *nm;
    }
  }

  Value evObject(Node* n, Scope* sc) {
    Obj* o = I.newObject();
    Value ov = Value::obj(o);
    for (Node* p : n->list) {
      if (p->sub == 5) {
        Value src = ev(p->b, sc);
        if (src.isObj()) { for (auto& k : I.keysOf(src.o)) I.defineData(o, k, I.get(src, k)); }
        else if (src.isStr()) { size_t n2 = strLength(src.s); for (size_t i = 0; i < n2; i++) I.defineData(o, std::to_string(i), I.str(strSlice(src.s, i, i + 1))); }
        continue;
      }
      std::string key = p->flag ? I.toKey(ev(p->a, sc)) : *p->name;
      if (p->sub == 0) {
        Value v = ev(p->b, sc);
        if (!p->flag) nameAnon(p->b, v, p->name); else nameAnon(p->b, v, atom(key));
        if (key == "__proto__" && !p->flag && !p->flag2) { if (v.isObj()) o->proto = v.o; else if (v.isNull()) o->proto = nullptr; continue; }
        I.defineData(o, key, v);
      } else {
        FuncObj* f = makeFunc(p->b->fn, sc); f->home = o; f->fname = key;
        if (p->sub == 1) I.defineAccessor(o, key, f, nullptr, P_ENUM | P_CONF);
        else if (p->sub == 2) I.defineAccessor(o, key, nullptr, f, P_ENUM | P_CONF);
        else I.defineData(o, key, Value::obj(f));
      }
    }
    return ov;
  }

  Value evClass(Node* n, Scope* sc) {
    Value parent; bool derived = n->a != nullptr;
    if (derived) {
      parent = ev(n->a, sc);
      if (!parent.isNull() && !(parent.isObj() && parent.o->kind == Kind::Func)) err("TypeError", "Class extends value is not a constructor or null");
    }
    Scope* cs = I.newScope(sc);
    if (n->name) cs->vars.push_back({n->name, Value(), 2});
    FuncObj* F = I.make<FuncObj>();
    F->proto = (derived && parent.isObj()) ? parent.o : I.FunctionProto;
    F->node = n->d ? n->d->fn : nullptr; F->env = cs; F->isClass = true; F->isCtor = true; F->isDerived = derived;
    F->fname = n->name ? *n->name : ""; F->fieldEnv = cs; F->flen = F->node ? F->node->length : 0;
    Obj* P = I.newObject();
    P->proto = derived ? (parent.isObj() ? I.get(parent, "prototype").isObj() ? I.get(parent, "prototype").o : nullptr : nullptr) : I.ObjectProto;
    I.defineData(F, "prototype", Value::obj(P), 0);
    I.defineData(P, "constructor", Value::obj(F), P_HIDDEN);
    if (F->node) F->home = P;
    std::vector<std::pair<Node*, std::string>> statics;
    for (Node* m : n->list) {
      std::string key = m->flag2 ? I.toKey(ev(m->a, cs)) : (m->name ? *m->name : "");
      Obj* target = m->flag ? (Obj*)F : P;
      if (m->sub == 4) {
        if (m->flag) statics.push_back({m, key});
        else { F->fields.push_back(m); F->fieldKeys.push_back(key); }
      } else if (m->sub == 6) statics.push_back({m, ""});
      else {
        FuncObj* f = makeFunc(m->b->fn, cs); f->home = target; f->fname = key;
        if (m->sub == 1) I.defineAccessor(target, key, f, nullptr, P_CONF);
        else if (m->sub == 2) I.defineAccessor(target, key, nullptr, f, P_CONF);
        else I.defineData(target, key, Value::obj(f), P_HIDDEN);
      }
    }
    if (n->name) { Binding* b = cs->find(n->name); b->v = Value::obj(F); b->flags = 1; }
    for (auto& s : statics) {
      Scope* ss = I.newScope(cs); ss->hasThis = true; ss->thisv = Value::obj(F); ss->func = F;
      if (s.first->sub == 6) { execBody(s.first->b->fn->body, ss); continue; }
      Value v = s.first->b ? ev(s.first->b->fn->body, ss) : Value();
      I.defineData(F, s.second, v);
    }
    return Value::obj(F);
  }

  void initFields(FuncObj* F, Obj* obj) {
    for (size_t i = 0; i < F->fields.size(); i++) {
      Node* m = F->fields[i];
      Value v;
      if (m->b) {
        Scope* s = I.newScope(F->fieldEnv); s->hasThis = true; s->thisv = Value::obj(obj); s->func = F;
        v = ev(m->b->fn->body, s);
        nameAnon(m->b->fn->body, v, atom(F->fieldKeys[i]));
      }
      I.defineData(obj, F->fieldKeys[i], v, F->fieldKeys[i][0] == '#' ? P_HIDDEN : P_ALL);
    }
  }

  Value evUnary(Node* n, Scope* sc) {
    switch (n->op) {
      case OP_TYPEOF: {
        if (n->a->k == NK::Ident) { Value out; if (!lookup(n->a->name, sc, out)) return I.str("undefined"); return I.str(I.typeOf(out)); }
        return I.str(I.typeOf(ev(n->a, sc)));
      }
      case OP_VOID: ev(n->a, sc); return Value();
      case OP_NOT: return Value::boolean(!I.truthy(ev(n->a, sc)));
      case OP_NEG: { Value v = ev(n->a, sc); return Value::num(-I.toNumber(v)); }
      case OP_POS: return Value::num(I.toNumber(ev(n->a, sc)));
      case OP_BNOT: return Value::num(~toInt32(I.toNumber(ev(n->a, sc))));
      case OP_DELETE: {
        Node* t = n->a; while (t->k == NK::Paren) t = t->a;
        if (t->k != NK::Member) return Value::boolean(true);
        Value base = ev(t->a, sc);
        std::string key = t->op == 1 ? I.toKey(ev(t->b, sc)) : *t->name;
        if (!base.isObj()) return Value::boolean(true);
        bool ok = base.o->delOwn(I, key);
        if (!ok) err("TypeError", "Cannot delete property '" + key + "'");
        return Value::boolean(ok);
      }
    }
    return Value();
  }

  Value arith(uint8_t op, const Value& a, const Value& b) {
    double x = I.toNumber(a), y = I.toNumber(b);
    switch (op) {
      case OP_SUB: return Value::num(x - y);
      case OP_MUL: return Value::num(x * y);
      case OP_DIV: return Value::num(x / y);
      case OP_MOD: return Value::num(std::fmod(x, y));
      case OP_EXP: return Value::num(std::isnan(y) ? NAN : (y == 0 ? 1 : (std::fabs(x) == 1 && std::isinf(y)) ? NAN : std::pow(x, y)));
      case OP_AND: return Value::num(toInt32(x) & toInt32(y));
      case OP_OR: return Value::num(toInt32(x) | toInt32(y));
      case OP_XOR: return Value::num(toInt32(x) ^ toInt32(y));
      case OP_SHL: return Value::num((int32_t)((uint32_t)toInt32(x) << (toUint32(y) & 31)));
      case OP_SHR: return Value::num(toInt32(x) >> (toUint32(y) & 31));
      case OP_USHR: return Value::num((double)(toUint32(x) >> (toUint32(y) & 31)));
    }
    return Value();
  }

  Value binop(uint8_t op, const Value& a, const Value& b) {
    switch (op) {
      case OP_ADD: {
        if (a.t == Value::Num && b.t == Value::Num) return Value::num(a.n + b.n);
        if (a.t == Value::String && b.t == Value::String) { Str* s = I.make<Str>(); s->s.reserve(a.s->s.size() + b.s->s.size()); s->s = a.s->s; s->s += b.s->s; return Value::str(s); }
        Value pa = a.isObj() ? I.toPrimitive(a, a.o->kind == Kind::Date) : a, pb = b.isObj() ? I.toPrimitive(b, b.o->kind == Kind::Date) : b;
        if (pa.isStr() || pb.isStr()) {
          if (pa.t == Value::Sym || pb.t == Value::Sym) err("TypeError", "Cannot convert a Symbol value to a string");
          Str* s = I.make<Str>(); s->s = I.toString(pa) + I.toString(pb); return Value::str(s);
        }
        return Value::num(I.toNumber(pa) + I.toNumber(pb));
      }
      case OP_SUB: if (a.t == Value::Num && b.t == Value::Num) return Value::num(a.n - b.n); return arith(op, a, b);
      case OP_MUL: if (a.t == Value::Num && b.t == Value::Num) return Value::num(a.n * b.n); return arith(op, a, b);
      case OP_DIV: case OP_MOD: case OP_EXP: case OP_AND: case OP_OR: case OP_XOR: case OP_SHL: case OP_SHR: case OP_USHR: return arith(op, a, b);
      case OP_SEQ: return Value::boolean(I.strictEquals(a, b));
      case OP_SNE: return Value::boolean(!I.strictEquals(a, b));
      case OP_EQ: return Value::boolean(I.looseEquals(a, b));
      case OP_NE: return Value::boolean(!I.looseEquals(a, b));
      case OP_LT: case OP_GT: case OP_LE: case OP_GE: {
        if (a.t == Value::Num && b.t == Value::Num) {
          switch (op) { case OP_LT: return Value::boolean(a.n < b.n); case OP_GT: return Value::boolean(a.n > b.n);
            case OP_LE: return Value::boolean(a.n <= b.n); default: return Value::boolean(a.n >= b.n); }
        }
        Value pa = I.toPrimitive(a, false), pb = I.toPrimitive(b, false);
        if (pa.isStr() && pb.isStr()) {
          int c = pa.s->s.compare(pb.s->s);
          switch (op) { case OP_LT: return Value::boolean(c < 0); case OP_GT: return Value::boolean(c > 0);
            case OP_LE: return Value::boolean(c <= 0); default: return Value::boolean(c >= 0); }
        }
        double x = I.toNumber(pa), y = I.toNumber(pb);
        switch (op) { case OP_LT: return Value::boolean(x < y); case OP_GT: return Value::boolean(x > y);
          case OP_LE: return Value::boolean(x <= y); default: return Value::boolean(x >= y); }
      }
      case OP_IN: {
        if (!b.isObj()) err("TypeError", "Cannot use 'in' operator to search for '" + I.toString(a) + "' in " + I.toString(b));
        return Value::boolean(I.hasProperty(b.o, I.toKey(a)));
      }
      case OP_INSTANCEOF: return Value::boolean(I.instanceOf(a, b));
    }
    return Value();
  }

  // ---- member access
  Value superBase(Scope* sc, Value& thisv) {
    thisv = thisOf(sc);
    for (Scope* s = sc; s; s = s->parent)
      if (s->func && !s->func->isArrow && s->func->home) return s->func->home->proto ? Value::obj(s->func->home->proto) : Value::null();
    err("SyntaxError", "'super' keyword unexpected here");
  }

  Value evMember(Node* n, Scope* sc) {
    if (n->a->k == NK::Super) {
      Value th; Value base = superBase(sc, th);
      std::string key = n->op == 1 ? I.toKey(ev(n->b, sc)) : *n->name;
      return base.isObj() ? I.getFrom(base.o, key, th) : Value();
    }
    Value base = ev(n->a, sc);
    if (d->chainShort) return Value();
    if (n->flag && base.isNullish()) { d->chainShort = true; return Value(); }
    if (n->op == 1) {
      Value kv = ev(n->b, sc);
      if (kv.t == Value::Num) return base.isNullish() ? nullErr(base, I.toKey(kv)) : I.getIdx(base, kv.n);
      std::string key = I.toKey(kv);
      if (base.isNullish()) nullErr(base, key);
      return I.get(base, key);
    }
    if (base.isNullish()) nullErr(base, *n->name);
    return I.get(base, *n->name);
  }
  Value nullErr(const Value& base, const std::string& key) {
    err("TypeError", "Cannot read properties of " + std::string(base.t == Value::Null ? "null" : "undefined") + " (reading '" + key + "')");
  }

  void evArgs(const std::vector<Node*>& list, Scope* sc, std::vector<Value>& out) {
    out.reserve(list.size());
    for (Node* a : list) {
      if (a->k == NK::Spread) { Value it = ev(a->a, sc); I.iterate(it, [&](const Value& v) { out.push_back(v); return true; }); }
      else out.push_back(ev(a, sc));
    }
  }

  Value evCall(Node* n, Scope* sc) {
    Node* cal = n->a;
    while (cal->k == NK::Paren && cal->a->k == NK::Member) cal = cal->a;
    Value fnv, thisv;
    d->curLine = n->line;
    if (cal->k == NK::Super) {
      Scope* fs = nullptr;
      for (Scope* s = sc; s; s = s->parent) if (s->hasThis && s->func && s->func->isDerived) { fs = s; break; }
      if (!fs) err("SyntaxError", "'super' keyword unexpected here");
      std::vector<Value> args; evArgs(n->list, sc, args);
      FuncObj* F = fs->func;
      if (!fs->thisUninit) err("ReferenceError", "Super constructor may only be called once");
      Value parent = F->proto ? Value::obj(F->proto) : Value();
      Value r = I.construct(parent, args, fs->newTarget ? fs->newTarget : F);
      fs->thisv = r; fs->thisUninit = false;
      if (r.isObj()) initFields(F, r.o);
      return Value();
    }
    if (cal->k == NK::Member) {
      if (cal->a->k == NK::Super) {
        Value th; Value base = superBase(sc, th);
        std::string key = cal->op == 1 ? I.toKey(ev(cal->b, sc)) : *cal->name;
        fnv = base.isObj() ? I.getFrom(base.o, key, th) : Value(); thisv = th;
      } else {
        thisv = ev(cal->a, sc);
        if (d->chainShort) return Value();
        if (cal->flag && thisv.isNullish()) { d->chainShort = true; return Value(); }
        if (cal->op == 1) {
          Value kv = ev(cal->b, sc);
          if (thisv.isNullish()) nullErr(thisv, I.toKey(kv));
          fnv = kv.t == Value::Num ? I.getIdx(thisv, kv.n) : I.get(thisv, I.toKey(kv));
        } else {
          if (thisv.isNullish()) nullErr(thisv, *cal->name);
          fnv = I.get(thisv, *cal->name);
        }
      }
    } else {
      fnv = ev(cal, sc);
      if (d->chainShort) return Value();
    }
    if (n->flag && fnv.isNullish()) { d->chainShort = true; return Value(); }
    if (!fnv.isObj() || fnv.o->kind != Kind::Func) { std::string b; err("TypeError", std::string(nodeText(cal, b)) + " is not a function"); }
    std::vector<Value> args; evArgs(n->list, sc, args);
    d->curLine = n->line;
    return I.callv(fnv, thisv, args.data(), (int)args.size());
  }

  Value evNew(Node* n, Scope* sc) {
    Value ctor = ev(n->a, sc);
    std::vector<Value> args; evArgs(n->list, sc, args);
    if (!ctor.isObj() || ctor.o->kind != Kind::Func) { std::string b; err("TypeError", std::string(nodeText(n->a, b)) + " is not a constructor"); }
    d->curLine = n->line;
    return I.construct(ctor, args);
  }

  // ---- assignment
  struct Ref { int kind = 0; const std::string* name = nullptr; Value base; std::string key; double idx = 0; bool isIdx = false; bool super = false; Value th; };
  Ref makeRef(Node* t, Scope* sc) {
    while (t->k == NK::Paren) t = t->a;
    Ref r;
    if (t->k == NK::Ident) { r.kind = 0; r.name = t->name; return r; }
    if (t->k != NK::Member) err("SyntaxError", "Invalid assignment target");
    r.kind = 1;
    if (t->a->k == NK::Super) { r.super = true; Value th; r.base = superBase(sc, th); r.th = th; r.key = t->op == 1 ? I.toKey(ev(t->b, sc)) : *t->name; return r; }
    r.base = ev(t->a, sc);
    if (t->op == 1) {
      Value kv = ev(t->b, sc);
      if (kv.t == Value::Num && r.base.isObj()) { r.isIdx = true; r.idx = kv.n; }
      else r.key = I.toKey(kv);
    } else r.key = *t->name;
    if (r.base.isNullish()) err("TypeError", "Cannot set properties of " + std::string(r.base.t == Value::Null ? "null" : "undefined") + " (setting '" + (r.isIdx ? Interp::numToString(r.idx) : r.key) + "')");
    return r;
  }
  Value refGet(const Ref& r, Scope* sc) {
    if (r.kind == 0) { Value out; if (!lookup(r.name, sc, out)) err("ReferenceError", *r.name + " is not defined"); return out; }
    if (r.super) return r.base.isObj() ? I.getFrom(r.base.o, r.key, r.th) : Value();
    return r.isIdx ? I.getIdx(r.base, r.idx) : I.get(r.base, r.key);
  }
  void refSet(const Ref& r, Scope* sc, const Value& v) {
    if (r.kind == 0) { assignIdent(r.name, sc, v); return; }
    if (r.super) { I.put(r.th, r.key, v); return; }
    if (r.isIdx) I.putIdx(r.base, r.idx, v); else I.put(r.base, r.key, v);
  }

  Value evAssign(Node* n, Scope* sc) {
    Node* t = n->a;
    if (n->op == OP_ASSIGN) {
      if (t->k == NK::PatArray || t->k == NK::PatObject) { Value v = ev(n->b, sc); bindPattern(t, v, sc, 0); return v; }
      Ref r = makeRef(t, sc);
      Value v = ev(n->b, sc);
      if (r.kind == 0) nameAnon(n->b, v, r.name);
      refSet(r, sc, v);
      return v;
    }
    Ref r = makeRef(t, sc);
    Value cur = refGet(r, sc);
    if (n->op == OP_LAND) { if (!I.truthy(cur)) return cur; Value v = ev(n->b, sc); refSet(r, sc, v); return v; }
    if (n->op == OP_LOR) { if (I.truthy(cur)) return cur; Value v = ev(n->b, sc); refSet(r, sc, v); return v; }
    if (n->op == OP_NULLISH) { if (!cur.isNullish()) return cur; Value v = ev(n->b, sc); refSet(r, sc, v); return v; }
    Value rhs = ev(n->b, sc);
    Value v = binop(n->op, cur, rhs);
    refSet(r, sc, v);
    return v;
  }

  Value evUpdate(Node* n, Scope* sc) {
    Ref r = makeRef(n->a, sc);
    Value cur = refGet(r, sc);
    double old = cur.t == Value::Num ? cur.n : I.toNumber(cur);
    double nv = n->op == OP_INC ? old + 1 : old - 1;
    refSet(r, sc, Value::num(nv));
    return Value::num(n->flag ? nv : old);
  }

  // mode: 0 assign, 1 let/const init, 2 var
  void bindPattern(Node* p, const Value& v, Scope* sc, int mode) {
    switch (p->k) {
      case NK::Ident:
        if (mode == 1) initBinding(sc, p->name, v); else assignIdent(p->name, sc, v);
        return;
      case NK::Member: { Ref r = makeRef(p, sc); refSet(r, sc, v); return; }
      case NK::Paren: bindPattern(p->a, v, sc, mode); return;
      case NK::PatDefault: {
        Value x = v;
        if (x.isUndef()) { x = ev(p->b, sc); if (p->a->k == NK::Ident) nameAnon(p->b, x, p->a->name); }
        bindPattern(p->a, x, sc, mode); return;
      }
      case NK::PatArray: {
        if (v.isNullish()) err("TypeError", std::string(v.t == Value::Null ? "null" : "undefined") + " is not iterable");
        std::vector<Value> items;
        bool needAll = false;
        for (Node* e : p->list) if (e && e->k == NK::PatRest) needAll = true;
        size_t want = p->list.size();
        I.iterate(v, [&](const Value& x) { items.push_back(x); return needAll || items.size() < want; });
        for (size_t i = 0; i < p->list.size(); i++) {
          Node* e = p->list[i];
          if (!e) continue;
          if (e->k == NK::PatRest) {
            ArrayObj* rest = I.newArray();
            for (size_t j = i; j < items.size(); j++) rest->el.push_back(items[j]);
            bindPattern(e->a, Value::obj(rest), sc, mode); break;
          }
          bindPattern(e, i < items.size() ? items[i] : Value(), sc, mode);
        }
        return;
      }
      case NK::PatObject: {
        if (v.isNullish()) err("TypeError", "Cannot destructure '" + I.toString(v) + "' as it is " + (v.t == Value::Null ? "null" : "undefined") + ".");
        std::vector<std::string> used;
        for (Node* e : p->list) {
          if (e->sub == 5) {
            Obj* rest = I.newObject();
            if (v.isObj()) for (auto& k : I.keysOf(v.o)) if (std::find(used.begin(), used.end(), k) == used.end()) I.defineData(rest, k, I.get(v, k));
            bindPattern(e->b, Value::obj(rest), sc, mode); continue;
          }
          std::string key = e->flag ? I.toKey(ev(e->a, sc)) : *e->name;
          used.push_back(key);
          bindPattern(e->b, I.get(v, key), sc, mode);
        }
        return;
      }
      default: err("SyntaxError", "Invalid destructuring target");
    }
  }

  // ---- statements
  C execList(const std::vector<Node*>& l, Scope* sc) {
    for (Node* s : l) { C c = exec(s, sc); if (c != C::Normal) return c; }
    return C::Normal;
  }
  C execBody(Node* blk, Scope* sc) { return execList(blk->list, sc); }

  // run a block-like body in a fresh scope if it declares anything
  C execBlock(Node* n, Scope* sc) {
    if (!n->hasLex()) return execList(n->list, sc);
    if (n->hasFn) { Scope* s = I.newScope(sc); hoist(n, s); return execList(n->list, s); }
    Scope s; s.parent = sc; hoist(n, &s);
    return execList(n->list, &s);
  }

  bool consumeBreak(C& c, const std::string* myLabel) {   // returns true when the loop must stop with `c` normal/propagated
    if (c == C::Break) {
      if (!d->label || d->label == myLabel) { d->label = nullptr; c = C::Normal; }
      return true;
    }
    if (c == C::Continue) {
      if (!d->label || d->label == myLabel) { d->label = nullptr; c = C::Normal; return false; }
      return true;
    }
    return c == C::Return;
  }

  C exec(Node* n, Scope* sc) {
    d->curLine = n->line;
    switch (n->k) {
      case NK::ExprStmt: d->lastValue = ev(n->a, sc); return C::Normal;
      case NK::Var: {
        for (Node* dc : n->list) {
          if (!dc->b) {
            if (n->sub == 0) continue;
            bindPattern(dc->a, Value(), sc, 1); continue;
          }
          Value v = ev(dc->b, sc);
          if (dc->a->k == NK::Ident) nameAnon(dc->b, v, dc->a->name);
          bindPattern(dc->a, v, sc, n->sub == 0 ? 2 : 1);
        }
        return C::Normal;
      }
      case NK::Block: return execBlock(n, sc);
      case NK::Empty: case NK::FuncDecl: return C::Normal;
      case NK::ClassDecl: { Value c = evClass(n, sc); initBinding(sc, n->name, c); return C::Normal; }
      case NK::If:
        if (I.truthy(ev(n->a, sc))) return exec(n->b, sc);
        return n->c ? exec(n->c, sc) : C::Normal;
      case NK::While: {
        const std::string* lab = d->nextLabel; d->nextLabel = nullptr;
        while (I.truthy(ev(n->a, sc))) { C c = exec(n->b, sc); if (c != C::Normal && consumeBreak(c, lab)) return c; }
        return C::Normal;
      }
      case NK::DoWhile: {
        const std::string* lab = d->nextLabel; d->nextLabel = nullptr;
        do { C c = exec(n->b, sc); if (c != C::Normal && consumeBreak(c, lab)) return c; } while (I.truthy(ev(n->a, sc)));
        return C::Normal;
      }
      case NK::For: return execFor(n, sc);
      case NK::ForOf: case NK::ForIn: return execForInOf(n, sc);
      case NK::Return: d->ret = n->a ? ev(n->a, sc) : Value(); return C::Return;
      case NK::Break: d->label = n->name; return C::Break;
      case NK::Continue: d->label = n->name; return C::Continue;
      case NK::Throw: { Value v = ev(n->a, sc); throw JSThrow{v}; }
      case NK::Labeled: {
        Node* inner = n->a;
        if (inner->k == NK::For || inner->k == NK::ForIn || inner->k == NK::ForOf || inner->k == NK::While || inner->k == NK::DoWhile) {
          d->nextLabel = n->name;
          return exec(inner, sc);
        }
        C c = exec(inner, sc);
        if (c == C::Break && d->label == n->name) { d->label = nullptr; return C::Normal; }
        return c;
      }
      case NK::Try: return execTry(n, sc);
      case NK::Switch: return execSwitch(n, sc);
      default: err("SyntaxError", "Cannot execute node");
    }
  }

  C execFor(Node* n, Scope* sc) {
    const std::string* lab = d->nextLabel; d->nextLabel = nullptr;
    bool lex = !n->lex.empty();
    Scope stackScope; Scope* ls = sc;
    if (lex) {
      if (n->hasFn) ls = I.newScope(sc); else { stackScope.parent = sc; ls = &stackScope; }
      hoistNames(n->lex, n->lexConst, ls);
    }
    if (n->a) { if (n->a->k == NK::Var) exec(n->a, ls); else ev(n->a, ls); }
    for (;;) {
      if (n->b && !I.truthy(ev(n->b, ls))) break;
      C c = exec(n->d, ls);
      if (c != C::Normal && consumeBreak(c, lab)) return c;
      if (lex && n->hasFn) { Scope* nx = I.newScope(sc); nx->vars = ls->vars; ls = nx; }
      if (n->c) ev(n->c, ls);
    }
    return C::Normal;
  }

  C execForInOf(Node* n, Scope* sc) {
    const std::string* lab = d->nextLabel; d->nextLabel = nullptr;
    bool of = n->k == NK::ForOf;
    Scope tdz; tdz.parent = sc;
    if (!n->lex.empty()) hoistNames(n->lex, n->lexConst, &tdz);
    Value subject = ev(n->b, n->lex.empty() ? sc : &tdz);
    C result = C::Normal;
    auto body = [&](const Value& item) -> bool {
      Scope stackScope; Scope* is = sc;
      if (!n->lex.empty()) {
        if (n->hasFn) is = I.newScope(sc); else { stackScope.parent = sc; is = &stackScope; }
        hoistNames(n->lex, n->lexConst, is);
      }
      if (n->flag) { Node* dc = n->a->list[0]; bindPattern(dc->a, item, is, n->a->sub == 0 ? 2 : 1); }
      else bindPattern(n->a, item, is, 0);
      C c = exec(n->d, is);
      if (c != C::Normal && consumeBreak(c, lab)) { result = c; return false; }
      return true;
    };
    if (of) I.iterate(subject, body);
    else {
      if (subject.isNullish()) return C::Normal;
      Obj* o = I.toObject(subject);
      std::vector<std::string> keys = I.keysOf(o, true, true);
      for (auto& k : keys) { if (!I.hasProperty(o, k)) continue; if (!body(I.str(k))) break; }
    }
    return result;
  }

  C execTry(Node* n, Scope* sc) {
    C c = C::Normal; bool thrown = false; Value exc;
    size_t frameDepth = d->frames.size(); int depth0 = I.depth;
    try { c = exec(n->a, sc); }
    catch (JSThrow& e) { thrown = true; exc = e.v; d->frames.resize(std::min(frameDepth, d->frames.size())); I.depth = depth0; }
    if (thrown && n->c) {
      thrown = false;
      Scope stackScope; Scope* cs = sc;
      if (n->b) {
        if (n->c->hasFn) cs = I.newScope(sc); else { stackScope.parent = sc; cs = &stackScope; }
        hoistNames(n->lex, n->lexConst, cs);
        bindPattern(n->b, exc, cs, 1);
      }
      try { c = exec(n->c, cs); }
      catch (JSThrow& e) { thrown = true; exc = e.v; d->frames.resize(std::min(frameDepth, d->frames.size())); I.depth = depth0; }
    }
    if (n->d) {
      Value sret = d->ret; const std::string* slabel = d->label;
      C fc = exec(n->d, sc);
      if (fc != C::Normal) return fc;
      d->ret = sret; d->label = slabel;
    }
    if (thrown) throw JSThrow{exc};
    return c;
  }

  C execSwitch(Node* n, Scope* sc) {
    Value disc = ev(n->a, sc);
    Scope stackScope; Scope* ss = sc;
    if (n->hasLex()) { if (n->hasFn) ss = I.newScope(sc); else { stackScope.parent = sc; ss = &stackScope; } hoist(n, ss); }
    int start = -1;
    for (size_t i = 0; i < n->list.size(); i++) {
      Node* c = n->list[i];
      if (!c->flag && I.strictEquals(disc, ev(c->a, ss))) { start = (int)i; break; }
    }
    if (start < 0) for (size_t i = 0; i < n->list.size(); i++) if (n->list[i]->flag) { start = (int)i; break; }
    if (start < 0) return C::Normal;
    for (size_t i = start; i < n->list.size(); i++) {
      C c = execList(n->list[i]->list, ss);
      if (c == C::Break && !d->label) return C::Normal;
      if (c != C::Normal) return c;
    }
    return C::Normal;
  }

  // ---- functions
  Value callScript(FuncObj* f, const Value& thisv, Value* args, int argc, Obj* nt, bool derivedCtor, Value* thisOut) {
    FuncNode* fn = f->node;
    if (I.depth > kMaxDepth) err("RangeError", "Maximum call stack size exceeded");
    DepthGuard dg(I);
    FrameGuard fg(d, fn);
    Scope stackScope; Scope* s;
    if (fn->hasInner) s = I.newScope(f->env); else { stackScope.parent = f->env; s = &stackScope; }
    s->func = f;
    if (!f->isArrow) {
      s->hasThis = true; s->thisv = thisv; s->newTarget = nt;
      if (derivedCtor) s->thisUninit = true;
    }
    if (fn->simpleParams) {
      for (size_t i = 0; i < fn->params.size(); i++) s->vars.push_back({fn->params[i]->name, (int)i < argc ? args[i] : Value(), 0});
    } else {
      for (Node* p : fn->params) { std::vector<const std::string*> nm; collectNames(p, nm); for (auto* x : nm) declare(s, x, Value(), 0); }
      for (size_t i = 0; i < fn->params.size(); i++) {
        Node* p = fn->params[i];
        if (p->k == NK::PatRest) {
          ArrayObj* rest = I.newArray();
          for (int j = (int)i; j < argc; j++) rest->el.push_back(args[j]);
          bindPattern(p->a, Value::obj(rest), s, 1);
        } else bindPattern(p, (int)i < argc ? args[i] : Value(), s, 1);
      }
    }
    if (fn->usesArgs && !f->isArrow) {
      ArrayObj* a = I.newArray(std::vector<Value>(args, args + argc)); a->cls = "Arguments";
      declare(s, atom("arguments"), Value::obj(a), 0);
    }
    for (auto* v : fn->varNames) if (!s->find(v)) s->vars.push_back({v, Value(), 0});
    Value result;
    if (fn->exprBody) result = ev(fn->body, s);
    else {
      hoist(fn->body, s);
      d->ret = Value();
      C c = execList(fn->body->list, s);
      if (c == C::Return) result = d->ret;
      d->ret = Value();
    }
    if (thisOut) { if (derivedCtor && s->thisUninit && !result.isObj()) err("ReferenceError", "Must call super constructor in derived class before accessing 'this' or returning from derived constructor"); *thisOut = s->thisv; }
    return result;
  }
  void collectNames(Node* p, std::vector<const std::string*>& out) {
    if (!p) return;
    switch (p->k) {
      case NK::Ident: out.push_back(p->name); break;
      case NK::PatDefault: case NK::PatRest: collectNames(p->a, out); break;
      case NK::PatArray: for (auto* e : p->list) collectNames(e, out); break;
      case NK::PatObject: for (auto* e : p->list) collectNames(e->b, out); break;
      default: break;
    }
  }
};

}  // namespace

// ------------------------------------------------------------------ public run/call API
Node* Interp::parseProgram(const std::string& src, const std::string& name) {
  Parser p(src, name);
  return p.parseProgram();
}

Value Interp::run(const std::string& src, const std::string& name) {
  Node* prog = parseProgram(src, name);
  Ev e(*this);
  DepthGuard dg(*this);
  Scope* top = d->top;
  for (auto* v : prog->fn->varNames) if (!top->find(v)) top->vars.push_back({v, Value(), 0});
  e.hoist(prog, top);
  d->lastValue = Value();
  auto C0 = e.execList(prog->list, top);
  (void)C0;
  Value r = d->lastValue; d->lastValue = Value();
  return r;
}

Value Interp::evalNode(Node* n, Scope* sc) { Ev e(*this); DepthGuard dg(*this); return e.ev(n, sc ? sc : d->top); }
Value Interp::runBlock(Node* body, Scope* sc) {
  Ev e(*this); DepthGuard dg(*this);
  d->lastValue = Value(); d->ret = Value();
  Scope* s = sc ? sc : d->top;
  if (body->hasLex()) { s = newScope(s); e.hoist(body, s); }
  auto c = e.execList(body->list, s);
  Value r = c == decltype(c)::Return ? d->ret : d->lastValue;
  d->ret = Value(); d->lastValue = Value();
  return r;
}

Value Interp::closure(FuncNode* fn, Scope* env) { Ev e(*this); return Value::obj(e.makeFunc(fn, env)); }

Value Interp::call(const Value& fn, const Value& thisv, std::vector<Value> args) { return callv(fn, thisv, args.data(), (int)args.size()); }

Value Interp::callv(const Value& fn, const Value& thisv, Value* args, int argc) {
  if (!fn.isObj() || fn.o->kind != Kind::Func) throwError("TypeError", inspect(fn, 0) + " is not a function");
  FuncObj* f = static_cast<FuncObj*>(fn.o);
  if (f->boundTarget) {
    std::vector<Value> all = f->boundArgs; all.insert(all.end(), args, args + argc);
    return callv(Value::obj(f->boundTarget), f->boundThis, all.data(), (int)all.size());
  }
  if (f->native) {
    if (depth > kMaxDepth) throwError("RangeError", "Maximum call stack size exceeded");
    DepthGuard dg(*this);
    Obj* saved = newTarget; newTarget = nullptr;
    struct R { Interp& I; Obj* s; ~R() { I.newTarget = s; } } r{*this, saved};
    return f->native(*this, thisv, args, argc);
  }
  if (f->isClass) throwError("TypeError", "Class constructor " + f->fname + " cannot be invoked without 'new'");
  Ev e(*this);
  return e.callScript(f, thisv, args, argc, nullptr, false, nullptr);
}

Value Interp::construct(const Value& fn, std::vector<Value> args, Obj* nt) {
  if (!fn.isObj() || fn.o->kind != Kind::Func) throwError("TypeError", inspect(fn, 0) + " is not a constructor");
  FuncObj* f = static_cast<FuncObj*>(fn.o);
  if (!nt) nt = f;
  if (f->boundTarget) {
    std::vector<Value> all = f->boundArgs; all.insert(all.end(), args.begin(), args.end());
    return construct(Value::obj(f->boundTarget), all, nt == f ? f->boundTarget : nt);
  }
  if (!f->isCtor) throwError("TypeError", (f->fname.empty() ? std::string("value") : f->fname) + " is not a constructor");
  if (f->native) {
    if (depth > kMaxDepth) throwError("RangeError", "Maximum call stack size exceeded");
    DepthGuard dg(*this);
    Obj* saved = newTarget; newTarget = nt;
    struct R { Interp& I; Obj* s; ~R() { I.newTarget = s; } } r{*this, saved};
    return f->native(*this, Value(), args.data(), (int)args.size());
  }
  Ev e(*this);
  Value pv = get(Value::obj(nt), "prototype");
  Obj* proto = pv.isObj() ? pv.o : ObjectProto;
  if (f->isDerived) {
    if (!f->node) {   // implicit constructor(...args) { super(...args) }
      Value parent = f->proto ? Value::obj(f->proto) : Value();
      Value r = construct(parent, args, nt);
      if (r.isObj()) e.initFields(f, r.o);
      return r;
    }
    Value thisv; Value res = e.callScript(f, Value(), args.data(), (int)args.size(), nt, true, &thisv);
    return res.isObj() ? res : thisv;
  }
  Obj* obj = newObject(); obj->proto = proto;
  Value ov = Value::obj(obj);
  if (f->isClass) e.initFields(f, obj);
  if (!f->node) return ov;
  Value res = e.callScript(f, ov, args.data(), (int)args.size(), nt, false, nullptr);
  return res.isObj() ? res : ov;
}

Value Interp::protoCall(Obj* proto, const char* name, const Value& thisv, std::vector<Value> args) {
  Value f = getFrom(proto, name, thisv);
  return call(f, thisv, std::move(args));
}

}  // namespace js
