#include "system/identity.h"

#include <cstdio>

namespace phone::sys {

bool isValidUnitName(std::string_view name) {
  if (name.empty() || name.size() > kMaxUnitNameLength || name.front() == '-') return false;
  for (char c : name) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
    if (!ok) return false;
  }
  return true;
}

std::string defaultUserName(const hal::MacAddress& mac) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "phone-%02x%02x%02x", mac.bytes[3], mac.bytes[4], mac.bytes[5]);
  return buf;
}

std::string effectiveUserName(const config::Config& config, const hal::SecretStore& store, const hal::MacAddress& mac) {
  if (const auto stored = store.get(hal::kSecretUnitName); stored && isValidUnitName(*stored)) return *stored;
  if (!config.sip.user.empty()) return config.sip.user;
  return defaultUserName(mac);
}

}  // namespace phone::sys
