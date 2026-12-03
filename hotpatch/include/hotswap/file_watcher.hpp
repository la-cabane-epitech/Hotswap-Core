/**
 * @file file_watcher.hpp
 * @brief Detects which source files were saved.
 */
#pragma once

#include "hotswap/compile_db.hpp"

#include <chrono>
#include <filesystem>
#include <vector>

namespace hotswap {

/**
 * @brief Watches the sources listed in `compile_commands.json`.
 *
 * Polling implementation: the modification time of every file is compared on
 * each call to changed(). Simple and portable; an `inotify` (Linux) or
 * `FSEvents` (macOS) backend could replace it behind the same interface.
 */
class FileWatcher {
public:
    /** @brief Time to wait between two calls to changed(). */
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
    std::vector<CompileCommand> changed();

private:
    struct Entry {
        CompileCommand command;
        std::filesystem::file_time_type mtime;
    };
    std::vector<Entry> files_;
};

} // namespace hotswap
