// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_input.h
// Created:     2026-12-14
// Description: hal::Input for the green CALL and red END buttons (active low,
//              internal pull-ups). poll() debounces (30 ms stable) and emits
//              Pressed/Released edges to the handler; the UI task calls it
//              every few milliseconds. Hold gestures live in the UI module.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>

#include "hal/clock.h"
#include "hal/ui.h"

namespace phone::esp {

class EspInput final : public hal::Input {
 public:
  explicit EspInput(const hal::Clock& clock) : clock_(clock) {}
  void init();
  void setHandler(Handler handler) override { handler_ = std::move(handler); }
  void poll();

 private:
  struct Line {
    int gpio;
    hal::Button button;
    bool stable{false};     // true = pressed, after debouncing
    bool candidate{false};
    hal::Clock::TimePoint since{};
  };
  const hal::Clock& clock_;
  Handler handler_;
  Line lines_[2];
};

}  // namespace phone::esp
