#include "config/config_loader.h"

namespace phone::config {

namespace {
bool isConfigFile(const std::string& name) {
  constexpr std::string_view kExt = ".lua";
  return name.size() > kExt.size() && name.front() != '.' &&
         name.compare(name.size() - kExt.size(), kExt.size(), kExt) == 0;
}
}  // namespace

void ConfigLoader::applyDirectory(const std::string& dir, Value& merged, LoadResult& result) const {
  for (const std::string& name : storage_.list(dir)) {
    if (!isConfigFile(name)) continue;
    const std::string path = (dir == "/" ? "" : dir) + "/" + name;

    const auto source = storage_.read(path);
    if (!source) {
      result.errors.push_back({path, "", "cannot read file"});
      continue;
    }
    LuaResult lua = evaluateConfigChunk(*source, path, limits_);
    if (!lua.value) {
      result.errors.push_back({path, "", lua.error});
      continue;
    }
    // `merged` is always valid, so any error here belongs to this file.
    Value tentative = Value::merge(merged, *lua.value);
    ParseResult parsed = parseConfig(tentative);
    if (!parsed.ok()) {
      for (auto& e : parsed.errors) {
        e.file = path;
        result.errors.push_back(std::move(e));
      }
      continue;
    }
    merged = std::move(tentative);
    result.accepted.push_back(path);
  }
}

LoadResult ConfigLoader::load() const {
  LoadResult result;
  Value merged = Value::makeObject();
  applyDirectory(paths_.defaultsDir, merged, result);
  applyDirectory(paths_.runtimeDir, merged, result);
  result.config = parseConfig(merged).config;
  return result;
}

}  // namespace phone::config
