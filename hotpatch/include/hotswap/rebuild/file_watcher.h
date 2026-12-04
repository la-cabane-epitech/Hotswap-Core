/**
 * @file rebuild/file_watcher.h
 * @brief Detects which translation units must be recompiled.
 */
#ifndef HOTSWAP_REBUILD_FILE_WATCHER_H_
#define HOTSWAP_REBUILD_FILE_WATCHER_H_

#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "hotswap/compile_db/compile_db.h"

namespace hotswap {

/**
 * @brief Watches the sources listed in `compile_commands.json` and the
 *        headers they include.
 *
 * Every watched file knows the TUs to recompile when it changes: a source,
 * itself; a header, every TU that includes it, directly or not. The headers
 * of a TU are given by SetDependencies(), from a depfile.
 *
 * Polling implementation: the modification time of every file is compared on
 * each call to Changed(). Simple and portable; an `inotify` (Linux) or
 * `FSEvents` (macOS) backend could replace it behind the same interface.
 */
class FileWatcher {
 public:
  /** @brief Time to wait between two calls to Changed(). */
  static constexpr std::chrono::milliseconds kPollInterval{100};

  /** @brief A TU to recompile, and why. */
  struct Change {
    CompileCommand command;  ///< The TU to recompile.
    std::string trigger;     ///< Modified file: the source or a header.
  };

  /**
   * @param commands Entries of the compilation database. Files that cannot
   *        be read (missing, generated later…) are not watched.
   */
  explicit FileWatcher(std::vector<CompileCommand> commands);

  /** @brief Watched TUs. */
  const std::vector<CompileCommand>& sources() const { return sources_; }

  /** @brief Number of watched TUs. */
  size_t size() const { return sources_.size(); }

  /** @brief Number of watched headers (files that are not a watched TU). */
  size_t header_count() const;

  /**
   * @brief Replaces the list of headers of a source.
   *
   * New headers are watched from now on; headers no longer included by any
   * TU stop being watched. If several entries of the database compile the
   * same file, they all get this list.
   *
   * @param source Absolute path of the source, as in CompileCommand::file.
   *        Unknown sources are ignored.
   * @param headers Absolute paths, as returned by ParseDepfile(). The source
   *        itself may be in the list.
   */
  void SetDependencies(const std::string& source,
                       const std::vector<std::string>& headers);

  /**
   * @brief Returns the TUs to recompile since the previous call.
   *
   * A header shared by several TUs gives one Change per TU; a TU is listed
   * once even if several of its files changed. Waits a little after a change
   * is detected so the editor has finished writing the files.
   */
  std::vector<Change> Changed();

 private:
  struct Watched {
    std::filesystem::file_time_type mtime;
    std::set<size_t> dependents;  ///< Indexes in sources_.
  };

  // Starts watching `path` for TU `index`. Returns false if it cannot be read.
  bool Watch(const std::string& path, size_t index);
  // Stops watching `path` for TU `index`, and drops it if nobody needs it.
  void Unwatch(const std::string& path, size_t index);

  std::vector<CompileCommand> sources_;
  std::vector<std::vector<std::string>> headers_;  ///< Per entry of sources_.
  std::map<std::string, Watched> files_;           ///< Every watched path.
};

}  // namespace hotswap

#endif  // HOTSWAP_REBUILD_FILE_WATCHER_H_
