#include <cctype>
#include "ast.hpp"

namespace m3ml {

using js::Node;
using js::NK;
using js::Parser;
using js::Token;

namespace {

struct DocParser {
  Parser p;
  Document* doc;
  std::string path;

  DocParser(const std::string& src, const std::string& file, Document* d) : p(src, file), doc(d), path(file) {
    p.curFn = new js::FuncNode();
    p.primaryHook = [this](Parser& ps) -> Node* { return hook(ps); };
  }

  [[noreturn]] void fail(const std::string& m) { throw ParseError{m, p.tok.line}; }
  bool isTypeStart() const { return p.tok.t == Token::Ident && !p.tok.text.empty() && std::isupper((unsigned char)p.tok.text[0]); }

  // `Type {` (possibly dotted) in expression position
  Node* hook(Parser& ps) {
    if (!(ps.tok.t == Token::Ident && std::isupper((unsigned char)ps.tok.text[0]))) return nullptr;
    Token nx = ps.peek();
    if (!(nx.t == Token::Punct && nx.text == "{")) return nullptr;
    // must not be a JS keyword-ish construct; types are capitalised identifiers
    Node* n = new Node(); n->k = NK::ObjDef; n->line = ps.tok.line;
    ps.noteClosure();
    std::string type = ps.tok.text; ps.next();
    ObjDef* def = parseObjectBody(type, ps.tok.line);
    n->extra = def;
    return n;
  }

  std::string dottedName() {
    if (p.tok.t != Token::Ident) fail("Expected identifier but found '" + p.tok.text + "'");
    std::string n = p.tok.text; p.next();
    while (p.isP(".")) {
      Token nx = p.peek();
      if (nx.t != Token::Ident) break;
      p.next(); n += "." + p.tok.text; p.next();
    }
    return n;
  }

  static bool isHandlerName(const std::string& key) {
    size_t dot = key.rfind('.');
    std::string last = dot == std::string::npos ? key : key.substr(dot + 1);
    return last.size() > 2 && last[0] == 'o' && last[1] == 'n' && std::isupper((unsigned char)last[2]);
  }

  // current token is '{'
  ObjDef* parseObjectBody(const std::string& type, int line) {
    ObjDef* def = new ObjDef(); def->type = type; def->file = path; def->line = line;
    p.expectP("{");
    parseMembers(def, "");
    p.expectP("}");
    return def;
  }

  js::FuncNode* newBlockFn() { js::FuncNode* f = new js::FuncNode(); f->file = js::atom(path); return f; }

  void parseMembers(ObjDef* def, const std::string& prefix) {
    while (!p.isP("}")) {
      if (p.tok.t == Token::End) fail("Unexpected end of file (missing '}')");
      if (p.eatP(";")) continue;
      if (p.tok.t != Token::Ident) fail("Unexpected token '" + p.tok.text + "'");
      int line = p.tok.line;
      const std::string kw = p.tok.text;
      Token nx = p.peek();
      auto nextIsIdent = nx.t == Token::Ident;

      // ---- declarations
      if ((kw == "property" || kw == "readonly" || kw == "default" || kw == "required") && nextIsIdent) { parseProperty(def, prefix); continue; }
      if (kw == "signal" && nextIsIdent) {
        p.next(); Member m; m.kind = Member::Signal; m.line = line; m.name = p.tok.text; p.next();
        if (p.eatP("(")) {
          while (!p.isP(")")) {
            // "int a" | "a" | "a: int"
            std::string last;
            while (!p.isP(",") && !p.isP(")")) { if (p.tok.t == Token::Ident) { if (last.empty() || true) last = p.tok.text; } p.next(); }
            if (!last.empty()) m.params.push_back(last);
            p.eatP(",");
          }
          p.next();
        }
        def->members.push_back(m); continue;
      }
      if (kw == "function" && nextIsIdent) {
        int start = p.tok.pos; p.next();
        Member m; m.kind = Member::Function; m.line = line; m.name = p.tok.text; p.next();
        js::FuncNode* saved = p.curFn;
        m.fn = p.parseFunctionRest(js::atom(m.name), start);
        p.curFn = saved;
        for (auto* prm : m.fn->params) if (prm->k == NK::Ident) m.params.push_back(*prm->name);
        def->members.push_back(m); continue;
      }
      if (kw == "enum" && nextIsIdent) {   // enum Name { A, B = 3 }  → Name.A accessible as constant object
        p.next(); Member m; m.kind = Member::EnumDecl; m.line = line; m.name = p.tok.text; p.next(); p.expectP("{");
        int val = 0;
        while (!p.isP("}")) {
          std::string en = p.tok.text; p.next();
          if (p.eatP("=")) { val = (int)p.tok.num; p.next(); }
          m.params.push_back(en + "=" + std::to_string(val++));
          p.eatP(",");
        }
        p.next(); def->members.push_back(m); continue;
      }
      if (kw == "component" && nextIsIdent) {   // component Name: Type { ... }
        p.next(); std::string name = p.tok.text; p.next(); p.expectP(":");
        std::string type = dottedName();
        doc->inlineComponents[name] = parseObjectBody(type, line);
        continue;
      }
      if (kw == "id" && nx.t == Token::Punct && nx.text == ":") {
        p.next(); p.next(); Member m; m.kind = Member::Id; m.line = line; m.name = p.tok.text; p.next();
        def->members.push_back(m); continue;
      }
      if (kw == "Behavior" && nextIsIdent && nx.text == "on") {
        p.next(); p.next(); std::string prop = dottedName();
        Member m; m.kind = Member::Behavior; m.line = line; m.name = prop;
        m.child = parseObjectBody("Behavior", line); m.child->behaviorProp = prop;
        def->members.push_back(m); continue;
      }

      // ---- dotted name
      std::string key = dottedName();
      // child object: `Type {` / `Type on prop {`
      if (p.isP("{") && std::isupper((unsigned char)key[0]) ) {
        Member m; m.kind = Member::Child; m.line = line; m.child = parseObjectBody(key, line);
        def->members.push_back(m); continue;
      }
      if (p.isP("{") && !std::isupper((unsigned char)key[0])) {   // group: anchors { fill: parent }
        p.next(); parseMembers(def, prefix + key + "."); p.expectP("}"); continue;
      }
      if (p.tok.t == Token::Ident && p.tok.text == "on" && std::isupper((unsigned char)key[0])) {   // Type on prop { }
        p.next(); std::string prop = dottedName();
        Member m; m.kind = Member::Behavior; m.line = line; m.name = prop; m.child = parseObjectBody(key, line); m.child->behaviorProp = prop;
        def->members.push_back(m); continue;
      }
      if (!p.isP(":")) fail("Expected ':' after '" + key + "'");
      p.next();
      Member m; m.line = line; m.name = prefix + key;
      parseValue(m, isHandlerName(key));
      def->members.push_back(m);
    }
  }

  void parseValue(Member& m, bool handler) {
    js::FuncNode* saved = p.curFn;
    m.fn = newBlockFn(); p.curFn = m.fn;
    if (p.isP("{")) {
      p.next(); m.expr = p.parseBlockBody(); m.block = true; m.kind = handler ? Member::Handler : Member::Binding;
    } else if (handler) {
      m.kind = Member::Handler; m.expr = p.parseExpr(); m.block = false;
    } else {
      m.kind = Member::Binding;
      m.expr = p.parseAssign();
      if (m.expr->k == NK::ObjDef) { m.kind = Member::ChildValue; m.child = (ObjDef*)m.expr->extra; m.expr = nullptr; }
    }
    p.curFn = saved;
  }

  void parseProperty(ObjDef* def, const std::string& prefix) {
    Member m; m.kind = Member::Property; m.line = p.tok.line;
    while (p.tok.t == Token::Ident && (p.tok.text == "readonly" || p.tok.text == "default" || p.tok.text == "required")) {
      if (p.tok.text == "readonly") m.readonly = true;
      if (p.tok.text == "default") m.isDefault = true;
      p.next();
    }
    if (!(p.tok.t == Token::Ident && p.tok.text == "property")) {
      // `required name` shorthand → nothing to declare
      while (!p.isP(";") && !p.isP("}") && !p.tok.nl) p.next();
      return;
    }
    p.next();
    std::string type = p.tok.text; p.next();
    if (type == "list" && p.isP("<")) { while (!p.isP(">")) p.next(); p.next(); }
    if (p.isP(".")) { while (p.isP(".")) { p.next(); type += "." + p.tok.text; p.next(); } }
    m.ptype = type;
    if (p.tok.t != Token::Ident) fail("Expected property name");
    m.name = prefix + p.tok.text; p.next();
    if (p.isP(":")) {
      p.next(); m.hasValue = true;
      Member v; v.line = m.line; parseValue(v, false);
      m.expr = v.expr; m.block = v.block; m.fn = v.fn; m.child = v.child;
      if (v.kind == Member::ChildValue) m.hasValue = true;
    }
    def->members.push_back(m);
  }

  Document* parseDoc() {
    // imports / pragmas
    for (;;) {
      if (p.tok.t == Token::Ident && p.tok.text == "import") {
        p.next();
        std::string what;
        if (p.tok.t == Token::Str) { what = p.tok.text; p.next(); }
        else { what = dottedName(); if (p.tok.t == Token::Num) p.next(); }
        std::string alias;
        if (p.tok.t == Token::Ident && p.tok.text == "as") { p.next(); alias = p.tok.text; p.next(); }
        doc->imports.push_back({what, alias});
        p.eatP(";"); continue;
      }
      if (p.tok.t == Token::Ident && p.tok.text == "pragma") { p.next(); while (!p.tok.nl && p.tok.t != Token::End) p.next(); continue; }
      if (p.eatP(";")) continue;
      break;
    }
    // inline components may precede the root
    while (p.tok.t == Token::Ident && p.tok.text == "component") {
      int line = p.tok.line; p.next(); std::string name = p.tok.text; p.next(); p.expectP(":");
      std::string type = dottedName();
      doc->inlineComponents[name] = parseObjectBody(type, line);
    }
    if (p.tok.t != Token::Ident) fail("Expected a root object");
    int line = p.tok.line;
    std::string type = dottedName();
    doc->root = parseObjectBody(type, line);
    if (p.tok.t != Token::End) fail("Unexpected content after the root object");
    return doc;
  }
};

}  // namespace

Document* parseDocument(const std::string& source, const std::string& path) {
  Document* d = new Document(); d->path = path; d->source = source;
  size_t sl = path.find_last_of("/\\"); d->dir = sl == std::string::npos ? "." : path.substr(0, sl);
  try {
    DocParser dp(source, path, d);
    return dp.parseDoc();
  } catch (js::SyntaxErr& e) { throw ParseError{e.msg, e.line}; }
}

}  // namespace m3ml
