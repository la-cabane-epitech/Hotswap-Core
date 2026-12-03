/**
 * @file error.h
 * @brief Exceptions thrown by the hotswap components.
 *
 * Errors are reported with exceptions (C++ Core Guidelines, E.2). Two rules
 * keep them from ever reaching the program the agent is injected into:
 *
 * - every exception is caught at the agent's boundaries: the watcher thread,
 *   the library constructor and the C API `hotswap_start`;
 * - nothing throws while the other threads are paused (platform::ApplyWrites),
 *   so a failure can never leave them stopped.
 */
#ifndef HOTSWAP_ERROR_H_
#define HOTSWAP_ERROR_H_

#include <stdexcept>

namespace hotswap {

/** @brief A step failed; what() is a message meant for the user. */
class Error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/** @brief The launcher's command line is invalid; usage should be shown. */
class UsageError : public Error {
 public:
  using Error::Error;
};

}  // namespace hotswap

#endif  // HOTSWAP_ERROR_H_
