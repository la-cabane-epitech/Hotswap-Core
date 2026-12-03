/**
 * @file hotswap.h
 * @brief Public API of the Hotswap hot patching agent.
 *
 * The agent is normally injected without modifying the target program
 * (`LD_PRELOAD` on Linux, `DYLD_INSERT_LIBRARIES` on macOS) by the `hotswap`
 * launcher. It then starts on its own when it finds the
 * `HOTSWAP_COMPILE_DB` environment variable.
 *
 * This API is only needed if you prefer to link the agent directly into the
 * program and start it by hand.
 */
#ifndef HOTSWAP_HOTSWAP_H_
#define HOTSWAP_HOTSWAP_H_

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Starts watching the sources and hot patching.
 *
 * Reads the compilation database, watches every source file it lists and, on
 * each save, recompiles the modified TU with the same flags, then redirects
 * the old functions to the new code.
 *
 * @param compile_db Path to `compile_commands.json`.
 * @return 0 if the agent started, -1 otherwise (details are written to stderr).
 *
 * @note Only the first call has an effect: later calls return 0 and do nothing.
 */
int hotswap_start(const char* compile_db);

#ifdef __cplusplus
}
#endif

#endif  // HOTSWAP_HOTSWAP_H_
