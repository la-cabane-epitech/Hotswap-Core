#include "hotswap/file_watcher.hpp"

#include <thread>

namespace fs = std::filesystem;

namespace hotswap {

FileWatcher::FileWatcher(std::vector<CompileCommand> commands) {
    for (auto &cc : commands) {
        std::error_code ec;
        auto t = fs::last_write_time(cc.file, ec);
        if (!ec)
            files_.push_back({std::move(cc), t});
    }
}

std::vector<CompileCommand> FileWatcher::changed() {
    std::vector<CompileCommand> out;
    for (auto &f : files_) {
        std::error_code ec;
        auto t = fs::last_write_time(f.command.file, ec);
        if (ec || t == f.mtime)
            continue;
        // Let the editor finish writing the file.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        f.mtime = fs::last_write_time(f.command.file, ec);
        out.push_back(f.command);
    }
    return out;
}

} // namespace hotswap
