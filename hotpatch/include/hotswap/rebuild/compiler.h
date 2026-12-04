/**
 * @file rebuild/compiler.h
 * @brief Recompiles one modified translation unit and lists its headers.
 */
#ifndef HOTSWAP_REBUILD_COMPILER_H_
#define HOTSWAP_REBUILD_COMPILER_H_

#include <string>
#include <vector>

#include "hotswap/compile_db/compile_db.h"

namespace hotswap {

/**
 * @brief Recompiles a TU with exactly the flags of the normal build.
 *
 * The original command from `compile_commands.json` is reused, with three
 * changes: `-fPIC` is added (the object goes into a shared library), the
 * build's own depfile options are replaced by ours (see DepfileOf()), and the
 * output goes to our own object file.
 *
 * Only the project's headers are listed in depfiles (`-MM`, `-MMD`): system
 * headers and those found through `-isystem` (dependencies installed by Conan,
 * for instance) are not watched.
 */
class Compiler {
 public:
  /**
   * @brief Command line used to recompile `cc` into `object`.
   *
   * The headers the TU includes are written to DepfileOf(object) at the same
   * time, at no extra cost.
   *
   * @param cc Entry of the compilation database.
   * @param object Path of the object file to produce.
   */
  static std::vector<std::string> Arguments(const CompileCommand& cc,
                                            const std::string& object);

  /** @brief Depfile written next to `object` by Compile(). */
  static std::string DepfileOf(const std::string& object);

  /**
   * @brief Command line that only lists the headers of `cc` into `depfile`.
   *
   * Runs the preprocessor alone (`-MM`): nothing is compiled. `-c` is removed
   * because Clang warns that it is unused, which `-Werror` would turn into an
   * error.
   */
  static std::vector<std::string> ScanArguments(const CompileCommand& cc,
                                                const std::string& depfile);

  /**
   * @brief Compiles `cc` into `object` (and its depfile, see Arguments()).
   * @throws Error with the compiler output if compilation fails.
   */
  void Compile(const CompileCommand& cc, const std::string& object) const;

  /**
   * @brief Lists the project headers included by `cc`, without compiling it.
   * @param cc Entry of the compilation database.
   * @param depfile Temporary file the compiler writes the list into.
   * @return Absolute paths of the headers; the source itself is not included.
   * @throws Error with the compiler output if preprocessing fails (missing
   *         header, for instance).
   */
  std::vector<std::string> ListDependencies(const CompileCommand& cc,
                                            const std::string& depfile) const;
};

}  // namespace hotswap

#endif  // HOTSWAP_REBUILD_COMPILER_H_
