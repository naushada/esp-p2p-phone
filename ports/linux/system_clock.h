// ---------------------------------------------------------------------------
// File:        ports/linux/system_clock.h
// Created:     2026-12-14
// Description: Linux Clock implementation backed by std::chrono::steady_clock.
// ---------------------------------------------------------------------------
#pragma once
#include "hal/clock.h"

namespace phone::linux_port {

class SystemClock final : public hal::Clock {
 public:
  TimePoint now() const override { return std::chrono::steady_clock::now(); }
};

}  // namespace phone::linux_port
