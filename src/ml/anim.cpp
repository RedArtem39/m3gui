// States, Transitions and animation objects (NumberAnimation, Sequential/ParallelAnimation, ...).
#include <algorithm>
#include <cmath>
#include "runtime.hpp"

namespace m3ml {

using js::Value;

// ------------------------------------------------------------------ easing
double easeValue(int type, double t) {
  t = std::min(1.0, std::max(0.0, t));
  const double c1 = 1.70158, c3 = c1 + 1, c2 = c1 * 1.525, c4 = 2 * M_PI / 3, c5 = 2 * M_PI / 4.5;
  auto bounceOut = [](double x) {
    const double n1 = 7.5625, d1 = 2.75;
    if (x < 1 / d1) return n1 * x * x;
    if (x < 2 / d1) { x -= 1.5 / d1; return n1 * x * x + 0.75; }
    if (x < 2.5 / d1) { x -= 2.25 / d1; return n1 * x * x + 0.9375; }
    x -= 2.625 / d1; return n1 * x * x + 0.984375;
  };
  auto inOut = [](double x, double (*in)(double)) { return x < 0.5 ? in(2 * x) / 2 : 1 - in(2 - 2 * x) / 2; };
  (void)inOut;
  switch (type) {
    case 1: return t * t;
    case 2: return 1 - (1 - t) * (1 - t);
    case 3: return t < 0.5 ? 2 * t * t : 1 - std::pow(-2 * t + 2, 2) / 2;
    case 4: return t * t * t;
    case 5: return 1 - std::pow(1 - t, 3);
    case 6: return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
    case 7: return std::pow(t, 4);
    case 8: return 1 - std::pow(1 - t, 4);
    case 9: return t < 0.5 ? 8 * std::pow(t, 4) : 1 - std::pow(-2 * t + 2, 4) / 2;
    case 10: return 1 - std::cos(t * M_PI / 2);
    case 11: return std::sin(t * M_PI / 2);
    case 12: return -(std::cos(M_PI * t) - 1) / 2;
    case 13: return t == 0 ? 0 : std::pow(2, 10 * t - 10);
    case 14: return t == 1 ? 1 : 1 - std::pow(2, -10 * t);
    case 15: return t == 0 ? 0 : t == 1 ? 1 : t < 0.5 ? std::pow(2, 20 * t - 10) / 2 : (2 - std::pow(2, -20 * t + 10)) / 2;
    case 16: return c3 * t * t * t - c1 * t * t;
    case 17: return 1 + c3 * std::pow(t - 1, 3) + c1 * std::pow(t - 1, 2);
    case 18: return t < 0.5 ? (std::pow(2 * t, 2) * ((c2 + 1) * 2 * t - c2)) / 2 : (std::pow(2 * t - 2, 2) * ((c2 + 1) * (t * 2 - 2) + c2) + 2) / 2;
    case 19: return t == 0 ? 0 : t == 1 ? 1 : -std::pow(2, 10 * t - 10) * std::sin((t * 10 - 10.75) * c4);
    case 20: return t == 0 ? 0 : t == 1 ? 1 : std::pow(2, -10 * t) * std::sin((t * 10 - 0.75) * c4) + 1;
    case 21: return t == 0 ? 0 : t == 1 ? 1 : t < 0.5 ? -(std::pow(2, 20 * t - 10) * std::sin((20 * t - 11.125) * c5)) / 2 : (std::pow(2, -20 * t + 10) * std::sin((20 * t - 11.125) * c5)) / 2 + 1;
    case 22: return 1 - bounceOut(1 - t);
    case 23: return bounceOut(t);
    case 24: return t < 0.5 ? (1 - bounceOut(1 - 2 * t)) / 2 : (1 + bounceOut(2 * t - 1)) / 2;
    case 25: return 1 - std::sqrt(1 - t * t);
    case 26: return std::sqrt(1 - std::pow(t - 1, 2));
    case 27: return t < 0.5 ? (1 - std::sqrt(1 - std::pow(2 * t, 2))) / 2 : (std::sqrt(1 - std::pow(-2 * t + 2, 2)) + 1) / 2;
    case 28: return std::pow(t, 5);
    case 29: return 1 - std::pow(1 - t, 5);
    case 30: return t < 0.5 ? 16 * std::pow(t, 5) : 1 - std::pow(-2 * t + 2, 5) / 2;
    default: return t;
  }
}

// ------------------------------------------------------------------ helpers
static std::vector<std::string> splitProps(const std::string& s) {
  std::vector<std::string> out; std::string cur;
  for (char c : s) { if (c == ',' || c == ' ') { if (!cur.empty()) out.push_back(cur); cur.clear(); } else cur += c; }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

static MObj* asObj(const Value& v) { return v.isObj() ? dynamic_cast<MObj*>(v.o) : nullptr; }
static bool isAnimation(MObj* o) { return o && !o->dead && o->isA("Animation"); }
static bool isContainer(MObj* o) { return o->isA("SequentialAnimation") || o->isA("ParallelAnimation"); }

static bool under(MObj* a, MObj* root) { for (MObj* p = a; p; p = p->parentObj) if (p == root) return true; return false; }

static Anim makeAnim(Runtime& rt, MObj* leaf, MObj* target, const std::string& prop, const Value& from, const Value& to) {
  Anim a; a.obj = target; a.prop = prop; a.from = from; a.to = to; a.owner = leaf;
  a.dur = std::max(0.0, leaf->num("duration", 250)) / 1000.0;
  a.easing = (int)leaf->num("easing.type", 0);
  if (leaf->isA("SpringAnimation")) { a.spring = true; a.stiffness = leaf->num("spring", 3) * 130; a.damping = leaf->num("damping", 0.4) * 1.5 + 0.3; }
  a.color = leaf->isA("ColorAnimation") || (to.isStr() && from.isStr());
  (void)rt;
  return a;
}

// true when `from` -> `to` can be interpolated
static bool animatable(const Value& from, const Value& to) {
  if (from.isNum() && to.isNum()) return from.n != to.n;
  if (from.isStr() && to.isStr()) { m3::Color a, b; return from.s->s != to.s->s && parseColor(from.s->s, a) && parseColor(to.s->s, b); }
  return false;
}

static void startLeaf(Runtime& rt, MObj* leaf) {
  if (leaf->isA("PauseAnimation")) return;
  if (leaf->isA("PropertyAction")) {
    MObj* t = asObj(leaf->get("target"));
    std::string pr = leaf->str("property");
    if (t && !pr.empty()) t->set(pr, leaf->get("value"));
    return;
  }
  // targets / properties are inherited from enclosing animations (`SequentialAnimation on x { NumberAnimation { to: 5 } }`)
  std::vector<MObj*> targets;
  std::vector<std::string> props = splitProps(leaf->str("properties"));
  for (auto& p : splitProps(leaf->str("property"))) props.push_back(p);
  for (MObj* up = leaf->parentObj; up && up->isA("Animation"); up = up->parentObj) {
    if (targets.empty()) if (MObj* t = asObj(up->get("target"))) targets.push_back(t);
    if (props.empty()) { props = splitProps(up->str("properties")); for (auto& p : splitProps(up->str("property"))) props.push_back(p); }
  }
  if (MObj* t = asObj(leaf->get("target"))) { targets.clear(); targets.push_back(t); }
  Value ts = leaf->get("targets");
  if (ts.isObj() && ts.o->kind == js::Kind::Array) for (auto& v : static_cast<js::ArrayObj*>(ts.o)->el) if (MObj* t = asObj(v)) targets.push_back(t);
  if (!leaf->isSet("to")) return;
  Value to = leaf->get("to");
  for (MObj* t : targets) for (auto& pr : props) {
    Value cur = t->get(pr);
    Value from = leaf->isSet("from") ? leaf->get("from") : cur;
    if (leaf->num("duration", 250) <= 0 || !animatable(from, to)) { t->set(pr, to); continue; }
    if (leaf->isSet("from")) t->set(pr, from);
    rt.startAnim(makeAnim(rt, leaf, t, pr, from, to));
  }
}

// ------------------------------------------------------------------ animation objects
static double schedule(MObj* a, double t0, std::vector<AnimEv>& evs) {
  if (a->isA("SequentialAnimation")) {
    double t = t0;
    for (MObj* k : a->kids) if (isAnimation(k)) t = schedule(k, t, evs);
    return t;
  }
  if (a->isA("ParallelAnimation")) {
    double m = t0;
    for (MObj* k : a->kids) if (isAnimation(k)) m = std::max(m, schedule(k, t0, evs));
    return m;
  }
  evs.push_back({t0, a});
  if (a->isA("PropertyAction")) return t0;
  double dur = a->isA("SpringAnimation") && !a->isSet("duration") ? 600 : a->num("duration", a->isA("PauseAnimation") ? 250 : 250);
  return t0 + std::max(0.0, dur) / 1000.0;
}

void Runtime::startRun(MObj* root) {
  for (auto& r : runs) if (r.root == root) return;
  AnimRun r; r.root = root; r.start = now;
  r.end = schedule(root, now, r.evs);
  std::stable_sort(r.evs.begin(), r.evs.end(), [](const AnimEv& a, const AnimEv& b) { return a.t < b.t; });
  runs.push_back(std::move(r));
  emit(root, "started");
  if (app) app->keepAnimating();
}

void Runtime::stopRun(MObj* root, bool finished) {
  for (size_t i = 0; i < runs.size(); i++) if (runs[i].root == root) { runs.erase(runs.begin() + i); break; }
  if (!finished) anims.erase(std::remove_if(anims.begin(), anims.end(), [&](Anim& a) { return a.owner && under(a.owner, root); }), anims.end());
  root->prop("running")->val = Value::boolean(false);
  notify(*root->prop("running"));
  emit(root, finished ? "finished" : "stopped");
}

void Runtime::tickAnimObjs() {
  // start/stop requests through `running`
  for (size_t i = 0; i < animObjs.size();) {
    MObj* a = animObjs[i];
    if (a->dead) { for (size_t k = 0; k < runs.size(); k++) if (runs[k].root == a) { runs.erase(runs.begin() + k); break; } animObjs.erase(animObjs.begin() + i); continue; }
    ++i;
    if (a->auxNum[3] == 1 || (a->parentObj && (a->parentObj->isA("Animation") || a->parentObj->isA("Transition")))) continue;
    bool want = a->boolean("running"), has = false;
    for (auto& r : runs) if (r.root == a) has = true;
    if (want && !has) startRun(a);
    else if (!want && has) stopRun(a, false);
  }
  // advance timelines
  for (size_t i = 0; i < runs.size();) {
    AnimRun& r = runs[i];
    MObj* root = r.root;
    while (r.next < r.evs.size() && r.evs[r.next].t <= now + 1e-9) { MObj* leaf = r.evs[r.next].leaf; r.next++; if (!leaf->dead) startLeaf(*this, leaf); }
    if (r.next >= r.evs.size() && now >= r.end - 1e-9) {
      int loops = (int)root->num("loops", 1);
      r.loopsDone++;
      if (loops < 0 || r.loopsDone < loops) {
        double s = r.end; int done = r.loopsDone;
        r.evs.clear(); r.next = 0; r.start = s; r.end = schedule(root, s, r.evs); r.loopsDone = done;
        std::stable_sort(r.evs.begin(), r.evs.end(), [](const AnimEv& a, const AnimEv& b) { return a.t < b.t; });
        ++i; continue;
      }
      stopRun(root, true);
      i = 0; continue;                                  // `runs` changed; restart the scan (cheap)
    }
    ++i;
  }
  if (!runs.empty() && app) app->keepAnimating();
}

// ------------------------------------------------------------------ states
static void collectLeaves(MObj* a, std::vector<MObj*>& out) {
  for (MObj* k : a->kids) {
    if (!isAnimation(k)) continue;
    if (isContainer(k)) collectLeaves(k, out); else out.push_back(k);
  }
}

static MObj* findTransition(Runtime&, MObj* o, const std::string& from, const std::string& to) {
  Value tv = o->get("transitions");
  if (!tv.isObj() || tv.o->kind != js::Kind::Array) return nullptr;
  for (auto& v : static_cast<js::ArrayObj*>(tv.o)->el) {
    MObj* t = asObj(v);
    if (!t || t->dead || !t->boolean("enabled", true)) continue;
    std::string f = t->str("from", "*"), tt = t->str("to", "*");
    if ((f == "*" || f == from) && (tt == "*" || tt == to)) return t;
    if (t->boolean("reversible") && (f == "*" || f == to) && (tt == "*" || tt == from)) return t;
  }
  return nullptr;
}

static MObj* leafFor(MObj* tr, MObj* target, const std::string& prop) {
  if (!tr) return nullptr;
  std::vector<MObj*> leaves; collectLeaves(tr, leaves);
  for (MObj* l : leaves) {
    if (l->isA("PauseAnimation") || l->isA("PropertyAction")) continue;
    if (MObj* lt = asObj(l->get("target"))) if (lt != target) continue;
    std::vector<std::string> props = splitProps(l->str("properties"));
    for (auto& p : splitProps(l->str("property"))) props.push_back(p);
    if (!props.empty() && std::find(props.begin(), props.end(), prop) == props.end()) continue;
    return l;
  }
  return nullptr;
}

// set `prop` of `t` to a value or binding, animating through `tr` when an animation covers it
static void applyProp(Runtime& rt, MObj* t, const std::string& prop, const Binding* nb, const Value& nv, MObj* tr) {
  MProp* p = t->prop(prop, true);
  Value old = p->val;
  Behavior* keep = p->behavior; p->behavior = nullptr;
  if (nb) {
    Binding* b = rt.bind(t, prop, nb->expr, nb->block, nb->fn, nb->ctx, nb->line);
    rt.evaluate(b);
  } else {
    t->set(prop, nv);
  }
  p->behavior = keep;
  Value cur = p->val;
  if (!tr) return;
  MObj* leaf = leafFor(tr, t, prop);
  if (!leaf || !animatable(old, cur)) return;
  p->val = old;
  Binding* kb = p->binding;
  rt.startAnim(makeAnim(rt, leaf, t, prop, old, cur));
  p->binding = kb;
}

static bool skipKey(const std::string& k) {
  return k == "target" || k == "explicit" || k == "restoreEntryValues" || k == "enabled" || k == "name" || (!k.empty() && k[0] == '\x01');
}

void Runtime::updateStates() {
  for (size_t i = 0; i < stateful.size();) {
    MObj* o = stateful[i];
    if (o->dead) { stateData.erase(o); stateful.erase(stateful.begin() + i); continue; }
    ++i;
    Value sv = o->get("states");
    std::vector<MObj*> states;
    if (sv.isObj() && sv.o->kind == js::Kind::Array) for (auto& v : static_cast<js::ArrayObj*>(sv.o)->el) if (MObj* s = asObj(v)) states.push_back(s);
    std::string desired;
    MObj* next = nullptr;
    if (o->isSet("state")) {
      desired = o->str("state");
    } else {
      for (MObj* s : states) if (!s->dead && s->boolean("when")) { desired = s->str("name"); break; }
    }
    for (MObj* s : states) if (!desired.empty() && s->str("name") == desired) { next = s; break; }
    if (next == nullptr) desired = "";
    StateData& sd = stateData[o];
    if (sd.init && desired == sd.current) continue;
    MObj* tr = sd.init ? findTransition(*this, o, sd.current, desired) : nullptr;
    std::string prev = sd.current;
    sd.init = true; sd.current = desired;
    // leave the previous state
    std::vector<SavedProp> saved; saved.swap(sd.saved);
    for (size_t k = saved.size(); k-- > 0;) {
      SavedProp& sp = saved[k];
      if (!sp.target || sp.target->dead) continue;
      if (sp.hadBinding) applyProp(*this, sp.target, sp.prop, &sp.b, Value(), tr);
      else applyProp(*this, sp.target, sp.prop, nullptr, sp.val, tr);
    }
    // enter the new one
    if (next) for (MObj* pc : next->kids) {
      if (pc->dead || !pc->isA("PropertyChanges") || !pc->boolean("enabled", true)) continue;
      MObj* target = asObj(pc->get("target"));
      if (!target) continue;
      std::vector<std::string> keys;
      for (auto& kv : pc->props) if (!skipKey(kv.first)) keys.push_back(kv.first);
      std::sort(keys.begin(), keys.end());
      for (auto& key : keys) {
        MProp* src = pc->prop(key, false);
        if (!src) continue;
        MProp* tp = target->prop(key, true);
        SavedProp sp; sp.target = target; sp.prop = key;
        if (tp->binding) { sp.hadBinding = true; sp.b = *tp->binding; sp.b.deps.clear(); }
        sp.val = tp->val;
        sd.saved.push_back(sp);
        if (src->binding) applyProp(*this, target, key, src->binding, Value(), tr);
        else applyProp(*this, target, key, nullptr, src->val, tr);
      }
    }
    MProp* sp = o->prop("state", true);
    sp->val = I.str(desired);
    notify(*sp);
    if (o->signals.count("stateChanged") && !o->signals["stateChanged"].handlers.empty()) emit(o, "stateChanged");
    needFrame = true;
    if (app) app->invalidate();
  }
}

}  // namespace m3ml
