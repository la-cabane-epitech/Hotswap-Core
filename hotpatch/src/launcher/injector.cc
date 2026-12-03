#include "hotswap/launcher/injector.h"

#include <stdlib.h>

#include <cstdint>
#include <cstdlib>

#include "hotswap/error.h"
#include "hotswap/platform/platform.h"

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace hotswap {
namespace {

// Path of the running executable (the launcher), or empty.
fs::path SelfPath() {
  std::error_code ec;
#if defined(__APPLE__)
  char buf[4096];
  uint32_t size = sizeof(buf);
  if (_NSGetExecutablePath(buf, &size) != 0) return {};
  fs::path p = fs::canonical(buf, ec);
  return ec ? fs::path(buf) : p;
#else
  return fs::read_symlink("/proc/self/exe", ec);
#endif
}

}  // namespace

fs::path FindAgent() {
  fs::path agent = SelfPath().parent_path() / (std::string("libhotswap_agent") +
                                               platform::SharedLibSuffix());
  std::error_code ec;
  if (!fs::exists(agent, ec))
    throw Error("agent introuvable : " + agent.string());
  return agent;
}

void InjectAgent(const fs::path& agent, const fs::path& compile_db,
                 bool verbose) {
  const char* var = platform::PreloadEnvVar();
  const char* prev = std::getenv(var);
  std::string preload = agent.string();
  if (prev && *prev) preload += std::string(":") + prev;
  setenv("HOTSWAP_PREV_PRELOAD", prev ? prev : "", 1);
  setenv(var, preload.c_str(), 1);
  setenv("HOTSWAP_COMPILE_DB", compile_db.c_str(), 1);
  if (verbose) setenv("HOTSWAP_VERBOSE", "1", 1);
}

}  // namespace hotswap
