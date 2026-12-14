#include "esp_secret_store.h"

#include <string>

#include "nvs.h"

namespace phone::esp {

namespace {
constexpr const char* kNamespace = "p2p";

struct Handle {
  nvs_handle_t h{0};
  bool ok{false};
  explicit Handle(nvs_open_mode_t mode) { ok = nvs_open(kNamespace, mode, &h) == ESP_OK; }
  ~Handle() {
    if (ok) nvs_close(h);
  }
};
}  // namespace

std::optional<std::string> EspSecretStore::get(std::string_view name) const {
  Handle nvs(NVS_READONLY);
  if (!nvs.ok) return std::nullopt;
  const std::string key(name);
  size_t len = 0;
  if (nvs_get_str(nvs.h, key.c_str(), nullptr, &len) != ESP_OK || len == 0) return std::nullopt;
  std::string value(len, '\0');
  if (nvs_get_str(nvs.h, key.c_str(), value.data(), &len) != ESP_OK) return std::nullopt;
  value.resize(len - 1);  // drop the terminator nvs counts
  return value;
}

bool EspSecretStore::set(std::string_view name, std::string_view value) {
  Handle nvs(NVS_READWRITE);
  if (!nvs.ok) return false;
  const std::string key(name), val(value);
  return nvs_set_str(nvs.h, key.c_str(), val.c_str()) == ESP_OK && nvs_commit(nvs.h) == ESP_OK;
}

bool EspSecretStore::erase(std::string_view name) {
  Handle nvs(NVS_READWRITE);
  if (!nvs.ok) return false;
  const std::string key(name);
  const esp_err_t err = nvs_erase_key(nvs.h, key.c_str());
  if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return false;
  return nvs_commit(nvs.h) == ESP_OK;
}

}  // namespace phone::esp
