// ---------------------------------------------------------------------------
// File:        core/config/polling_file_watcher.h
// Created:     2026-12-14
// Description: hal::FileWatcher for ports without inotify (ESP-IDF): lists the
//              watched directory through hal::Storage at a fixed interval and
//              reports created, modified (size or mtime changed) and deleted
//              files. The first scan after watch() is the baseline and reports
//              nothing. The owner calls tick().
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <map>
#include <optional>
#include <string>

#include "hal/clock.h"
#include "hal/file_watcher.h"
#include "hal/storage.h"

namespace phone::config {

class PollingFileWatcher final : public hal::FileWatcher {
 public:
  PollingFileWatcher(const hal::Storage& storage, const hal::Clock& clock,
                     std::chrono::milliseconds interval = std::chrono::milliseconds(1000))
      : storage_(storage), clock_(clock), interval_(interval) {}

  bool watch(const std::string& directory, Callback callback) override;
  void stop() override;

  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const;

 private:
  struct Snapshot {
    std::size_t size{0};
    hal::Clock::TimePoint mtime{};
  };
  std::map<std::string, Snapshot> scan() const;

  const hal::Storage& storage_;
  const hal::Clock& clock_;
  std::chrono::milliseconds interval_;
  std::string directory_;
  Callback callback_;
  std::map<std::string, Snapshot> known_;
  hal::Clock::TimePoint next_{};
  bool active_{false};
};

}  // namespace phone::config
