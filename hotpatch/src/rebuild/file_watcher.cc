#include "hotswap/rebuild/file_watcher.h"

#include <thread>

namespace fs = std::filesystem;

namespace hotswap {

FileWatcher::FileWatcher(std::vector<CompileCommand> commands) {
  for (auto& cc : commands) {
    std::error_code ec;
    if (!fs::exists(cc.file, ec)) continue;
    sources_.push_back(std::move(cc));
    headers_.emplace_back();
    Watch(sources_.back().file, sources_.size() - 1);
  }
}

size_t FileWatcher::header_count() const {
  size_t n = 0;
  for (const auto& [path, watched] : files_) {
    bool is_source = false;
    for (size_t i : watched.dependents) is_source |= sources_[i].file == path;
    n += !is_source;
  }
  return n;
}

bool FileWatcher::Watch(const std::string& path, size_t index) {
  auto it = files_.find(path);
  if (it == files_.end()) {
    std::error_code ec;
    auto t = fs::last_write_time(path, ec);
    if (ec) return false;
    it = files_.emplace(path, Watched{t, {}}).first;
  }
  it->second.dependents.insert(index);
  return true;
}

void FileWatcher::Unwatch(const std::string& path, size_t index) {
  auto it = files_.find(path);
  if (it == files_.end()) return;
  it->second.dependents.erase(index);
  if (it->second.dependents.empty()) files_.erase(it);
}

void FileWatcher::SetDependencies(const std::string& source,
                                  const std::vector<std::string>& headers) {
  for (size_t i = 0; i < sources_.size(); ++i) {
    if (sources_[i].file != source) continue;
    // Watch the new list first, so a header kept in both is never dropped
    // (and keeps its modification time).
    std::vector<std::string> kept;
    for (const std::string& h : headers)
      if (h != source && Watch(h, i)) kept.push_back(h);
    for (const std::string& h : headers_[i]) {
      bool still_used = false;
      for (const std::string& k : kept) still_used |= k == h;
      if (!still_used) Unwatch(h, i);
    }
    headers_[i] = std::move(kept);
  }
}

std::vector<FileWatcher::Change> FileWatcher::Changed() {
  std::vector<std::string> modified;
  for (const auto& [path, watched] : files_) {
    std::error_code ec;
    auto t = fs::last_write_time(path, ec);
    if (!ec && t != watched.mtime) modified.push_back(path);
  }
  if (modified.empty()) return {};

  // Let the editor finish writing the files (once for all of them).
  std::this_thread::sleep_for(std::chrono::milliseconds(50));

  std::vector<Change> out;
  std::set<size_t> queued;
  for (const std::string& path : modified) {
    Watched& w = files_.at(path);
    std::error_code ec;
    auto t = fs::last_write_time(path, ec);
    if (!ec) w.mtime = t;
    for (size_t i : w.dependents)
      if (queued.insert(i).second) out.push_back({sources_[i], path});
  }
  return out;
}

}  // namespace hotswap
