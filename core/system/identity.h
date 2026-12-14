// ---------------------------------------------------------------------------
// File:        core/system/identity.h
// Created:     2026-12-14
// Description: What a unit calls itself. The SIP user (From, Contact, mDNS user=) is stable and
//              needs no coordination, so it never depends on which unit is leader:
//                1. the name stored on the unit (scripts/provision_name.py, in NVS), else
//                2. sip.user from the Lua config, if set, else
//                3. phone-<last 3 MAC bytes in hex>, the same label as the mDNS host name.
//              Names are letters, digits and '-', 1 to 24 characters, not starting with '-'.
// ---------------------------------------------------------------------------
#pragma once
#include <string>
#include <string_view>

#include "config/config.h"
#include "hal/net_types.h"
#include "hal/secret_store.h"

namespace phone::sys {

inline constexpr std::size_t kMaxUnitNameLength = 24;

bool isValidUnitName(std::string_view name);

// "phone-a1b2c3" from the last three bytes of the MAC.
std::string defaultUserName(const hal::MacAddress& mac);

// The user this unit puts in its From and advertises over mDNS.
std::string effectiveUserName(const config::Config& config, const hal::SecretStore& store, const hal::MacAddress& mac);

}  // namespace phone::sys
