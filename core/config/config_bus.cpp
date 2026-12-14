#include "config/config_bus.h"

namespace phone::config {

ConfigBus::Token ConfigBus::subscribe(Section section, SectionHandler handler) {
  const Token t = next_++;
  sections_[t] = Entry{section, std::move(handler)};
  return t;
}

ConfigBus::Token ConfigBus::subscribeErrors(ErrorHandler handler) {
  const Token t = next_++;
  errors_[t] = std::move(handler);
  return t;
}

void ConfigBus::unsubscribe(Token token) {
  sections_.erase(token);
  errors_.erase(token);
}

void ConfigBus::publish(const Config& config, const std::vector<std::string>& changed, bool initial) {
  const auto snapshot = sections_;  // a handler may unsubscribe
  for (const auto& [token, entry] : snapshot) {
    if (sections_.count(token) == 0) continue;  // removed by an earlier handler
    ChangeSet cs;
    cs.initial = initial;
    for (const auto& path : changed) {
      if (sectionOf(path) == entry.section) cs.paths.push_back(path);
    }
    if (initial || !cs.paths.empty()) entry.handler(config, cs);
  }
}

void ConfigBus::publishErrors(const std::vector<ConfigError>& errors) {
  const auto snapshot = errors_;
  for (const auto& [token, handler] : snapshot) {
    if (errors_.count(token) != 0) handler(errors);
  }
}

}  // namespace phone::config
