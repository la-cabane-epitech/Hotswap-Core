#include "hotswap/rebuild/linker.h"

#include <filesystem>

#include "hotswap/platform/platform.h"
#include "hotswap/platform/process.h"

namespace hotswap {

std::vector<std::string> Linker::Driver(const CompileCommand& cc) {
  std::vector<std::string> out{cc.arguments[0]};
  std::string base = std::filesystem::path(cc.arguments[0]).filename().string();
  if ((base == "ccache" || base == "sccache") && cc.arguments.size() > 1)
    out.push_back(cc.arguments[1]);
  return out;
}

bool Linker::Link(const CompileCommand& cc, const std::string& object,
                  const std::string& library, std::string& error) const {
  std::vector<std::string> argv = Driver(cc);
  for (auto& f : platform::SharedLinkFlags()) argv.push_back(f);
  argv.insert(argv.end(), {"-o", library, object});
  RunResult r = RunCommand(argv, cc.directory);
  if (r.exit_code != 0) {
    error = r.output;
    return false;
  }
  return true;
}

}  // namespace hotswap
