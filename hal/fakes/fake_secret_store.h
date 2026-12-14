// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_secret_store.h
// Created:     2026-12-14
// Description: In-memory SecretStore for host tests. failWrites makes set/erase fail.
// ---------------------------------------------------------------------------
#pragma once
#include <map>

#include "hal/secret_store.h"

namespace phone::hal {

class FakeSecretStore final : public SecretStore {
 public:
  bool failWrites{false};
  std::optional<std::string> get(std::string_view name) const override {
    const auto it = values_.find(std::string(name));
    if (it == values_.end()) return std::nullopt;
    return it->second;
  }
  bool set(std::string_view name, std::string_view value) override {
    if (failWrites) return false;
    values_[std::string(name)] = std::string(value);
    return true;
  }
  bool erase(std::string_view name) override {
    if (failWrites) return false;
    values_.erase(std::string(name));
    return true;
  }

 private:
  std::map<std::string, std::string> values_;
};

}  // namespace phone::hal
