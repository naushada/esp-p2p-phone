// ---------------------------------------------------------------------------
// File:        core/system/secrets.h
// Created:     2026-12-14
// Description: The per-pair Wi-Fi key and how it gets into a unit (Phase 11).
//              - applySecrets(): overrides network.psk with the key from the SecretStore (NVS on the
//                ESP32, encrypted in the secure flavor). It wins over any Lua file, which stays only
//                as a plaintext fallback for development.
//              - handleProvisioningLine(): the three serial commands a host script sends to store,
//                clear or query the key. Replies never contain the key.
//                  P2P-PSK-SET <key>   P2P-PSK-CLEAR   P2P-PSK-STATUS
//                and the unit's name (not secret; the SIP user, see system/identity.h):
//                  P2P-NAME-SET <name>   P2P-NAME-CLEAR   P2P-NAME-STATUS
// ---------------------------------------------------------------------------
#pragma once
#include <string>
#include <string_view>

#include "config/config.h"
#include "hal/secret_store.h"

namespace phone::sys {

// WPA2 passphrase: 8..63 printable ASCII characters (space allowed).
bool isValidPsk(std::string_view psk);

enum class SecretOutcome { NoneStored, Applied, StoredButInvalid };

// Replaces config.network.psk with the stored pair key, if there is a valid one.
SecretOutcome applySecrets(config::Config& config, const hal::SecretStore& store);

struct ProvisionReply {
  bool handled{false};  // false: not a provisioning line, leave it to the caller
  bool restart{false};  // the key changed: the unit must restart to use it
  std::string text;     // one line, no newline, never contains the key
};

ProvisionReply handleProvisioningLine(std::string_view line, hal::SecretStore& store);

}  // namespace phone::sys
