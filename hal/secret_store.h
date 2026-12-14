// ---------------------------------------------------------------------------
// File:        hal/secret_store.h
// Created:     2026-12-14
// Description: HAL interface for small named secrets (the per-pair Wi-Fi key). Unlike Storage it
//              is meant for values that must not sit in a plain file: on the ESP32 it is NVS,
//              which is encrypted in the secure firmware flavor. Values are never logged.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace phone::hal {

inline constexpr std::string_view kSecretPairPsk = "pair_psk";  // NVS key names are limited to 15 characters
inline constexpr std::string_view kSecretUnitName = "unit_name";  // not secret, but stored beside the key

class SecretStore {
 public:
  virtual ~SecretStore() = default;
  virtual std::optional<std::string> get(std::string_view name) const = 0;
  virtual bool set(std::string_view name, std::string_view value) = 0;
  virtual bool erase(std::string_view name) = 0;
};

}  // namespace phone::hal
