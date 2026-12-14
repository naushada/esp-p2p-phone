#include "config/config_manager.h"

#include <algorithm>

namespace phone::config {

namespace {
std::string baseName(const std::string& path) {
  const auto pos = path.rfind('/');
  return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::vector<std::string> errorTexts(const std::vector<ConfigError>& errors) {
  std::vector<std::string> out;
  out.reserve(errors.size());
  for (const auto& e : errors) out.push_back(e.toString());
  return out;
}
}  // namespace

ConfigManager::ConfigManager(const hal::Storage& storage, const hal::Clock& clock, hal::FileWatcher& watcher,
                             ConfigManagerOptions options)
    : clock_(clock), watcher_(watcher), options_(options), loader_(storage, options.paths, options.limits) {}

ConfigManager::~ConfigManager() { watcher_.stop(); }

void ConfigManager::start() {
  if (started_) return;
  started_ = true;
  reload(/*initial=*/true);
  tryWatch();
}

bool ConfigManager::tryWatch() {
  watching_ = watcher_.watch(options_.paths.runtimeDir, [this](const hal::FileEvent& e) { onFileEvent(e); });
  nextWatchTry_ = watching_ ? std::nullopt : std::optional<hal::Clock::TimePoint>(clock_.now() + options_.watchRetry);
  return watching_;
}

void ConfigManager::onFileEvent(const hal::FileEvent& event) {
  if (!isConfigFileName(baseName(event.path)) && event.path != options_.paths.runtimeDir) return;
  const auto now = clock_.now();
  if (!dirty_) firstEvent_ = now;
  dirty_ = true;
  lastEvent_ = now;
}

std::optional<hal::Clock::TimePoint> ConfigManager::nextWake() const {
  std::optional<hal::Clock::TimePoint> wake;
  if (dirty_) wake = std::min(lastEvent_ + options_.debounce, firstEvent_ + options_.maxDelay);
  if (nextWatchTry_ && (!wake || *nextWatchTry_ < *wake)) wake = nextWatchTry_;
  return wake;
}

void ConfigManager::tick() {
  if (!started_) return;
  const auto now = clock_.now();
  if (!watching_ && nextWatchTry_ && now >= *nextWatchTry_) {
    if (tryWatch()) {  // files may have changed while we were not watching
      dirty_ = true;
      firstEvent_ = lastEvent_ = now;
    }
  }
  if (dirty_ && now >= std::min(lastEvent_ + options_.debounce, firstEvent_ + options_.maxDelay)) reload(false);
}

void ConfigManager::reloadNow() {
  if (started_) reload(false);
}

void ConfigManager::reload(bool initial) {
  dirty_ = false;
  LoadResult loaded = loader_.load();

  std::vector<std::string> changed;
  if (initial) {
    active_ = loaded.config;
    pendingRestart_.clear();
  } else {
    Config next = applyKeepingRestartKeys(active_, loaded.config);
    pendingRestart_.clear();
    for (auto& path : changedPaths(active_, loaded.config)) {
      if (requiresRestart(path)) pendingRestart_.push_back(std::move(path));
    }
    changed = changedPaths(active_, next);
    active_ = std::move(next);
  }
  errors_ = std::move(loaded.errors);

  if (initial || !changed.empty()) bus_.publish(active_, changed, initial);

  auto texts = errorTexts(errors_);
  if (texts != publishedErrors_) {
    publishedErrors_ = std::move(texts);
    bus_.publishErrors(errors_);
  }
}

}  // namespace phone::config
