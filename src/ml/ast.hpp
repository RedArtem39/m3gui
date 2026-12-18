// m3ml document model: a QML-like declarative language whose expressions are JavaScript (m3js).
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "../js/ast.hpp"

namespace m3ml {

struct ObjDef;

struct Member {
  enum Kind { Binding, Handler, Property, Signal, Function, Child, ChildValue, Behavior, Id, EnumDecl } kind = Binding;
  std::string name;                    // dotted for bindings/handlers
  std::string ptype;                   // Property: declared type; "alias" for aliases
  bool readonly = false, isDefault = false, hasValue = false;
  js::Node* expr = nullptr;            // binding expression (Block when `block`)
  bool block = false;                  // expr is a statement Block (handlers, block bindings)
  ObjDef* child = nullptr;             // Child / ChildValue / Behavior
  js::FuncNode* fn = nullptr;          // Function
  std::vector<std::string> params;     // Signal params / Function params
  int line = 0;
};

struct ObjDef {
  std::string type;
  std::string file;
  int line = 0;
  std::vector<Member> members;
  std::string behaviorProp;            // when this object is `Behavior on prop { ... }`
};

struct Document {
  std::string path, dir, source;
  ObjDef* root = nullptr;
  std::map<std::string, ObjDef*> inlineComponents;
  std::vector<std::pair<std::string, std::string>> imports;   // (path-or-module, alias)
};

struct ParseError { std::string msg; int line = 0; };

// Parses m3ml source text. Throws ParseError.
Document* parseDocument(const std::string& source, const std::string& path);

}  // namespace m3ml
