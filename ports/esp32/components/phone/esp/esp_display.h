// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_display.h
// Created:     2026-12-14
// Description: hal::Display on a 240x240 ST7789 SPI LCD (esp_lcd). Each status
//              row is rendered with the 5x7 font at 2x into a one-row RGB565
//              band and pushed to the panel; the backlight is a plain GPIO.
// ---------------------------------------------------------------------------
#pragma once
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "hal/ui.h"

namespace phone::esp {

class EspDisplay final : public hal::Display {
 public:
  bool init();
  void show(const std::vector<std::string>& rows) override;
  void setBacklight(bool on) override;

 private:
  esp_lcd_panel_handle_t panel_{nullptr};
};

}  // namespace phone::esp
