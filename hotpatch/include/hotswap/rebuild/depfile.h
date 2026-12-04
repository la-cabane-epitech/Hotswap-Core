/**
 * @file rebuild/depfile.h
 * @brief Reading the dependency files (depfiles) written by GCC and Clang.
 */
#ifndef HOTSWAP_REBUILD_DEPFILE_H_
#define HOTSWAP_REBUILD_DEPFILE_H_

#include <string>
#include <vector>

namespace hotswap {

/**
 * @brief Extracts the prerequisites of a Make-style depfile.
 *
 * Understands what GCC and Clang write with `-M`, `-MM`, `-MD`, `-MMD` and
 * `-MP`: line continuations (`\` at the end of a line), escaped spaces and
 * `#` (`\ `, `\#`), `$$` for `$`, several targets and several rules. The
 * targets themselves are dropped; the phony rules added by `-MP` have no
 * prerequisite, so they add nothing.
 *
 * Linux and macOS paths only: a Windows drive letter (`C:\…`) would be taken
 * for the end of the target list.
 *
 * @param text Content of the depfile.
 * @param directory Directory the compiler ran in: relative paths are resolved
 *        against it.
 * @return Absolute, normalized paths, each listed once, in the order of the
 *         file (the source of the TU comes first).
 */
std::vector<std::string> ParseDepfile(const std::string& text,
                                      const std::string& directory);

/**
 * @brief Reads a depfile from disk, then calls ParseDepfile().
 * @throws Error if the file cannot be read.
 */
std::vector<std::string> ReadDepfile(const std::string& path,
                                     const std::string& directory);

}  // namespace hotswap

#endif  // HOTSWAP_REBUILD_DEPFILE_H_
