#include "config/polling_file_watcher.h"

namespace phone::config {

namespace {
std::string join(const std::string& dir, const std::string& name) {
  std::string p = dir;
  if (p.empty() || p.back() != '/') p.push_back('/');
  p.append(name);
  return p;
}
}  // namespace

std::map<std::string, PollingFileWatcher::Snapshot> PollingFileWatcher::scan() const {
  std::map<std::string, Snapshot> out;
  for (const auto& name : storage_.list(directory_)) {
    const auto path = join(directory_, name);
    if (auto info = storage_.stat(path)) out[path] = Snapshot{info->size, info->mtime};
  }
  return out;
}

bool PollingFileWatcher::watch(const std::string& directory, Callback callback) {
  directory_ = directory;
  callback_ = std::move(callback);
  known_ = scan();
  next_ = clock_.now() + interval_;
  active_ = true;
  return true;
}

void PollingFileWatcher::stop() {
  active_ = false;
  callback_ = nullptr;
  known_.clear();
}

void PollingFileWatcher::tick() {
  if (!active_ || clock_.now() < next_) return;
  next_ = clock_.now() + interval_;
  auto now = scan();
  std::vector<hal::FileEvent> events;
  for (const auto& [path, snap] : now) {
    auto it = known_.find(path);
    if (it == known_.end()) {
      events.push_back({hal::FileEventType::Created, path});
    } else if (it->second.size != snap.size || it->second.mtime != snap.mtime) {
      events.push_back({hal::FileEventType::Modified, path});
    }
  }
  for (const auto& [path, snap] : known_) {
    if (!now.count(path)) events.push_back({hal::FileEventType::Deleted, path});
  }
  known_ = std::move(now);
  if (!callback_) return;
  auto cb = callback_;  // the callback may stop() the watcher
  for (const auto& e : events) cb(e);
}

std::optional<hal::Clock::TimePoint> PollingFileWatcher::nextWake() const {
  if (!active_) return std::nullopt;
  return next_;
}

}  // namespace phone::config
