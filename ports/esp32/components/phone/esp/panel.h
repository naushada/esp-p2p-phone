// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/panel.h
// Created:     2026-12-15
// Description: Port-internal seam below hal::Display (DESIGN 9a.1): one SPI LCD panel that
//              can be initialised and can draw a rectangle of RGB565 pixels. Pure C++
//              (no ESP-IDF types) so the text renderer is tested on the host with a fake.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>

namespace phone::esp {

struct PanelInfo {
  int width{240};
  int height{240};
  bool invert{false};
  bool swapXy{false};
  bool mirrorX{false};
  bool mirrorY{false};
};

class Panel {
 public:
  virtual ~Panel() = default;
  virtual bool init() = 0;
  virtual PanelInfo info() const = 0;
  // Draws w x h RGB565 pixels with the top-left corner at (x, y); false if the panel rejects it.
  virtual bool drawBand(int x, int y, int w, int h, const std::uint16_t* rgb565) = 0;
};

}  // namespace phone::esp
