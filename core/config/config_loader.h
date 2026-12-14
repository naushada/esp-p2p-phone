// ---------------------------------------------------------------------------
// File:        core/config/config_loader.h
// Created:     2026-12-14
// Description: Loads and layers the Lua config files: /etc/phone first, then
//              /runtime/config (sorted, later wins per key). A bad file is rejected whole
//              and the rest are kept.
// ---------------------------------------------------------------------------
#pragma once
#include <string>
#include <vector>

#include "config/config.h"
#include "config/lua_loader.h"
#include "hal/storage.h"

namespace phone::config {

struct ConfigPaths {
  std::string defaultsDir{"/etc/phone"};       // read-only image
  std::string runtimeDir{"/runtime/config"};   // writable, watched
};

// True for "*.lua" names that do not start with '.'.
bool isConfigFileName(const std::string& name);

struct LoadResult {
  Config config;                        // always usable; defaults where nothing valid was loaded
  std::vector<std::string> accepted;    // files applied, in order
  std::vector<ConfigError> errors;      // one or more per rejected file
};

// Applies every "*.lua" in the defaults directory, then in the runtime directory
// (each sorted by name; later wins key by key; lists are replaced, not merged).
// A file that fails to run, has unknown keys, bad values, or would make the
// combined config invalid is rejected as a whole and the rest is kept.
// Files starting with '.' are ignored (editor temp files).
class ConfigLoader {
 public:
  explicit ConfigLoader(const hal::Storage& storage, ConfigPaths paths = {}, LuaLimits limits = {})
      : storage_(storage), paths_(std::move(paths)), limits_(limits) {}

  LoadResult load() const;

 private:
  void applyDirectory(const std::string& dir, Value& merged, LoadResult& result) const;

  const hal::Storage& storage_;
  ConfigPaths paths_;
  LuaLimits limits_;
};

}  // namespace phone::config
