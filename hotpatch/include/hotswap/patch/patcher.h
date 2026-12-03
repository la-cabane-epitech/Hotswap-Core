/**
 * @file patch/patcher.h
 * @brief Redirects old functions to their new version.
 */
#ifndef HOTSWAP_PATCH_PATCHER_H_
#define HOTSWAP_PATCH_PATCHER_H_

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace hotswap {

/**
 * @brief Keeps every known version of each function and writes the jumps.
 *
 * For each function, the entries are the original (executable or project
 * library) followed by each patch. A new patch rewrites the reserved area of
 * **every** previous version to jump straight to the newest one, so a call
 * never goes through a chain of trampolines.
 */
class Patcher {
 public:
  /** @brief Outcome of Redirect(). */
  struct Result {
    size_t functions = 0;  ///< Functions now pointing to the new patch.
    size_t jumps = 0;      ///< Jumps written.
    size_t skipped =
        0;  ///< Functions left alone (no reserved area in the original).
  };

  /**
   * @brief Records the original address of the symbols seen for the first time.
   *
   * Must run **before** the patch is loaded, so the lookup cannot land on the
   * new version. Functions without a reserved area (compiled without
   * `-fpatchable-function-entry`) are marked as unpatchable.
   */
  void RecordOriginals(const std::vector<std::string>& symbols);

  /**
   * @brief Points every previous version to the new entries, threads paused.
   * @param new_entries Each function of the patch with its address in the
   * patch.
   * @return What was redirected.
   * @throws Error if the jumps could not be written; nothing is written and
   *         the known versions are unchanged then.
   */
  Result Redirect(
      const std::vector<std::pair<std::string, uint8_t*>>& new_entries);

 private:
  /// Every known address of a function: the original, then each patch.
  struct FunctionVersions {
    std::vector<uint8_t*> entries;
    std::vector<int64_t>
        room_offsets;  ///< Offset of the NOP area for each entry.
    bool unpatchable =
        false;  ///< The original has no reserved area: leave it alone.
  };
  std::map<std::string, FunctionVersions> functions_;
};

}  // namespace hotswap

#endif  // HOTSWAP_PATCH_PATCHER_H_
