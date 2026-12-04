#include "hotswap/rebuild/compiler.h"

#include <algorithm>

#include "hotswap/error.h"
#include "hotswap/platform/process.h"
#include "hotswap/rebuild/depfile.h"

namespace hotswap {
namespace {

// The build's command without what decides where its outputs go: the object
// (-o) and the depfile options. With `keep_compile` false, -c is removed too.
std::vector<std::string> WithoutOutputs(const std::vector<std::string>& a,
                                        bool keep_compile) {
  std::vector<std::string> out;
  for (size_t i = 0; i < a.size(); ++i) {
    const std::string& arg = a[i];
    if (arg == "-o" || arg == "-MF" || arg == "-MT" || arg == "-MQ") {
      ++i;  // skip its value too
      continue;
    }
    if (arg == "-M" || arg == "-MM" || arg == "-MD" || arg == "-MMD" ||
        arg == "-MP")
      continue;
    if (arg == "-c" && !keep_compile) continue;
    out.push_back(arg);
  }
  return out;
}

}  // namespace

std::vector<std::string> Compiler::Arguments(const CompileCommand& cc,
                                             const std::string& object) {
  std::vector<std::string> out = WithoutOutputs(cc.arguments, true);
  out.insert(out.end(),
             {"-fPIC", "-MMD", "-MF", DepfileOf(object), "-o", object});
  return out;
}

std::string Compiler::DepfileOf(const std::string& object) {
  return object + ".d";
}

std::vector<std::string> Compiler::ScanArguments(const CompileCommand& cc,
                                                 const std::string& depfile) {
  std::vector<std::string> out = WithoutOutputs(cc.arguments, false);
  out.insert(out.end(), {"-MM", "-MF", depfile});
  return out;
}

void Compiler::Compile(const CompileCommand& cc,
                       const std::string& object) const {
  RunResult r = RunCommand(Arguments(cc, object), cc.directory);
  if (r.exit_code != 0) throw Error("erreur de compilation :\n" + r.output);
}

std::vector<std::string> Compiler::ListDependencies(
    const CompileCommand& cc, const std::string& depfile) const {
  RunResult r = RunCommand(ScanArguments(cc, depfile), cc.directory);
  if (r.exit_code != 0)
    throw Error("analyse des en-têtes impossible :\n" + r.output);
  std::vector<std::string> deps = ReadDepfile(depfile, cc.directory);
  deps.erase(std::remove(deps.begin(), deps.end(), cc.file), deps.end());
  return deps;
}

}  // namespace hotswap
