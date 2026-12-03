/**
 * @file launcher/cli.h
 * @brief Command line of the `hotswap` launcher.
 *
 * `hotswap [-p compile_commands.json] [-v] [--] program [args...]`
 */
#ifndef HOTSWAP_LAUNCHER_CLI_H_
#define HOTSWAP_LAUNCHER_CLI_H_

#include <string>

namespace hotswap {

/** @brief Options of the launcher, read from argv. */
struct LauncherOptions {
  std::string compile_db;  ///< Value of -p; empty: search for it.
  bool verbose = false;    ///< -v: detailed log.
  int program_index = 0;   ///< Index in argv of the program to start.
};

/**
 * @brief Reads the launcher options from argv.
 *
 * Options stop at `--` or at the first argument that does not start with
 * `-`: that argument is the program, and everything after it belongs to the
 * program.
 *
 * @param argc Number of arguments, as given to main().
 * @param argv Arguments, as given to main().
 * @param options Filled in on success.
 * @return false if the command line is invalid (unknown option, -p without a
 *         value, no program).
 */
bool ParseArgs(int argc, const char* const* argv, LauncherOptions& options);

/** @brief Prints the usage message to stderr. */
void PrintUsage();

}  // namespace hotswap

#endif  // HOTSWAP_LAUNCHER_CLI_H_
