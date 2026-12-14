// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_storage.h
// Created:     2026-12-14
// Description: hal::Storage on the VFS (SPIFFS partitions mounted at
//              /etc/phone for the read-only image and /runtime for runtime
//              config). SPIFFS is flat and keeps no mtimes, so this class
//              stamps files it writes itself; that is enough for the polling
//              watcher because only this code writes /runtime.
// ---------------------------------------------------------------------------
#pragma once
#include <map>

#include "hal/clock.h"
#include "hal/storage.h"

namespace phone::esp {

// Mounts both partitions. The read-only one is never written by this firmware.
bool mountStorage();

class EspStorage final : public hal::Storage {
 public:
  explicit EspStorage(const hal::Clock& clock) : clock_(clock) {}
  std::optional<std::string> read(const std::string& path) const override;
  bool write(const std::string& path, std::string_view data) override;
  bool remove(const std::string& path) override;
  std::optional<hal::FileInfo> stat(const std::string& path) const override;
  std::vector<std::string> list(const std::string& directory) const override;

 private:
  const hal::Clock& clock_;
  std::map<std::string, hal::Clock::TimePoint> stamps_;
};

}  // namespace phone::esp
