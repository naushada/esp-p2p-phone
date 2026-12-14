// ---------------------------------------------------------------------------
// File:        hal/storage.h
// Created:     2026-12-14
// Description: HAL interface for whole-file access to the filesystem (read, write,
//              remove, stat, list). Read-only mounts reject writes.
// ---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hal/clock.h"

namespace phone::hal {

struct FileInfo {
  std::size_t size{0};
  Clock::TimePoint mtime{};
};

// Whole-file access. Paths are absolute, '/' separated.
// The read-only root (/etc/phone) rejects write and remove.
class Storage {
 public:
  virtual ~Storage() = default;
  virtual std::optional<std::string> read(const std::string& path) const = 0;
  // False when the path is on a read-only mount or the write fails.
  virtual bool write(const std::string& path, std::string_view data) = 0;
  virtual bool remove(const std::string& path) = 0;
  virtual std::optional<FileInfo> stat(const std::string& path) const = 0;
  // File names (not paths) directly inside `directory`, sorted.
  virtual std::vector<std::string> list(const std::string& directory) const = 0;
};

}  // namespace phone::hal
