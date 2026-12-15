// ---------------------------------------------------------------------------
// File:        ui/touch_input.h
// Created:     2026-12-15
// Description: Stylus touch as virtual buttons. A touch in the top half of the screen is the green
//              CALL button, in the bottom half the red END button; holding the stylus down gives the
//              same hold gesture (volume) as holding the button, because the UiController only sees
//              press and release edges. Pure logic (no hardware): the ESP port feeds it samples from
//              the XPT2046 after mapTouch() turned the raw readings into screen coordinates.
//              Debounced: a touch must be seen kPressSamples times in a row to count, and gone
//              kReleaseSamples times in a row to end (a resistive layer flickers at the edges).
// ---------------------------------------------------------------------------
#pragma once
#include <optional>

#include "hal/ui.h"

namespace phone::ui {

struct TouchCalibration {
  int rawXMin{200}, rawXMax{3900};
  int rawYMin{200}, rawYMax{3900};
  bool swapXy{false};
  bool invertX{false};
  bool invertY{false};
};

struct ScreenPoint {
  int x;
  int y;
};

// Touch pressure from the XPT2046 Z1 and Z2 readings (12 bit): about 0 when nothing touches the layer
// (Z1 near 0, Z2 near 4095), and rising with the pressure. This replaces the T_IRQ wire.
constexpr int kTouchPressureMin = 400;
inline int touchPressure(int z1, int z2) { return z1 + 4095 - z2; }
// z1 or z2 at 0 means the chip sent nothing (data line floating or not connected): not a touch.
inline bool isTouched(int z1, int z2) { return z2 > 0 && touchPressure(z1, z2) >= kTouchPressureMin; }
// A real position is never at the rails: all zeros or all ones is a dead data line.
inline bool plausiblePosition(int rawX, int rawY) { return rawX > 0 && rawX < 4095 && rawY > 0 && rawY < 4095; }

// Raw 12-bit XPT2046 readings to pixels of a width x height screen (clamped to the screen).
ScreenPoint mapTouch(int rawX, int rawY, const TouchCalibration& cal, int width, int height);

class TouchInput final : public hal::Input {
 public:
  static constexpr int kPressSamples = 2;
  static constexpr int kReleaseSamples = 3;

  // inner (may be null): the physical buttons, passed through unchanged.
  explicit TouchInput(hal::Input* inner) : inner_(inner) {}
  void setHandler(Handler handler) override;

  // One reading of the touch layer; call it on every UI loop pass. point is empty when not touched.
  void feed(const std::optional<ScreenPoint>& point, int screenHeight);

  hal::Button zoneFor(int y, int screenHeight) const { return y * 2 < screenHeight ? hal::Button::Call : hal::Button::End; }

 private:
  hal::Input* inner_;
  Handler handler_;
  int seenDown_{0};
  int seenUp_{0};
  std::optional<hal::Button> pressed_;
};

}  // namespace phone::ui
