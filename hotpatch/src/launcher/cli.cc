#include "hotswap/launcher/cli.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "hotswap/error.h"

namespace hotswap {

LauncherOptions ParseArgs(int argc, const char* const* argv) {
  LauncherOptions options;
  int i = 1;
  for (; i < argc; ++i) {
    if (std::strcmp(argv[i], "--") == 0) {
      ++i;
      break;
    }
    if (argv[i][0] != '-') break;  // first argument that is not an option
    if (std::strcmp(argv[i], "-p") == 0) {
      if (i + 1 >= argc) throw UsageError("-p attend un chemin");
      options.compile_db = argv[++i];
    } else if (std::strcmp(argv[i], "-v") == 0) {
      options.verbose = true;
    } else {
      throw UsageError(std::string("option inconnue : ") + argv[i]);
    }
  }
  if (i >= argc) throw UsageError("aucun programme à lancer");
  options.program_index = i;
  return options;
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
