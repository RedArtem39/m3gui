// m3js: run a JavaScript file (or start a tiny REPL) with the m3gui JS engine.
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include "js/js.hpp"

int main(int argc, char** argv) {
  js::Interp I;
  auto runSrc = [&](const std::string& src, const std::string& name, bool echo) -> bool {
    try {
      js::Value v = I.run(src, name);
      if (echo && !v.isUndef()) std::printf("%s\n", I.inspect(v, 3).c_str());
    } catch (js::SyntaxErr& e) { std::fprintf(stderr, "SyntaxError: %s (%s:%d)\n", e.msg.c_str(), name.c_str(), e.line); return false; }
    catch (js::JSThrow& t) { std::fprintf(stderr, "Uncaught %s\n", I.describe(t.v).c_str()); return false; }
    I.maybeCollect();
    return true;
  };
  if (argc > 1) {
    std::ifstream f(argv[1]); if (!f) { std::fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
    std::stringstream ss; ss << f.rdbuf();
    return runSrc(ss.str(), argv[1], false) ? 0 : 1;
  }
  std::string line;
  while (std::printf("> "), std::fflush(stdout), std::getline(std::cin, line)) runSrc(line, "<repl>", true);
  return 0;
}
