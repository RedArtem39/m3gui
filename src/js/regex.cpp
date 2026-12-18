// Backtracking regular-expression engine (ECMAScript flavour) + RegExp / String regex methods.
#include <algorithm>
#include <memory>
#include "internal.hpp"

namespace js {

namespace {

enum Opc : uint8_t { CHAR, ANY, CLASS, SPLIT, JMP, SAVE, BOL, EOL, WORDB, NWORDB, BACKREF, LOOK, LOOKEND, MARK, PROGRESS, MATCH, FAIL };

struct Inst { Opc op; int x = 0, y = 0; };
struct ClassSet {
  std::vector<std::pair<uint32_t, uint32_t>> ranges;
  bool negate = false;
};
struct Prog {
  std::vector<Inst> code;
  std::vector<ClassSet> classes;
  int ngroups = 1;        // including group 0
  int nmarks = 0;
  std::vector<std::pair<std::string, int>> names;
  bool icase = false, multiline = false, dotAll = false, unicode = false;
};

struct RegExpObj : Obj {
  std::string source, flags;
  std::shared_ptr<Prog> prog;
  bool global = false, sticky = false;
  RegExpObj() { kind = Kind::RegExp; cls = "RegExp"; }
};

// ------------------------------------------------------------------ compiler
struct RNode {
  enum T { Empty, Char, Any, Class, Cat, Alt, Star, Group, Look, Bol, Eol, WordB, NWordB, BackRef } t = Empty;
  uint32_t ch = 0; int cls = 0;
  int min = 0, max = -1; bool lazy = false;      // Star (generalised repeat)
  int group = -1;                                 // Group capture index (-1 = non capturing)
  bool ahead = true, neg = false;                 // Look
  int ref = 0; std::string refName;
  std::vector<std::unique_ptr<RNode>> kids;
};

bool isWordCh(uint32_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

struct RegexParser {
  const std::u16string& s; size_t p = 0; Prog& prog; Interp& I; bool u;
  RegexParser(const std::u16string& str, Prog& pr, Interp& i) : s(str), prog(pr), I(i), u(pr.unicode) {}
  [[noreturn]] void fail(const std::string& m) { I.throwError("SyntaxError", "Invalid regular expression: " + m); }
  bool more() const { return p < s.size(); }
  uint32_t peek() const { return s[p]; }
  uint32_t nextCp() {
    uint32_t c = s[p++];
    if (u && c >= 0xD800 && c < 0xDC00 && p < s.size() && s[p] >= 0xDC00 && s[p] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[p++] - 0xDC00);
    return c;
  }
  std::unique_ptr<RNode> mk(RNode::T t) { auto n = std::make_unique<RNode>(); n->t = t; return n; }

  std::unique_ptr<RNode> parseAlt() {
    auto first = parseCat();
    if (!more() || peek() != '|') return first;
    auto alt = mk(RNode::Alt); alt->kids.push_back(std::move(first));
    while (more() && peek() == '|') { p++; alt->kids.push_back(parseCat()); }
    return alt;
  }
  std::unique_ptr<RNode> parseCat() {
    auto cat = mk(RNode::Cat);
    while (more() && peek() != '|' && peek() != ')') {
      auto a = parseTerm();
      cat->kids.push_back(std::move(a));
    }
    return cat;
  }
  bool parseInt(int& out) {
    size_t st = p; long v = 0;
    while (more() && peek() >= '0' && peek() <= '9') { v = v * 10 + (peek() - '0'); if (v > 100000) v = 100000; p++; }
    out = (int)v; return p > st;
  }
  std::unique_ptr<RNode> parseTerm() {
    std::unique_ptr<RNode> atom;
    uint32_t c = peek();
    switch (c) {
      case '^': p++; return mk(RNode::Bol);
      case '$': p++; return mk(RNode::Eol);
      case '(': {
        p++;
        auto g = mk(RNode::Group);
        if (more() && peek() == '?') {
          p++;
          if (!more()) fail("Invalid group");
          uint32_t k = s[p++];
          if (k == ':') {}
          else if (k == '=' || k == '!') { g->t = RNode::Look; g->ahead = true; g->neg = k == '!'; }
          else if (k == '<' && more() && (peek() == '=' || peek() == '!')) { g->t = RNode::Look; g->ahead = false; g->neg = s[p++] == '!'; }
          else if (k == '<') {
            std::string name; while (more() && peek() != '>') name += (char)s[p++];
            if (!more()) fail("Invalid capture group name"); p++;
            g->group = prog.ngroups++; prog.names.push_back({name, g->group});
          } else fail("Invalid group");
        } else g->group = prog.ngroups++;
        g->kids.push_back(parseAlt());
        if (!more() || peek() != ')') fail("Unterminated group");
        p++;
        atom = std::move(g);
        if (atom->t == RNode::Look) { if (!more() || (peek() != '*' && peek() != '+' && peek() != '?' && peek() != '{')) return atom; }
        break;
      }
      case '.': p++; atom = mk(RNode::Any); break;
      case '[': atom = parseClass(); break;
      case '\\': atom = parseEscape(); break;
      case '*': case '+': case '?': fail("Nothing to repeat");
      case '{': {
        size_t save = p; int a; p++;
        if (parseInt(a)) { fail("Nothing to repeat"); }
        p = save; p++; atom = mk(RNode::Char); atom->ch = '{'; break;
      }
      default: { atom = mk(RNode::Char); atom->ch = nextCp(); }
    }
    // quantifier
    if (more()) {
      int mn = -1, mx = -1; uint32_t q = peek();
      if (q == '*') { mn = 0; mx = -1; p++; }
      else if (q == '+') { mn = 1; mx = -1; p++; }
      else if (q == '?') { mn = 0; mx = 1; p++; }
      else if (q == '{') {
        size_t save = p; p++; int a, b = -1; bool ok = false;
        if (parseInt(a)) {
          if (more() && peek() == '}') { p++; mn = mx = a; ok = true; }
          else if (more() && peek() == ',') { p++; if (more() && peek() == '}') { p++; mn = a; mx = -1; ok = true; } else if (parseInt(b) && more() && peek() == '}') { p++; mn = a; mx = b; ok = true; } }
        }
        if (!ok) { p = save; return atom; }
        if (mx >= 0 && mx < mn) fail("numbers out of order in {} quantifier");
      } else return atom;
      auto st = mk(RNode::Star); st->min = mn; st->max = mx;
      if (more() && peek() == '?') { p++; st->lazy = true; }
      st->kids.push_back(std::move(atom));
      return st;
    }
    return atom;
  }

  void addClassEscape(ClassSet& cs, uint32_t e) {
    auto add = [&](uint32_t a, uint32_t b) { cs.ranges.push_back({a, b}); };
    switch (e) {
      case 'd': add('0', '9'); break;
      case 'w': add('a', 'z'); add('A', 'Z'); add('0', '9'); add('_', '_'); break;
      case 's': add(9, 13); add(' ', ' '); add(0xA0, 0xA0); add(0x1680, 0x1680); add(0x2000, 0x200A); add(0x2028, 0x2029); add(0x202F, 0x202F); add(0x205F, 0x205F); add(0x3000, 0x3000); add(0xFEFF, 0xFEFF); break;
      case 'D': invert(cs, {{'0', '9'}}); break;
      case 'W': invert(cs, {{'a', 'z'}, {'A', 'Z'}, {'0', '9'}, {'_', '_'}}); break;
      case 'S': invert(cs, {{9, 13}, {' ', ' '}, {0xA0, 0xA0}, {0x1680, 0x1680}, {0x2000, 0x200A}, {0x2028, 0x2029}, {0x202F, 0x202F}, {0x205F, 0x205F}, {0x3000, 0x3000}, {0xFEFF, 0xFEFF}}); break;
    }
  }
  void invert(ClassSet& cs, std::vector<std::pair<uint32_t, uint32_t>> r) {
    std::sort(r.begin(), r.end()); uint32_t lo = 0;
    for (auto& x : r) { if (x.first > lo) cs.ranges.push_back({lo, x.first - 1}); lo = x.second + 1; }
    cs.ranges.push_back({lo, 0x10FFFF});
  }
  bool unicodeProp(ClassSet& cs, const std::string& name, bool neg) {
    std::vector<std::pair<uint32_t, uint32_t>> r;
    std::string n = name; size_t eq = n.find('='); if (eq != std::string::npos) n = n.substr(eq + 1);
    if (n == "L" || n == "Letter" || n == "Alphabetic" || n == "Alpha") r = {{'a', 'z'}, {'A', 'Z'}, {0xAA, 0xAA}, {0xB5, 0xB5}, {0xBA, 0xBA}, {0xC0, 0xD6}, {0xD8, 0xF6}, {0xF8, 0x2C1}, {0x370, 0x373}, {0x376, 0x377}, {0x37B, 0x37D}, {0x386, 0x386}, {0x388, 0x3FF}, {0x400, 0x481}, {0x48A, 0x52F}, {0x531, 0x556}, {0x561, 0x587}, {0x5D0, 0x5EA}, {0x620, 0x64A}, {0x904, 0x939}, {0xE01, 0xE30}, {0x1E00, 0x1FFF}, {0x3041, 0x3096}, {0x30A1, 0x30FA}, {0x4E00, 0x9FFF}, {0xAC00, 0xD7A3}};
    else if (n == "Lu" || n == "Uppercase_Letter" || n == "Uppercase") { r = {{'A', 'Z'}, {0xC0, 0xD6}, {0xD8, 0xDE}, {0x391, 0x3A9}, {0x400, 0x42F}}; for (uint32_t c = 0x100; c < 0x180; c += 2) r.push_back({c, c}); }
    else if (n == "Ll" || n == "Lowercase_Letter" || n == "Lowercase") { r = {{'a', 'z'}, {0xDF, 0xF6}, {0xF8, 0xFF}, {0x3B1, 0x3C9}, {0x430, 0x45F}}; for (uint32_t c = 0x101; c < 0x180; c += 2) r.push_back({c, c}); }
    else if (n == "N" || n == "Nd" || n == "Number" || n == "Decimal_Number") r = {{'0', '9'}, {0x660, 0x669}, {0x966, 0x96F}, {0xFF10, 0xFF19}};
    else if (n == "P" || n == "Punctuation") r = {{'!', '#'}, {'%', '*'}, {',', '/'}, {':', ';'}, {'?', '@'}, {'[', ']'}, {'_', '_'}, {'{', '{'}, {'}', '}'}, {0xA1, 0xA1}, {0xA7, 0xA7}, {0xAB, 0xAB}, {0xB6, 0xB7}, {0xBB, 0xBB}, {0xBF, 0xBF}, {0x2010, 0x2027}, {0x3001, 0x3003}};
    else if (n == "S" || n == "Symbol") r = {{'$', '$'}, {'+', '+'}, {'<', '>'}, {'^', '^'}, {'`', '`'}, {'|', '|'}, {'~', '~'}, {0xA2, 0xA9}, {0x20A0, 0x20CF}, {0x2190, 0x23FF}, {0x2600, 0x27BF}, {0x1F300, 0x1FAFF}};
    else if (n == "Emoji" || n == "Emoji_Presentation" || n == "Extended_Pictographic") r = {{0x2600, 0x27BF}, {0x1F300, 0x1FAFF}, {0x1F1E6, 0x1F1FF}, {0x2B00, 0x2BFF}};
    else if (n == "Cyrillic" || n == "Cyrl") r = {{0x400, 0x52F}, {0x1C80, 0x1C8F}, {0x2DE0, 0x2DFF}, {0xA640, 0xA69F}};
    else if (n == "Latin" || n == "Latn") r = {{'a', 'z'}, {'A', 'Z'}, {0xC0, 0x24F}, {0x1E00, 0x1EFF}};
    else if (n == "Greek" || n == "Grek") r = {{0x370, 0x3FF}, {0x1F00, 0x1FFF}};
    else if (n == "Han" || n == "Hani") r = {{0x4E00, 0x9FFF}, {0x3400, 0x4DBF}};
    else if (n == "Z" || n == "Zs" || n == "White_Space" || n == "Separator") r = {{' ', ' '}, {0xA0, 0xA0}, {0x2000, 0x200A}, {0x3000, 0x3000}};
    else if (n == "Any") r = {{0, 0x10FFFF}};
    else if (n == "ASCII") r = {{0, 127}};
    else return false;
    if (neg) invert(cs, r); else cs.ranges.insert(cs.ranges.end(), r.begin(), r.end());
    return true;
  }
  uint32_t parseHexN(int n) { uint32_t v = 0; for (int i = 0; i < n; i++) { if (!more()) fail("Invalid escape"); char16_t h = s[p++]; int d = (h >= '0' && h <= '9') ? h - '0' : (h | 32) >= 'a' && (h | 32) <= 'f' ? (h | 32) - 'a' + 10 : -1; if (d < 0) fail("Invalid escape"); v = v * 16 + d; } return v; }
  // escape that yields a single code point (after the backslash was consumed and `e` read)
  uint32_t charEscape(uint32_t e) {
    switch (e) {
      case 'n': return '\n'; case 'r': return '\r'; case 't': return '\t'; case 'v': return '\v'; case 'f': return '\f'; case '0': return 0;
      case 'x': return parseHexN(2);
      case 'u': {
        if (more() && peek() == '{' && u) { p++; uint32_t v = 0; while (more() && peek() != '}') { v = v * 16 + parseHexN(1); } p++; return v; }
        uint32_t v = parseHexN(4);
        if (u && v >= 0xD800 && v < 0xDC00 && p + 5 < s.size() + 1 && p + 1 < s.size() && s[p] == '\\' && s[p + 1] == 'u') { size_t sv = p; p += 2; uint32_t lo = parseHexN(4); if (lo >= 0xDC00 && lo < 0xE000) return 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00); p = sv; }
        return v;
      }
      case 'c': { if (more()) { char16_t l = s[p++]; return l % 32; } return 'c'; }
      default: return e;
    }
  }
  std::unique_ptr<RNode> parseEscape() {
    p++;   // backslash
    if (!more()) fail("\\ at end of pattern");
    uint32_t e = s[p++];
    if (e == 'b') return mk(RNode::WordB);
    if (e == 'B') return mk(RNode::NWordB);
    if (std::string("dDwWsS").find((char)e) != std::string::npos && e < 128) {
      auto n = mk(RNode::Class); ClassSet cs; addClassEscape(cs, e); prog.classes.push_back(cs); n->cls = (int)prog.classes.size() - 1; return n;
    }
    if ((e == 'p' || e == 'P') && u && more() && peek() == '{') {
      p++; std::string name; while (more() && peek() != '}') name += (char)s[p++]; p++;
      auto n = mk(RNode::Class); ClassSet cs;
      if (!unicodeProp(cs, name, e == 'P')) fail("Invalid property name");
      prog.classes.push_back(cs); n->cls = (int)prog.classes.size() - 1; return n;
    }
    if (e >= '1' && e <= '9') {
      p--; int v; parseInt(v);
      auto n = mk(RNode::BackRef); n->ref = v; return n;
    }
    if (e == 'k' && more() && peek() == '<') {
      p++; std::string name; while (more() && peek() != '>') name += (char)s[p++]; p++;
      auto n = mk(RNode::BackRef); n->refName = name; return n;
    }
    auto n = mk(RNode::Char); n->ch = charEscape(e); return n;
  }
  std::unique_ptr<RNode> parseClass() {
    p++; ClassSet cs;
    if (more() && peek() == '^') { cs.negate = true; p++; }
    bool first = true;
    while (true) {
      if (!more()) fail("Unterminated character class");
      if (peek() == ']') { p++; break; }
      first = false;
      uint32_t lo; bool isClassEsc = false;
      if (peek() == '\\') {
        p++; if (!more()) fail("\\ at end of pattern");
        uint32_t e = s[p++];
        if (std::string("dDwWsS").find((char)e) != std::string::npos && e < 128) { addClassEscape(cs, e); isClassEsc = true; lo = 0; }
        else if ((e == 'p' || e == 'P') && u && more() && peek() == '{') { p++; std::string name; while (more() && peek() != '}') name += (char)s[p++]; p++; if (!unicodeProp(cs, name, e == 'P')) fail("Invalid property name"); isClassEsc = true; lo = 0; }
        else if (e == 'b') lo = 8;
        else if (e == '-') lo = '-';
        else lo = charEscape(e);
      } else lo = nextCp();
      if (isClassEsc) continue;
      if (more() && peek() == '-' && p + 1 < s.size() && s[p + 1] != ']') {
        size_t save = p; p++;
        uint32_t hi; bool hiClass = false;
        if (peek() == '\\') { p++; uint32_t e = s[p++]; if (std::string("dDwWsS").find((char)e) != std::string::npos && e < 128) hiClass = true; else hi = e == 'b' ? 8 : charEscape(e); }
        else hi = nextCp();
        if (hiClass) { p = save; cs.ranges.push_back({lo, lo}); continue; }
        if (hi < lo) fail("Range out of order in character class");
        cs.ranges.push_back({lo, hi});
      } else cs.ranges.push_back({lo, lo});
    }
    (void)first;
    auto n = mk(RNode::Class); prog.classes.push_back(cs); n->cls = (int)prog.classes.size() - 1; return n;
  }
};

struct Compiler {
  Prog& pr; Interp& I;
  std::vector<std::pair<std::string, int>> names;
  Compiler(Prog& p, Interp& i) : pr(p), I(i) {}
  int emit(Opc op, int x = 0, int y = 0) { pr.code.push_back({op, x, y}); if (pr.code.size() > 400000) I.throwError("SyntaxError", "Invalid regular expression: pattern too large"); return (int)pr.code.size() - 1; }
  int here() { return (int)pr.code.size(); }
  void gen(RNode* n) {
    switch (n->t) {
      case RNode::Empty: break;
      case RNode::Char: emit(CHAR, (int)n->ch); break;
      case RNode::Any: emit(ANY); break;
      case RNode::Class: emit(CLASS, n->cls); break;
      case RNode::Bol: emit(BOL); break;
      case RNode::Eol: emit(EOL); break;
      case RNode::WordB: emit(WORDB); break;
      case RNode::NWordB: emit(NWORDB); break;
      case RNode::BackRef: {
        int r = n->ref;
        if (!n->refName.empty()) { r = -1; for (auto& nm : pr.names) if (nm.first == n->refName) r = nm.second; if (r < 0) I.throwError("SyntaxError", "Invalid regular expression: Invalid named reference"); }
        emit(BACKREF, r); break;
      }
      case RNode::Cat: for (auto& k : n->kids) gen(k.get()); break;
      case RNode::Alt: {
        std::vector<int> jumps;
        for (size_t i = 0; i < n->kids.size(); i++) {
          if (i + 1 < n->kids.size()) {
            int sp = emit(SPLIT); pr.code[sp].x = here();
            gen(n->kids[i].get());
            jumps.push_back(emit(JMP));
            pr.code[sp].y = here();
          } else gen(n->kids[i].get());
        }
        for (int j : jumps) pr.code[j].x = here();
        break;
      }
      case RNode::Group:
        if (n->group >= 0) emit(SAVE, n->group * 2);
        gen(n->kids[0].get());
        if (n->group >= 0) emit(SAVE, n->group * 2 + 1);
        break;
      case RNode::Look: {
        int l = emit(LOOK, (n->ahead ? 0 : 1) | (n->neg ? 2 : 0));
        gen(n->kids[0].get());
        emit(LOOKEND);
        pr.code[l].y = here();
        break;
      }
      case RNode::Star: genRepeat(n); break;
    }
  }
  bool canBeEmpty(RNode* n) {
    switch (n->t) {
      case RNode::Char: case RNode::Any: case RNode::Class: return false;
      case RNode::Cat: for (auto& k : n->kids) if (!canBeEmpty(k.get())) return false; return true;
      case RNode::Alt: for (auto& k : n->kids) if (canBeEmpty(k.get())) return true; return false;
      case RNode::Star: return n->min == 0 || canBeEmpty(n->kids[0].get());
      case RNode::Group: return canBeEmpty(n->kids[0].get());
      default: return true;
    }
  }
  void capRange(RNode* n, int& lo, int& hi) {
    if (n->t == RNode::Group && n->group >= 0) { lo = std::min(lo, n->group); hi = std::max(hi, n->group); }
    for (auto& k : n->kids) capRange(k.get(), lo, hi);
  }
  void genRepeat(RNode* n) {
    RNode* body = n->kids[0].get();
    for (int i = 0; i < n->min; i++) gen(body);
    bool empty = canBeEmpty(body);
    if (n->max < 0) {   // star
      int split = emit(SPLIT);
      int mark = -1;
      if (empty) { mark = pr.nmarks++; emit(MARK, mark); }
      gen(body);
      if (empty) emit(PROGRESS, mark);
      emit(JMP, split);
      int end = here();
      if (n->lazy) { pr.code[split].x = end; pr.code[split].y = split + 1; } else { pr.code[split].x = split + 1; pr.code[split].y = end; }
    } else {
      std::vector<int> splits;
      for (int i = n->min; i < n->max; i++) { splits.push_back(emit(SPLIT)); gen(body); }
      int end = here();
      for (int sp : splits) { if (n->lazy) { pr.code[sp].x = end; pr.code[sp].y = sp + 1; } else { pr.code[sp].x = sp + 1; pr.code[sp].y = end; } }
    }
  }
};

// ------------------------------------------------------------------ matcher
struct Matcher {
  const Prog& pr; const std::u16string& s;
  std::vector<int> caps; std::vector<int> marks;
  long steps = 0;
  Matcher(const Prog& p, const std::u16string& str) : pr(p), s(str), caps(p.ngroups * 2, -1), marks(p.nmarks, -1) {}

  uint32_t cpAt(int pos, int& len) const {
    uint32_t c = s[pos]; len = 1;
    if (pr.unicode && c >= 0xD800 && c < 0xDC00 && pos + 1 < (int)s.size() && s[pos + 1] >= 0xDC00 && s[pos + 1] < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (s[pos + 1] - 0xDC00); len = 2; }
    return c;
  }
  uint32_t fold(uint32_t c) const { return pr.icase ? jsCpLower(jsCpUpper(c)) : c; }
  bool inClass(const ClassSet& cs, uint32_t c) const {
    bool in = false;
    for (auto& r : cs.ranges) if (c >= r.first && c <= r.second) { in = true; break; }
    if (!in && pr.icase) { uint32_t lo = jsCpLower(c), up = jsCpUpper(c); for (auto& r : cs.ranges) if ((lo >= r.first && lo <= r.second) || (up >= r.first && up <= r.second)) { in = true; break; } }
    return in != cs.negate;
  }
  bool isWordAt(int pos) const { return pos >= 0 && pos < (int)s.size() && isWordCh(s[pos]); }
  bool isLT(uint32_t c) const { return c == '\n' || c == '\r' || c == 0x2028 || c == 0x2029; }

  struct Bt { int pc, pos; int kind; int idx, old; };   // kind 0 branch, 1 restore cap, 2 restore mark

  // run from pc at pos; returns end position or -1. `lookTarget` >= 0: lookbehind must end exactly there.
  int run(int pc, int pos, int lookTarget = -1) {
    std::vector<Bt> st;
    for (;;) {
      bool fail = false;
      if (++steps > 50000000) throw JSThrow{Value()};   // catastrophic backtracking guard
      const Inst& in = pr.code[pc];
      switch (in.op) {
        case CHAR: {
          if (pos >= (int)s.size()) { fail = true; break; }
          int len; uint32_t c = cpAt(pos, len);
          if (c == (uint32_t)in.x || (pr.icase && fold(c) == fold(in.x))) { pos += len; pc++; } else fail = true;
          break;
        }
        case ANY: {
          if (pos >= (int)s.size()) { fail = true; break; }
          int len; uint32_t c = cpAt(pos, len);
          if (!pr.dotAll && isLT(c)) { fail = true; break; }
          pos += len; pc++; break;
        }
        case CLASS: {
          if (pos >= (int)s.size()) { fail = true; break; }
          int len; uint32_t c = cpAt(pos, len);
          if (inClass(pr.classes[in.x], c)) { pos += len; pc++; } else fail = true;
          break;
        }
        case SPLIT: st.push_back({in.y, pos, 0, 0, 0}); pc = in.x; break;
        case JMP: pc = in.x; break;
        case SAVE: st.push_back({0, 0, 1, in.x, caps[in.x]}); caps[in.x] = pos; pc++; break;
        case MARK: st.push_back({0, 0, 2, in.x, marks[in.x]}); marks[in.x] = pos; pc++; break;
        case PROGRESS: if (marks[in.x] == pos) fail = true; else pc++; break;
        case BOL: if (pos == 0 || (pr.multiline && isLT(s[pos - 1]))) pc++; else fail = true; break;
        case EOL: if (pos == (int)s.size() || (pr.multiline && isLT(s[pos]))) pc++; else fail = true; break;
        case WORDB: if (isWordAt(pos - 1) != isWordAt(pos)) pc++; else fail = true; break;
        case NWORDB: if (isWordAt(pos - 1) == isWordAt(pos)) pc++; else fail = true; break;
        case BACKREF: {
          int a = caps[in.x * 2], b = caps[in.x * 2 + 1];
          if (a < 0 || b < 0) { pc++; break; }
          int len = b - a;
          if (pos + len > (int)s.size()) { fail = true; break; }
          bool ok = true;
          for (int i = 0; i < len; i++) if (fold(s[a + i]) != fold(s[pos + i])) { ok = false; break; }
          if (ok) { pos += len; pc++; } else fail = true;
          break;
        }
        case LOOK: {
          bool ahead = !(in.x & 1), neg = in.x & 2;
          std::vector<int> saved = caps;
          bool matched = false;
          if (ahead) matched = run(pc + 1, pos) >= 0;
          else { for (int start = pos; start >= 0 && !matched; start--) matched = run(pc + 1, start, pos) >= 0; }
          if (neg) caps = saved;
          if (matched != neg) pc = in.y; else { caps = saved; fail = true; }
          break;
        }
        case LOOKEND: if (lookTarget >= 0 && pos != lookTarget) fail = true; else return pos; break;
        case MATCH: return pos;
        case FAIL: fail = true; break;
      }
      if (fail) {
        for (;;) {
          if (st.empty()) return -1;
          Bt b = st.back(); st.pop_back();
          if (b.kind == 1) caps[b.idx] = b.old;
          else if (b.kind == 2) marks[b.idx] = b.old;
          else { pc = b.pc; pos = b.pos; break; }
        }
      }
    }
  }

  bool matchFrom(int start, std::vector<int>& out) {
    std::fill(caps.begin(), caps.end(), -1); std::fill(marks.begin(), marks.end(), -1);
    int e = run(0, start);
    if (e < 0) return false;
    caps[0] = start; caps[1] = e; out = caps; return true;
  }
};

std::shared_ptr<Prog> compileRegex(Interp& I, const std::string& src, const std::string& flags) {
  auto pr = std::make_shared<Prog>();
  for (char f : flags) {
    if (f == 'i') pr->icase = true; else if (f == 'm') pr->multiline = true; else if (f == 's') pr->dotAll = true; else if (f == 'u') pr->unicode = true;
    else if (f == 'g' || f == 'y' || f == 'd' || f == 'v') {}
    else I.throwError("SyntaxError", "Invalid flags supplied to RegExp constructor '" + flags + "'");
  }
  std::u16string u = toU16(src);
  RegexParser rp(u, *pr, I);
  auto ast = rp.parseAlt();
  if (rp.more()) rp.fail(rp.peek() == ')' ? "Unmatched ')'" : "Unexpected character");
  Compiler c(*pr, I);
  c.emit(SAVE, 0);
  c.gen(ast.get());
  c.emit(SAVE, 1);
  c.emit(MATCH);
  return pr;
}

RegExpObj* asRegExp(const Value& v) { return v.isObj() && v.o->kind == Kind::RegExp ? static_cast<RegExpObj*>(v.o) : nullptr; }

Value makeRegExp(Interp& I, const std::string& src, const std::string& flags, Obj* proto = nullptr) {
  RegExpObj* r = I.make<RegExpObj>(); r->proto = proto ? proto : I.RegExpProto;
  r->source = src; r->flags = flags; r->prog = compileRegex(I, src, flags);
  r->global = flags.find('g') != std::string::npos; r->sticky = flags.find('y') != std::string::npos;
  I.defineData(r, "lastIndex", Value::num(0), P_WRITE);
  return Value::obj(r);
}

// exec at/after `from` (search forward unless sticky). Returns false if no match.
bool execAt(RegExpObj* re, const std::u16string& s, size_t from, std::vector<int>& caps, bool sticky) {
  Matcher m(*re->prog, s);
  for (size_t i = from; i <= s.size(); i++) {
    if (m.matchFrom((int)i, caps)) return true;
    if (sticky) return false;
  }
  return false;
}

Value buildMatch(Interp& I, RegExpObj* re, const std::u16string& s, const std::string& inputStr, const std::vector<int>& caps) {
  ArrayObj* a = I.newArray();
  for (int g = 0; g < re->prog->ngroups; g++) {
    if (caps[g * 2] < 0) a->el.push_back(Value());
    else a->el.push_back(I.str(fromU16(s.substr(caps[g * 2], caps[g * 2 + 1] - caps[g * 2]))));
  }
  I.defineData(a, "index", Value::num(caps[0]));
  I.defineData(a, "input", I.str(inputStr));
  if (re->prog->names.empty()) I.defineData(a, "groups", Value());
  else { Obj* g = I.newObject(); for (auto& nm : re->prog->names) I.defineData(g, nm.first, a->el[nm.second]); I.defineData(a, "groups", Value::obj(g)); }
  return Value::obj(a);
}

// RegExp.prototype.exec semantics (handles lastIndex for g/y)
Value regExec(Interp& I, RegExpObj* re, const Value& strV) {
  std::string input = I.toString(strV); std::u16string s = toU16(input);
  bool useLast = re->global || re->sticky;
  size_t last = 0;
  if (useLast) { double li = toInteger(I, I.get(Value::obj(re), "lastIndex")); if (li < 0) li = 0; if (li > (double)s.size()) { I.put(Value::obj(re), "lastIndex", Value::num(0)); return Value::null(); } last = (size_t)li; }
  std::vector<int> caps;
  try {
    if (!execAt(re, s, last, caps, re->sticky)) { if (useLast) I.put(Value::obj(re), "lastIndex", Value::num(0)); return Value::null(); }
  } catch (JSThrow& t) { if (t.v.isUndef()) I.throwError("RangeError", "Regular expression too complex (catastrophic backtracking)"); throw; }
  if (useLast) I.put(Value::obj(re), "lastIndex", Value::num(caps[1]));
  return buildMatch(I, re, s, input, caps);
}

std::string expandReplacement(Interp& I, const std::string& tmpl, const std::u16string& s, const std::vector<int>& caps, RegExpObj* re) {
  std::u16string t = toU16(tmpl), o;
  auto grp = [&](int g) { return s.substr(caps[g * 2], caps[g * 2 + 1] - caps[g * 2]); };
  int ng = (int)caps.size() / 2;
  for (size_t i = 0; i < t.size(); i++) {
    if (t[i] != '$' || i + 1 >= t.size()) { o += t[i]; continue; }
    char16_t c = t[i + 1];
    if (c == '$') { o += u'$'; i++; }
    else if (c == '&') { o += grp(0); i++; }
    else if (c == '`') { o += s.substr(0, caps[0]); i++; }
    else if (c == '\'') { o += s.substr(caps[1]); i++; }
    else if (c >= '0' && c <= '9') {
      int g = c - '0'; size_t len = 1;
      if (i + 2 < t.size() && t[i + 2] >= '0' && t[i + 2] <= '9' && g * 10 + (t[i + 2] - '0') < ng) { g = g * 10 + (t[i + 2] - '0'); len = 2; }
      if (g >= 1 && g < ng) { if (caps[g * 2] >= 0) o += grp(g); i += len; } else o += t[i];
    } else if (c == '<' && re && !re->prog->names.empty()) {
      size_t e = t.find(u'>', i + 2);
      if (e == std::u16string::npos) { o += t[i]; continue; }
      std::string name = fromU16(t.substr(i + 2, e - i - 2));
      for (auto& nm : re->prog->names) if (nm.first == name && caps[nm.second * 2] >= 0) o += grp(nm.second);
      i = e;
    } else o += t[i];
  }
  (void)I;
  return fromU16(o);
}

bool isFunc(const Value& v) { return v.isObj() && v.o->kind == Kind::Func; }

}  // namespace

#define FN [](Interp& I, const Value& th, Value* a, int n) -> Value
#define ARG(i) (i < n ? a[i] : Value())

void setupRegExp(Interp& I) {
  FuncObj* C = I.newNative("RegExp", 2, FN {
    RegExpObj* src = asRegExp(ARG(0));
    std::string pat = src ? src->source : (ARG(0).isUndef() ? "(?:)" : I.toString(ARG(0)));
    std::string fl = !ARG(1).isUndef() ? I.toString(ARG(1)) : (src ? src->flags : "");
    if (pat.empty()) pat = "(?:)";
    Obj* proto = nullptr; if (I.newTarget) { Value p = I.get(Value::obj(I.newTarget), "prototype"); if (p.isObj()) proto = p.o; }
    return makeRegExp(I, pat, fl, proto);
  }, true);
  I.defineData(C, "prototype", Value::obj(I.RegExpProto), 0);
  I.defineData(I.RegExpProto, "constructor", Value::obj(C), P_HIDDEN);
  I.defineData(I.global, "RegExp", Value::obj(C), P_HIDDEN);
  I.d->keep.push_back(C);
  I.defineFn(C, "escape", 1, FN { std::string s = I.toString(ARG(0)), o; for (char c : s) { if (std::string("\\^$.*+?()[]{}|/").find(c) != std::string::npos) o += '\\'; o += c; } return I.str(o); });

  Obj* P = I.RegExpProto;
  auto self = [](Interp& I, const Value& th) -> RegExpObj* { RegExpObj* r = asRegExp(th); if (!r) I.throwError("TypeError", "Receiver is not a RegExp"); return r; };
  static auto S = self; (void)S;
  I.defineFn(P, "exec", 1, [self](Interp& I, const Value& th, Value* a, int n) -> Value { return regExec(I, self(I, th), ARG(0)); });
  I.defineFn(P, "test", 1, [self](Interp& I, const Value& th, Value* a, int n) -> Value { return Value::boolean(!regExec(I, self(I, th), ARG(0)).isNull()); });
  I.defineFn(P, "toString", 0, [self](Interp& I, const Value& th, Value*, int) -> Value { RegExpObj* r = self(I, th); return I.str("/" + r->source + "/" + r->flags); });
  auto getter = [&](const char* name, std::function<Value(Interp&, RegExpObj*)> f) {
    FuncObj* g = I.newNative(name, 0, [self, f](Interp& I, const Value& th, Value*, int) -> Value { if (th.isObj() && th.o == I.RegExpProto) return Value(); return f(I, self(I, th)); });
    I.defineAccessor(P, name, g, nullptr, P_CONF);
  };
  getter("source", [](Interp& I, RegExpObj* r) { return I.str(r->source); });
  getter("flags", [](Interp& I, RegExpObj* r) { std::string f = r->flags; std::sort(f.begin(), f.end()); return I.str(f); });
  getter("global", [](Interp&, RegExpObj* r) { return Value::boolean(r->global); });
  getter("ignoreCase", [](Interp&, RegExpObj* r) { return Value::boolean(r->prog->icase); });
  getter("multiline", [](Interp&, RegExpObj* r) { return Value::boolean(r->prog->multiline); });
  getter("sticky", [](Interp&, RegExpObj* r) { return Value::boolean(r->sticky); });
  getter("unicode", [](Interp&, RegExpObj* r) { return Value::boolean(r->prog->unicode); });
  getter("dotAll", [](Interp&, RegExpObj* r) { return Value::boolean(r->prog->dotAll); });

  Obj* SP = I.StringProto;
  // ---- match
  I.defineFn(SP, "match", 1, FN {
    std::string s = I.toString(th);
    Value rv = ARG(0); RegExpObj* re = asRegExp(rv);
    if (!re) { rv = makeRegExp(I, rv.isUndef() ? "(?:)" : I.toString(rv), ""); re = asRegExp(rv); }
    if (!re->global) return regExec(I, re, I.str(s));
    std::u16string u = toU16(s); ArrayObj* out = I.newArray(); size_t pos = 0; std::vector<int> caps;
    while (pos <= u.size() && execAt(re, u, pos, caps, re->sticky)) {
      out->el.push_back(I.str(fromU16(u.substr(caps[0], caps[1] - caps[0]))));
      pos = caps[1] == caps[0] ? caps[1] + 1 : caps[1];
    }
    I.put(rv, "lastIndex", Value::num(0));
    return out->el.empty() ? Value::null() : Value::obj(out);
  });
  I.defineFn(SP, "matchAll", 1, FN {
    std::string s = I.toString(th);
    Value rv = ARG(0); RegExpObj* re = asRegExp(rv);
    if (re && !re->global) I.throwError("TypeError", "String.prototype.matchAll called with a non-global RegExp argument");
    if (!re) { rv = makeRegExp(I, I.toString(rv), "g"); re = asRegExp(rv); }
    ArrayObj* all = I.newArray(); std::u16string u = toU16(s); size_t pos = 0; std::vector<int> caps;
    while (pos <= u.size() && execAt(re, u, pos, caps, re->sticky)) { all->el.push_back(buildMatch(I, re, u, s, caps)); pos = caps[1] == caps[0] ? caps[1] + 1 : caps[1]; }
    return I.call(I.get(Value::obj(all), "values"), Value::obj(all));
  });
  I.defineFn(SP, "search", 1, FN {
    std::string s = I.toString(th); Value rv = ARG(0); RegExpObj* re = asRegExp(rv);
    if (!re) { rv = makeRegExp(I, I.toString(rv), ""); re = asRegExp(rv); }
    std::u16string u = toU16(s); std::vector<int> caps;
    return Value::num(execAt(re, u, 0, caps, re->sticky) ? caps[0] : -1);
  });
  auto replaceImpl = [](Interp& I, const Value& th, Value* a, int n, bool all) -> Value {
    std::string str = I.toString(th); std::u16string s = toU16(str);
    Value pat = ARG(0), rep = ARG(1);
    RegExpObj* re = asRegExp(pat);
    if (re && all && !re->global) I.throwError("TypeError", "replaceAll must be called with a global RegExp");
    std::string repStr; if (!isFunc(rep)) repStr = I.toString(rep);
    std::u16string out; size_t pos = 0, copied = 0;
    auto apply = [&](const std::vector<int>& caps) {
      out += s.substr(copied, caps[0] - copied);
      if (isFunc(rep)) {
        std::vector<Value> args;
        for (int g = 0; g < (int)caps.size() / 2; g++) args.push_back(caps[g * 2] < 0 ? Value() : I.str(fromU16(s.substr(caps[g * 2], caps[g * 2 + 1] - caps[g * 2]))));
        args.push_back(Value::num(caps[0])); args.push_back(I.str(str));
        if (re && !re->prog->names.empty()) { Obj* g = I.newObject(); for (auto& nm : re->prog->names) I.defineData(g, nm.first, args[nm.second]); args.push_back(Value::obj(g)); }
        out += toU16(I.toString(I.callv(rep, Value(), args.data(), (int)args.size())));
      } else out += toU16(expandReplacement(I, repStr, s, caps, re));
      copied = caps[1];
    };
    if (re) {
      std::vector<int> caps;
      bool g = re->global;
      if (!g) { size_t from = re->sticky ? (size_t)std::max(0.0, toInteger(I, I.get(pat, "lastIndex"))) : 0; if (execAt(re, s, from, caps, re->sticky)) apply(caps); }
      else {
        while (pos <= s.size() && execAt(re, s, pos, caps, re->sticky)) { apply(caps); pos = caps[1] == caps[0] ? caps[1] + 1 : caps[1]; }
        I.put(pat, "lastIndex", Value::num(0));
      }
    } else {
      std::u16string needle = toU16(I.toString(pat));
      while (pos <= s.size()) {
        size_t f = s.find(needle, pos);
        if (f == std::u16string::npos) break;
        apply({(int)f, (int)(f + needle.size())});
        pos = needle.empty() ? f + 1 : f + needle.size();
        if (!all) break;
      }
    }
    out += s.substr(std::min(copied, s.size()));
    return I.str(fromU16(out));
  };
  I.defineFn(SP, "replace", 2, [replaceImpl](Interp& I, const Value& th, Value* a, int n) -> Value { return replaceImpl(I, th, a, n, false); });
  I.defineFn(SP, "replaceAll", 2, [replaceImpl](Interp& I, const Value& th, Value* a, int n) -> Value { return replaceImpl(I, th, a, n, true); });
  I.defineFn(SP, "split", 2, FN {
    std::string str = I.toString(th); Value sep = ARG(0);
    double lim = ARG(1).isUndef() ? 4294967295.0 : (double)toUint32(I.toNumber(ARG(1)));
    ArrayObj* out = I.newArray();
    if (lim == 0) return Value::obj(out);
    if (sep.isUndef()) { out->el.push_back(I.str(str)); return Value::obj(out); }
    std::u16string s = toU16(str);
    RegExpObj* re = asRegExp(sep);
    if (!re) {
      std::u16string d = toU16(I.toString(sep));
      if (d.empty()) { for (size_t i = 0; i < s.size() && out->el.size() < lim; i++) out->el.push_back(I.str(fromU16(s.substr(i, 1)))); return Value::obj(out); }
      size_t pos = 0;
      for (;;) {
        size_t f = s.find(d, pos);
        if (f == std::u16string::npos) break;
        out->el.push_back(I.str(fromU16(s.substr(pos, f - pos)))); if (out->el.size() >= lim) return Value::obj(out);
        pos = f + d.size();
      }
      out->el.push_back(I.str(fromU16(s.substr(pos)))); return Value::obj(out);
    }
    if (s.empty()) { std::vector<int> c; if (!execAt(re, s, 0, c, true)) out->el.push_back(I.str("")); return Value::obj(out); }
    size_t p = 0, q = 0; std::vector<int> caps;
    while (q < s.size()) {
      if (!execAt(re, s, q, caps, true)) { q++; continue; }
      size_t e = caps[1];
      if (e == p || (e == q && caps[1] == caps[0] && false)) { q++; continue; }
      if (caps[1] == caps[0] && (size_t)caps[0] >= s.size()) break;
      out->el.push_back(I.str(fromU16(s.substr(p, q - p)))); if (out->el.size() >= lim) return Value::obj(out);
      for (int g = 1; g < (int)caps.size() / 2; g++) { out->el.push_back(caps[g * 2] < 0 ? Value() : I.str(fromU16(s.substr(caps[g * 2], caps[g * 2 + 1] - caps[g * 2])))); if (out->el.size() >= lim) return Value::obj(out); }
      p = e; q = p == q ? q + 1 : p;
    }
    out->el.push_back(I.str(fromU16(s.substr(p))));
    return Value::obj(out);
  });
}

}  // namespace js
