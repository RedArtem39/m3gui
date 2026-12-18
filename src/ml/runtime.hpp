#pragma once
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include "../core/app.hpp"
#include "../js/internal.hpp"
#include "ast.hpp"

namespace m3ml {

using js::Value;
class Runtime;
struct MObj;
struct Ctx;
struct MType;

// A default value for a builtin property (kept free of GC values).
struct DefVal {
  enum K { Undef, Num, Bool, Str, Null, EmptyList } k = Undef;
  double n = 0; std::string s;
  static DefVal num(double v) { DefVal d; d.k = Num; d.n = v; return d; }
  static DefVal boolean(bool v) { DefVal d; d.k = Bool; d.n = v; return d; }
  static DefVal str(std::string v) { DefVal d; d.k = Str; d.s = std::move(v); return d; }
  static DefVal null() { DefVal d; d.k = Null; return d; }
  static DefVal list() { DefVal d; d.k = EmptyList; return d; }
};

struct Binding {
  MObj* owner = nullptr;
  std::string prop;                 // target property
  js::Node* expr = nullptr;
  bool block = false;
  js::FuncNode* fn = nullptr;
  Ctx* ctx = nullptr;               // lexical context (ids etc.)
  std::vector<struct MProp*> deps;
  bool queued = false, dead = false, readsPlain = false;
  int line = 0; std::string file;
};

struct MProp {
  Value val;
  std::string type;
  bool readonly = false;
  bool set = false;                 // explicitly assigned or bound (as opposed to a layout/default value)
  Binding* binding = nullptr;
  std::vector<Binding*> dependents;
  std::string aliasId, aliasProp;   // alias target
  Ctx* aliasCtx = nullptr;
  int anim = -1;                    // index of running animation, or -1
  struct Behavior* behavior = nullptr;
};

struct Handler {
  MObj* tag = nullptr;                // Connections object that registered this handler
  js::Node* body = nullptr;
  bool block = false;
  js::FuncNode* fn = nullptr;
  Ctx* ctx = nullptr;
  std::vector<std::string> params;
  Value callback;                   // JS function (connect(), function onFoo() {})
  int line = 0; std::string file;
};

struct Signal {
  std::vector<std::string> params;
  std::vector<Handler> handlers;
  Value emitter;                    // cached callable
};

// Name resolution scope for code attached to one object inside one component context.
struct ObjScope : js::GcBase, js::HostScope {
  MObj* self = nullptr;
  Ctx* ctx = nullptr;
  bool lookup(js::Interp&, const std::string& name, Value& out) override;
  bool assign(js::Interp&, const std::string& name, const Value& v) override;
  void trace(js::Marker& m) override;
};

// One component instantiation: ids, delegate locals, root object.
struct Ctx : js::GcBase {
  Runtime* rt = nullptr;
  Document* doc = nullptr;
  MObj* root = nullptr;
  Ctx* outer = nullptr;             // enclosing context (delegates see the ids of where they were declared)
  std::map<std::string, MObj*> ids;
  std::map<std::string, Value> locals;     // modelData, index, role names…
  std::map<std::string, Value> enums;
  MObj* localsObj = nullptr;               // reactive delegate data (index, modelData, roles)
  void trace(js::Marker& m) override;
};

struct Behavior {
  MObj* anim = nullptr;             // the animation object
};

struct MObj : js::HostObj {
  Runtime* rt = nullptr;
  MType* type = nullptr;
  MObj* parentObj = nullptr;
  std::unordered_map<std::string, MProp> props;
  std::unordered_map<std::string, Value> funcs;
  std::unordered_map<std::string, Signal> signals;
  std::vector<MObj*> kids;                         // children in declaration order (visual and non-visual)
  std::vector<ObjScope*> scopes;
  std::vector<Binding*> bindings;                  // bindings that write into this object's properties
  std::string idName;
  Ctx* defCtx = nullptr;                           // creator context
  ObjDef* def = nullptr;                           // Component objects keep their definition here
  Ctx* defOuter = nullptr;
  bool dead = false, completed = false;
  int serial = 0;
  // runtime payload used by view/types (timers, animations, models…)
  std::shared_ptr<void> aux;
  double auxNum[4] = {0, 0, 0, 0};

  // ---- JS object protocol
  bool getOwn(js::Interp&, const std::string& key, Value& out, const Value& recv) override;
  bool setOwn(js::Interp&, const std::string& key, const Value& v, const Value& recv) override;
  bool hasOwn(js::Interp&, const std::string& key) override;
  bool delOwn(js::Interp&, const std::string&) override { return false; }
  void ownKeys(js::Interp&, std::vector<std::string>& out, bool onlyEnum) override;
  void traceExtra(js::Marker& m) override;

  // ---- property access for the runtime
  Value get(const std::string& name);              // dependency-tracking read; undefined if missing
  double num(const std::string& name, double dflt = 0);
  bool boolean(const std::string& name, bool dflt = false);
  std::string str(const std::string& name, const std::string& dflt = "");
  bool has(const std::string& name);               // declared (builtin default or dynamic) property / function / signal
  bool isSet(const std::string& name);             // explicitly assigned
  void set(const std::string& name, const Value& v, bool fromBinding = false);   // full semantics (breaks binding, signals)
  void setLayout(const std::string& name, double v);                              // layout writeback for unset props
  MProp* prop(const std::string& name, bool create = true);
  ObjScope* scopeFor(Ctx* c);
  bool isA(const std::string& typeName) const;
  MProp* resolveAlias(MProp* p, MObj*& target, std::string& name);
};

struct MType {
  std::string name;
  MType* base = nullptr;
  bool visual = false;
  std::unordered_map<std::string, DefVal> defaults;
  std::unordered_map<std::string, std::vector<std::string>> signals;
  std::function<m3::Element(Runtime&, MObj&)> build;
  std::unordered_map<std::string, std::function<Value(Runtime&, MObj&, std::vector<Value>&)>> methods;
  std::function<void(Runtime&, MObj&)> onCreate;      // after construction, before bindings
  std::function<void(Runtime&, MObj&)> onCompleted;
  std::function<void(Runtime&, MObj&, double dt)> onTick;   // runtime-driven behaviour (timers, animations)
  bool lookupDefault(const std::string& prop, DefVal& out) const;
  bool lookupSignal(const std::string& sig, std::vector<std::string>& params) const;
  const std::function<Value(Runtime&, MObj&, std::vector<Value>&)>* findMethod(const std::string& n) const;
  const std::function<m3::Element(Runtime&, MObj&)>* findBuild() const;
  bool derivesFrom(const std::string& n) const;
};

struct Anim {
  MObj* obj = nullptr; std::string prop;
  Value from, to;
  double t = 0, dur = 0.25, delay = 0;
  int easing = 0;
  bool spring = false; float sv = 0, sd = 0; double stiffness = 400, damping = 0.8;
  bool color = false;
  MObj* owner = nullptr;                    // animation object to report completion to
  bool done = false;
};

struct SavedProp {
  MObj* target = nullptr; std::string prop;
  bool hadBinding = false; Binding b; Value val;
};
struct StateData { std::string current; bool init = false; std::vector<SavedProp> saved; };
struct AnimEv { double t; MObj* leaf; };
struct AnimRun { MObj* root = nullptr; double start = 0, end = 0; size_t next = 0; int loopsDone = 0; std::vector<AnimEv> evs; };
double easeValue(int type, double t);

class Runtime {
 public:
  Runtime();
  ~Runtime();
  js::Interp I;
  std::string error;                                  // last load error (empty = ok)

  bool load(const std::string& path);
  bool hotReload = false;                             // watch loaded .m3ml files and reload on change (keeps the old UI if the new one fails to parse)
  bool reload();                 // parse + instantiate the root object
  bool loadSource(const std::string& source, const std::string& path);
  MObj* root() const { return root_; }
  Document* document() const { return doc_; }

  // frame hooks
  void beginFrame(m3::App& app);
  m3::Element buildRoot(m3::App& app);
  void flush();                                       // propagate dirty bindings

  // object model
  MObj* create(ObjDef* def, Ctx* ctx, MObj* parent);
  MObj* createType(const std::string& typeName, Ctx* ctx, MObj* parent);
  MObj* instantiateComponent(MObj* comp, MObj* parent, MObj* localsObj, Value initial = Value(), bool detached = false);
  void destroy(MObj* o);
  Ctx* newCtx(Document* d, Ctx* outer);
  MType* findType(const std::string& name);
  MType* defineType(const std::string& name, const std::string& base, bool visual = false);

  // reactive
  Binding* bind(MObj* owner, const std::string& prop, js::Node* expr, bool block, js::FuncNode* fn, Ctx* ctx, int line);
  void unbind(MProp& p);
  void markDirty(Binding* b);
  void evaluate(Binding* b);
  Binding* current = nullptr;
  void notify(MProp& p);                              // value changed: queue dependents
  void addDep(MProp* p);
  void emit(MObj* o, const std::string& sig, std::vector<Value> args = {});
  Value runHandler(Handler& h, MObj* self, const std::vector<Value>& args, const std::vector<std::string>& names);
  Value callFn(const Value& fn, std::vector<Value> args = {});
  void warn(const std::string& msg);
  void logError(const Value& exc, const std::string& where);

  // animations & timers (driven by beginFrame)
  void startAnim(const Anim& a);
  std::vector<Anim> anims;
  std::vector<MObj*> timers;
  std::vector<MObj*> keyObjs;                         // Shortcut objects and items with Keys.on* handlers
  bool handleKey(const m3::KeyEvent& e);
  std::vector<MObj*> stateful, animObjs;              // objects with `states`; root animation objects
  std::map<MObj*, StateData> stateData;
  std::vector<AnimRun> runs;
  void updateStates();
  void tickAnimObjs();
  void startRun(MObj* root);
  void stopRun(MObj* root, bool finished);
  std::function<void()> tickJs;                       // setTimeout/setInterval driver
  double now = 0, dt = 0;
  bool needFrame = false;
  m3::App* app = nullptr;

  // lookup helpers
  Value wrap(MObj* o) { return o ? Value::obj(o) : Value::null(); }
  std::vector<std::function<void()>> afterFlush;
  std::vector<MObj*> pendingCompleted;
  int createDepth = 0;
  int serialCounter = 0;
  std::string baseDir;
  std::map<std::string, Document*> docs;
  Document* loadDoc(const std::string& path);
  ObjDef* resolveComponent(const std::string& type, Document* from, Document*& ownerDoc);
 private:
  std::map<std::string, long long> mtimes_;
  double nextPoll_ = 0;
  std::string rootPath_;
  void pollFiles();
  MObj* root_ = nullptr;
  Document* doc_ = nullptr;
  std::deque<Binding*> dirtyQ_;
  std::vector<Binding*> plain_;
  std::vector<Binding*> allBindings_;
  uint64_t lastEpoch_ = 0;
  bool inFlush_ = false;
  std::unordered_map<std::string, MType*> types_;
  std::vector<Ctx*> ctxs_;
  friend struct MObj;
  void applyMembers(MObj* o, ObjDef* def, Ctx* ctx);
  void setupGlobals();
  void runCompleted();
};

// builtin type registry (types.cpp / view.cpp)
void registerTypes(Runtime& rt);
void registerControls(Runtime& rt);
// helpers shared by view code
bool parseColor(const std::string& s, m3::Color& out);
std::string colorToString(const m3::Color& c);
m3::Color colorOf(Runtime& rt, MObj& o, const std::string& prop, m3::Color dflt);

}  // namespace m3ml
