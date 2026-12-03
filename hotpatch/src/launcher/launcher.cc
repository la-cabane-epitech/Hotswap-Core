// `hotswap` launcher: starts a program with the agent injected, without
// changing its code.
//
// Steps: read the options (cli.h) → find compile_commands.json (compile_db.h)
// → find the agent and set the environment (injector.h) → execvp. The
// launcher then becomes the program: there is only one process.
//
// Every failure is an exception caught in main(), which prints it and returns
// the exit code: 2 for a bad command line, 1 for any other error.
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "hotswap/compile_db/compile_db.h"
#include "hotswap/error.h"
#include "hotswap/launcher/cli.h"
#include "hotswap/launcher/injector.h"

namespace fs = std::filesystem;

namespace {

// Prepares the environment, then replaces this process with the program.
// Only returns by throwing.
[[noreturn]] void Launch(int argc, char** argv) {
  const hotswap::LauncherOptions options = hotswap::ParseArgs(argc, argv);
  char** program = argv + options.program_index;

  std::string db = options.compile_db.empty()
                       ? hotswap::FindCompileDb(program[0])
                       : options.compile_db;
  std::error_code ec;
  if (db.empty() || !fs::exists(db, ec))
    throw hotswap::Error(
        "compile_commands.json introuvable à côté du programme ni dans le "
        "dossier courant (option -p, et CMAKE_EXPORT_COMPILE_COMMANDS=ON côté "
        "projet)");
  fs::path abs_db = fs::absolute(db, ec);
  if (ec) abs_db = db;
  if (options.verbose)
    std::fprintf(stderr, "hotswap : base de compilation %s\n", abs_db.c_str());

  hotswap::InjectAgent(hotswap::FindAgent(), abs_db, options.verbose);

  execvp(program[0], program);
  throw hotswap::Error(std::string("impossible de lancer ") + program[0] +
                       " : " + std::strerror(errno));
}

}  // namespace

int main(int argc, char** argv) {
  try {
    Launch(argc, argv);
  } catch (const hotswap::UsageError& error) {
    std::fprintf(stderr, "hotswap : %s\n", error.what());
    hotswap::PrintUsage();
    return 2;
  } catch (const hotswap::Error& error) {
    std::fprintf(stderr, "hotswap : %s\n", error.what());
    return 1;
  }
}
