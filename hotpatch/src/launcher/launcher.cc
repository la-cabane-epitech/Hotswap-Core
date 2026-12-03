// `hotswap` launcher: starts a program with the agent injected, without
// changing its code.
//
// Steps: read the options (cli.h) → find compile_commands.json (compile_db.h)
// → find the agent and set the environment (injector.h) → execvp. The
// launcher then becomes the program: there is only one process.
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <string>

#include "hotswap/compile_db/compile_db.h"
#include "hotswap/launcher/cli.h"
#include "hotswap/launcher/injector.h"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  hotswap::LauncherOptions options;
  if (!hotswap::ParseArgs(argc, argv, options)) {
    hotswap::PrintUsage();
    return 2;
  }
  char** program = argv + options.program_index;

  std::string db = options.compile_db.empty()
                       ? hotswap::FindCompileDb(program[0])
                       : options.compile_db;
  std::error_code ec;
  if (db.empty() || !fs::exists(db, ec)) {
    std::fprintf(stderr,
                 "hotswap : compile_commands.json introuvable à côté du "
                 "programme ni dans le dossier courant (option -p, et "
                 "CMAKE_EXPORT_COMPILE_COMMANDS=ON côté projet)\n");
    return 1;
  }
  fs::path abs_db = fs::absolute(db, ec);
  if (ec) abs_db = db;
  if (options.verbose)
    std::fprintf(stderr, "hotswap : base de compilation %s\n", abs_db.c_str());

  fs::path agent;
  std::string error;
  if (!hotswap::FindAgent(agent, error)) {
    std::fprintf(stderr, "hotswap : %s\n", error.c_str());
    return 1;
  }
  hotswap::InjectAgent(agent, abs_db, options.verbose);

  execvp(program[0], program);
  std::perror("hotswap : impossible de lancer le programme");
  return 127;
}
