#include "hotswap/rebuild/compiler.h"

#include "hotswap/platform/process.h"

namespace hotswap {

std::vector<std::string> Compiler::Arguments(const CompileCommand& cc,
                                             const std::string& object) {
  std::vector<std::string> out;
  const auto& a = cc.arguments;
  for (size_t i = 0; i < a.size(); ++i) {
    const std::string& arg = a[i];
    if (arg == "-o" || arg == "-MF" || arg == "-MT" || arg == "-MQ") {
      ++i;  // skip its value too
      continue;
    }
    if (arg == "-MD" || arg == "-MMD") continue;
    out.push_back(arg);
  }
  out.push_back("-fPIC");
  out.push_back("-o");
  out.push_back(object);
  return out;
}

bool Compiler::Compile(const CompileCommand& cc, const std::string& object,
                       std::string& error) const {
  RunResult r = RunCommand(Arguments(cc, object), cc.directory);
  if (r.exit_code != 0) {
    error = r.output;
    return false;
  }
  return true;
}

}  // namespace hotswap
