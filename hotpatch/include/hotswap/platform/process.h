/**
 * @file platform/process.h
 * @brief Running external commands (compiler, linker, nm).
 */
#ifndef HOTSWAP_PLATFORM_PROCESS_H_
#define HOTSWAP_PLATFORM_PROCESS_H_

#include <string>
#include <vector>

namespace hotswap {

/** @brief Result of a command. */
struct RunResult {
  int exit_code =
      -1;  ///< Exit code, or -1 if the process could not be started.
  std::string output;  ///< stdout and stderr interleaved.
};

/**
 * @brief Runs `argv` in directory `cwd` and waits for it to finish.
 * @param argv Command and arguments (argv[0] is looked up in PATH).
 * @param cwd Working directory; empty to keep the current one.
 */
RunResult RunCommand(const std::vector<std::string>& argv,
                     const std::string& cwd);

}  // namespace hotswap

#endif  // HOTSWAP_PLATFORM_PROCESS_H_
