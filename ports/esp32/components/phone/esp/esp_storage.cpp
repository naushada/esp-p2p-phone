#include "esp_storage.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>

#include "esp_log.h"
#include "esp_spiffs.h"

namespace phone::esp {

namespace {
const char* TAG = "storage";

bool mountOne(const char* base, const char* label) {
  esp_vfs_spiffs_conf_t conf{};
  conf.base_path = base;
  conf.partition_label = label;
  conf.max_files = 6;
  conf.format_if_mount_failed = true;  // a fresh runtime partition is formatted; rofs is rewritten by flashing
  const auto err = esp_vfs_spiffs_register(&conf);
  if (err != ESP_OK) ESP_LOGE(TAG, "mount %s at %s failed: %s", label, base, esp_err_to_name(err));
  return err == ESP_OK;
}
}  // namespace

bool mountStorage() {
  const bool ro = mountOne("/etc/phone", "rofs");
  const bool rw = mountOne("/runtime", "runtime");
  return ro && rw;
}

std::optional<std::string> EspStorage::read(const std::string& path) const {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return std::nullopt;
  std::string out;
  char buf[256];
  std::size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return out;
}

bool EspStorage::write(const std::string& path, std::string_view data) {
  if (path.rfind("/etc/phone", 0) == 0) return false;  // read-only image
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  std::fclose(f);
  if (!ok) {
    ::unlink(path.c_str());
    return false;
  }
  stamps_[path] = clock_.now();
  return true;
}

bool EspStorage::remove(const std::string& path) {
  if (path.rfind("/etc/phone", 0) == 0) return false;
  stamps_.erase(path);
  return ::unlink(path.c_str()) == 0;
}

std::optional<hal::FileInfo> EspStorage::stat(const std::string& path) const {
  struct ::stat st{};
  if (::stat(path.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) return std::nullopt;
  hal::FileInfo info;
  info.size = static_cast<std::size_t>(st.st_size);
  auto it = stamps_.find(path);
  if (it != stamps_.end()) info.mtime = it->second;
  return info;
}

std::vector<std::string> EspStorage::list(const std::string& directory) const {
  std::vector<std::string> out;
  // SPIFFS has no directories: a path like /runtime/config is the mount point's file list.
  DIR* d = ::opendir(directory.c_str());
  if (!d) return out;
  while (const dirent* e = ::readdir(d)) out.emplace_back(e->d_name);
  ::closedir(d);
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace phone::esp
