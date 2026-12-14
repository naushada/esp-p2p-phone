#pragma once
#include <chrono>

namespace phone::hal {

// Monotonic time source. All timers and timestamps in the project use
// std::chrono types, never raw integers.
class Clock {
 public:
  using TimePoint = std::chrono::steady_clock::time_point;
  using Duration = std::chrono::steady_clock::duration;

  virtual ~Clock() = default;
  virtual TimePoint now() const = 0;
};

}  // namespace phone::hal
