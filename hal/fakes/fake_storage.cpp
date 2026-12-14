#include "hal/fakes/fake_storage.h"

namespace phone::hal {

std::string normalizePath(std::string_view path) {
  std::string s(path);
  while (s.size() > 1 && s.back() == '/') s.pop_back();
  return s;
}

std::string parentDirectory(const std::string& path) {
  const auto pos = path.rfind('/');
  if (pos == std::string::npos) return "";
  if (pos == 0) return "/";
  return path.substr(0, pos);
}

void FakeStorage::mountReadOnly(const std::string& prefix) { readOnly_.push_back(normalizePath(prefix)); }

void FakeStorage::seed(const std::string& path, std::string_view data) {
  files_[path] = Entry{std::string(data), clock_.now()};
}

bool FakeStorage::isReadOnly(const std::string& path) const {
  for (const auto& p : readOnly_) {
    if (path == p || path.compare(0, p.size() + 1, p + "/") == 0) return true;
  }
  return false;
}

std::optional<std::string> FakeStorage::read(const std::string& path) const {
  const auto it = files_.find(path);
  if (it == files_.end()) return std::nullopt;
  return it->second.data;
}

bool FakeStorage::write(const std::string& path, std::string_view data) {
  if (isReadOnly(path)) return false;
  const bool existed = files_.count(path) != 0;
  files_[path] = Entry{std::string(data), clock_.now()};
  notify(path, existed ? FileEventType::Modified : FileEventType::Created);
  return true;
}

bool FakeStorage::remove(const std::string& path) {
  if (isReadOnly(path)) return false;
  if (files_.erase(path) == 0) return false;
  notify(path, FileEventType::Deleted);
  return true;
}

std::optional<FileInfo> FakeStorage::stat(const std::string& path) const {
  const auto it = files_.find(path);
  if (it == files_.end()) return std::nullopt;
  return FileInfo{it->second.data.size(), it->second.mtime};
}

std::vector<std::string> FakeStorage::list(const std::string& directory) const {
  const std::string dir = normalizePath(directory);
  const std::string prefix = dir == "/" ? "/" : dir + "/";
  std::vector<std::string> names;
  for (const auto& [path, entry] : files_) {
    if (path.compare(0, prefix.size(), prefix) != 0) continue;
    const std::string rest = path.substr(prefix.size());
    if (!rest.empty() && rest.find('/') == std::string::npos) names.push_back(rest);
  }
  return names;  // std::map keeps them sorted
}

int FakeStorage::addListener(Listener listener) {
  const int id = nextListener_++;
  listeners_[id] = std::move(listener);
  return id;
}

void FakeStorage::removeListener(int id) { listeners_.erase(id); }

void FakeStorage::notify(const std::string& path, FileEventType type) {
  const auto snapshot = listeners_;  // a listener may add or remove listeners
  for (const auto& [id, listener] : snapshot) listener(path, type);
}

bool FakeFileWatcher::watch(const std::string& directory, Callback callback) {
  stop();
  const std::string dir = normalizePath(directory);
  listenerId_ = storage_.addListener([dir, callback = std::move(callback)](const std::string& path, FileEventType type) {
    if (parentDirectory(path) == dir) callback(FileEvent{type, path});
  });
  return true;
}

void FakeFileWatcher::stop() {
  if (listenerId_ != -1) {
    storage_.removeListener(listenerId_);
    listenerId_ = -1;
  }
}

}  // namespace phone::hal
