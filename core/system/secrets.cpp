#include "system/secrets.h"

#include "system/identity.h"

namespace phone::sys {

namespace {
constexpr std::string_view kPrefix = "P2P-PSK-";
constexpr std::string_view kSet = "P2P-PSK-SET";
constexpr std::string_view kClear = "P2P-PSK-CLEAR";
constexpr std::string_view kStatus = "P2P-PSK-STATUS";

std::string_view trimEol(std::string_view s) {
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.remove_suffix(1);
  return s;
}
}  // namespace

bool isValidPsk(std::string_view psk) {
  if (psk.size() < 8 || psk.size() > 63) return false;
  for (unsigned char c : psk) {
    if (c < 0x20 || c > 0x7e) return false;
  }
  return true;
}

SecretOutcome applySecrets(config::Config& config, const hal::SecretStore& store) {
  const auto stored = store.get(hal::kSecretPairPsk);
  if (!stored) return SecretOutcome::NoneStored;
  if (!isValidPsk(*stored)) return SecretOutcome::StoredButInvalid;  // keep the configured key; the caller logs it
  config.network.psk = *stored;
  return SecretOutcome::Applied;
}

namespace {
ProvisionReply handleNameLine(std::string_view line, hal::SecretStore& store) {
  constexpr std::string_view kNameSet = "P2P-NAME-SET";
  ProvisionReply r;
  r.handled = true;
  if (line == "P2P-NAME-STATUS") {
    const auto stored = store.get(hal::kSecretUnitName);
    r.text = "P2P-NAME-OK status " + (stored && !stored->empty() ? *stored : std::string("unset"));
  } else if (line == "P2P-NAME-CLEAR") {
    if (store.erase(hal::kSecretUnitName)) {
      r.text = "P2P-NAME-OK cleared";
      r.restart = true;
    } else {
      r.text = "P2P-NAME-ERR storage";
    }
  } else if (line.substr(0, kNameSet.size()) == kNameSet && (line.size() == kNameSet.size() || line[kNameSet.size()] == ' ')) {
    const std::string_view name = line.size() > kNameSet.size() ? line.substr(kNameSet.size() + 1) : std::string_view();
    if (!isValidUnitName(name)) {
      r.text = "P2P-NAME-ERR invalid (letters, digits and '-', 1 to 24 characters, not starting with '-')";
    } else if (!store.set(hal::kSecretUnitName, name)) {
      r.text = "P2P-NAME-ERR storage";
    } else {
      r.text = "P2P-NAME-OK set";
      r.restart = true;
    }
  } else {
    r.text = "P2P-NAME-ERR unknown command";
  }
  return r;
}
}  // namespace

ProvisionReply handleProvisioningLine(std::string_view rawLine, hal::SecretStore& store) {
  const std::string_view line = trimEol(rawLine);
  if (line.substr(0, 9) == "P2P-NAME-") return handleNameLine(line, store);
  if (line.substr(0, kPrefix.size()) != kPrefix) return {};

  ProvisionReply r;
  r.handled = true;
  if (line == kStatus) {
    const auto stored = store.get(hal::kSecretPairPsk);
    r.text = std::string("P2P-PSK-OK status ") + (stored ? "set" : "unset");
  } else if (line == kClear) {
    if (store.erase(hal::kSecretPairPsk)) {
      r.text = "P2P-PSK-OK cleared";
      r.restart = true;
    } else {
      r.text = "P2P-PSK-ERR storage";
    }
  } else if (line.substr(0, kSet.size()) == kSet && (line.size() == kSet.size() || line[kSet.size()] == ' ')) {
    const std::string_view key = line.size() > kSet.size() ? line.substr(kSet.size() + 1) : std::string_view();
    if (!isValidPsk(key)) {
      r.text = "P2P-PSK-ERR invalid (8 to 63 printable characters)";
    } else if (!store.set(hal::kSecretPairPsk, key)) {
      r.text = "P2P-PSK-ERR storage";
    } else {
      r.text = "P2P-PSK-OK set";
      r.restart = true;
    }
  } else {
    r.text = "P2P-PSK-ERR unknown command";
  }
  return r;
}

}  // namespace phone::sys
