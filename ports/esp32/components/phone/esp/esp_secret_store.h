// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_secret_store.h
// Created:     2026-12-14
// Description: SecretStore on the ESP32's NVS (namespace "p2p"). In the secure firmware flavor
//              (CONFIG_NVS_ENCRYPTION, flash encryption active) NVS is encrypted with a key that
//              lives in the encrypted nvs_keys partition, so the stored pair key cannot be read
//              out of the flash. In the plain flavor the same code stores it unencrypted.
//              nvs_flash_init() must have succeeded before use.
// ---------------------------------------------------------------------------
#pragma once
#include "hal/secret_store.h"

namespace phone::esp {

class EspSecretStore final : public hal::SecretStore {
 public:
  std::optional<std::string> get(std::string_view name) const override;
  bool set(std::string_view name, std::string_view value) override;
  bool erase(std::string_view name) override;
};

}  // namespace phone::esp
