// ---------------------------------------------------------------------------
// File:        core/config/config_bus.h
// Created:     2026-12-14
// Description: Publish/subscribe for config changes. A module subscribes to the one
//              section it owns and is called only when a key of that section changed;
//              error subscribers get the list of rejected files.
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "config/config.h"
#include "config/config_diff.h"

namespace phone::config {

struct ChangeSet {
  bool initial{false};            // first delivery after start(); `paths` is empty
  std::vector<std::string> paths; // changed keys inside the subscribed section
};

// Publish/subscribe for config changes. A module subscribes to the one section
// it owns and is called only when a key of that section changed. Single
// threaded: call from the event loop. Handlers may unsubscribe.
class ConfigBus {
 public:
  using Token = int;
  using SectionHandler = std::function<void(const Config&, const ChangeSet&)>;
  using ErrorHandler = std::function<void(const std::vector<ConfigError>&)>;

  Token subscribe(Section section, SectionHandler handler);
  Token subscribeErrors(ErrorHandler handler);
  void unsubscribe(Token token);

  // Calls each section's subscribers once, only if that section has changes
  // (or `initial`). `changed` holds dotted paths from changedPaths().
  void publish(const Config& config, const std::vector<std::string>& changed, bool initial);
  void publishErrors(const std::vector<ConfigError>& errors);

 private:
  struct Entry {
    Section section;
    SectionHandler handler;
  };
  std::map<Token, Entry> sections_;
  std::map<Token, ErrorHandler> errors_;
  Token next_{1};
};

}  // namespace phone::config
