// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/xpt2046.h
// Created:     2026-12-15
// Description: XPT2046 resistive touch controller on the LCD module, on the SPI bus the display
//              already uses (own chip-select, GPIO 17). T_IRQ is not used: a touch is detected from the
//              chip's pressure reading (ui/touch_input.h). read() returns the raw 12-bit position,
//              the median of three, or nothing when not touched. Call it from the UI task only: that is the task that also draws,
//              so the two never use the shared bus at the same moment.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>

#include "driver/spi_master.h"

namespace phone::esp {

struct RawTouch {
  int x;
  int y;
};

class Xpt2046 {
 public:
  bool init();
  std::optional<RawTouch> read();

 private:
  int sample(std::uint8_t command);
  bool pressed();
  spi_device_handle_t dev_{nullptr};
};

}  // namespace phone::esp
