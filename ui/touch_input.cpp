#include "ui/touch_input.h"

#include <algorithm>

namespace phone::ui {

ScreenPoint mapTouch(int rawX, int rawY, const TouchCalibration& cal, int width, int height) {
  int rx = rawX, ry = rawY;
  int xMin = cal.rawXMin, xMax = cal.rawXMax, yMin = cal.rawYMin, yMax = cal.rawYMax;
  if (cal.swapXy) {
    std::swap(rx, ry);
    std::swap(xMin, yMin);
    std::swap(xMax, yMax);
  }
  auto scale = [](int v, int lo, int hi, int size) {
    if (hi <= lo || size <= 1) return 0;
    const long p = static_cast<long>(std::clamp(v, lo, hi) - lo) * (size - 1) / (hi - lo);
    return static_cast<int>(p);
  };
  int x = scale(rx, xMin, xMax, width);
  int y = scale(ry, yMin, yMax, height);
  if (cal.invertX) x = width - 1 - x;
  if (cal.invertY) y = height - 1 - y;
  return {x, y};
}

void TouchInput::setHandler(Handler handler) {
  handler_ = handler;
  if (inner_) inner_->setHandler(std::move(handler));
}

void TouchInput::feed(const std::optional<ScreenPoint>& point, int screenHeight) {
  if (point) {
    seenUp_ = 0;
    if (pressed_) return;  // a drag into the other half does not switch the button
    if (++seenDown_ < kPressSamples) return;
    pressed_ = zoneFor(point->y, screenHeight);
    if (handler_) handler_(hal::ButtonEvent{*pressed_, hal::ButtonEdge::Pressed});
  } else {
    seenDown_ = 0;
    if (!pressed_) return;
    if (++seenUp_ < kReleaseSamples) return;
    const hal::Button b = *pressed_;
    pressed_.reset();
    seenUp_ = 0;
    if (handler_) handler_(hal::ButtonEvent{b, hal::ButtonEdge::Released});
  }
}

}  // namespace phone::ui
