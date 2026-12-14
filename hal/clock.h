// ---------------------------------------------------------------------------
// File:        hal/clock.h
// Created:     2026-12-14
// Description: HAL interface for the monotonic clock. All timers and timestamps use
//              std::chrono types from this clock, never raw integers.
// ---------------------------------------------------------------------------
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
