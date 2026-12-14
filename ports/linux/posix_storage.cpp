#include "posix_storage.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

#include "path_map.h"

namespace phone::linux_port {

namespace fs = std::filesystem;

std::optional<std::string> PosixStorage::read(const std::string& path) const {
  const auto real = resolveUnderRoot(root_, path);
  if (!real) return std::nullopt;
  std::error_code ec;
  if (!fs::is_regular_file(*real, ec)) return std::nullopt;
  std::ifstream in(*real, std::ios::binary);
  if (!in) return std::nullopt;
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool PosixStorage::write(const std::string& path, std::string_view data) {
  const auto real = resolveUnderRoot(root_, path);
  if (!real) return false;
  std::error_code ec;
  fs::create_directories(real->parent_path(), ec);
  if (ec) return false;
  std::string tempName = ".";
  tempName += real->filename().string();
  tempName += ".tmp";
  const fs::path temp = real->parent_path() / tempName;
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out) {
      fs::remove(temp, ec);
      return false;
    }
  }
  fs::rename(temp, *real, ec);
  if (ec) {
    fs::remove(temp, ec);
    return false;
  }
  return true;
}

bool PosixStorage::remove(const std::string& path) {
  const auto real = resolveUnderRoot(root_, path);
  if (!real) return false;
  std::error_code ec;
  return fs::remove(*real, ec) && !ec;
}

std::optional<hal::FileInfo> PosixStorage::stat(const std::string& path) const {
  const auto real = resolveUnderRoot(root_, path);
  if (!real) return std::nullopt;
  std::error_code ec;
  if (!fs::is_regular_file(*real, ec)) return std::nullopt;
  const auto size = fs::file_size(*real, ec);
  if (ec) return std::nullopt;
  const auto written = fs::last_write_time(*real, ec);
  if (ec) return std::nullopt;
  // File times use the wall clock; express them on the HAL clock by their age.
  const auto age = fs::file_time_type::clock::now() - written;
  return hal::FileInfo{static_cast<std::size_t>(size),
                       clock_.now() - std::chrono::duration_cast<hal::Clock::Duration>(age)};
}

std::vector<std::string> PosixStorage::list(const std::string& directory) const {
  std::vector<std::string> names;
  const auto real = resolveUnderRoot(root_, directory);
  if (!real) return names;
  std::error_code ec;
  for (fs::directory_iterator it(*real, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code fileEc;
    if (it->is_regular_file(fileEc)) names.push_back(it->path().filename().string());
  }
  std::sort(names.begin(), names.end());
  return names;
}

}  // namespace phone::linux_port
