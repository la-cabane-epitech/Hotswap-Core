#include "hotswap/launcher/cli.h"

#include <cstdio>
#include <cstring>

namespace hotswap {

bool ParseArgs(int argc, const char* const* argv, LauncherOptions& options) {
  options = LauncherOptions();
  int i = 1;
  for (; i < argc; ++i) {
    if (std::strcmp(argv[i], "--") == 0) {
      ++i;
      break;
    }
    if (argv[i][0] != '-') break;  // first argument that is not an option
    if (std::strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
      options.compile_db = argv[++i];
    } else if (std::strcmp(argv[i], "-v") == 0) {
      options.verbose = true;
    } else {
      return false;
    }
  }
  if (i >= argc) return false;  // no program
  options.program_index = i;
  return true;
}

void PrintUsage() {
  std::fprintf(stderr,
               "usage : hotswap [-p compile_commands.json] [-v] [--] programme "
               "[args...]\n"
               "  -p  base de compilation (défaut : cherchée à côté du "
               "programme en remontant,\n"
               "      puis dans ./ et ./build/)\n"
               "  -v  journal détaillé\n");
}

}  // namespace hotswap
