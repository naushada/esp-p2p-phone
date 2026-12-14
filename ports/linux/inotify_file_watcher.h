// ---------------------------------------------------------------------------
// File:        ports/linux/inotify_file_watcher.h
// Created:     2026-12-14
// Description: Linux inotify implementation of FileWatcher for one directory. No thread:
//              the owner polls fd() and calls dispatch().
// ---------------------------------------------------------------------------
#pragma once
#include <filesystem>
#include <string>

#include "hal/file_watcher.h"

namespace phone::linux_port {

// Linux inotify implementation of FileWatcher for one directory (not recursive).
// The directory is a virtual path placed under `root`; events carry virtual paths.
//
// No thread is started. The owner adds fd() to its event loop (poll/epoll,
// readable) and calls dispatch() when it is readable. dispatch() never blocks.
class InotifyFileWatcher final : public hal::FileWatcher {
 public:
  explicit InotifyFileWatcher(std::filesystem::path root);
  ~InotifyFileWatcher() override;
  InotifyFileWatcher(const InotifyFileWatcher&) = delete;
  InotifyFileWatcher& operator=(const InotifyFileWatcher&) = delete;

  bool watch(const std::string& directory, Callback callback) override;
  void stop() override;

  int fd() const noexcept { return fd_; }
  void dispatch();

 private:
  std::filesystem::path root_;
  int fd_{-1};
  int watchDescriptor_{-1};
  std::string directory_;
  Callback callback_;
};

}  // namespace phone::linux_port
