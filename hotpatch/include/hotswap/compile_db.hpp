/**
 * @file compile_db.hpp
 * @brief Reading `compile_commands.json`.
 */
#pragma once

#include <string>
#include <vector>

namespace hotswap {

/** @brief One entry of the compilation database. */
struct CompileCommand {
    std::string directory;              ///< Directory to run the compiler from.
    std::string file;                   ///< Absolute path of the source file.
    std::vector<std::string> arguments; ///< Compiler command line (argv).
};

/**
 * @brief Loads `compile_commands.json`.
 * @param path Path of the file.
 * @return The entries, with absolute source paths.
 * @throws std::runtime_error if the file cannot be read or is malformed.
 */
std::vector<CompileCommand> load_compile_db(const std::string &path);

/**
 * @brief Splits a command line as CMake writes it in the `command` field.
 *
 * Handles single quotes, double quotes and backslash escapes.
 */
std::vector<std::string> split_command(const std::string &command);

} // namespace hotswap
