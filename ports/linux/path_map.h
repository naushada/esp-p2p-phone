// ---------------------------------------------------------------------------
// File:        ports/linux/path_map.h
// Created:     2026-12-14
// Description: Maps virtual absolute paths onto a real root directory and refuses
//              relative paths and '..' so callers cannot escape the root.
// ---------------------------------------------------------------------------
#pragma once
#include <filesystem>
#include <optional>
#include <string_view>

namespace phone::linux_port {

// Maps a virtual absolute path ("/runtime/config/a.lua") to root + path.
// Relative paths and any ".." component are refused so a caller cannot escape the root.
inline std::optional<std::filesystem::path> resolveUnderRoot(const std::filesystem::path& root,
                                                             std::string_view virtualPath) {
  if (virtualPath.empty() || virtualPath.front() != '/') return std::nullopt;
  const std::filesystem::path rel = std::filesystem::path(virtualPath).relative_path();
  for (const auto& part : rel) {
    if (part == "..") return std::nullopt;
  }
  return root / rel;
}

}  // namespace phone::linux_port
