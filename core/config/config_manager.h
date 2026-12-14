// ---------------------------------------------------------------------------
// File:        core/config/config_manager.h
// Created:     2026-12-14
// Description: Owns the live config: watches the runtime directory, debounces bursts of
//              file events, reloads, and publishes only what changed. Event-loop driven
//              through tick() and nextWake().
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "config/config_bus.h"
#include "config/config_loader.h"
#include "hal/clock.h"
#include "hal/file_watcher.h"
#include "hal/storage.h"

namespace phone::config {

struct ConfigManagerOptions {
  ConfigPaths paths;
  LuaLimits limits;
  std::chrono::milliseconds debounce{200};      // quiet time after the last file event
  std::chrono::milliseconds maxDelay{2000};     // never wait longer than this after the first event
  std::chrono::milliseconds watchRetry{5000};   // retry interval when the directory cannot be watched
};

// Owns the live config. Watches the runtime directory, waits for a burst of
// file events to settle (debounce), reloads, and publishes only what changed.
//
// Event-loop contract: call tick() whenever nextWake() is reached (and after any
// file event). Nothing here blocks or starts threads; all time comes from the Clock.
class ConfigManager {
 public:
  ConfigManager(const hal::Storage& storage, const hal::Clock& clock, hal::FileWatcher& watcher,
                ConfigManagerOptions options = {});
  ~ConfigManager();
  ConfigManager(const ConfigManager&) = delete;
  ConfigManager& operator=(const ConfigManager&) = delete;

  // Load once, deliver the initial config to subscribers, start watching.
  void start();

  // The config in effect now. Restart-required keys keep their boot-time values.
  const Config& config() const noexcept { return active_; }
  // Restart-required keys whose stored value differs from the running one.
  const std::vector<std::string>& pendingRestart() const noexcept { return pendingRestart_; }
  // Errors from the last load (empty when every file was accepted).
  const std::vector<ConfigError>& errors() const noexcept { return errors_; }
  bool watching() const noexcept { return watching_; }

  ConfigBus& bus() noexcept { return bus_; }

  // Earliest time tick() has work to do, or nullopt when idle.
  std::optional<hal::Clock::TimePoint> nextWake() const;
  void tick();
  // Reload now, ignoring the debounce.
  void reloadNow();

 private:
  void onFileEvent(const hal::FileEvent& event);
  bool tryWatch();
  void reload(bool initial);

  const hal::Clock& clock_;
  hal::FileWatcher& watcher_;
  ConfigManagerOptions options_;
  ConfigLoader loader_;
  ConfigBus bus_;

  Config active_;
  std::vector<std::string> pendingRestart_;
  std::vector<ConfigError> errors_;
  std::vector<std::string> publishedErrors_;  // as text, to publish only on change

  bool started_{false};
  bool watching_{false};
  std::optional<hal::Clock::TimePoint> nextWatchTry_;
  bool dirty_{false};
  hal::Clock::TimePoint firstEvent_{};
  hal::Clock::TimePoint lastEvent_{};
};

}  // namespace phone::config
