/**
 * @file compile_db/compile_db.h
 * @brief Reading `compile_commands.json`.
 */
#ifndef HOTSWAP_COMPILE_DB_COMPILE_DB_H_
#define HOTSWAP_COMPILE_DB_COMPILE_DB_H_

#include <string>
#include <vector>

namespace hotswap {

/** @brief One entry of the compilation database. */
struct CompileCommand {
  std::string directory;               ///< Directory to run the compiler from.
  std::string file;                    ///< Absolute path of the source file.
  std::vector<std::string> arguments;  ///< Compiler command line (argv).
};

/**
 * @brief Loads `compile_commands.json`.
 * @param path Path of the file.
 * @param out Filled with the entries, with absolute source paths.
 * @param error Filled in if the file cannot be read or is malformed.
 * @return true on success.
 */
bool LoadCompileDb(const std::string& path, std::vector<CompileCommand>& out,
                   std::string& error);

/**
 * @brief Splits a command line as CMake writes it in the `command` field.
 *
 * Handles single quotes, double quotes and backslash escapes.
 */
std::vector<std::string> SplitCommand(const std::string& command);

/**
 * @brief Finds the `compile_commands.json` that goes with a program.
 *
 * CMake writes it at the root of the build directory, and the binary lives in
 * that directory or a subdirectory. So, when `program` is a path, the
 * directories above the binary are searched (up to 4 levels). Then
 * `compile_commands.json` and `build/compile_commands.json` are tried,
 * relative to the current directory.
 *
 * @param program The program as typed on the command line.
 * @return Path of the file, or an empty string if none was found.
 */
std::string FindCompileDb(const std::string& program);

}  // namespace hotswap

#endif  // HOTSWAP_COMPILE_DB_COMPILE_DB_H_
