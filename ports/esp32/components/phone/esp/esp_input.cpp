#include "esp_input.h"

#include "driver/gpio.h"
#include "pins.h"

namespace phone::esp {

void EspInput::init() {
  lines_[0] = Line{kButtonCall, hal::Button::Call};
  lines_[1] = Line{kButtonEnd, hal::Button::End};
  for (auto& l : lines_) {
    gpio_config_t c{};
    c.pin_bit_mask = 1ULL << l.gpio;
    c.mode = GPIO_MODE_INPUT;
    c.pull_up_en = GPIO_PULLUP_ENABLE;
    c.pull_down_en = GPIO_PULLDOWN_DISABLE;
    c.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&c);
    l.since = clock_.now();
  }
}

void EspInput::poll() {
  using namespace std::chrono_literals;
  const auto now = clock_.now();
  for (auto& l : lines_) {
    const bool pressed = gpio_get_level(static_cast<gpio_num_t>(l.gpio)) == 0;
    if (pressed != l.candidate) {
      l.candidate = pressed;
      l.since = now;
    } else if (pressed != l.stable && now - l.since >= 30ms) {
      l.stable = pressed;
      if (handler_) handler_({l.button, pressed ? hal::ButtonEdge::Pressed : hal::ButtonEdge::Released});
    }
  }
}

}  // namespace phone::esp
