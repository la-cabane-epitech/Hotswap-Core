/**
 * @file platform/platform.h
 * @brief Everything that depends on the OS: writing into code, pausing threads.
 *
 * Implementations: platform_linux.cc (Linux) and platform_macos.cc (macOS).
 */
#ifndef HOTSWAP_PLATFORM_PLATFORM_H_
#define HOTSWAP_PLATFORM_PLATFORM_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hotswap/patch/jump.h"

namespace hotswap::platform {

/** @brief One jump write to apply to the code. */
struct CodeWrite {
  uint8_t* addr = nullptr;         ///< Where to write.
  uint8_t bytes[kPatchRoom] = {};  ///< The jump bytes.
  size_t size = 0;                 ///< Number of meaningful bytes in `bytes`.
};

/** @brief Sets up what pausing threads needs (signal handler on Linux). */
void Init();

/**
 * @brief Applies the writes while all other threads are paused.
 *
 * The other threads are paused, then we check that none is stopped in the
 * middle of an area about to be rewritten. If one is, they are resumed and the
 * attempt is retried a little later. The instruction cache is flushed after
 * writing. Nothing throws while the threads are paused: the error is thrown
 * once they run again.
 *
 * @param writes Writes to apply.
 * @throws Error if the writes could not be applied.
 */
void ApplyWrites(const std::vector<CodeWrite>& writes);

/** @brief Name of the preload environment variable (`LD_PRELOAD` or
 * `DYLD_INSERT_LIBRARIES`). */
const char* PreloadEnvVar();

/** @brief Shared library extension (`.so` or `.dylib`). */
const char* SharedLibSuffix();

/** @brief Arguments to add to link a patch as a shared library. */
std::vector<std::string> SharedLinkFlags();

/** @brief Strips the `_` macOS prepends to C symbols; does nothing on Linux. */
std::string SymbolToDlsymName(const std::string& nm_name);

/**
 * @brief Current address of a program function (executable or already loaded
 *        shared library), looked up in the global symbol namespace.
 *
 * Patches are loaded with RTLD_LOCAL, so they are never found here. The caller
 * then checks the NOP area: system libraries, compiled without
 * `-fpatchable-function-entry`, are filtered out that way.
 */
void* FindOriginal(const char* name);

/** @brief True when building for Linux (non-static globals are shared there
 * through interposition). */
constexpr bool kGlobalsInterposed =
#if defined(__linux__)
    true;
#else
    false;
#endif

}  // namespace hotswap::platform

#endif  // HOTSWAP_PLATFORM_PLATFORM_H_
