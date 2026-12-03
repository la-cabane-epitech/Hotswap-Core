/**
 * @file platform/log.h
 * @brief Agent logging, shared by every component.
 */
#ifndef HOTSWAP_PLATFORM_LOG_H_
#define HOTSWAP_PLATFORM_LOG_H_

#include <unistd.h>

#include <cstdio>
#include <string>

namespace hotswap {

/** @brief Extra details (set from the `HOTSWAP_VERBOSE` environment variable).
 */
inline bool verbose = false;

/**
 * @brief Writes one `[hotswap] ...` line to stderr, printf style.
 *
 * The line is sent in a single `write`, so it does not interleave with the
 * program's own output.
 */
template <typename... Args>
void Log(const char* fmt, Args... args) {
  char body[8192];
  std::snprintf(body, sizeof(body), fmt, args...);
  std::string line = std::string("[hotswap] ") + body + "\n";
  ssize_t ignored = write(STDERR_FILENO, line.data(), line.size());
  (void)ignored;
}

}  // namespace hotswap

#endif  // HOTSWAP_PLATFORM_LOG_H_
