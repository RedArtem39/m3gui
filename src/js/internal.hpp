#pragma once
#include <cmath>
#include <cstring>
#include "ast.hpp"
#include "js.hpp"

namespace js {

struct Frame { FuncNode* fn; int callLine; };

struct Interp::Impl {
  Scope* top = nullptr;
  bool chainShort = false;
  Value ret;
  const std::string* label = nullptr;
  const std::string* nextLabel = nullptr;
  std::vector<Str*> lits;
  std::vector<Frame> frames;
  int curLine = 0;
  const std::string* curFile = nullptr;
  Value lastValue;
  std::vector<Obj*> keep;                 // builtin prototypes etc. (always rooted)
  std::unordered_map<std::string, Obj*> symbols;   // Symbol.for registry
  uint64_t symCounter = 0;
};

struct BoxedObj : Obj { Value prim; BoxedObj() { kind = Kind::Boxed; } void traceExtra(Marker& m) override { m.mark(prim); } };
struct DateObj : Obj { double t = 0; DateObj() { kind = Kind::Date; cls = "Date"; } };
struct ErrorObj : Obj { ErrorObj() { kind = Kind::Error; cls = "Error"; } };

struct ValueHash { size_t operator()(const Value& v) const; };
struct MapObj : Obj {
  struct Ent { Value k, v; bool dead = false; };
  std::vector<Ent> ents;
  std::unordered_multimap<size_t, uint32_t> idx;
  size_t live = 0;
  bool isSet = false;
  MapObj() { kind = Kind::Map; cls = "Map"; }
  void traceExtra(Marker& m) override { for (auto& e : ents) if (!e.dead) { m.mark(e.k); m.mark(e.v); } }
};

// UTF-8 <-> UTF-16 helpers (JS strings are UTF-16 sequences; we store UTF-8)
std::u16string toU16(const std::string& s);
std::string fromU16(const std::u16string& s);
bool isAscii(Str* s);
size_t strLength(Str* s);                                   // UTF-16 length
std::string strSlice(Str* s, size_t from, size_t to);       // by UTF-16 units
bool parseIndex(const std::string& k, uint32_t& out);
inline Value arg(Value* a, int n, int i) { return i < n ? a[i] : Value(); }
double toInteger(Interp& I, const Value& v);
int32_t toInt32(double d);
uint32_t toUint32(double d);
Obj* makeErrorObj(Interp& I, Obj* proto, const std::string& msg);
Value makeBoxed(Interp& I, const Value& prim);
std::string quoteJSON(const std::string& s);
MapObj* newMap(Interp& I, bool isSet);
void mapSet(Interp& I, MapObj* m, const Value& k, const Value& v);
Value dateFromMs(Interp& I, double ms);
uint32_t jsCpLower(uint32_t c);
uint32_t jsCpUpper(uint32_t c);

}  // namespace js
