// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_display.h
// Created:     2026-12-14
// Description: hal::Display on the SPI LCD chosen by the Lua key display.driver (DESIGN 9a.1).
//              Owns the panel (St7789Panel or Ili9341Panel), the text renderer on top of it and
//              the backlight GPIO. init() returns false for driver "none" and when the panel
//              fails, and the screen is then mirrored to the serial UI only.
// ---------------------------------------------------------------------------
#pragma once
#include <memory>

#include "config/config.h"
#include "hal/ui.h"
#include "panel.h"
#include "text_screen.h"

namespace phone::esp {

class EspDisplay final : public hal::Display {
 public:
  bool init(config::DisplayDriver driver);
  void show(const std::vector<std::string>& rows) override;
  void setBacklight(bool on) override;
  PanelInfo panelInfo() const { return panel_ ? panel_->info() : PanelInfo{}; }

 private:
  std::unique_ptr<Panel> panel_;
  std::unique_ptr<TextScreen> screen_;
};

}  // namespace phone::esp
