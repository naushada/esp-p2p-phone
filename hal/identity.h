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
