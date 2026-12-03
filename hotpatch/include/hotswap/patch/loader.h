/**
 * @file patch/loader.h
 * @brief Loads a patch into the running process.
 *
 * Current implementation: `dlopen` / `dlsym` (POSIX, Linux and macOS). A custom
 * loader (`mmap` + relocations) could replace it behind the same interface to
 * avoid the cost of the first `dlopen` on macOS.
 */
#ifndef HOTSWAP_PATCH_LOADER_H_
#define HOTSWAP_PATCH_LOADER_H_

#include <cstdint>
#include <string>

namespace hotswap {

/**
 * @brief A patch loaded in memory.
 *
 * Never unloaded: older versions can still be running on another thread's
 * stack, and the jumps of later patches go through them.
 */
class LoadedPatch {
 public:
  explicit LoadedPatch(void* handle = nullptr) : handle_(handle) {}

  /** @brief True if the patch was loaded. */
  explicit operator bool() const { return handle_ != nullptr; }

  /** @brief Address of `symbol` inside this patch, or nullptr. */
  uint8_t* Find(const std::string& symbol) const;

 private:
  void* handle_;
};

/** @brief Loads patches with `RTLD_NOW | RTLD_LOCAL`. */
class Loader {
 public:
  /**
   * @brief Loads `library`.
   *
   * `RTLD_LOCAL` keeps the patch out of the global symbol namespace, so a
   * later lookup of an original function can never land on a patch.
   *
   * @param error Filled in on failure.
   * @return The loaded patch; empty on failure.
   */
  LoadedPatch Load(const std::string& library, std::string& error) const;
};

}  // namespace hotswap

#endif  // HOTSWAP_PATCH_LOADER_H_
