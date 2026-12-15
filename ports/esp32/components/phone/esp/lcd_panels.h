// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/lcd_panels.h
// Created:     2026-12-15
// Description: The two SPI LCD panels behind esp::Panel (DESIGN 9a.1): St7789Panel (1.3" 240x240
//              IPS, esp_lcd driver) and Ili9341Panel (2.8" 240x320, in-tree init table over the
//              esp_lcd SPI panel-IO, because IDF 5.4 ships no ILI9341 driver). Both use the pins of
//              pins.h on SPI3; the first init() brings up the shared bus.
// ---------------------------------------------------------------------------
#pragma once
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "panel.h"

namespace phone::esp {

// Brings up the SPI3 bus shared by the LCD and the touch chip (safe to call twice).
bool initLcdBus();

class St7789Panel final : public Panel {
 public:
  bool init() override;
  PanelInfo info() const override { return PanelInfo{240, 240, true, false, false, false}; }
  bool drawBand(int x, int y, int w, int h, const std::uint16_t* rgb565) override;

 private:
  esp_lcd_panel_handle_t panel_{nullptr};
};

class Ili9341Panel final : public Panel {
 public:
  bool init() override;
  PanelInfo info() const override { return PanelInfo{320, 240, false, false, false, false}; }  // on its side: 320 across, 240 up (seen on the V1.1 module)
  bool drawBand(int x, int y, int w, int h, const std::uint16_t* rgb565) override;

 private:
  esp_lcd_panel_io_handle_t io_{nullptr};
};

}  // namespace phone::esp
