// ---------------------------------------------------------------------------
// File:        hal/file_watcher.h
// Created:     2026-12-14
// Description: HAL interface for watching one directory for created, modified and deleted
//              files (inotify on Linux).
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <string>

namespace phone::hal {

enum class FileEventType { Created, Modified, Deleted };

struct FileEvent {
  FileEventType type;
  std::string path;  // full path of the file
};

// Watches one directory (not recursive) for files created, modified or deleted.
// Events are raw; debouncing is done by the config layer.
class FileWatcher {
 public:
  using Callback = std::function<void(const FileEvent&)>;

  virtual ~FileWatcher() = default;
  virtual bool watch(const std::string& directory, Callback callback) = 0;
  virtual void stop() = 0;
};

}  // namespace phone::hal
