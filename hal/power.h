#pragma once
#include <optional>

namespace phone::hal {

struct BatteryStatus {
  int millivolts{0};
  bool charging{false};
  // Only when the hardware can tell (fuel gauge). 4xAA cells discharge almost
  // flat, so percent is usually derived above this layer from millivolts.
  std::optional<int> percent;
};

class Power {
 public:
  virtual ~Power() = default;
  virtual BatteryStatus read() const = 0;
};

}  // namespace phone::hal
