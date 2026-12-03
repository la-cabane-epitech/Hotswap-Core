/**
 * @file compile_db.h
 * @brief Reading `compile_commands.json`.
 */
#ifndef HOTSWAP_COMPILE_DB_H_
#define HOTSWAP_COMPILE_DB_H_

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

}  // namespace hotswap

#endif  // HOTSWAP_COMPILE_DB_H_
