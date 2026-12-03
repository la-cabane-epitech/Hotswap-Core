#include "hotswap/linker.hpp"

#include "hotswap/platform.hpp"
#include "hotswap/process.hpp"

#include <filesystem>

namespace hotswap {

std::vector<std::string> Linker::driver(const CompileCommand &cc) {
    std::vector<std::string> out{cc.arguments[0]};
    std::string base = std::filesystem::path(cc.arguments[0]).filename().string();
    if ((base == "ccache" || base == "sccache") && cc.arguments.size() > 1)
        out.push_back(cc.arguments[1]);
    return out;
}

bool Linker::link(const CompileCommand &cc, const std::string &object, const std::string &library,
                  std::string &error) const {
    std::vector<std::string> argv = driver(cc);
    for (auto &f : platform::shared_link_flags())
        argv.push_back(f);
    argv.insert(argv.end(), {"-o", library, object});
    RunResult r = run_command(argv, cc.directory);
    if (r.exit_code != 0) {
        error = r.output;
        return false;
    }
    return true;
}

} // namespace hotswap
