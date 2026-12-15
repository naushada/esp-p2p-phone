#include "xpt2046.h"

#include <algorithm>

#include "driver/gpio.h"
#include "esp_log.h"
#include "lcd_panels.h"
#include "pins.h"
#include "ui/touch_input.h"

namespace phone::esp {

namespace {
const char* TAG = "touch";
constexpr std::uint8_t kCmdX = 0xD0;  // start, channel X, 12 bit, differential
constexpr std::uint8_t kCmdY = 0x90;
constexpr std::uint8_t kCmdZ1 = 0xB1;  // pressure, first plate reading
constexpr std::uint8_t kCmdZ2 = 0xC1;  // pressure, second plate reading
}  // namespace

bool Xpt2046::init() {
  if (!initLcdBus()) return false;
  spi_device_interface_config_t dc{};
  dc.clock_speed_hz = 1 * 1000 * 1000;  // the chip is slow; 1 MHz is safe over breadboard wires
  dc.mode = 0;
  dc.spics_io_num = kTouchCs;
  dc.queue_size = 1;
  if (spi_bus_add_device(SPI3_HOST, &dc, &dev_) != ESP_OK) return false;
  // One reading at startup, with nothing touching: an answer of all zeros or all ones means the data line
  // (T_DO to GPIO 35) or the chip select (T_CS to GPIO 17) is not connected as expected.
  const int z1 = sample(kCmdZ1), z2 = sample(kCmdZ2), x = sample(kCmdX), y = sample(kCmdY);
  ESP_LOGI(TAG, "idle reading z1=%d z2=%d x=%d y=%d (untouched: z1 near 0, z2 near 4095)", z1, z2, x, y);
  ESP_LOGI(TAG, "XPT2046 ready (CS %d, DO %d, pressure detect, no IRQ)", kTouchCs, kTouchDo);
  return true;
}

int Xpt2046::sample(std::uint8_t command) {
  std::uint8_t tx[3] = {command, 0, 0};
  std::uint8_t rx[3] = {0, 0, 0};
  spi_transaction_t t{};
  t.length = 24;
  t.tx_buffer = tx;
  t.rx_buffer = rx;
  if (spi_device_transmit(dev_, &t) != ESP_OK) return -1;
  return ((rx[1] << 8) | rx[2]) >> 3 & 0x0FFF;
}

bool Xpt2046::pressed() {
  const int z1 = sample(kCmdZ1);
  const int z2 = sample(kCmdZ2);
  return z1 >= 0 && z2 >= 0 && ui::isTouched(z1, z2);
}

std::optional<RawTouch> Xpt2046::read() {
  if (dev_ == nullptr || !pressed()) return std::nullopt;
  int xs[3], ys[3];
  for (int i = 0; i < 3; ++i) {
    xs[i] = sample(kCmdX);
    ys[i] = sample(kCmdY);
    if (xs[i] < 0 || ys[i] < 0) return std::nullopt;
  }
  std::sort(xs, xs + 3);
  std::sort(ys, ys + 3);
  // Re-check the pressure: a release in the middle of the reading gives rubbish values.
  if (!pressed() || !ui::plausiblePosition(xs[1], ys[1])) return std::nullopt;
  return RawTouch{xs[1], ys[1]};
}

}  // namespace phone::esp
