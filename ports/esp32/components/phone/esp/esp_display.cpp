#include "esp_display.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "lcd_panels.h"
#include "pins.h"

namespace phone::esp {

namespace {
const char* TAG = "lcd";
}

bool EspDisplay::init(config::DisplayDriver driver) {
  if (driver == config::DisplayDriver::None) {
    ESP_LOGI(TAG, "display.driver = none");
    return false;
  }
  gpio_config_t bl{};
  bl.pin_bit_mask = 1ULL << kLcdBacklight;
  bl.mode = GPIO_MODE_OUTPUT;
  gpio_config(&bl);
  gpio_set_level(static_cast<gpio_num_t>(kLcdBacklight), 0);

  // The panel is never swapped for another one if it fails: the wrong init sequence can garble it.
  if (driver == config::DisplayDriver::Ili9341) {
    panel_ = std::make_unique<Ili9341Panel>();
  } else {
    panel_ = std::make_unique<St7789Panel>();
  }
  if (!panel_->init()) {
    ESP_LOGE(TAG, "panel init failed");
    panel_.reset();
    return false;
  }
  screen_ = std::make_unique<TextScreen>(*panel_);
  screen_->clear();
  return true;
}

void EspDisplay::setBacklight(bool on) { gpio_set_level(static_cast<gpio_num_t>(kLcdBacklight), on ? 1 : 0); }

void EspDisplay::show(const std::vector<std::string>& rows) {
  if (screen_) screen_->show(rows);
}

}  // namespace phone::esp
