#pragma once
#include "hal/clock.h"

namespace phone::hal {

// A clock that only moves when the test advances it.
class FakeClock final : public Clock {
 public:
  TimePoint now() const override { return now_; }
  void advance(Duration d) { now_ += d; }

 private:
  TimePoint now_{};
};

}  // namespace phone::hal
