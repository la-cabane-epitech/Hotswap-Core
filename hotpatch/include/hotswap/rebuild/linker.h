/**
 * @file rebuild/linker.h
 * @brief Links a recompiled object file into a shared library (the patch).
 */
#ifndef HOTSWAP_REBUILD_LINKER_H_
#define HOTSWAP_REBUILD_LINKER_H_

#include <string>
#include <vector>

#include "hotswap/compile_db/compile_db.h"

namespace hotswap {

/**
 * @brief Turns the recompiled object into a `.so` (Linux) or `.dylib` (macOS).
 *
 * Symbols from other TUs are left unresolved: they are found in the running
 * executable when the patch is loaded, so the patch shares the program's
 * functions and globals. Platform flags come from platform::SharedLinkFlags().
 */
class Linker {
 public:
  /**
   * @brief Driver used to link: the TU's compiler (`cc`, `c++`, `clang`…),
   *        keeping a leading `ccache` / `sccache` if there is one.
   */
  static std::vector<std::string> Driver(const CompileCommand& cc);

  /**
   * @brief Links `object` into `library`.
   * @param cc Entry the object was compiled from (gives the driver and
   * directory).
   * @param error Filled with the linker output on failure.
   * @return true on success.
   */
  bool Link(const CompileCommand& cc, const std::string& object,
            const std::string& library, std::string& error) const;
};

}  // namespace hotswap

#endif  // HOTSWAP_REBUILD_LINKER_H_
