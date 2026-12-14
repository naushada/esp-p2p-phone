// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_storage.h
// Created:     2026-12-14
// Description: In-memory Storage with read-only mounts and fake-clock modification times,
//              plus a FakeFileWatcher that reports its changes like inotify.
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "hal/clock.h"
#include "hal/file_watcher.h"
#include "hal/storage.h"

namespace phone::hal {

// "/a/b/" -> "/a/b"; "/" stays "/".
std::string normalizePath(std::string_view path);
// "/a/b/c" -> "/a/b"; "/a" -> "/".
std::string parentDirectory(const std::string& path);

// In-memory filesystem with read-only mounts. Files carry the fake clock's time.
class FakeStorage final : public Storage {
 public:
  using Listener = std::function<void(const std::string& path, FileEventType type)>;

  explicit FakeStorage(const Clock& clock) : clock_(clock) {}

  // Everything at or under `prefix` rejects write() and remove().
  void mountReadOnly(const std::string& prefix);
  // Put a file in place regardless of read-only mounts and without events
  // (builds the read-only image).
  void seed(const std::string& path, std::string_view data);

  std::optional<std::string> read(const std::string& path) const override;
  bool write(const std::string& path, std::string_view data) override;
  bool remove(const std::string& path) override;
  std::optional<FileInfo> stat(const std::string& path) const override;
  std::vector<std::string> list(const std::string& directory) const override;

  int addListener(Listener listener);
  void removeListener(int id);

 private:
  struct Entry {
    std::string data;
    Clock::TimePoint mtime;
  };
  bool isReadOnly(const std::string& path) const;
  void notify(const std::string& path, FileEventType type);

  const Clock& clock_;
  std::map<std::string, Entry> files_;
  std::vector<std::string> readOnly_;
  std::map<int, Listener> listeners_;
  int nextListener_{1};
};

// Delivers FakeStorage changes for one directory, like inotify would.
class FakeFileWatcher final : public FileWatcher {
 public:
  explicit FakeFileWatcher(FakeStorage& storage) : storage_(storage) {}
  ~FakeFileWatcher() override { stop(); }

  bool watch(const std::string& directory, Callback callback) override;
  void stop() override;

 private:
  FakeStorage& storage_;
  int listenerId_{-1};
};

}  // namespace phone::hal
