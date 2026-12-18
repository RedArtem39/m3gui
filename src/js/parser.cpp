#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include "ast.hpp"

namespace js {

const std::string* atom(const std::string& s) {
  static std::unordered_set<std::string>* table = new std::unordered_set<std::string>();
  static std::mutex mu;
  std::lock_guard<std::mutex> g(mu);
  return &*table->insert(s).first;
}

namespace {

void appendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) out += (char)cp;
  else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63)); }
  else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
  else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 63)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
}
bool idStart(unsigned char c) { return std::isalpha(c) || c == '_' || c == '$' || c >= 0x80; }
bool idPart(unsigned char c) { return std::isalnum(c) || c == '_' || c == '$' || c >= 0x80; }
int hexv(char c) { if (c >= '0' && c <= '9') return c - '0'; if (c >= 'a' && c <= 'f') return c - 'a' + 10; if (c >= 'A' && c <= 'F') return c - 'A' + 10; return -1; }

const char* kPunct[] = {">>>=", "...", "===", "!==", "**=", "<<=", ">>=", ">>>", "&&=", "||=", "?\?=", "=>", "==", "!=", "<=", ">=", "&&",
                        "||", "??", "?.", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", ">>", "**", nullptr};

const std::unordered_set<std::string>& reserved() {
  static const std::unordered_set<std::string> r = {"break", "case", "catch", "class", "const", "continue", "debugger", "default", "delete",
      "do", "else", "export", "extends", "finally", "for", "function", "if", "import", "in", "instanceof", "new", "return", "super",
      "switch", "this", "throw", "try", "typeof", "var", "void", "while", "with", "null", "true", "false", "enum"};
  return r;
}

}  // namespace

Parser::Parser(const std::string& s, const std::string& name, int line0) : src(s), fileName(name), line_(line0) {
  if (src.size() > 1 && src[0] == '#' && src[1] == '!') while (pos_ < (int)src.size() && src[pos_] != '\n') pos_++;
  next();
}

void Parser::fail(const std::string& m) { throw SyntaxErr{m, tok.line}; }
FuncNode* Parser::newFn() { FuncNode* f = new FuncNode(); f->file = atom(fileName); funcCounter_++; if (curFn) curFn->hasInner = true; return f; }
Node* Parser::mk(NK k) { Node* n = new Node(); n->k = k; n->line = tok.line; return n; }

void Parser::skipWs() {
  for (;;) {
    if (pos_ >= (int)src.size()) return;
    unsigned char c = src[pos_];
    if (c == '\n') { line_++; tok.nl = true; pos_++; }
    else if (c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f') pos_++;
    else if (c == 0xC2 && pos_ + 1 < (int)src.size() && (unsigned char)src[pos_ + 1] == 0xA0) pos_ += 2;
    else if (c == 0xEF && pos_ + 2 < (int)src.size() && (unsigned char)src[pos_ + 1] == 0xBB && (unsigned char)src[pos_ + 2] == 0xBF) pos_ += 3;
    else if (c == '/' && pos_ + 1 < (int)src.size() && src[pos_ + 1] == '/') { while (pos_ < (int)src.size() && src[pos_] != '\n') pos_++; }
    else if (c == '/' && pos_ + 1 < (int)src.size() && src[pos_ + 1] == '*') {
      pos_ += 2;
      while (pos_ + 1 < (int)src.size() && !(src[pos_] == '*' && src[pos_ + 1] == '/')) { if (src[pos_] == '\n') { line_++; tok.nl = true; } pos_++; }
      pos_ += 2;
    } else return;
  }
}

static bool readEscape(const std::string& s, int& p, std::string& out, bool& badOctal) {
  // s[p] is the char after the backslash
  char c = s[p++];
  switch (c) {
    case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': out += '\r'; break;
    case 'b': out += '\b'; break; case 'f': out += '\f'; break; case 'v': out += '\v'; break;
    case '0': out += '\0'; break;
    case '\r': if (p < (int)s.size() && s[p] == '\n') p++; break;
    case '\n': break;
    case 'x': {
      int h1 = p < (int)s.size() ? hexv(s[p]) : -1, h2 = p + 1 < (int)s.size() ? hexv(s[p + 1]) : -1;
      if (h1 < 0 || h2 < 0) return false;
      appendUtf8(out, h1 * 16 + h2); p += 2; break;
    }
    case 'u': {
      uint32_t cp = 0;
      if (p < (int)s.size() && s[p] == '{') {
        p++;
        while (p < (int)s.size() && s[p] != '}') { int h = hexv(s[p]); if (h < 0) return false; cp = cp * 16 + h; p++; }
        p++;
      } else {
        for (int i = 0; i < 4; i++) { int h = p < (int)s.size() ? hexv(s[p]) : -1; if (h < 0) return false; cp = cp * 16 + h; p++; }
        if (cp >= 0xD800 && cp < 0xDC00 && p + 5 < (int)s.size() && s[p] == '\\' && s[p + 1] == 'u') {
          uint32_t lo = 0; bool ok = true;
          for (int i = 0; i < 4; i++) { int h = hexv(s[p + 2 + i]); if (h < 0) { ok = false; break; } lo = lo * 16 + h; }
          if (ok && lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
        }
      }
      appendUtf8(out, cp); break;
    }
    default: out += c;
  }
  (void)badOctal;
  return true;
}

void Parser::lexToken(Token& t) {
  t.nl = false; t.escaped = false;
  skipWs();
  t.line = line_; t.pos = pos_; t.text.clear(); t.cooked.clear(); t.exprs.clear(); t.exprLines.clear();
  if (pos_ >= (int)src.size()) { t.t = Token::End; t.end = pos_; return; }
  unsigned char c = src[pos_];
  const int n = (int)src.size();
  if (idStart(c) || c == '\\') {
    std::string id;
    while (pos_ < n) {
      unsigned char d = src[pos_];
      if (idPart(d)) { id += (char)d; pos_++; }
      else if (d == '\\' && pos_ + 1 < n && src[pos_ + 1] == 'u') { pos_++; bool b = false; int p = pos_; readEscape(src, p, id, b); pos_ = p; t.escaped = true; }
      else break;
    }
    t.t = Token::Ident; t.text = id; t.end = pos_; return;
  }
  if (c == '#' && pos_ + 1 < n && idStart(src[pos_ + 1])) {
    int s = pos_++;
    while (pos_ < n && idPart(src[pos_])) pos_++;
    t.t = Token::Private; t.text = src.substr(s, pos_ - s); t.end = pos_; return;
  }
  if (std::isdigit(c) || (c == '.' && pos_ + 1 < n && std::isdigit((unsigned char)src[pos_ + 1]))) {
    t.t = Token::Num;
    if (c == '0' && pos_ + 1 < n && (src[pos_ + 1] == 'x' || src[pos_ + 1] == 'X' || src[pos_ + 1] == 'o' || src[pos_ + 1] == 'O' || src[pos_ + 1] == 'b' || src[pos_ + 1] == 'B')) {
      int base = (src[pos_ + 1] | 32) == 'x' ? 16 : (src[pos_ + 1] | 32) == 'o' ? 8 : 2;
      pos_ += 2; double v = 0;
      while (pos_ < n && (hexv(src[pos_]) >= 0 || src[pos_] == '_')) { if (src[pos_] != '_') { int h = hexv(src[pos_]); if (h >= base) break; v = v * base + h; } pos_++; }
      t.num = v;
    } else {
      std::string num;
      while (pos_ < n && (std::isdigit((unsigned char)src[pos_]) || src[pos_] == '_')) { if (src[pos_] != '_') num += src[pos_]; pos_++; }
      if (pos_ < n && src[pos_] == '.') { num += '.'; pos_++; while (pos_ < n && (std::isdigit((unsigned char)src[pos_]) || src[pos_] == '_')) { if (src[pos_] != '_') num += src[pos_]; pos_++; } }
      if (pos_ < n && (src[pos_] == 'e' || src[pos_] == 'E')) {
        int save = pos_; std::string ex = "e"; pos_++;
        if (pos_ < n && (src[pos_] == '+' || src[pos_] == '-')) ex += src[pos_++];
        if (pos_ < n && std::isdigit((unsigned char)src[pos_])) { while (pos_ < n && std::isdigit((unsigned char)src[pos_])) ex += src[pos_++]; num += ex; }
        else pos_ = save;
      }
      t.num = std::strtod(num.c_str(), nullptr);
    }
    if (pos_ < n && src[pos_] == 'n') pos_++;   // BigInt literal: treated as a number
    t.end = pos_; return;
  }
  if (c == '"' || c == '\'') {
    pos_++; std::string out;
    while (pos_ < n && src[pos_] != (char)c) {
      if (src[pos_] == '\n') fail("Unterminated string");
      if (src[pos_] == '\\') { pos_++; if (pos_ >= n) break; if (src[pos_] == '\n') line_++; bool b = false; int p = pos_; if (!readEscape(src, p, out, b)) fail("Invalid escape sequence"); pos_ = p; }
      else out += src[pos_++];
    }
    if (pos_ >= n) fail("Unterminated string");
    pos_++; t.t = Token::Str; t.text = out; t.end = pos_; return;
  }
  if (c == '`') {
    pos_++; std::string cur;
    t.t = Token::Template;
    for (;;) {
      if (pos_ >= n) fail("Unterminated template literal");
      char d = src[pos_];
      if (d == '`') { pos_++; t.cooked.push_back(cur); break; }
      if (d == '\\') { pos_++; if (src[pos_] == '\n') line_++; bool b = false; int p = pos_; if (!readEscape(src, p, cur, b)) fail("Invalid escape sequence"); pos_ = p; continue; }
      if (d == '$' && pos_ + 1 < n && src[pos_ + 1] == '{') {
        pos_ += 2; t.cooked.push_back(cur); cur.clear();
        int depth = 1, start = pos_; t.exprLines.push_back(line_);
        while (pos_ < n && depth > 0) {
          char e = src[pos_];
          if (e == '{') depth++;
          else if (e == '}') { depth--; if (depth == 0) break; }
          else if (e == '\n') line_++;
          else if (e == '"' || e == '\'') { pos_++; while (pos_ < n && src[pos_] != e) { if (src[pos_] == '\\') pos_++; pos_++; } }
          else if (e == '`') {   // nested template: skip it (recursively balanced)
            int dd = 0; pos_++;
            while (pos_ < n) {
              if (src[pos_] == '\\') pos_ += 2;
              else if (src[pos_] == '`' && dd == 0) break;
              else { if (src[pos_] == '$' && pos_ + 1 < n && src[pos_ + 1] == '{') { dd++; pos_++; } else if (src[pos_] == '}' && dd > 0) dd--; pos_++; }
            }
          }
          pos_++;
        }
        t.exprs.push_back(src.substr(start, pos_ - start));
        pos_++;
        continue;
      }
      if (d == '\n') line_++;
      cur += d; pos_++;
    }
    t.end = pos_; return;
  }
  // punctuators
  t.t = Token::Punct;
  for (int i = 0; kPunct[i]; i++) {
    size_t l = std::strlen(kPunct[i]);
    if (src.compare(pos_, l, kPunct[i]) == 0) {
      if (l == 2 && kPunct[i][0] == '?' && kPunct[i][1] == '.' && pos_ + 2 < n && std::isdigit((unsigned char)src[pos_ + 2])) continue;
      t.text = kPunct[i]; pos_ += (int)l; t.end = pos_; return;
    }
  }
  t.text = std::string(1, (char)c); pos_++; t.end = pos_;
}

void Parser::next() { lexToken(tok); }

Token Parser::peek() { State s = save(); next(); Token t = tok; restore(s); return t; }

void Parser::expectP(const char* p) {
  if (!isP(p)) fail(std::string("Expected '") + p + "' but found '" + (tok.t == Token::End ? "end of input" : tok.text) + "'");
  next();
}

const std::string* Parser::ident() {
  if (tok.t != Token::Ident) fail("Expected identifier");
  const std::string* a = atom(tok.text);
  next();
  return a;
}

bool Parser::consumeSemi() {
  if (isP(";")) { next(); return true; }
  if (isP("}") || tok.t == Token::End || tok.nl) return true;
  fail("Unexpected token '" + tok.text + "'");
}

void Parser::rescanRegex() {
  pos_ = tok.pos + 1;
  const int n = (int)src.size();
  bool inClass = false; std::string body;
  for (;;) {
    if (pos_ >= n || src[pos_] == '\n') fail("Unterminated regular expression");
    char c = src[pos_];
    if (c == '\\') { body += c; body += src[pos_ + 1]; pos_ += 2; continue; }
    if (c == '[') inClass = true; else if (c == ']') inClass = false;
    else if (c == '/' && !inClass) break;
    body += c; pos_++;
  }
  pos_++;
  std::string flags;
  while (pos_ < n && idPart(src[pos_])) flags += src[pos_++];
  tok.t = Token::Regex; tok.text = body; tok.cooked.assign(1, flags); tok.end = pos_;
}

// ---------------------------------------------------------------- declarations helpers
void Parser::declareVar(const std::string* n) {
  if (!curFn) return;
  for (auto* v : curFn->varNames) if (v == n) return;
  curFn->varNames.push_back(n);
}
void Parser::declareLex(const std::string* name, bool isConst) {
  if (blockStack_.empty()) return;
  Node* b = blockStack_.back();
  for (size_t i = 0; i < b->lex.size(); i++) if (b->lex[i] == name) { b->lexConst[i] = isConst; return; }
  b->lex.push_back(name); b->lexConst.push_back(isConst);
}
void Parser::collectPatNames(Node* p, std::vector<const std::string*>& out) {
  if (!p) return;
  switch (p->k) {
    case NK::Ident: out.push_back(p->name); break;
    case NK::PatDefault: collectPatNames(p->a, out); break;
    case NK::PatRest: collectPatNames(p->a, out); break;
    case NK::PatArray: for (auto* e : p->list) collectPatNames(e, out); break;
    case NK::PatObject: for (auto* e : p->list) collectPatNames(e->b, out); break;   // e = Prop node
    default: break;
  }
}

// binding patterns (declarations, params)
Node* Parser::parseBindingTarget() {
  if (isP("[")) {
    Node* n = mk(NK::PatArray); next();
    while (!isP("]")) {
      if (isP(",")) { next(); n->list.push_back(nullptr); continue; }
      if (isP("...")) { next(); Node* r = mk(NK::PatRest); r->a = parseBindingTarget(); n->list.push_back(r); }
      else {
        Node* t = parseBindingTarget();
        if (isP("=")) { next(); Node* d = mk(NK::PatDefault); d->a = t; d->b = parseAssign(); t = d; }
        n->list.push_back(t);
      }
      if (!isP("]")) expectP(",");
    }
    next(); return n;
  }
  if (isP("{")) {
    Node* n = mk(NK::PatObject); next();
    while (!isP("}")) {
      Node* p = mk(NK::Prop);
      if (isP("...")) { next(); p->sub = 5; p->b = parseBindingTarget(); n->list.push_back(p); if (!isP("}")) expectP(","); continue; }
      if (isP("[")) { next(); p->flag = true; p->a = parseAssign(); expectP("]"); }
      else if (tok.t == Token::Str || tok.t == Token::Num) { p->name = atom(tok.t == Token::Str ? tok.text : Interp::numToString(tok.num)); next(); }
      else { if (tok.t != Token::Ident) fail("Unexpected token in pattern"); p->name = atom(tok.text); next(); }
      if (isP(":")) { next(); p->b = parseBindingTarget(); }
      else {
        Node* id = mk(NK::Ident); id->name = p->name; p->b = id;
        p->flag2 = true;
      }
      if (isP("=")) { next(); Node* d = mk(NK::PatDefault); d->a = p->b; d->b = parseAssign(); p->b = d; }
      n->list.push_back(p);
      if (!isP("}")) expectP(",");
    }
    next(); return n;
  }
  Node* id = mk(NK::Ident); id->name = ident(); return id;
}

// expression -> assignment pattern
Node* Parser::toPattern(Node* n) {
  switch (n->k) {
    case NK::Ident: case NK::Member: return n;
    case NK::Array: {
      Node* p = new Node(*n); p->k = NK::PatArray;
      for (auto& e : p->list) {
        if (!e || e->k == NK::Hole) { e = nullptr; continue; }
        if (e->k == NK::Spread) { Node* r = new Node(*e); r->k = NK::PatRest; r->a = toPattern(e->a); e = r; }
        else e = toPattern(e);
      }
      return p;
    }
    case NK::Object: {
      Node* p = new Node(*n); p->k = NK::PatObject;
      for (auto& e : p->list) {
        Node* q = new Node(*e);
        if (q->sub == 5) q->b = toPattern(q->b); else q->b = toPattern(q->b);
        e = q;
      }
      return p;
    }
    case NK::Assign:
      if (n->op == OP_ASSIGN) { Node* d = new Node(*n); d->k = NK::PatDefault; d->a = toPattern(n->a); d->b = n->b; return d; }
      break;
    case NK::PatArray: case NK::PatObject: case NK::PatDefault: return n;
    default: break;
  }
  fail("Invalid assignment target");
}

// ---------------------------------------------------------------- functions
void Parser::parseFuncParams(FuncNode* fn) {
  expectP("(");
  while (!isP(")")) {
    Node* p;
    if (isP("...")) { next(); p = mk(NK::PatRest); p->a = parseBindingTarget(); fn->simpleParams = false; }
    else {
      p = parseBindingTarget();
      if (p->k != NK::Ident) fn->simpleParams = false;
      if (isP("=")) { next(); Node* d = mk(NK::PatDefault); d->a = p; d->b = parseAssign(); p = d; fn->simpleParams = false; }
    }
    fn->params.push_back(p);
    if (!isP(")")) expectP(",");
  }
  next();
  fn->length = 0;
  for (auto* p : fn->params) { if (p->k == NK::PatDefault || p->k == NK::PatRest) break; fn->length++; }
}

void Parser::parseFuncBody(FuncNode* fn) {
  // current token is '{'
  expectP("{");
  Node* b = mk(NK::Block);
  blockStack_.push_back(b);
  while (!isP("}")) { if (tok.t == Token::End) fail("Unexpected end of input"); b->list.push_back(parseStatement()); }
  blockStack_.pop_back();
  next();
  fn->body = b;
}

// parses "(params) { body }" with curFn switched to a fresh FuncNode
FuncNode* Parser::parseFuncCommon(const std::string* name, bool arrow, int startPos) {
  FuncNode* fn = newFn();
  fn->name = name; fn->arrow = arrow; fn->line = tok.line;
  FuncNode* saved = curFn; curFn = fn;
  std::vector<Node*> savedStack; savedStack.swap(blockStack_);
  parseFuncParams(fn);
  parseFuncBody(fn);
  blockStack_.swap(savedStack);
  curFn = saved;
  fn->src = src.substr(startPos, tok.pos > startPos ? (size_t)(std::max(startPos, pos_ - (int)tok.text.size() - 0)) - startPos : 0);
  return fn;
}

FuncNode* Parser::parseFunctionRest(const std::string* name, int startPos) {
  FuncNode* fn = parseFuncCommon(name, false, startPos);
  fn->src = src.substr(startPos, std::max(0, tok.pos - startPos));
  return fn;
}

Node* Parser::parseFunction(bool decl) {
  int start = tok.pos;
  next();   // 'function'
  if (isP("*")) fail("Generators are not supported");
  const std::string* name = nullptr;
  if (tok.t == Token::Ident && !isP("(")) name = ident();
  else if (decl) fail("Function name expected");
  Node* n = mk(decl ? NK::FuncDecl : NK::Func);
  FuncNode* fn = parseFuncCommon(name, false, start);
  fn->src = src.substr(start, std::max(0, tok.pos - start));
  n->fn = fn; n->name = name;
  return n;
}

Node* Parser::parseArrowFrom(std::vector<Node*> params, int startPos, int line) {
  // at '=>'
  expectP("=>");
  FuncNode* fn = newFn();
  fn->arrow = true; fn->line = line; fn->params = params;
  for (auto* p : params) { if (p->k != NK::Ident) fn->simpleParams = false; }
  for (auto* p : params) { if (p->k == NK::PatDefault || p->k == NK::PatRest) break; fn->length++; }
  FuncNode* saved = curFn; curFn = fn;
  std::vector<Node*> savedStack; savedStack.swap(blockStack_);
  if (isP("{")) { parseFuncBody(fn); }
  else { fn->exprBody = true; fn->body = parseAssign(); }
  blockStack_.swap(savedStack);
  curFn = saved;
  // arrows inherit `arguments` from the enclosing function
  if (fn->usesArgs && curFn) curFn->usesArgs = true;
  fn->src = src.substr(startPos, std::max(0, tok.pos - startPos));
  Node* n = mk(NK::Func); n->fn = fn; n->line = line; return n;
}

bool Parser::arrowAhead() {
  // tok is '(' : find the matching ')' and check for '=>'
  int p = tok.pos, depth = 0; const int n = (int)src.size();
  for (; p < n; p++) {
    char c = src[p];
    if (c == '(' || c == '[' || c == '{') depth++;
    else if (c == ')' || c == ']' || c == '}') { depth--; if (depth == 0) { p++; break; } }
    else if (c == '"' || c == '\'') { char q = c; p++; while (p < n && src[p] != q) { if (src[p] == '\\') p++; p++; } }
    else if (c == '`') { p++; int dd = 0; while (p < n) { if (src[p] == '\\') p++; else if (src[p] == '`' && dd == 0) break; else if (src[p] == '$' && p + 1 < n && src[p + 1] == '{') { dd++; p++; } else if (src[p] == '}' && dd > 0) dd--; p++; } }
    else if (c == '/' && p + 1 < n && src[p + 1] == '/') { while (p < n && src[p] != '\n') p++; }
    else if (c == '/' && p + 1 < n && src[p + 1] == '*') { p += 2; while (p + 1 < n && !(src[p] == '*' && src[p + 1] == '/')) p++; p++; }
  }
  while (p < n && (src[p] == ' ' || src[p] == '\t' || src[p] == '\r' || src[p] == '\n')) p++;
  return p + 1 < n && src[p] == '=' && src[p + 1] == '>';
}

// ---------------------------------------------------------------- expressions
Node* Parser::parseTemplate() {
  Node* n = mk(NK::Template);
  n->list.clear();
  Token t = tok;
  next();
  for (size_t i = 0; i < t.cooked.size(); i++) {
    Node* s = mk(NK::Str); s->str = t.cooked[i]; n->list.push_back(s);
    if (i < t.exprs.size()) {
      Parser sub(t.exprs[i], fileName, t.exprLines[i]);
      sub.curFn = curFn; sub.blockStack_ = blockStack_; sub.primaryHook = primaryHook;
      Node* e = sub.parseExpr();
      if (sub.tok.t != Token::End) sub.fail("Unexpected token in template expression");
      n->list.push_back(e);
    }
  }
  return n;
}

Node* Parser::parseArrayLit() {
  Node* n = mk(NK::Array); next();
  while (!isP("]")) {
    if (isP(",")) { next(); n->list.push_back(mk(NK::Hole)); continue; }
    if (isP("...")) { Node* s = mk(NK::Spread); next(); s->a = parseAssign(); n->list.push_back(s); }
    else n->list.push_back(parseAssign());
    if (!isP("]")) expectP(",");
  }
  next(); return n;
}

Node* Parser::parseObjectLit() {
  Node* n = mk(NK::Object); next();
  while (!isP("}")) {
    Node* p = mk(NK::Prop);
    if (isP("...")) { next(); p->sub = 5; p->b = parseAssign(); n->list.push_back(p); if (!isP("}")) expectP(","); continue; }
    int start = tok.pos;
    bool isGet = false, isSet = false;
    if ((isKw("get") || isKw("set"))) {
      Token nx = peek();
      if (!(nx.t == Token::Punct && (nx.text == "," || nx.text == ":" || nx.text == "(" || nx.text == "}" || nx.text == "="))) { isGet = isKw("get"); isSet = !isGet; next(); }
    }
    if (isP("[")) { next(); p->flag = true; p->a = parseAssign(); expectP("]"); }
    else if (tok.t == Token::Str) { p->name = atom(tok.text); next(); }
    else if (tok.t == Token::Num) { p->name = atom(Interp::numToString(tok.num)); next(); }
    else if (tok.t == Token::Ident || tok.t == Token::Private) { p->name = atom(tok.text); }
    else fail("Unexpected token '" + tok.text + "' in object literal");
    bool wasIdent = tok.t == Token::Ident;
    if (!p->flag && (tok.t == Token::Ident || tok.t == Token::Private)) next();
    if (isGet || isSet || isP("(")) {
      p->sub = isGet ? 1 : isSet ? 2 : 3;
      FuncNode* fn = parseFuncCommon(p->name, false, start);
      fn->src = src.substr(start, std::max(0, tok.pos - start)); fn->isMethod = true; fn->isGetter = isGet; fn->isSetter = isSet;
      Node* f = mk(NK::Func); f->fn = fn; p->b = f;
    } else if (isP(":")) {
      next(); p->b = parseAssign();
    } else if (wasIdent && !p->flag) {   // shorthand
      Node* id = mk(NK::Ident); id->name = p->name; p->b = id; p->flag2 = true;
      if (id->name == atom("arguments") && curFn) curFn->usesArgs = true;
      if (isP("=")) { next(); Node* a = mk(NK::Assign); a->op = OP_ASSIGN; a->a = id; a->b = parseAssign(); p->b = a; }
    } else fail("Unexpected token '" + tok.text + "' in object literal");
    n->list.push_back(p);
    if (!isP("}")) expectP(",");
  }
  next(); return n;
}

Node* Parser::parseClass(bool decl) {
  int start = tok.pos;
  next();   // 'class'
  noteClosure();
  Node* n = mk(decl ? NK::ClassDecl : NK::Class);
  if (tok.t == Token::Ident && !isKw("extends")) n->name = ident();
  else if (decl) fail("Class name expected");
  if (isKw("extends")) { next(); n->a = parseUnary(); }
  expectP("{");
  while (!isP("}")) {
    if (isP(";")) { next(); continue; }
    Node* p = mk(NK::Prop);
    int mstart = tok.pos;
    if (isKw("static")) {
      Token nx = peek();
      if (!(nx.t == Token::Punct && (nx.text == "(" || nx.text == "=" || nx.text == ";" || nx.text == "}"))) { p->flag = true; next(); }
    }
    if (p->flag && isP("{")) {   // static block
      Node* fnode = mk(NK::Func); FuncNode* fn = newFn(); fn->isMethod = true;
      FuncNode* saved = curFn; curFn = fn; std::vector<Node*> ss; ss.swap(blockStack_);
      parseFuncBody(fn); blockStack_.swap(ss); curFn = saved;
      fnode->fn = fn; p->sub = 6; p->b = fnode; n->list.push_back(p); continue;
    }
    bool isGet = false, isSet = false;
    if (isKw("get") || isKw("set")) {
      Token nx = peek();
      if (!(nx.t == Token::Punct && (nx.text == "(" || nx.text == "=" || nx.text == ";" || nx.text == "}"))) { isGet = isKw("get"); isSet = !isGet; next(); }
    }
    if (isP("*")) fail("Generators are not supported");
    if (isP("[")) { next(); p->flag2 = true; p->a = parseAssign(); expectP("]"); }
    else if (tok.t == Token::Str) { p->name = atom(tok.text); next(); }
    else if (tok.t == Token::Num) { p->name = atom(Interp::numToString(tok.num)); next(); }
    else if (tok.t == Token::Ident || tok.t == Token::Private) { p->name = atom(tok.text); next(); }
    else fail("Unexpected token '" + tok.text + "' in class body");
    if (isP("(")) {
      bool ctor = !p->flag && !p->flag2 && p->name && *p->name == "constructor" && !isGet && !isSet;
      FuncNode* fn = parseFuncCommon(p->name, false, mstart);
      fn->src = src.substr(mstart, std::max(0, tok.pos - mstart));
      fn->isMethod = true; fn->isGetter = isGet; fn->isSetter = isSet; fn->isCtor = ctor;
      Node* f = mk(NK::Func); f->fn = fn; p->b = f;
      if (ctor) { n->d = f; continue; }
      p->sub = isGet ? 1 : isSet ? 2 : 3;
    } else {   // field
      p->sub = 4;
      if (isP("=")) {
        next();
        FuncNode* fn = newFn(); fn->isMethod = true; fn->arrow = false; fn->exprBody = true;
        FuncNode* saved = curFn; curFn = fn; std::vector<Node*> ss; ss.swap(blockStack_);
        fn->body = parseAssign();
        blockStack_.swap(ss); curFn = saved;
        Node* f = mk(NK::Func); f->fn = fn; p->b = f;
      }
      consumeSemi();
    }
    n->list.push_back(p);
  }
  next();
  n->str = src.substr(start, std::max(0, tok.pos - start));
  return n;
}

Node* Parser::parsePrimary() {
  switch (tok.t) {
    case Token::Num: { Node* n = mk(NK::Num); n->num = tok.num; next(); return n; }
    case Token::Str: { Node* n = mk(NK::Str); n->str = tok.text; next(); return n; }
    case Token::Template: return parseTemplate();
    case Token::Private: { Node* n = mk(NK::Str); n->str = tok.text; next(); return n; }   // `#x in obj`
    case Token::Punct: {
      if (isP("(")) {
        int line = tok.line, start = tok.pos;
        if (arrowAhead()) {
          next();
          std::vector<Node*> params; FuncNode tmp;
          // parse params with the shared routine by rewinding one token
          State s = save(); (void)s;
          while (!isP(")")) {
            Node* p;
            if (isP("...")) { next(); p = mk(NK::PatRest); p->a = parseBindingTarget(); }
            else {
              p = parseBindingTarget();
              if (isP("=")) { next(); Node* d = mk(NK::PatDefault); d->a = p; d->b = parseAssign(); p = d; }
            }
            params.push_back(p);
            if (!isP(")")) expectP(",");
          }
          next();
          return parseArrowFrom(params, start, line);
        }
        next();
        Node* e = parseExpr();
        expectP(")");
        Node* p = mk(NK::Paren); p->a = e; return p;
      }
      if (isP("[")) return parseArrayLit();
      if (isP("{")) return parseObjectLit();
      if (isP("/") || isP("/=")) {
        rescanRegex();
        Node* n = mk(NK::Regex); n->str = tok.text; n->str2 = tok.cooked[0]; next(); return n;
      }
      fail("Unexpected token '" + tok.text + "'");
    }
    case Token::Ident: break;
    case Token::End: fail("Unexpected end of input");
    default: fail("Unexpected token");
  }
  // identifiers & keywords
  const std::string& t = tok.text;
  if (!tok.escaped) {
    if (primaryHook) { if (Node* h = primaryHook(*this)) return h; }
    if (t == "function") return parseFunction(false);
    if (t == "class") return parseClass(false);
    if (t == "this") { Node* n = mk(NK::This); next(); return n; }
    if (t == "null") { Node* n = mk(NK::Null); next(); return n; }
    if (t == "undefined") { Node* n = mk(NK::Undef); next(); return n; }
    if (t == "true") { Node* n = mk(NK::True); next(); return n; }
    if (t == "false") { Node* n = mk(NK::False); next(); return n; }
    if (t == "super") { Node* n = mk(NK::Super); next(); return n; }
    if (t == "new") {
      Node* n = mk(NK::New); next();
      if (isP(".")) { next(); if (!isKw("target")) fail("Expected new.target"); next(); n->k = NK::NewTarget; return n; }
      Node* callee = parsePrimary();
      for (;;) {   // member chain without calls
        if (isP(".")) { next(); Node* m = mk(NK::Member); m->a = callee; if (tok.t != Token::Ident && tok.t != Token::Private) fail("Expected property name"); m->name = atom(tok.text); next(); callee = m; }
        else if (isP("[")) { next(); Node* m = mk(NK::Member); m->a = callee; m->flag2 = false; m->b = parseExpr(); m->op = 1; expectP("]"); callee = m; }
        else break;
      }
      n->a = callee;
      if (isP("(")) {
        next();
        while (!isP(")")) {
          if (isP("...")) { Node* s = mk(NK::Spread); next(); s->a = parseAssign(); n->list.push_back(s); } else n->list.push_back(parseAssign());
          if (!isP(")")) expectP(",");
        }
        next();
      }
      return n;
    }
    if (t == "async") { Token nx = peek(); if (!nx.nl && nx.t == Token::Ident && nx.text == "function") fail("async functions are not supported"); }
    if (reserved().count(t)) fail("Unexpected token '" + t + "'");
  }
  Node* id = mk(NK::Ident); id->name = atom(t);
  int line = tok.line, start = tok.pos;
  if (*id->name == "arguments" && curFn) curFn->usesArgs = true;
  next();
  if (isP("=>") && !tok.nl) return parseArrowFrom({id}, start, line);
  return id;
}

Node* Parser::parseCallTail(Node* e) {
  bool anyOpt = false;
  for (;;) {
    if (isP(".")) {
      next(); Node* m = mk(NK::Member); m->a = e;
      if (tok.t != Token::Ident && tok.t != Token::Private) fail("Expected property name");
      m->name = atom(tok.text); next(); e = m;
    } else if (isP("?.")) {
      next(); anyOpt = true;
      if (isP("(")) {
        Node* c = mk(NK::Call); c->a = e; c->flag = true; next();
        while (!isP(")")) { if (isP("...")) { Node* s = mk(NK::Spread); next(); s->a = parseAssign(); c->list.push_back(s); } else c->list.push_back(parseAssign()); if (!isP(")")) expectP(","); }
        next(); e = c;
      } else if (isP("[")) {
        next(); Node* m = mk(NK::Member); m->a = e; m->flag = true; m->op = 1; m->b = parseExpr(); expectP("]"); e = m;
      } else {
        Node* m = mk(NK::Member); m->a = e; m->flag = true;
        if (tok.t != Token::Ident && tok.t != Token::Private) fail("Expected property name");
        m->name = atom(tok.text); next(); e = m;
      }
    } else if (isP("[")) {
      next(); Node* m = mk(NK::Member); m->a = e; m->op = 1; m->b = parseExpr(); expectP("]"); e = m;
    } else if (isP("(")) {
      Node* c = mk(NK::Call); c->a = e; next();
      while (!isP(")")) { if (isP("...")) { Node* s = mk(NK::Spread); next(); s->a = parseAssign(); c->list.push_back(s); } else c->list.push_back(parseAssign()); if (!isP(")")) expectP(","); }
      next(); e = c;
    } else if (tok.t == Token::Template) {
      Node* t = mk(NK::Tagged); t->a = e; Node* tpl = parseTemplate(); t->b = tpl; e = t;
    } else break;
  }
  if (anyOpt) e->flag2 = true;   // chain root: resets short-circuit state
  return e;
}

Node* Parser::parsePostfix() {
  Node* e = parseCallTail(parsePrimary());
  if ((isP("++") || isP("--")) && !tok.nl) {
    Node* u = mk(NK::Update); u->op = isP("++") ? OP_INC : OP_DEC; u->flag = false; u->a = e; next(); return u;
  }
  return e;
}

Node* Parser::parseUnary() {
  if (tok.t == Token::Punct) {
    uint8_t op = 0;
    if (isP("!")) op = OP_NOT; else if (isP("~")) op = OP_BNOT; else if (isP("-")) op = OP_NEG; else if (isP("+")) op = OP_POS;
    if (op) { Node* u = mk(NK::Unary); u->op = op; next(); u->a = parseUnary(); return u; }
    if (isP("++") || isP("--")) { Node* u = mk(NK::Update); u->op = isP("++") ? OP_INC : OP_DEC; u->flag = true; next(); u->a = parseUnary(); return u; }
  } else if (tok.t == Token::Ident && !tok.escaped) {
    uint8_t op = 0;
    if (tok.text == "typeof") op = OP_TYPEOF; else if (tok.text == "void") op = OP_VOID; else if (tok.text == "delete") op = OP_DELETE;
    if (op) { Node* u = mk(NK::Unary); u->op = op; next(); u->a = parseUnary(); return u; }
    if (tok.text == "await") fail("await is not supported");
  }
  return parsePostfix();
}

static int binPrec(const Token& t, bool noIn, uint8_t& op, bool& right) {
  right = false;
  if (t.t == Token::Ident && !t.escaped) {
    if (t.text == "instanceof") { op = OP_INSTANCEOF; return 8; }
    if (t.text == "in" && !noIn) { op = OP_IN; return 8; }
    return -1;
  }
  if (t.t != Token::Punct) return -1;
  const std::string& s = t.text;
  switch (s[0]) {
    case '?': if (s == "??") { op = OP_NULLISH; return 1; } return -1;
    case '|': if (s == "||") { op = OP_LOR; return 2; } if (s == "|") { op = OP_OR; return 4; } return -1;
    case '&': if (s == "&&") { op = OP_LAND; return 3; } if (s == "&") { op = OP_AND; return 6; } return -1;
    case '^': if (s == "^") { op = OP_XOR; return 5; } return -1;
    case '=': if (s == "==") { op = OP_EQ; return 7; } if (s == "===") { op = OP_SEQ; return 7; } return -1;
    case '!': if (s == "!=") { op = OP_NE; return 7; } if (s == "!==") { op = OP_SNE; return 7; } return -1;
    case '<': if (s == "<") { op = OP_LT; return 8; } if (s == "<=") { op = OP_LE; return 8; } if (s == "<<") { op = OP_SHL; return 9; } return -1;
    case '>': if (s == ">") { op = OP_GT; return 8; } if (s == ">=") { op = OP_GE; return 8; } if (s == ">>") { op = OP_SHR; return 9; } if (s == ">>>") { op = OP_USHR; return 9; } return -1;
    case '+': if (s == "+") { op = OP_ADD; return 10; } return -1;
    case '-': if (s == "-") { op = OP_SUB; return 10; } return -1;
    case '*': if (s == "*") { op = OP_MUL; return 11; } if (s == "**") { op = OP_EXP; right = true; return 12; } return -1;
    case '/': if (s == "/") { op = OP_DIV; return 11; } return -1;
    case '%': if (s == "%") { op = OP_MOD; return 11; } return -1;
  }
  return -1;
}

static bool noInFlag = false;

Node* Parser::parseBinary(int minPrec) {
  Node* left = parseUnary();
  for (;;) {
    uint8_t op; bool right;
    int prec = binPrec(tok, noInFlag, op, right);
    if (prec < 0 || prec < minPrec) return left;
    Node* n = mk(op == OP_LAND || op == OP_LOR || op == OP_NULLISH ? NK::Logical : NK::Binary);
    n->op = op; next();
    n->a = left;
    n->b = parseBinary(right ? prec : prec + 1);
    left = n;
  }
}

Node* Parser::parseAssign() {
  int start = tok.pos;
  Node* left = parseBinary(1);
  if (isP("?")) {
    Node* c = mk(NK::Cond); next(); c->a = left;
    bool saved = noInFlag; noInFlag = false;
    c->b = parseAssign(); noInFlag = saved;
    expectP(":"); c->c = parseAssign(); return c;
  }
  (void)start;
  if (tok.t == Token::Punct) {
    const std::string& s = tok.text;
    uint8_t op = 0;
    if (s == "=") op = OP_ASSIGN;
    else if (s.size() >= 2 && s.back() == '=' && s != "==" && s != "===" && s != "!=" && s != "!==" && s != "<=" && s != ">=" && s != "=>") {
      std::string b = s.substr(0, s.size() - 1);
      static const std::pair<const char*, uint8_t> m[] = {{"+", OP_ADD}, {"-", OP_SUB}, {"*", OP_MUL}, {"/", OP_DIV}, {"%", OP_MOD}, {"**", OP_EXP},
        {"<<", OP_SHL}, {">>", OP_SHR}, {">>>", OP_USHR}, {"&", OP_AND}, {"|", OP_OR}, {"^", OP_XOR}, {"&&", OP_LAND}, {"||", OP_LOR}, {"??", OP_NULLISH}};
      for (auto& e : m) if (b == e.first) op = e.second;
    }
    if (op) {
      Node* n = mk(NK::Assign); n->op = op; next();
      n->sub = 0;
      if (s == "=" || true) {}
      n->a = (op == OP_ASSIGN && (left->k == NK::Array || left->k == NK::Object)) ? toPattern(left) : left;
      if (n->a->k == NK::Paren) n->a = n->a->a;
      if (n->a->k != NK::Ident && n->a->k != NK::Member && n->a->k != NK::PatArray && n->a->k != NK::PatObject) fail("Invalid assignment target");
      n->b = parseAssign();
      return n;
    }
  }
  return left;
}

Node* Parser::parseExpr() {
  Node* e = parseAssign();
  if (isP(",")) {
    Node* s = mk(NK::Seq); s->list.push_back(e);
    while (eatP(",")) s->list.push_back(parseAssign());
    return s;
  }
  return e;
}

// ---------------------------------------------------------------- statements
Node* Parser::parseVar(bool inFor) {
  Node* n = mk(NK::Var);
  n->sub = isKw("var") ? 0 : isKw("let") ? 1 : 2;
  next();
  for (;;) {
    Node* target = parseBindingTarget();
    Node* d = mk(NK::Var); d->a = target;
    std::vector<const std::string*> names; collectPatNames(target, names);
    for (auto* nm : names) { if (n->sub == 0) declareVar(nm); else declareLex(nm, n->sub == 2); }
    if (isP("=")) { next(); bool sv = noInFlag; noInFlag = inFor; d->b = parseAssign(); noInFlag = sv; }
    else if (!inFor && n->sub == 2) fail("Missing initializer in const declaration");
    n->list.push_back(d);
    if (!isP(",")) break;
    next();
  }
  return n;
}

Node* Parser::parseBlock() {
  Node* b = mk(NK::Block);
  int fc = funcCounter_;
  expectP("{");
  blockStack_.push_back(b);
  while (!isP("}")) { if (tok.t == Token::End) fail("Unexpected end of input"); b->list.push_back(parseStatement()); }
  blockStack_.pop_back();
  b->hasFn = funcCounter_ != fc;
  next(); return b;
}

Node* Parser::parseBlockBody() {
  Node* b = mk(NK::Block);
  int fc = funcCounter_;
  blockStack_.push_back(b);
  while (!isP("}")) { if (tok.t == Token::End) fail("Unexpected end of input"); b->list.push_back(parseStatement()); }
  blockStack_.pop_back();
  b->hasFn = funcCounter_ != fc;
  next(); return b;
}

Node* Parser::parseStatement() {
  if (tok.t == Token::Punct) {
    if (isP("{")) return parseBlock();
    if (isP(";")) { Node* n = mk(NK::Empty); next(); return n; }
  }
  if (tok.t == Token::Ident && !tok.escaped) {
    const std::string& t = tok.text;
    if (t == "var" || t == "const") { Node* n = parseVar(false); consumeSemi(); return n; }
    if (t == "let") {
      Token nx = peek();
      if (nx.t == Token::Ident || (nx.t == Token::Punct && (nx.text == "[" || nx.text == "{"))) { Node* n = parseVar(false); consumeSemi(); return n; }
    }
    if (t == "function") {
      Node* n = parseFunction(true);
      if (!blockStack_.empty()) { blockStack_.back()->funcs.push_back(n); }
      else if (curFn) declareVar(n->name);
      return n;
    }
    if (t == "class") { Node* n = parseClass(true); declareLex(n->name, false); return n; }
    if (t == "if") {
      Node* n = mk(NK::If); next(); expectP("("); n->a = parseExpr(); expectP(")");
      n->b = parseStatement();
      if (isKw("else")) { next(); n->c = parseStatement(); }
      return n;
    }
    if (t == "while") { Node* n = mk(NK::While); next(); expectP("("); n->a = parseExpr(); expectP(")"); n->b = parseStatement(); return n; }
    if (t == "do") {
      Node* n = mk(NK::DoWhile); next(); n->b = parseStatement();
      if (!isKw("while")) fail("Expected 'while'");
      next(); expectP("("); n->a = parseExpr(); expectP(")"); if (isP(";")) next(); return n;
    }
    if (t == "for") {
      Node* loopScope = mk(NK::Block);   // holds let/const of the head
      int fc = funcCounter_;
      blockStack_.push_back(loopScope);
      next(); expectP("(");
      Node* init = nullptr; bool isDecl = false;
      if (isP(";")) {}
      else if (isKw("var") || isKw("const") || (isKw("let") && (peek().t == Token::Ident || peek().text == "[" || peek().text == "{"))) { init = parseVar(true); isDecl = true; }
      else { bool sv = noInFlag; noInFlag = true; init = parseExpr(); noInFlag = sv; }
      if (isKw("of") || isKw("in")) {
        bool of = isKw("of"); next();
        Node* n = mk(of ? NK::ForOf : NK::ForIn);
        if (!isDecl) init = toPattern(init);
        n->a = init; n->flag = isDecl;
        n->b = of ? parseAssign() : parseExpr();
        expectP(")");
        n->d = parseStatement();
        blockStack_.pop_back();
        n->lex = loopScope->lex; n->lexConst = loopScope->lexConst; n->hasFn = funcCounter_ != fc;
        return n;
      }
      Node* n = mk(NK::For); n->a = init;
      expectP(";");
      if (!isP(";")) n->b = parseExpr();
      expectP(";");
      if (!isP(")")) n->c = parseExpr();
      expectP(")");
      n->d = parseStatement();
      blockStack_.pop_back();
      n->lex = loopScope->lex; n->lexConst = loopScope->lexConst; n->hasFn = funcCounter_ != fc;
      return n;
    }
    if (t == "return") {
      Node* n = mk(NK::Return); next();
      if (!isP(";") && !isP("}") && tok.t != Token::End && !tok.nl) n->a = parseExpr();
      consumeSemi(); return n;
    }
    if (t == "break" || t == "continue") {
      Node* n = mk(t == "break" ? NK::Break : NK::Continue); next();
      if (tok.t == Token::Ident && !tok.nl && !isP(";")) n->name = ident();
      consumeSemi(); return n;
    }
    if (t == "throw") { Node* n = mk(NK::Throw); next(); if (tok.nl) fail("Illegal newline after throw"); n->a = parseExpr(); consumeSemi(); return n; }
    if (t == "try") {
      Node* n = mk(NK::Try); next(); n->a = parseBlock();
      if (isKw("catch")) {
        next();
        Node* scope = mk(NK::Block); blockStack_.push_back(scope);
        if (isP("(")) { next(); n->b = parseBindingTarget(); expectP(")"); std::vector<const std::string*> nm; collectPatNames(n->b, nm); for (auto* x : nm) declareLex(x, false); }
        n->c = parseBlock();
        blockStack_.pop_back();
        n->lex = scope->lex; n->lexConst = scope->lexConst;
      }
      if (isKw("finally")) { next(); n->d = parseBlock(); }
      if (!n->c && !n->d) fail("Missing catch or finally after try");
      return n;
    }
    if (t == "switch") {
      Node* n = mk(NK::Switch); next(); expectP("("); n->a = parseExpr(); expectP(")"); expectP("{");
      int fc = funcCounter_;
      blockStack_.push_back(n);
      while (!isP("}")) {
        Node* c = mk(NK::Case);
        if (isKw("case")) { next(); c->a = parseExpr(); }
        else if (isKw("default")) { next(); c->flag = true; }
        else fail("Expected case or default");
        expectP(":");
        while (!isP("}") && !isKw("case") && !isKw("default")) c->list.push_back(parseStatement());
        n->list.push_back(c);
      }
      blockStack_.pop_back();
      n->hasFn = funcCounter_ != fc;
      next(); return n;
    }
    if (t == "debugger") { next(); consumeSemi(); return mk(NK::Empty); }
    if (t == "import" || t == "export" || t == "with") fail("'" + t + "' is not supported");
    // label
    Token nx = peek();
    if (nx.t == Token::Punct && nx.text == ":" && !reserved().count(t)) {
      Node* n = mk(NK::Labeled); n->name = ident(); next(); n->a = parseStatement(); return n;
    }
  }
  Node* n = mk(NK::ExprStmt);
  n->a = parseExpr();
  consumeSemi();
  return n;
}

Node* Parser::parseProgram() {
  FuncNode* top = newFn(); curFn = top;
  Node* p = mk(NK::Program);
  blockStack_.push_back(p);
  while (tok.t != Token::End) p->list.push_back(parseStatement());
  blockStack_.pop_back();
  p->fn = top;
  return p;
}

}  // namespace js
