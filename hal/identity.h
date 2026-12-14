// ---------------------------------------------------------------------------
// File:        hal/identity.h
// Created:     2026-12-14
// Description: HAL interface for the unit's unique, stable identity: MAC address and a
//              node id text derived from it.
// ---------------------------------------------------------------------------
#pragma once
#include <string>

#include "hal/net_types.h"

namespace phone::hal {

// Unique, stable identity of this unit (ESP32: efuse MAC; Linux: configured).
class Identity {
 public:
  virtual ~Identity() = default;
  virtual MacAddress mac() const = 0;
  // Stable text id, e.g. "node-aabbccddeeff". Used for election tiebreaks and names.
  virtual std::string nodeId() const = 0;
};

}  // namespace phone::hal
