/**
 * @file launcher/injector.h
 * @brief Gets the agent loaded into the program the launcher starts.
 *
 * Injection uses the dynamic loader's preload variable (platform specific,
 * see platform::PreloadEnvVar()): `LD_PRELOAD` on Linux,
 * `DYLD_INSERT_LIBRARIES` on macOS. The variables are set in the launcher's
 * own environment, which the program inherits through `execvp`.
 */
#ifndef HOTSWAP_LAUNCHER_INJECTOR_H_
#define HOTSWAP_LAUNCHER_INJECTOR_H_

#include <filesystem>
#include <string>

namespace hotswap {

/**
 * @brief Finds the agent library, installed next to the launcher.
 * @param agent Filled with its path on success.
 * @param error Filled in if it is missing.
 * @return true if the agent was found.
 */
bool FindAgent(std::filesystem::path& agent, std::string& error);

/**
 * @brief Sets the environment so that the next `exec` loads the agent.
 *
 * - The agent is put first in the preload variable; the previous value is
 *   kept after it, and saved in `HOTSWAP_PREV_PRELOAD` so the agent can
 *   restore it for the compilers it starts.
 * - `HOTSWAP_COMPILE_DB` tells the agent which database to read.
 * - `HOTSWAP_VERBOSE=1` when `verbose` is set.
 *
 * @param agent Path of the agent library.
 * @param compile_db Absolute path of `compile_commands.json`.
 * @param verbose Turns on the agent's detailed log.
 */
void InjectAgent(const std::filesystem::path& agent,
                 const std::filesystem::path& compile_db, bool verbose);

}  // namespace hotswap

#endif  // HOTSWAP_LAUNCHER_INJECTOR_H_
