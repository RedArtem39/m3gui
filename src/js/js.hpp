// m3js — a self-contained JavaScript (ES2020-ish) interpreter: tree-walking, mark/sweep GC.
// No dependencies beyond the C++ standard library. GC runs only when the host calls Interp::maybeCollect()
// at depth 0 (no JS frame active), so native code may hold Values freely while JS is executing.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace js {

struct Interp;
struct Obj;
struct Str;
struct Scope;
struct Node;
struct FuncNode;
struct Marker;

struct GcBase {
  GcBase* gcNext = nullptr;
  bool marked = false;
  virtual ~GcBase() = default;
  virtual void trace(Marker&) {}
};

struct Value {
  enum T : uint8_t { Undef, Null, Bool, Num, String, Sym, Object };
  T t = Undef;
  union { bool b; double n; Str* s; Obj* o; };
  Value() : n(0) {}
  static Value undef() { return Value(); }
  static Value null() { Value v; v.t = Null; return v; }
  static Value boolean(bool x) { Value v; v.t = Bool; v.b = x; return v; }
  static Value num(double x) { Value v; v.t = Num; v.n = x; return v; }
  static Value str(Str* x) { Value v; v.t = String; v.s = x; return v; }
  static Value sym(Str* x) { Value v; v.t = Sym; v.s = x; return v; }
  static Value obj(Obj* x) { Value v; v.t = Object; v.o = x; return v; }
  bool isUndef() const { return t == Undef; }
  bool isNull() const { return t == Null; }
  bool isNullish() const { return t == Undef || t == Null; }
  bool isNum() const { return t == Num; }
  bool isStr() const { return t == String; }
  bool isObj() const { return t == Object; }
  bool isBool() const { return t == Bool; }
};

struct Str : GcBase { std::string s; int8_t ascii = -1; };

struct Marker {
  std::vector<GcBase*> work;
  void mark(GcBase* g) { if (g && !g->marked) { g->marked = true; work.push_back(g); } }
  void mark(const Value& v) { if (v.t >= Value::String) mark(v.t == Value::Object ? (GcBase*)v.o : (GcBase*)v.s); }
};

struct JSThrow { Value v; };   // C++ exception carrying a thrown JS value
struct SyntaxErr { std::string msg; int line = 0; };

enum : uint8_t { P_ENUM = 1, P_WRITE = 2, P_CONF = 4, P_ALL = 7, P_HIDDEN = P_WRITE | P_CONF };
struct Prop {
  std::string key;
  Value v;
  Obj* getter = nullptr; Obj* setter = nullptr;
  uint8_t flags = P_ALL;
  bool accessor() const { return getter || setter; }
};

class PropMap {
 public:
  Prop* find(const std::string& k);
  const Prop* find(const std::string& k) const { return const_cast<PropMap*>(this)->find(k); }
  Prop& add(const std::string& k);          // assumes absent
  bool erase(const std::string& k);
  size_t size() const { return v_.size(); }
  std::vector<Prop>& all() { return v_; }
  const std::vector<Prop>& all() const { return v_; }
 private:
  std::vector<Prop> v_;
  std::unordered_map<std::string, uint32_t> idx_;   // built when large
  void reindex();
};

enum class Kind : uint8_t { Plain, Array, Func, Error, Date, RegExp, Map, Set, Boxed, Host, Arguments };

struct Obj : GcBase {
  Kind kind = Kind::Plain;
  Obj* proto = nullptr;
  PropMap props;
  bool frozen = false, sealed = false, noExt = false;
  std::string cls = "Object";
  void trace(Marker& m) override;
  // exotic hooks (arrays, host objects). Return true when handled.
  virtual bool getOwn(Interp&, const std::string& key, Value& out, const Value& recv);
  virtual bool setOwn(Interp&, const std::string& key, const Value& v, const Value& recv) { return false; }
  virtual bool hasOwn(Interp&, const std::string& key);
  virtual bool delOwn(Interp&, const std::string& key);
  virtual void ownKeys(Interp&, std::vector<std::string>& out, bool onlyEnum);
  virtual void traceExtra(Marker&) {}
};

struct ArrayObj : Obj {
  std::vector<Value> el;
  ArrayObj() { kind = Kind::Array; cls = "Array"; }
  bool getOwn(Interp&, const std::string&, Value&, const Value&) override;
  bool setOwn(Interp&, const std::string&, const Value&, const Value&) override;
  bool hasOwn(Interp&, const std::string&) override;
  bool delOwn(Interp&, const std::string&) override;
  void ownKeys(Interp&, std::vector<std::string>&, bool) override;
  void traceExtra(Marker& m) override { for (auto& v : el) m.mark(v); }
};

using NativeFn = std::function<Value(Interp&, const Value& thisv, Value* args, int argc)>;

struct FuncObj : Obj {
  FuncNode* node = nullptr;     // script function
  Scope* env = nullptr;
  Obj* home = nullptr;          // for super lookups
  NativeFn native;              // native function
  bool isCtor = true, isClass = false, isDerived = false, isArrow = false;
  Value boundThis; Obj* boundTarget = nullptr; std::vector<Value> boundArgs;
  std::vector<Node*> fields; std::vector<std::string> fieldKeys;   // class instance fields (Prop nodes + evaluated keys)
  Scope* fieldEnv = nullptr;
  std::string fname; int flen = 0;
  FuncObj() { kind = Kind::Func; cls = "Function"; }
  void traceExtra(Marker& m) override;
  bool getOwn(Interp&, const std::string&, Value&, const Value&) override;
  bool hasOwn(Interp&, const std::string&) override;
};

struct Binding { const std::string* name; Value v; uint8_t flags = 0; };  // flags: 1=const 2=uninit(TDZ)
struct HostScope {                                                   // lets embedders resolve free identifiers
  virtual ~HostScope() = default;
  virtual bool lookup(Interp&, const std::string& name, Value& out) = 0;
  virtual bool assign(Interp&, const std::string& name, const Value& v) = 0;
  virtual void trace(Marker&) {}
};
struct Scope : GcBase {
  Scope* parent = nullptr;
  std::vector<Binding> vars;
  Value thisv; bool hasThis = false;
  FuncObj* func = nullptr;               // function this scope belongs to (for super / new.target)
  Obj* newTarget = nullptr;
  bool thisUninit = false;
  HostScope* host = nullptr;             // owned by the embedder; must outlive the scope
  Binding* find(const std::string* n) { for (auto& b : vars) if (b.name == n) return &b; return nullptr; }
  void trace(Marker& m) override;
};

// host-defined object: property access forwarded to virtual get/set (QML objects etc.)
struct HostObj : Obj {
  HostObj() { kind = Kind::Host; cls = "Object"; }
};

struct Heap {
  GcBase* head = nullptr;
  size_t count = 0, threshold = 200000;
  template <class T> T* make() { T* t = new T(); t->gcNext = head; head = t; ++count; return t; }
  template <class T> T* adopt(T* t) { t->gcNext = head; head = t; ++count; return t; }
};

const std::string* atom(const std::string& s);

struct Interp {
  Interp();
  ~Interp();
  Interp(const Interp&) = delete;

  Heap heap;
  Obj* global = nullptr;
  Obj *ObjectProto, *FunctionProto, *ArrayProto, *StringProto, *NumberProto, *BooleanProto, *SymbolProto,
      *ErrorProto, *DateProto, *RegExpProto, *MapProto, *SetProto, *IteratorProto;
  std::vector<std::function<void(Marker&)>> rootTracers;
  std::vector<Value> pins;                 // explicitly pinned values
  int depth = 0;                           // JS frames active
  uint64_t mutationEpoch = 0;              // bumped on writes to plain objects/arrays (dependency hint for hosts)
  std::function<void(const std::string&)> printHook;   // console.log sink (default: stdout)
  Obj* newTarget = nullptr;                // set while a native runs as constructor
  bool trackReads = false; bool readPlain = false;     // host dependency tracking: set when a plain object is read
  std::function<Value(Interp&, Node*, Scope*)> objDefHook;   // evaluates NK::ObjDef nodes (m3ml)
  std::string describe(const Value& err);             // "TypeError: msg\n    at ..."

  // ---- running code
  Value run(const std::string& src, const std::string& name = "<script>");            // global program; returns last expression value
  Node* parseProgram(const std::string& src, const std::string& name = "<script>");   // throws SyntaxErr
  Value evalNode(Node* n, Scope* sc);                                                  // evaluate an expression node
  Value runBlock(Node* body, Scope* sc);                                               // statement list node, returns completion value
  Scope* newScope(Scope* parent);
  Value call(const Value& fn, const Value& thisv, std::vector<Value> args = {});
  Value callv(const Value& fn, const Value& thisv, Value* args, int argc);
  Value construct(const Value& fn, std::vector<Value> args, Obj* newTarget = nullptr);
  Value closure(FuncNode* fn, Scope* env);                                            // make a function object from parsed code

  // ---- value helpers
  Value str(const std::string& s);
  Value str(const char* s) { return str(std::string(s)); }
  Obj* newObject();
  ArrayObj* newArray(std::vector<Value> el = {});
  FuncObj* newNative(const std::string& name, int length, NativeFn f, bool ctor = false);
  Value makeError(const std::string& type, const std::string& msg);
  [[noreturn]] void throwError(const std::string& type, const std::string& msg);
  template <class T> T* make() { return heap.make<T>(); }

  bool truthy(const Value& v);
  double toNumber(const Value& v);
  std::string toString(const Value& v);
  Value toPrimitive(const Value& v, bool preferString = false);
  Obj* toObject(const Value& v);
  std::string toKey(const Value& v);
  std::string typeOf(const Value& v);
  bool strictEquals(const Value& a, const Value& b);
  bool looseEquals(const Value& a, const Value& b);
  bool sameValueZero(const Value& a, const Value& b);
  static std::string numToString(double d, int radix = 10);
  std::string inspect(const Value& v, int depthLimit = 2);   // debug-style formatting (console.log)

  // ---- property access
  Value get(const Value& base, const std::string& key);
  Value getIdx(const Value& base, double idx);
  void put(const Value& base, const std::string& key, const Value& v);
  void putIdx(const Value& base, double idx, const Value& v);
  Value getFrom(Obj* o, const std::string& key, const Value& recv);
  void setOn(Obj* o, const std::string& key, const Value& v, const Value& recv);
  bool hasProperty(Obj* o, const std::string& key);
  void defineData(Obj* o, const std::string& key, const Value& v, uint8_t flags = P_ALL);
  void defineAccessor(Obj* o, const std::string& key, Obj* getter, Obj* setter, uint8_t flags = P_CONF);
  void defineFn(Obj* o, const std::string& name, int len, NativeFn f);
  bool instanceOf(const Value& v, const Value& ctor);
  std::vector<std::string> keysOf(Obj* o, bool onlyEnum = true, bool inherited = false);
  // iteration protocol (arrays/strings/Map/Set/objects with [Symbol.iterator])
  void iterate(const Value& iterable, const std::function<bool(const Value&)>& f);

  // ---- memory
  void pin(const Value& v) { pins.push_back(v); }
  void collect();
  void maybeCollect() { if (depth == 0 && heap.count > heap.threshold) collect(); }
  std::vector<std::string> sourceNames;
  Value symIterator, symHasInstance, symToPrimitive, symAsyncIterator;

  // ---- internals shared between translation units
  struct Impl; Impl* d = nullptr;
  Value protoCall(Obj* proto, const char* name, const Value& thisv, std::vector<Value> args);
};

// builtins (builtins.cpp, regex.cpp)
void setupBuiltins(Interp&);
void setupRegExp(Interp&);
std::string numberToFixed(double d, int digits);

}  // namespace js
