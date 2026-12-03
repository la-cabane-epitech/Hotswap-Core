/**
 * @file rebuild/file_watcher.h
 * @brief Detects which source files were saved.
 */
#ifndef HOTSWAP_REBUILD_FILE_WATCHER_H_
#define HOTSWAP_REBUILD_FILE_WATCHER_H_

#include <chrono>
#include <filesystem>
#include <vector>

#include "hotswap/compile_db/compile_db.h"

namespace hotswap {

/**
 * @brief Watches the sources listed in `compile_commands.json`.
 *
 * Polling implementation: the modification time of every file is compared on
 * each call to Changed(). Simple and portable; an `inotify` (Linux) or
 * `FSEvents` (macOS) backend could replace it behind the same interface.
 */
class FileWatcher {
 public:
  /** @brief Time to wait between two calls to Changed(). */
  static constexpr std::chrono::milliseconds kPollInterval{100};

  /**
   * @param commands Entries of the compilation database. Files that cannot
   *        be read (missing, generated later…) are not watched.
   */
  explicit FileWatcher(std::vector<CompileCommand> commands);

  /** @brief Number of watched files. */
  size_t size() const { return files_.size(); }

  /**
   * @brief Returns the files modified since the previous call.
   *
   * Waits a little after each detected change so the editor has finished
   * writing the file.
   */
  std::vector<CompileCommand> Changed();

 private:
  struct Entry {
    CompileCommand command;
    std::filesystem::file_time_type mtime;
  };
  std::vector<Entry> files_;
};

}  // namespace hotswap

#endif  // HOTSWAP_REBUILD_FILE_WATCHER_H_
