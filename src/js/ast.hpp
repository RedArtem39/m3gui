#pragma once
#include <functional>
#include <string>
#include <vector>
#include "js.hpp"

namespace js {

enum class NK : uint8_t {
  // expressions
  Num, Str, Template, Tagged, Ident, This, Super, NewTarget, Null, Undef, True, False, Array, Object, Prop, Func, Class,
  Unary, Update, Binary, Logical, Assign, Cond, Call, New, Member, Seq, Spread, Regex, Hole, ObjDef, Paren,
  // patterns
  PatArray, PatObject, PatDefault, PatRest,
  // statements
  Var, ExprStmt, Block, If, For, ForIn, ForOf, While, DoWhile, Return, Break, Continue, Throw, Try, Switch, Case,
  Labeled, FuncDecl, ClassDecl, Empty, Program
};

enum Op : uint8_t {
  OP_NONE, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_EXP, OP_EQ, OP_NE, OP_SEQ, OP_SNE, OP_LT, OP_GT, OP_LE, OP_GE,
  OP_SHL, OP_SHR, OP_USHR, OP_AND, OP_OR, OP_XOR, OP_LAND, OP_LOR, OP_NULLISH, OP_IN, OP_INSTANCEOF,
  OP_NOT, OP_BNOT, OP_NEG, OP_POS, OP_TYPEOF, OP_VOID, OP_DELETE, OP_INC, OP_DEC, OP_ASSIGN,
};

struct FuncNode;
struct Node {
  NK k = NK::Empty;
  int line = 0;
  uint8_t op = 0;
  bool flag = false;     // computed (Member/Prop), prefix (Update), optional (Member/Call), static (Prop in classes)
  bool flag2 = false;    // shorthand, chain root, ...
  uint8_t sub = 0;       // Prop kind: 0 init 1 get 2 set 3 method 4 field ; Var kind: 0 var 1 let 2 const
  double num = 0;
  const std::string* name = nullptr;    // atom (identifiers, member names)
  std::string str;                      // string / regex source
  std::string str2;                     // regex flags
  Node *a = nullptr, *b = nullptr, *c = nullptr, *d = nullptr;
  std::vector<Node*> list;
  FuncNode* fn = nullptr;
  void* extra = nullptr;                // ObjDef* (m3ml)
  std::vector<const std::string*> lex;  // lexical names declared directly in this block (let/const/class)
  std::vector<uint8_t> lexConst;
  std::vector<Node*> funcs;             // function declarations to hoist at block entry
  bool hasFn = false;                   // a function/class is created somewhere inside (scopes may be captured)
  bool hasLex() const { return !lex.empty() || !funcs.empty(); }
};

struct FuncNode {
  const std::string* name = nullptr;
  std::vector<Node*> params;            // patterns (PatDefault / PatRest / Ident / PatArray / PatObject)
  Node* body = nullptr;                 // Block, or expression when exprBody
  bool arrow = false, exprBody = false, usesArgs = false, isMethod = false, isCtor = false, isGetter = false, isSetter = false;
  bool simpleParams = true, hasInner = false;
  const std::string* file = nullptr;
  std::vector<const std::string*> varNames;
  int line = 0;
  std::string src;
  int length = 0;
};

struct Token {
  enum T : uint8_t { End, Num, Str, Template, Ident, Punct, Regex, Private } t = End;
  std::string text;      // identifier / punctuator / string value
  double num = 0;
  bool nl = false;       // newline before this token
  bool escaped = false;
  int line = 1, pos = 0, end = 0;
  std::vector<std::string> cooked, exprs;   // template parts
  std::vector<int> exprLines;
};

class Parser {
 public:
  Parser(const std::string& src, const std::string& name = "<script>", int line0 = 1);
  Token tok;
  std::string src;
  std::string fileName;
  // m3ml hook: called on an identifier in primary-expression position; return a node to take over.
  std::function<Node*(Parser&)> primaryHook;
  Node* parseProgram();
  Node* parseAssign();
  Node* parseExpr();                    // with comma
  Node* parseBlockBody();               // after '{' consumed: statements until '}', consumes '}'
  Node* parseStatement();
  FuncNode* parseFunctionRest(const std::string* name, int startPos);   // at '(' ; used by m3ml `function` members
  void next();
  bool isP(const char* p) const { return tok.t == Token::Punct && tok.text == p; }
  bool isKw(const char* k) const { return tok.t == Token::Ident && !tok.escaped && tok.text == k; }
  bool eatP(const char* p) { if (isP(p)) { next(); return true; } return false; }
  void expectP(const char* p);
  [[noreturn]] void fail(const std::string& m);
  Token peek();                          // one-token lookahead
  struct State { int pos, line; Token tok; };
  State save() const { return {pos_, line_, tok}; }
  void restore(const State& s) { pos_ = s.pos; line_ = s.line; tok = s.tok; }
  const std::string* ident();            // expect identifier name
  Node* mk(NK k);
  FuncNode* curFn = nullptr;             // function being parsed (for var hoisting)
  bool consumeSemi();

 private:
  int pos_ = 0, line_ = 1;
  std::vector<Node*> blockStack_;
  void lexToken(Token& t);
  void rescanRegex();
  Node* parseUnary(); Node* parseBinary(int minPrec); Node* parsePostfix(); Node* parsePrimary(); Node* parseCallTail(Node* e);
  Node* parseArrayLit(); Node* parseObjectLit(); Node* parseTemplate(); Node* parseClass(bool decl); Node* parseFunction(bool decl);
  Node* parseArrowFrom(std::vector<Node*> params, int startPos, int line);
  bool arrowAhead();
  Node* toPattern(Node* n);
  Node* parseVar(bool inFor);
  Node* parseBlock();
  Node* parseBindingTarget();
  void declareLex(const std::string* name, bool isConst);
  void collectPatNames(Node* pat, std::vector<const std::string*>& out);
  void declareVar(const std::string* n);
  void parseFuncParams(FuncNode* fn);
  void parseFuncBody(FuncNode* fn);
  FuncNode* newFn();
 public:
  void noteClosure() { funcCounter_++; if (curFn) curFn->hasInner = true; }
 private:
  int funcCounter_ = 0;
  FuncNode* parseFuncCommon(const std::string* name, bool arrow, int startPos);
  void skipWs();
};

}  // namespace js
