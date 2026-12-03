/**
 * @file log.hpp
 * @brief Agent logging, shared by every component.
 */
#pragma once

#include <cstdio>
#include <string>
#include <unistd.h>

namespace hotswap {

/** @brief Extra details (set from the `HOTSWAP_VERBOSE` environment variable). */
inline bool g_verbose = false;

/**
 * @brief Writes one `[hotswap] ...` line to stderr, printf style.
 *
 * The line is sent in a single `write`, so it does not interleave with the
 * program's own output.
 */
template <typename... Args> void log(const char *fmt, Args... args) {
    char body[8192];
    std::snprintf(body, sizeof body, fmt, args...);
    std::string line = std::string("[hotswap] ") + body + "\n";
    ssize_t ignored = write(STDERR_FILENO, line.data(), line.size());
    (void)ignored;
}

} // namespace hotswap
