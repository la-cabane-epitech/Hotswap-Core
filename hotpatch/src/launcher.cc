// `hotswap` launcher: starts a program with the agent injected, without
// changing its code. Usage: hotswap [-p compile_commands.json] [-v] -- program
// [args...]
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace {

#if defined(__APPLE__)
constexpr const char* kPreloadVar = "DYLD_INSERT_LIBRARIES";
constexpr const char* kAgentName = "libhotswap_agent.dylib";
#else
constexpr const char* kPreloadVar = "LD_PRELOAD";
constexpr const char* kAgentName = "libhotswap_agent.so";
#endif

// std::filesystem without exceptions: a failure reads as "does not exist".
bool Exists(const fs::path& p) {
  std::error_code ec;
  return fs::exists(p, ec);
}

fs::path Absolute(const fs::path& p) {
  std::error_code ec;
  fs::path abs = fs::absolute(p, ec);
  return ec ? p : abs;
}

fs::path SelfPath() {
#if defined(__APPLE__)
  char buf[4096];
  uint32_t size = sizeof(buf);
  if (_NSGetExecutablePath(buf, &size) != 0) return {};
  std::error_code ec;
  fs::path p = fs::canonical(buf, ec);
  return ec ? fs::path(buf) : p;
#else
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec);
#endif
}

int Usage() {
  std::fprintf(stderr,
               "usage : hotswap [-p compile_commands.json] [-v] [--] programme "
               "[args...]\n"
               "  -p  base de compilation (défaut : cherchée à côté du "
               "programme en remontant,\n"
               "      puis dans ./ et ./build/)\n"
               "  -v  journal détaillé\n");
  return 2;
}

// CMake writes compile_commands.json at the root of the build directory, and
// the binary lives in that directory or a subdirectory: walk up from the
// binary.
std::string FindCompileDb(const std::string& program) {
  if (program.find('/') != std::string::npos) {
    std::error_code ec;
    fs::path dir = fs::canonical(program, ec).parent_path();
    for (int depth = 0; !ec && depth < 4 && !dir.empty();
         ++depth, dir = dir.parent_path()) {
      if (Exists(dir / "compile_commands.json"))
        return (dir / "compile_commands.json").string();
      if (dir == dir.root_path()) break;
    }
  }
  for (const char* candidate :
       {"compile_commands.json", "build/compile_commands.json"})
    if (Exists(candidate)) return candidate;
  return {};
}

}  // namespace

int main(int argc, char** argv) {
  std::string db;
  bool verbose = false;
  int i = 1;
  for (; i < argc; ++i) {
    if (std::strcmp(argv[i], "--") == 0) {
      ++i;
      break;
    }
    if (argv[i][0] != '-')
      break;  // first argument that is not an option: the program
    if (std::strcmp(argv[i], "-p") == 0 && i + 1 < argc)
      db = argv[++i];
    else if (std::strcmp(argv[i], "-v") == 0)
      verbose = true;
    else
      return Usage();
  }
  if (i >= argc) return Usage();

  if (db.empty()) db = FindCompileDb(argv[i]);
  if (db.empty() || !Exists(db)) {
    std::fprintf(stderr,
                 "hotswap : compile_commands.json introuvable à côté du "
                 "programme ni dans le "
                 "dossier courant (option -p, et "
                 "CMAKE_EXPORT_COMPILE_COMMANDS=ON côté projet)\n");
    return 1;
  }
  if (verbose)
    std::fprintf(stderr, "hotswap : base de compilation %s\n",
                 Absolute(db).c_str());

  fs::path agent = SelfPath().parent_path() / kAgentName;
  if (!Exists(agent)) {
    std::fprintf(stderr, "hotswap : agent introuvable : %s\n", agent.c_str());
    return 1;
  }

  const char* prev = std::getenv(kPreloadVar);
  std::string preload = agent.string();
  if (prev && *prev) preload += std::string(":") + prev;
  setenv("HOTSWAP_PREV_PRELOAD", prev ? prev : "", 1);
  setenv(kPreloadVar, preload.c_str(), 1);
  setenv("HOTSWAP_COMPILE_DB", Absolute(db).c_str(), 1);
  if (verbose) setenv("HOTSWAP_VERBOSE", "1", 1);

  execvp(argv[i], argv + i);
  std::perror("hotswap : impossible de lancer le programme");
  return 127;
}
