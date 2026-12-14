// ---------------------------------------------------------------------------
// File:        ports/linux/posix_storage.h
// Created:     2026-12-14
// Description: Storage on a real directory tree. Writes use a temporary file plus rename
//              so a watcher never sees a half-written file.
// ---------------------------------------------------------------------------
#pragma once
#include <filesystem>

#include "hal/clock.h"
#include "hal/storage.h"

namespace phone::linux_port {

// Storage on a real directory tree. Virtual paths are placed under `root`
// (use "/" to work on real absolute paths). Writes go to a temporary file in the
// same directory and are renamed into place, so a watcher never sees a half-written file.
// Read-only mounts are the operating system's business (permissions, --read-only).
class PosixStorage final : public hal::Storage {
 public:
  PosixStorage(std::filesystem::path root, const hal::Clock& clock) : root_(std::move(root)), clock_(clock) {}

  std::optional<std::string> read(const std::string& path) const override;
  bool write(const std::string& path, std::string_view data) override;
  bool remove(const std::string& path) override;
  std::optional<hal::FileInfo> stat(const std::string& path) const override;
  std::vector<std::string> list(const std::string& directory) const override;

 private:
  std::filesystem::path root_;
  const hal::Clock& clock_;
};

}  // namespace phone::linux_port
