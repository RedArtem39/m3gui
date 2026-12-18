#include <filesystem>
#include "runtime.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include "../m3/theme.hpp"

namespace m3ml {

using js::Interp;
using js::JSThrow;
using js::Kind;

// ------------------------------------------------------------------ MType
bool MType::lookupDefault(const std::string& prop, DefVal& out) const {
  for (const MType* t = this; t; t = t->base) { auto it = t->defaults.find(prop); if (it != t->defaults.end()) { out = it->second; return true; } }
  return false;
}
bool MType::lookupSignal(const std::string& sig, std::vector<std::string>& params) const {
  for (const MType* t = this; t; t = t->base) { auto it = t->signals.find(sig); if (it != t->signals.end()) { params = it->second; return true; } }
  return false;
}
const std::function<Value(Runtime&, MObj&, std::vector<Value>&)>* MType::findMethod(const std::string& n) const {
  for (const MType* t = this; t; t = t->base) { auto it = t->methods.find(n); if (it != t->methods.end()) return &it->second; }
  return nullptr;
}
const std::function<m3::Element(Runtime&, MObj&)>* MType::findBuild() const {
  for (const MType* t = this; t; t = t->base) if (t->build) return &t->build;
  return nullptr;
}
bool MType::derivesFrom(const std::string& n) const {
  for (const MType* t = this; t; t = t->base) if (t->name == n) return true;
  return false;
}

// ------------------------------------------------------------------ GC glue
void ObjScope::trace(js::Marker& m) { m.mark(this); m.mark(self); m.mark(ctx); }
void Ctx::trace(js::Marker& m) {
  m.mark(root); m.mark(outer); m.mark(localsObj);
  for (auto& kv : ids) m.mark(kv.second);
  for (auto& kv : locals) m.mark(kv.second);
  for (auto& kv : enums) m.mark(kv.second);
}
void MObj::traceExtra(js::Marker& m) {
  m.mark(parentObj); m.mark(defCtx); m.mark(defOuter);
  for (auto& kv : props) m.mark(kv.second.val);
  for (auto& kv : funcs) m.mark(kv.second);
  for (auto& kv : signals) { m.mark(kv.second.emitter); for (auto& h : kv.second.handlers) { m.mark(h.callback); m.mark(h.ctx); } }
  for (auto* k : kids) m.mark(k);
  for (auto* s : scopes) m.mark(s);
  for (auto& kv : props) m.mark(kv.second.aliasCtx);
  for (auto* b : bindings) m.mark(b->ctx);
}

// ------------------------------------------------------------------ name resolution
static bool objLookup(MObj* o, const std::string& name, Value& out) {
  if (!o->has(name)) return false;
  js::Interp& I = o->rt->I;
  Value v;
  if (o->getOwn(I, name, v, Value::obj(o))) { out = v; return true; }
  return false;
}

bool ObjScope::lookup(js::Interp&, const std::string& name, Value& out) {
  if (self && objLookup(self, name, out)) return true;
  for (Ctx* c = ctx; c; c = c->outer) {
    if (c->localsObj && objLookup(c->localsObj, name, out)) return true;
    auto l = c->locals.find(name); if (l != c->locals.end()) { out = l->second; return true; }
    auto it = c->ids.find(name); if (it != c->ids.end()) { out = Value::obj(it->second); return true; }
    auto en = c->enums.find(name); if (en != c->enums.end()) { out = en->second; return true; }
    if (c->root && c->root != self && objLookup(c->root, name, out)) return true;
  }
  return false;
}
bool ObjScope::assign(js::Interp&, const std::string& name, const Value& v) {
  if (self && self->has(name)) { self->set(name, v); return true; }
  for (Ctx* c = ctx; c; c = c->outer) {
    auto l = c->locals.find(name); if (l != c->locals.end()) { l->second = v; return true; }
    if (c->root && c->root != self && c->root->has(name)) { c->root->set(name, v); return true; }
  }
  return false;
}

ObjScope* MObj::scopeFor(Ctx* c) {
  for (auto* s : scopes) if (s->ctx == c) return s;
  ObjScope* s = rt->I.heap.adopt(new ObjScope());
  s->self = this; s->ctx = c;
  scopes.push_back(s);
  return s;
}

bool MObj::isA(const std::string& n) const { return type && type->derivesFrom(n); }

// ------------------------------------------------------------------ group proxies (anchors.fill, font.pixelSize, Layout.fillWidth …)
struct GroupObj : js::HostObj {
  MObj* owner = nullptr; std::string prefix;
  bool getOwn(js::Interp& I, const std::string& key, Value& out, const Value& recv) override {
    if (key == "toString") return false;
    out = owner->get(prefix + key); return true;
  }
  bool setOwn(js::Interp&, const std::string& key, const Value& v, const Value&) override { owner->set(prefix + key, v); return true; }
  bool hasOwn(js::Interp&, const std::string& key) override { return owner->has(prefix + key); }
  void traceExtra(js::Marker& m) override { m.mark(owner); }
};
static bool isGroup(const std::string& k) {
  return k == "anchors" || k == "font" || k == "border" || k == "Layout" || k == "Keys" || k == "Material" || k == "margins" || k == "Component";
}

// ------------------------------------------------------------------ MObj properties
MProp* MObj::prop(const std::string& name, bool create) {
  auto it = props.find(name);
  if (it != props.end()) return &it->second;
  DefVal d;
  if (type && type->lookupDefault(name, d)) {
    MProp& p = props[name];
    switch (d.k) {
      case DefVal::Num: p.val = Value::num(d.n); break;
      case DefVal::Bool: p.val = Value::boolean(d.n != 0); break;
      case DefVal::Str: p.val = rt->I.str(d.s); break;
      case DefVal::Null: p.val = Value::null(); break;
      case DefVal::EmptyList: p.val = Value::obj(rt->I.newArray()); break;
      default: break;
    }
    return &p;
  }
  if (!create) return nullptr;
  return &props[name];
}

MProp* MObj::resolveAlias(MProp* p, MObj*& target, std::string& name) {
  target = this; name.clear();
  int guard = 0;
  while (p && !p->aliasId.empty() && guard++ < 8) {
    MObj* t = nullptr;
    for (Ctx* c = p->aliasCtx; c && !t; c = c->outer) { auto it = c->ids.find(p->aliasId); if (it != c->ids.end()) t = it->second; }
    if (!t) { if (p->aliasId == "parent") t = target->parentObj; }
    if (!t) return nullptr;
    target = t; name = p->aliasProp;
    if (name.empty()) return p;     // alias to an object
    p = t->prop(name, false);
    if (!p) return nullptr;
    if (p->aliasId.empty()) return p;
  }
  return p;
}

bool MObj::has(const std::string& name) {
  if (props.count(name) || funcs.count(name) || signals.count(name)) return true;
  DefVal d; std::vector<std::string> sp;
  if (type && (type->lookupDefault(name, d) || type->lookupSignal(name, sp) || type->findMethod(name))) return true;
  if (name == "parent" || name == "children" || name == "data" || name == "resources" || name == "objectName") return true;
  if (name.size() > 7 && name.compare(name.size() - 7, 7, "Changed") == 0) return true;
  return isGroup(name);
}
bool MObj::isSet(const std::string& name) { auto it = props.find(name); return it != props.end() && it->second.set; }

Value MObj::get(const std::string& name) {
  MProp* p = prop(name, false);
  if (!p) return Value();
  if (!p->aliasId.empty()) {
    MObj* t; std::string n; MProp* tp = resolveAlias(p, t, n);
    if (n.empty()) return t == this ? Value() : Value::obj(t);
    if (!tp) return Value();
    if (rt->current) rt->addDep(tp);
    return tp->val;
  }
  if (rt->current) rt->addDep(p);
  return p->val;
}
double MObj::num(const std::string& name, double dflt) {
  Value v = get(name);
  if (v.isNum()) return v.n;
  if (v.isBool()) return v.b ? 1 : 0;
  if (v.isStr()) { double d = rt->I.toNumber(v); return std::isnan(d) ? dflt : d; }
  return dflt;
}
bool MObj::boolean(const std::string& name, bool dflt) {
  Value v = get(name);
  if (v.isUndef() || v.isNull()) return dflt;
  return rt->I.truthy(v);
}
std::string MObj::str(const std::string& name, const std::string& dflt) {
  Value v = get(name);
  if (v.isUndef() || v.isNull()) return dflt;
  return rt->I.toString(v);
}

static bool sameValue(Interp& I, const Value& a, const Value& b) {
  if (a.t == Value::Num && b.t == Value::Num) return a.n == b.n || (std::isnan(a.n) && std::isnan(b.n));
  return I.strictEquals(a, b);
}

void MObj::set(const std::string& name, const Value& vIn, bool fromBinding) {
  Value v = vIn;
  MProp* p = prop(name, true);
  if (!p->aliasId.empty()) {
    MObj* t; std::string n; MProp* tp = resolveAlias(p, t, n);
    if (tp && !n.empty()) { t->set(n, v, fromBinding); return; }
    return;
  }
  if (p->readonly && !fromBinding && completed) { rt->warn("Cannot assign to read-only property '" + name + "'"); return; }
  if (!fromBinding && p->binding) rt->unbind(*p);
  p->set = true;
  const std::string& ty = p->type;
  if (!ty.empty()) {
    if (ty == "int") { if (!v.isNullish()) v = Value::num(std::trunc(rt->I.toNumber(v))); }
    else if (ty == "real" || ty == "double") { if (!v.isNullish()) v = Value::num(rt->I.toNumber(v)); }
    else if (ty == "bool") v = Value::boolean(rt->I.truthy(v));
    else if (ty == "string") { if (!v.isNullish()) v = rt->I.str(rt->I.toString(v)); else v = rt->I.str(""); }
  } else {
    DefVal d;
    if (type && type->lookupDefault(name, d)) {
      if (d.k == DefVal::Num && !v.isNum() && !v.isNullish() && !v.isObj() && name != "model") { double x = rt->I.toNumber(v); v = Value::num(x); }
      else if (d.k == DefVal::Bool && !v.isBool()) v = Value::boolean(rt->I.truthy(v));
      else if (d.k == DefVal::Str && !v.isStr() && !v.isNullish() && !v.isObj()) v = rt->I.str(rt->I.toString(v));
    }
  }
  if (p->behavior && completed && p->behavior->anim && v.isNum() && p->val.isNum() && !rt->I.truthy(Value::boolean(false))) {
    // Behavior: animate towards the new value instead of jumping
    Anim a; a.obj = this; a.prop = name; a.from = p->val; a.to = v;
    MObj* an = p->behavior->anim;
    a.dur = an->num("duration", 250) / 1000.0; a.easing = (int)an->num("easing.type", 0);
    if (an->isA("SpringAnimation")) { a.spring = true; a.stiffness = an->num("spring", 3) * 130; a.damping = an->num("damping", 0.4) * 1.5 + 0.3; }
    rt->startAnim(a);
    return;
  }
  if (sameValue(rt->I, p->val, v)) return;
  p->val = v;
  rt->notify(*p);
  auto it = signals.find(name + "Changed");
  if (it != signals.end() && !it->second.handlers.empty()) rt->emit(this, name + "Changed", {});
  rt->needFrame = true;
}

void MObj::setLayout(const std::string& name, double v) {
  MProp* p = prop(name, true);
  if (p->set) return;
  if (p->val.isNum() && p->val.n == v) return;
  p->val = Value::num(v);
  rt->notify(*p);
  auto it = signals.find(name + "Changed");
  if (it != signals.end() && !it->second.handlers.empty()) rt->emit(this, name + "Changed", {});
}

bool MObj::getOwn(js::Interp& I, const std::string& key, Value& out, const Value& recv) {
  if (key.empty()) return false;
  if (key == "parent") { if (rt->current) {} out = parentObj ? Value::obj(parentObj) : Value::null(); if (MProp* p = prop("parent", false)) { out = get("parent"); } return true; }
  if (key == "children") { js::ArrayObj* a = I.newArray(); for (auto* k : kids) if (k->type && k->type->visual) a->el.push_back(Value::obj(k)); out = Value::obj(a); return true; }
  if (key == "data" || key == "resources") { js::ArrayObj* a = I.newArray(); for (auto* k : kids) a->el.push_back(Value::obj(k)); out = Value::obj(a); return true; }
  if (type && type->visual && !props.count(key)) {
    static const char* names[] = {"left", "right", "top", "bottom", "horizontalCenter", "verticalCenter"};
    static const int edges[] = {0, 1, 2, 3, 4, 5};
    for (int i = 0; i < 6; i++) if (key == names[i]) {
      js::Obj* o = I.newObject(); I.defineData(o, "\x01item", Value::obj(this)); I.defineData(o, "\x01" "edge", Value::num(edges[i]));
      out = Value::obj(o); return true;
    }
  }
  if (props.count(key)) { out = get(key); return true; }
  DefVal d;
  if (type && type->lookupDefault(key, d)) { out = get(key); return true; }
  auto f = funcs.find(key); if (f != funcs.end()) { out = f->second; return true; }
  // signals: declared on the object or by its type
  {
    auto s = signals.find(key);
    std::vector<std::string> sp;
    bool known = s != signals.end() || (type && type->lookupSignal(key, sp)) ||
                 (key.size() > 7 && key.compare(key.size() - 7, 7, "Changed") == 0);
    if (known) {
      Signal& sig = signals[key];
      if (sig.params.empty() && !sp.empty()) sig.params = sp;
      if (sig.emitter.isUndef()) {
        MObj* self = this; std::string name = key;
        js::FuncObj* fo = I.newNative(key, 0, [self, name](Interp& I, const Value&, Value* a, int n) -> Value {
          self->rt->emit(self, name, std::vector<Value>(a, a + n)); return Value();
        });
        js::FuncObj* conn = I.newNative("connect", 1, [self, name](Interp&, const Value&, Value* a, int n) -> Value {
          if (n > 0) { Handler h; h.callback = a[0]; self->signals[name].handlers.push_back(h); } return Value();
        });
        I.defineData(fo, "connect", Value::obj(conn), js::P_HIDDEN);
        js::FuncObj* disc = I.newNative("disconnect", 1, [self, name](Interp& I, const Value&, Value* a, int n) -> Value {
          auto& hs = self->signals[name].handlers; if (n > 0) hs.erase(std::remove_if(hs.begin(), hs.end(), [&](Handler& h) { return I.strictEquals(h.callback, a[0]); }), hs.end()); return Value();
        });
        I.defineData(fo, "disconnect", Value::obj(disc), js::P_HIDDEN);
        sig.emitter = Value::obj(fo);
      }
      out = sig.emitter; return true;
    }
  }
  if (type) if (auto* m = type->findMethod(key)) {
    auto it = funcs.find("\x01m:" + key);
    if (it == funcs.end()) {
      MObj* self = this; auto fn = *m;
      js::FuncObj* fo = I.newNative(key, 0, [self, fn](Interp& I, const Value&, Value* a, int n) -> Value {
        std::vector<Value> args(a, a + n); return fn(*self->rt, *self, args);
      });
      it = funcs.emplace("\x01m:" + key, Value::obj(fo)).first;
    }
    out = it->second; return true;
  }
  if (key == "objectName") { out = I.str(""); return true; }
  if (isGroup(key)) {
    GroupObj* g = I.make<GroupObj>(); g->proto = I.ObjectProto; g->owner = this; g->prefix = key + ".";
    out = Value::obj(g); return true;
  }
  if (key == "toString") { out = Value::obj(I.newNative("toString", 0, [this](Interp& I, const Value&, Value*, int) -> Value { return I.str(type->name + "(" + idName + ")"); })); return true; }
  return false;
}
bool MObj::setOwn(js::Interp& I, const std::string& key, const Value& v, const Value&) {
  if (key == "parent") { return true; }
  if (isGroup(key)) return true;
  set(key, v);
  return true;
}
bool MObj::hasOwn(js::Interp&, const std::string& key) { return has(key); }
void MObj::ownKeys(js::Interp&, std::vector<std::string>& out, bool onlyEnum) {
  for (auto& kv : props) if (kv.first.find('.') == std::string::npos) out.push_back(kv.first);
}

// ------------------------------------------------------------------ Runtime
Runtime::Runtime() {
  I.rootTracers.push_back([this](js::Marker& m) {
    m.mark(root_);
    for (auto* o : pendingCompleted) m.mark(o);
    for (auto* o : timers) m.mark(o);
    for (auto* o : keyObjs) m.mark(o);
    for (auto& a : anims) { m.mark(a.obj); m.mark(a.owner); m.mark(a.from); m.mark(a.to); }
    for (auto* c : ctxs_) m.mark(c);
    for (auto& kv : stateData) for (auto& sp : kv.second.saved) { m.mark(sp.val); m.mark(sp.target); }
  });
  I.objDefHook = [this](Interp& I, js::Node* n, js::Scope* sc) -> Value {
    ObjDef* def = (ObjDef*)n->extra;
    ObjScope* os = nullptr;
    for (js::Scope* s = sc; s && !os; s = s->parent) if (s->host) os = dynamic_cast<ObjScope*>(s->host);
    Ctx* ctx = os ? os->ctx : (root_ ? root_->defCtx : nullptr);
    if (!ctx) throw JSThrow{I.makeError("Error", "Object definition outside of a component")};
    if (def->type == "Component") {
      MObj* c = createType("Component", ctx, os ? os->self : nullptr);
      c->def = def->members.empty() ? nullptr : (def->members[0].child);
      c->defOuter = ctx;
      return Value::obj(c);
    }
    MObj* o = create(def, ctx, os ? os->self : nullptr);
    if (createDepth == 0) { flush(); runCompleted(); }
    return Value::obj(o);
  };
  registerTypes(*this);
  setupGlobals();
}
Runtime::~Runtime() {
  for (auto* b : allBindings_) delete b;
}

MType* Runtime::findType(const std::string& name) {
  auto it = types_.find(name);
  return it == types_.end() ? nullptr : it->second;
}
MType* Runtime::defineType(const std::string& name, const std::string& base, bool visual) {
  MType* t = new MType(); t->name = name; t->visual = visual;
  if (!base.empty()) { t->base = findType(base); if (t->base && t->base->visual) t->visual = true; }
  types_[name] = t; return t;
}

Ctx* Runtime::newCtx(Document* d, Ctx* outer) {
  Ctx* c = I.heap.adopt(new Ctx()); c->rt = this; c->doc = d; c->outer = outer;
  ctxs_.push_back(c);
  if (ctxs_.size() > 256) {   // drop contexts nothing refers to anymore on the next GC (they are re-marked via objects)
  }
  return c;
}

void Runtime::warn(const std::string& msg) {
  if (I.printHook) I.printHook("warning: " + msg); else std::fprintf(stderr, "m3ml: warning: %s\n", msg.c_str());
}
void Runtime::logError(const Value& exc, const std::string& where) {
  std::string d = I.describe(exc);
  std::string text = where + ": " + d;
  if (I.printHook) I.printHook("error: " + text); else std::fprintf(stderr, "m3ml: %s\n", text.c_str());
}

// ---------------------------------------------------------------- reactive
void Runtime::addDep(MProp* p) {
  Binding* b = current;
  if (!b) return;
  if (std::find(b->deps.begin(), b->deps.end(), p) != b->deps.end()) return;
  b->deps.push_back(p); p->dependents.push_back(b);
}
void Runtime::markDirty(Binding* b) {
  if (b->queued || b->dead) return;
  b->queued = true; dirtyQ_.push_back(b);
}
void Runtime::notify(MProp& p) {
  for (Binding* b : p.dependents) markDirty(b);
  needFrame = true;
}
void Runtime::unbind(MProp& p) {
  if (!p.binding) return;
  Binding* b = p.binding; p.binding = nullptr;
  b->dead = true;
  for (auto* d : b->deps) d->dependents.erase(std::remove(d->dependents.begin(), d->dependents.end(), b), d->dependents.end());
  b->deps.clear();
  plain_.erase(std::remove(plain_.begin(), plain_.end(), b), plain_.end());
  if (b->owner) b->owner->bindings.erase(std::remove(b->owner->bindings.begin(), b->owner->bindings.end(), b), b->owner->bindings.end());
}

Binding* Runtime::bind(MObj* owner, const std::string& prop, js::Node* expr, bool block, js::FuncNode* fn, Ctx* ctx, int line) {
  MProp* p = owner->prop(prop, true);
  if (p->binding) unbind(*p);
  Binding* b = new Binding(); allBindings_.push_back(b);
  b->owner = owner; b->prop = prop; b->expr = expr; b->block = block; b->fn = fn; b->ctx = ctx; b->line = line; b->file = ctx && ctx->doc ? ctx->doc->path : "";
  p->binding = b; p->set = true;
  owner->bindings.push_back(b);
  markDirty(b);
  return b;
}

static Value evalIn(Runtime& rt, ObjScope* os, js::Node* expr, bool block, js::FuncNode* fn, const std::vector<std::string>* names, const std::vector<Value>* args) {
  js::Interp& I = rt.I;
  bool heap = !fn || fn->hasInner;
  js::Scope stackScope; js::Scope* s;
  if (heap) s = I.newScope(nullptr); else { s = &stackScope; }
  s->host = os;
  if (names) for (size_t i = 0; i < names->size(); i++) s->vars.push_back({js::atom((*names)[i]), i < args->size() ? (*args)[i] : Value(), 0});
  if (block) {
    if (fn) for (auto* v : fn->varNames) if (!s->find(v)) s->vars.push_back({v, Value(), 0});
    return I.runBlock(expr, s);
  }
  return I.evalNode(expr, s);
}

void Runtime::evaluate(Binding* b) {
  MObj* o = b->owner;
  if (!o || b->dead) return;
  for (auto* d : b->deps) d->dependents.erase(std::remove(d->dependents.begin(), d->dependents.end(), b), d->dependents.end());
  b->deps.clear();
  Binding* savedCur = current; bool savedTrack = I.trackReads, savedPlain = I.readPlain;
  current = b; I.trackReads = true; I.readPlain = false;
  Value v; bool ok = true;
  try { v = evalIn(*this, o->scopeFor(b->ctx), b->expr, b->block, b->fn, nullptr, nullptr); }
  catch (JSThrow& t) { ok = false; I.trackReads = savedTrack; current = savedCur; logError(t.v, b->file + ":" + std::to_string(b->line) + ": binding '" + b->prop + "'"); }
  catch (js::SyntaxErr& e) { ok = false; warn(e.msg); }
  bool rp = I.readPlain;
  current = savedCur; I.trackReads = savedTrack; I.readPlain = savedPlain;
  if (rp != b->readsPlain) {
    b->readsPlain = rp;
    if (rp) plain_.push_back(b); else plain_.erase(std::remove(plain_.begin(), plain_.end(), b), plain_.end());
  }
  if (ok) {
    // write without breaking the binding
    MProp* p = o->prop(b->prop, true);
    Binding* keep = p->binding;
    o->set(b->prop, v, true);
    p->binding = keep;
  }
}

void Runtime::flush() {
  if (inFlush_) return;
  inFlush_ = true;
  if (I.mutationEpoch != lastEpoch_) { for (Binding* b : plain_) markDirty(b); }
  int guard = 0;
  while (!dirtyQ_.empty()) {
    if (++guard > 200000) { warn("binding loop detected (too many re-evaluations)"); dirtyQ_.clear(); break; }
    Binding* b = dirtyQ_.front(); dirtyQ_.pop_front();
    b->queued = false;
    if (b->dead) continue;
    evaluate(b);
  }
  lastEpoch_ = I.mutationEpoch;
  inFlush_ = false;
  // free dead bindings that are no longer queued
  static int counter = 0;
  if (++counter % 600 == 0) {
    allBindings_.erase(std::remove_if(allBindings_.begin(), allBindings_.end(), [&](Binding* b) { if (b->dead && !b->queued) { delete b; return true; } return false; }), allBindings_.end());
  }
}

// ---------------------------------------------------------------- signals / handlers
Value Runtime::runHandler(Handler& h, MObj* self, const std::vector<Value>& args, const std::vector<std::string>& names) {
  Binding* savedCur = current; current = nullptr; bool savedTrack = I.trackReads; I.trackReads = false;
  Value r;
  try {
    if (h.callback.isObj()) r = I.call(h.callback, Value(), args);
    else {
      r = evalIn(*this, self->scopeFor(h.ctx ? h.ctx : self->defCtx), h.body, h.block, h.fn, &names, &args);
      // `onFoo: (a) => { … }` — an expression handler that evaluates to a function is called with the signal arguments
      if (!h.block && r.isObj() && r.o->kind == js::Kind::Func) r = I.call(r, Value(), args);
    }
  } catch (JSThrow& t) { logError(t.v, h.file + ":" + std::to_string(h.line) + ": signal handler"); }
  current = savedCur; I.trackReads = savedTrack;
  return r;
}

void Runtime::emit(MObj* o, const std::string& name, std::vector<Value> args) {
  auto it = o->signals.find(name);
  if (it == o->signals.end() || it->second.handlers.empty()) return;
  std::vector<std::string> names = it->second.params;
  if (names.empty()) { std::vector<std::string> sp; if (o->type && o->type->lookupSignal(name, sp)) names = sp; }
  std::vector<Handler> hs = it->second.handlers;     // copy: handlers may connect/disconnect
  for (auto& h : hs) runHandler(h, o, args, names);
  needFrame = true;
  if (!inFlush_ && createDepth == 0) flush();
}

Value Runtime::callFn(const Value& fn, std::vector<Value> args) {
  Binding* savedCur = current; current = nullptr; bool savedTrack = I.trackReads; I.trackReads = false;
  Value r;
  try { r = I.call(fn, Value(), std::move(args)); } catch (JSThrow& t) { logError(t.v, "callback"); }
  current = savedCur; I.trackReads = savedTrack;
  return r;
}

// ---------------------------------------------------------------- component resolution
Document* Runtime::loadDoc(const std::string& path) {
  auto it = docs.find(path); if (it != docs.end()) return it->second;
  std::ifstream f(path);
  if (!f) return nullptr;
  std::stringstream ss; ss << f.rdbuf();
  Document* d = parseDocument(ss.str(), path);   // may throw ParseError
  docs[path] = d; return d;
}

ObjDef* Runtime::resolveComponent(const std::string& type, Document* from, Document*& ownerDoc) {
  if (type.empty() || !std::isupper((unsigned char)type[0])) return nullptr;
  if (from) {
    auto ic = from->inlineComponents.find(type);
    if (ic != from->inlineComponents.end()) { ownerDoc = from; return ic->second; }
  }
  std::vector<std::string> dirs;
  if (from) { dirs.push_back(from->dir); for (auto& im : from->imports) if (!im.first.empty() && im.first.find(".m3ml") == std::string::npos && im.first.find(".qml") == std::string::npos) dirs.push_back(from->dir + "/" + im.first); }
  if (!baseDir.empty()) dirs.push_back(baseDir);
  std::string typeName = type; std::string dotted = type;
  for (auto& d : dirs) {
    for (const char* ext : {".m3ml", ".qml"}) {
      std::string path = d + "/" + typeName + ext;
      std::ifstream f(path);
      if (!f) continue;
      f.close();
      Document* doc = loadDoc(path);
      if (doc && doc->root) { ownerDoc = doc; return doc->root; }
    }
  }
  // `import "Foo.m3ml" as Alias` → Alias.Type is not supported; `import "Foo.m3ml"` makes Foo available (matched above by file name)
  return nullptr;
}

// ---------------------------------------------------------------- object creation
MObj* Runtime::createType(const std::string& typeName, Ctx* ctx, MObj* parent) {
  MType* t = findType(typeName);
  if (!t) throw std::runtime_error("Unknown type '" + typeName + "'");
  MObj* o = I.make<MObj>();
  o->proto = I.ObjectProto; o->rt = this; o->type = t; o->parentObj = parent; o->defCtx = ctx; o->serial = ++serialCounter;
  o->cls = typeName;
  if (t->onCreate) t->onCreate(*this, *o);
  return o;
}

MObj* Runtime::create(ObjDef* def, Ctx* ctx, MObj* parent) {
  struct Depth { int& d; Depth(int& x) : d(x) { ++d; } ~Depth() { --d; } } depth(createDepth);
  Document* ownerDoc = nullptr;
  ObjDef* comp = resolveComponent(def->type, ctx ? ctx->doc : nullptr, ownerDoc);
  MObj* o;
  if (comp && comp != def) {
    Ctx* ic = newCtx(ownerDoc, nullptr);
    o = create(comp, ic, parent);
    if (ctx && !ctx->root) ctx->root = o;
    applyMembers(o, def, ctx);
    return o;
  }
  o = createType(def->type, ctx, parent);
  if (ctx && !ctx->root) ctx->root = o;
  if (parent) parent->kids.push_back(o);
  applyMembers(o, def, ctx);
  return o;
}

static bool isLiteral(js::Node* n, Value& out, Interp& I) {
  switch (n->k) {
    case js::NK::Num: out = Value::num(n->num); return true;
    case js::NK::Str: out = I.str(n->str); return true;
    case js::NK::True: out = Value::boolean(true); return true;
    case js::NK::False: out = Value::boolean(false); return true;
    case js::NK::Null: out = Value::null(); return true;
    case js::NK::Unary: if (n->op == js::OP_NEG && n->a->k == js::NK::Num) { out = Value::num(-n->a->num); return true; } return false;
    default: return false;
  }
}

static bool isComponentProp(const std::string& n) { return n == "delegate" || n == "sourceComponent" || n == "component" || n == "highlight" && false; }

void Runtime::applyMembers(MObj* o, ObjDef* def, Ctx* ctx) {
  ObjScope* os = o->scopeFor(ctx);
  // pass 1: declarations
  for (auto& m : def->members) {
    switch (m.kind) {
      case Member::Id:
        if (ctx) { ctx->ids[m.name] = o; }
        if (o->idName.empty()) o->idName = m.name;
        break;
      case Member::Property: {
        MProp* p = o->prop(m.name, true);
        p->type = m.ptype; p->readonly = m.readonly;
        if (m.ptype == "list") p->val = Value::obj(I.newArray());
        break;
      }
      case Member::Signal: o->signals[m.name].params = m.params; break;
      case Member::Function: {
        js::Scope* s = I.newScope(nullptr); s->host = os;
        o->funcs[m.name] = I.closure(m.fn, s);
        break;
      }
      case Member::EnumDecl: {
        js::Obj* eo = I.newObject();
        for (auto& e : m.params) { size_t eq = e.find('='); I.defineData(eo, e.substr(0, eq), Value::num(std::atof(e.c_str() + eq + 1))); }
        if (ctx) ctx->enums[m.name] = Value::obj(eo);
        break;
      }
      default: break;
    }
  }
  // pass 2: values, handlers, children
  for (auto& m : def->members) {
    switch (m.kind) {
      case Member::Property:
        if (m.ptype == "alias") {
          // alias target: `id` or `id.prop`
          MProp* p = o->prop(m.name, true);
          js::Node* e = m.expr;
          if (e && e->k == js::NK::Ident) { p->aliasId = *e->name; }
          else if (e && e->k == js::NK::Member && e->a->k == js::NK::Ident && e->op != 1) { p->aliasId = *e->a->name; p->aliasProp = *e->name; }
          else warn(def->file + ":" + std::to_string(m.line) + ": unsupported alias expression");
          p->aliasCtx = ctx;
        } else if (m.hasValue) {
          Value lit;
          if (m.child) { /* property var x: Item {} */
            MObj* ch = create(m.child, ctx, o); o->set(m.name, Value::obj(ch), true);
          } else if (!m.block && m.expr && isLiteral(m.expr, lit, I)) { o->set(m.name, lit, true); }
          else bind(o, m.name, m.expr, m.block, m.fn, ctx, m.line);
        }
        break;
      case Member::Binding: {
        Value lit;
        if (!m.block && isLiteral(m.expr, lit, I)) { o->set(m.name, lit, true); o->prop(m.name)->set = true; }
        else bind(o, m.name, m.expr, m.block, m.fn, ctx, m.line);
        break;
      }
      case Member::ChildValue: {
        if (isComponentProp(m.name) || m.child->type == "Component") {
          MObj* c = createType("Component", ctx, o);
          c->def = m.child->type == "Component" ? (m.child->members.empty() ? nullptr : m.child->members[0].child) : m.child;
          c->defOuter = ctx; c->parentObj = o;
          o->set(m.name, Value::obj(c), true); o->prop(m.name)->set = true;
        } else {
          MObj* ch = create(m.child, ctx, o);
          o->set(m.name, Value::obj(ch), true); o->prop(m.name)->set = true;
        }
        break;
      }
      case Member::Handler: {
        std::string key = m.name;
        size_t dot = key.rfind('.'); std::string last = dot == std::string::npos ? key : key.substr(dot + 1);
        std::string sig = last.substr(2); sig[0] = (char)std::tolower((unsigned char)sig[0]);
        Handler h; h.body = m.expr; h.block = m.block; h.fn = m.fn; h.ctx = ctx; h.line = m.line; h.file = def->file;
        if (key == "Component.onCompleted") { o->signals["Component.completed"].handlers.push_back(h); break; }
        if (key == "Component.onDestruction") { o->signals["Component.destruction"].handlers.push_back(h); break; }
        if (key.compare(0, 5, "Keys.") == 0) {          // Keys.onPressed / Keys.onReturnPressed …
          sig = "Keys." + sig;
          if (std::find(keyObjs.begin(), keyObjs.end(), o) == keyObjs.end()) keyObjs.push_back(o);
          o->signals[sig].params = {"event"};
        }
        Signal& s = o->signals[sig];
        if (s.params.empty()) { std::vector<std::string> sp; if (o->type && o->type->lookupSignal(sig, sp)) s.params = sp; }
        s.handlers.push_back(h);
        break;
      }
      case Member::Child: {
        MObj* ch = create(m.child, ctx, o);
        (void)ch;
        break;
      }
      case Member::Behavior: {
        if (m.child->type != "Behavior") {          // `NumberAnimation on x { ... }`
          MObj* an = create(m.child, ctx, o);
          an->prop("target")->val = Value::obj(o); an->prop("property")->val = I.str(m.name);
          if (!an->isSet("running")) an->prop("running")->val = Value::boolean(true);
          break;
        }
        MObj* anim = nullptr;
        for (auto& bm : m.child->members) if (bm.kind == Member::Child) { anim = create(bm.child, ctx, o); break; }
        if (anim) {
          anim->auxNum[3] = 1;
          MProp* p = o->prop(m.name, true);
          Behavior* bh = new Behavior(); bh->anim = anim; p->behavior = bh;
        }
        break;
      }
      default: break;
    }
  }
  for (auto& m : def->members) if (m.name == "states") { if (std::find(stateful.begin(), stateful.end(), o) == stateful.end()) stateful.push_back(o); break; }
  pendingCompleted.push_back(o);
}

void Runtime::runCompleted() {
  std::vector<MObj*> list; list.swap(pendingCompleted);
  for (auto* o : list) {
    if (o->completed || o->dead) continue;
    o->completed = true;
    if (o->type && o->type->onCompleted) o->type->onCompleted(*this, *o);
    auto it = o->signals.find("Component.completed");
    if (it != o->signals.end()) { auto hs = it->second.handlers; for (auto& h : hs) runHandler(h, o, {}, {}); }
  }
}

void Runtime::destroy(MObj* o) {
  if (!o || o->dead) return;
  o->dead = true;
  for (auto* k : std::vector<MObj*>(o->kids)) destroy(k);
  auto it = o->signals.find("Component.destruction");
  if (it != o->signals.end()) { auto hs = it->second.handlers; for (auto& h : hs) runHandler(h, o, {}, {}); }
  for (auto* b : std::vector<Binding*>(o->bindings)) { MProp* p = o->prop(b->prop, false); if (p) unbind(*p); }
  for (auto& kv : o->props) {
    for (Binding* b : kv.second.dependents) b->deps.erase(std::remove(b->deps.begin(), b->deps.end(), &kv.second), b->deps.end());
    kv.second.dependents.clear();
  }
  if (o->parentObj) { auto& k = o->parentObj->kids; k.erase(std::remove(k.begin(), k.end(), o), k.end()); }
  timers.erase(std::remove(timers.begin(), timers.end(), o), timers.end());
  keyObjs.erase(std::remove(keyObjs.begin(), keyObjs.end(), o), keyObjs.end());
  anims.erase(std::remove_if(anims.begin(), anims.end(), [&](Anim& a) { return a.obj == o; }), anims.end());
  for (auto& kv : o->props) if (kv.second.behavior) { delete kv.second.behavior; kv.second.behavior = nullptr; }
}

MObj* Runtime::instantiateComponent(MObj* comp, MObj* parent, MObj* localsObj, Value initial, bool detached) {
  if (!comp || !comp->def) return nullptr;
  Ctx* ctx = newCtx(comp->defOuter ? comp->defOuter->doc : doc_, comp->defOuter);
  ctx->localsObj = localsObj;
  ctx->root = nullptr;
  MObj* o = create(comp->def, ctx, parent);
  if (detached && parent) { auto& k = parent->kids; k.erase(std::remove(k.begin(), k.end(), o), k.end()); }
  if (initial.isObj()) for (auto& k : I.keysOf(initial.o)) o->set(k, I.get(initial, k));
  if (createDepth == 0) { flush(); runCompleted(); }
  return o;
}

// ---------------------------------------------------------------- loading
static long long mtimeOf(const std::string& p) {
  std::error_code ec; auto t = std::filesystem::last_write_time(p, ec);
  return ec ? -1 : (long long)t.time_since_epoch().count();
}

bool Runtime::reload() {
  // parse everything first into a scratch runtime; only swap if it loads
  Runtime probe;
  if (!probe.load(rootPath_)) { std::fprintf(stderr, "[m3ml] reload failed: %s\n", probe.error.c_str()); error = probe.error; return false; }
  MObj* old = root_;
  root_ = nullptr;
  if (old) destroy(old);
  stateful.clear(); animObjs.clear(); runs.clear(); stateData.clear(); keyObjs.clear(); timers.clear(); anims.clear(); pendingCompleted.clear();
  docs.clear();
  bool ok = load(rootPath_);
  if (!ok) std::fprintf(stderr, "[m3ml] reload failed: %s\n", error.c_str());
  else std::fprintf(stderr, "[m3ml] reloaded %s\n", rootPath_.c_str());
  if (app) app->invalidate();
  return ok;
}

void Runtime::pollFiles() {
  if (!hotReload || rootPath_.empty() || !app) return;
  double t = app->time();
  if (t >= nextPoll_) {
    nextPoll_ = t + 0.4;
    bool changed = false;
    for (auto& kv : mtimes_) { long long m = mtimeOf(kv.first); if (m != kv.second) { changed = true; break; } }
    if (changed) { reload(); return; }
  }
  app->wakeIn(0.4);
}

bool Runtime::load(const std::string& path) {
  std::ifstream f(path);
  if (!f) { error = "cannot open " + path; return false; }
  std::stringstream ss; ss << f.rdbuf();
  return loadSource(ss.str(), path);
}

bool Runtime::loadSource(const std::string& source, const std::string& path) {
  error.clear();
  try {
    doc_ = parseDocument(source, path);
    docs[path] = doc_;
    size_t sl = path.find_last_of("/\\"); baseDir = sl == std::string::npos ? "." : path.substr(0, sl);
    Ctx* ctx = newCtx(doc_, nullptr);
    root_ = create(doc_->root, ctx, nullptr);
    ctx->root = root_;
    flush(); runCompleted(); flush();
  } catch (ParseError& e) { error = path + ":" + std::to_string(e.line) + ": " + e.msg; return false; }
  catch (std::runtime_error& e) { error = e.what(); return false; }
  if (rootPath_.empty() || rootPath_ == path) {
    rootPath_ = path;
    mtimes_.clear();
    for (auto& kv : docs) mtimes_[kv.first] = mtimeOf(kv.first);
  }
  return true;
}

// ---------------------------------------------------------------- animations
static double ease(int type, double t) { return easeValue(type, t); }

void Runtime::startAnim(const Anim& a) {
  for (auto& x : anims) if (x.obj == a.obj && x.prop == a.prop) { x = a; needFrame = true; return; }
  anims.push_back(a); needFrame = true;
  if (app) app->keepAnimating();
}

// ---- keyboard: Shortcut { sequence: "Ctrl+S" } and Keys.onPressed on focused items / the window
static bool seqMatches(const std::string& seq, const m3::KeyEvent& e) {
  bool ctrl = false, shift = false, alt = false; std::string k;
  size_t i = 0;
  while (i <= seq.size()) {
    size_t j = seq.find('+', i);
    std::string part = seq.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (part.empty() && j != std::string::npos && j + 1 >= seq.size()) { k = "+"; break; }   // "Ctrl++"
    std::string lo; for (char c : part) lo += (char)std::tolower((unsigned char)c);
    if (lo == "ctrl" || lo == "control") ctrl = true; else if (lo == "shift") shift = true; else if (lo == "alt") alt = true; else k = lo;
    if (j == std::string::npos) break;
    i = j + 1;
  }
  if (ctrl != e.ctrl || shift != e.shift || alt != e.alt) return false;
  m3::Key want = m3::Key::Other;
  static const std::pair<const char*, m3::Key> names[] = {{"left", m3::Key::Left}, {"right", m3::Key::Right}, {"up", m3::Key::Up}, {"down", m3::Key::Down},
    {"home", m3::Key::Home}, {"end", m3::Key::End}, {"backspace", m3::Key::Backspace}, {"del", m3::Key::Delete}, {"delete", m3::Key::Delete},
    {"return", m3::Key::Enter}, {"enter", m3::Key::Enter}, {"esc", m3::Key::Escape}, {"escape", m3::Key::Escape}, {"tab", m3::Key::Tab},
    {"space", m3::Key::Space}, {"pgup", m3::Key::PageUp}, {"pgdown", m3::Key::PageDown}, {"ins", m3::Key::Insert}, {"+", m3::Key::Plus}, {"plus", m3::Key::Plus},
    {"-", m3::Key::Minus}, {"minus", m3::Key::Minus}};
  for (auto& n : names) if (k == n.first) want = n.second;
  if (want == m3::Key::Other && k.size() == 1) want = m3::keyFromChar(k[0]);
  if (want == m3::Key::Other && k.size() >= 2 && k[0] == 'f' && std::isdigit((unsigned char)k[1])) want = (m3::Key)((int)m3::Key::F1 + std::atoi(k.c_str() + 1) - 1);
  return want != m3::Key::Other && want == e.key;
}

bool Runtime::handleKey(const m3::KeyEvent& e) {
  static const std::pair<m3::Key, const char*> specific[] = {{m3::Key::Enter, "returnPressed"}, {m3::Key::Escape, "escapePressed"}, {m3::Key::Tab, "tabPressed"},
    {m3::Key::Up, "upPressed"}, {m3::Key::Down, "downPressed"}, {m3::Key::Left, "leftPressed"}, {m3::Key::Right, "rightPressed"}, {m3::Key::Space, "spacePressed"},
    {m3::Key::Delete, "deletePressed"}, {m3::Key::Backspace, "backspacePressed"}, {m3::Key::PageUp, "pageUpPressed"}, {m3::Key::PageDown, "pageDownPressed"}};
  bool handled = false;
  for (MObj* o : std::vector<MObj*>(keyObjs)) {
    if (!o || o->dead) continue;
    if (o->type && o->type->name == "Shortcut") {
      if (!I.truthy(o->get("enabled"))) continue;
      bool hit = false;
      Value sq = o->get("sequence");
      if (sq.isStr() && seqMatches(I.toString(sq), e)) hit = true;
      Value sqs = o->get("sequences");
      if (!hit && sqs.isObj() && sqs.o->kind == js::Kind::Array)
        for (auto& v : static_cast<js::ArrayObj*>(sqs.o)->el) if (v.isStr() && seqMatches(I.toString(v), e)) hit = true;
      if (hit) { emit(o, "activated"); handled = true; break; }
      continue;
    }
    // Keys handlers fire on the item that has `focus: true` (and always on the window)
    bool isWin = o->type && (o->type->name == "Window" || o->type->name == "ApplicationWindow");
    if (!isWin && !I.truthy(o->get("focus"))) continue;
    js::Obj* ev = I.newObject();
    I.defineData(ev, "key", Value::num((double)e.key)); I.defineData(ev, "text", I.str(""));
    I.defineData(ev, "ctrl", Value::boolean(e.ctrl)); I.defineData(ev, "shift", Value::boolean(e.shift)); I.defineData(ev, "alt", Value::boolean(e.alt));
    I.defineData(ev, "isAutoRepeat", Value::boolean(e.repeat));
    I.defineData(ev, "modifiers", Value::num((e.ctrl ? 0x04000000 : 0) | (e.shift ? 0x02000000 : 0) | (e.alt ? 0x08000000 : 0)));
    I.defineData(ev, "accepted", Value::boolean(false));
    Value evv = Value::obj(ev);
    for (auto& sp : specific) if (sp.first == e.key) {
      auto it = o->signals.find(std::string("Keys.") + sp.second);
      if (it != o->signals.end() && !it->second.handlers.empty()) { emit(o, std::string("Keys.") + sp.second, {evv}); handled = true; }
    }
    auto it = o->signals.find("Keys.pressed");
    if (!handled && it != o->signals.end() && !it->second.handlers.empty()) {
      emit(o, "Keys.pressed", {evv});
      handled = I.truthy(I.get(evv, "accepted"));
    }
    if (handled) break;
  }
  return handled;
}

void Runtime::beginFrame(m3::App& a) {
  app = &a;
  pollFiles();
  if (!a.keyHook) a.keyHook = [this](const m3::KeyEvent& e) { return handleKey(e); };
  double t = a.time();
  dt = std::min(0.1, std::max(0.0, t - now)); now = t;
  if (std::getenv("M3ML_GC_STRESS")) I.collect(); else I.maybeCollect();
  // animations
  for (size_t i = 0; i < anims.size();) {
    Anim& an = anims[i];
    if (!an.obj || an.obj->dead) { anims.erase(anims.begin() + i); continue; }
    double v; double colorFrac = -1;
    bool finished = false;
    if (an.spring) {
      float k = (float)an.stiffness, c = 2.f * (float)an.damping * std::sqrt(k);
      float target = (float)an.to.n, h = 1.f / 240.f; double left = dt;
      if (an.t == 0) { an.sv = (float)an.from.n; an.sd = 0; }
      float val = an.sv, vel = an.sd;
      while (left > 1e-6) { float step = std::min((float)left, h); float acc = -k * (val - target) - c * vel; vel += acc * step; val += vel * step; left -= step; }
      an.sv = val; an.sd = vel; an.t += dt;
      finished = std::fabs(val - target) < 0.01f && std::fabs(vel) < 0.05f;
      v = finished ? target : val;
    } else {
      an.t += dt;
      double p = an.dur <= 0 ? 1 : (an.t - an.delay) / an.dur;
      if (p < 0) { ++i; continue; }
      finished = p >= 1;
      double f = ease(an.easing, p);
      if (an.color) { colorFrac = finished ? 1.0 : f; v = 0; }
      else { v = an.from.n + (an.to.n - an.from.n) * f; if (finished) v = an.to.n; }
    }
    MObj* o = an.obj; std::string prop = an.prop; MObj* owner = an.owner;
    MProp* p = o->prop(prop, true);
    Behavior* keep = p->behavior; p->behavior = nullptr;     // do not re-trigger the behaviour
    Binding* kb = p->binding;
    if (an.color) {
      m3::Color c0, c1;
      std::string a0 = an.from.isStr() ? an.from.s->s : "", a1 = an.to.isStr() ? an.to.s->s : "";
      if (parseColor(a0, c0) && parseColor(a1, c1)) {
        float f = (float)(colorFrac < 0 ? 1.0 : colorFrac);
        m3::Color c{c0.r + (c1.r - c0.r) * f, c0.g + (c1.g - c0.g) * f, c0.b + (c1.b - c0.b) * f, c0.a + (c1.a - c0.a) * f};
        o->set(prop, I.str(colorToString(c)), true);
      }
    } else o->set(prop, Value::num(v), true);
    p->binding = kb;
    p->behavior = keep;
    if (finished) { i = (size_t)(&an - &anims[0]); if (i < anims.size() && anims[i].obj == o && anims[i].prop == prop) anims.erase(anims.begin() + i); if (owner) emit(owner, "finished"); }
    else ++i;
  }
  // timers
  for (MObj* tmo : std::vector<MObj*>(timers)) {
    if (tmo->dead) continue;
    if (!tmo->boolean("running")) { tmo->auxNum[0] = 0; continue; }
    double interval = std::max(1.0, tmo->num("interval", 1000)) / 1000.0;
    if (tmo->auxNum[0] == 0) tmo->auxNum[0] = now;
    int fired = 0;
    while (now - tmo->auxNum[0] >= interval && fired < 20) {
      tmo->auxNum[0] += interval; fired++;
      if (!tmo->boolean("repeat")) { tmo->set("running", Value::boolean(false)); }
      emit(tmo, "triggered");
      if (!tmo->boolean("running")) break;
    }
    if (tmo->boolean("running")) a.wakeIn(std::max(0.0, tmo->auxNum[0] + interval - now));
  }
  if (tickJs) tickJs();
  flush();
  updateStates();
  tickAnimObjs();
  flush();
  if (!anims.empty() || !runs.empty()) a.keepAnimating();
  if (needFrame) { needFrame = false; }
}

}  // namespace m3ml
