#include "lcd_panels.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pins.h"

namespace phone::esp {

namespace {
const char* TAG = "lcd";
constexpr int kMaxBandPixels = 320 * 16;  // widest panel x one text band

}  // namespace

bool initLcdBus() {
  static bool done = false;
  if (done) return true;
  spi_bus_config_t bus{};
  bus.sclk_io_num = kLcdSclk;
  bus.mosi_io_num = kLcdMosi;
  bus.miso_io_num = kTouchDo;  // only the touch chip talks back; floating and unused without it
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = kMaxBandPixels * 2;
  if (spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;
  done = true;
  return true;
}

namespace {
bool newIo(esp_lcd_panel_io_handle_t* io, int mhz) {
  esp_lcd_panel_io_spi_config_t ioc{};
  ioc.dc_gpio_num = kLcdDc;
  ioc.cs_gpio_num = kLcdCs;
  ioc.pclk_hz = mhz * 1000 * 1000;
  ioc.lcd_cmd_bits = 8;
  ioc.lcd_param_bits = 8;
  ioc.spi_mode = 0;
  ioc.trans_queue_depth = 4;
  return esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(SPI3_HOST), &ioc, io) == ESP_OK;
}

struct InitStep {
  std::uint8_t cmd;
  std::uint8_t len;
  std::uint8_t data[15];
};

// The usual ILI9341 power-on sequence for 240x320 modules (RGB565, portrait, BGR filter order).
constexpr InitStep kIli9341Init[] = {
    {0xCF, 3, {0x00, 0xC1, 0x30}},
    {0xED, 4, {0x64, 0x03, 0x12, 0x81}},
    {0xE8, 3, {0x85, 0x00, 0x78}},
    {0xCB, 5, {0x39, 0x2C, 0x00, 0x34, 0x02}},
    {0xF7, 1, {0x20}},
    {0xEA, 2, {0x00, 0x00}},
    {0xC0, 1, {0x23}},  // power control 1
    {0xC1, 1, {0x10}},  // power control 2
    {0xC5, 2, {0x3E, 0x28}},  // VCOM 1
    {0xC7, 1, {0x86}},  // VCOM 2
    {0x36, 1, {0x48}},  // memory access: portrait, BGR
    {0x3A, 1, {0x55}},  // 16 bits per pixel
    {0xB1, 2, {0x00, 0x18}},  // frame rate
    {0xB6, 3, {0x08, 0x82, 0x27}},  // display function
    {0xF2, 1, {0x00}},  // 3-gamma off
    {0x26, 1, {0x01}},  // gamma curve 1
    {0xE0, 15, {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00}},
    {0xE1, 15, {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F}},
};
}  // namespace

bool St7789Panel::init() {
  if (!initLcdBus()) return false;
  esp_lcd_panel_io_handle_t io = nullptr;
  if (!newIo(&io, 20)) return false;
  esp_lcd_panel_dev_config_t pc{};
  pc.reset_gpio_num = kLcdRst;
  pc.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  pc.bits_per_pixel = 16;
  if (esp_lcd_new_panel_st7789(io, &pc, &panel_) != ESP_OK) return false;
  esp_lcd_panel_reset(panel_);
  esp_lcd_panel_init(panel_);
  esp_lcd_panel_invert_color(panel_, info().invert);  // IPS ST7789 modules are wired inverted
  esp_lcd_panel_disp_on_off(panel_, true);
  ESP_LOGI(TAG, "ST7789 ready (240x240)");
  return true;
}

bool St7789Panel::drawBand(int x, int y, int w, int h, const std::uint16_t* rgb565) {
  return panel_ != nullptr && esp_lcd_panel_draw_bitmap(panel_, x, y, x + w, y + h, rgb565) == ESP_OK;
}

bool Ili9341Panel::init() {
  if (!initLcdBus()) return false;
  gpio_config_t rst{};
  rst.pin_bit_mask = 1ULL << kLcdRst;
  rst.mode = GPIO_MODE_OUTPUT;
  gpio_config(&rst);
  gpio_set_level(static_cast<gpio_num_t>(kLcdRst), 0);
  vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(static_cast<gpio_num_t>(kLcdRst), 1);
  vTaskDelay(pdMS_TO_TICKS(120));
  if (!newIo(&io_, 40)) return false;
  for (const InitStep& s : kIli9341Init) {
    if (esp_lcd_panel_io_tx_param(io_, s.cmd, s.data, s.len) != ESP_OK) return false;
  }
  if (info().invert) esp_lcd_panel_io_tx_param(io_, 0x21, nullptr, 0);
  esp_lcd_panel_io_tx_param(io_, 0x11, nullptr, 0);  // sleep out
  vTaskDelay(pdMS_TO_TICKS(120));
  esp_lcd_panel_io_tx_param(io_, 0x29, nullptr, 0);  // display on
  ESP_LOGI(TAG, "ILI9341 ready (320x240)");
  return true;
}

bool Ili9341Panel::drawBand(int x, int y, int w, int h, const std::uint16_t* rgb565) {
  if (io_ == nullptr || w <= 0 || h <= 0) return false;
  const std::uint8_t col[4] = {static_cast<std::uint8_t>(x >> 8), static_cast<std::uint8_t>(x), static_cast<std::uint8_t>((x + w - 1) >> 8),
                               static_cast<std::uint8_t>(x + w - 1)};
  const std::uint8_t page[4] = {static_cast<std::uint8_t>(y >> 8), static_cast<std::uint8_t>(y), static_cast<std::uint8_t>((y + h - 1) >> 8),
                                static_cast<std::uint8_t>(y + h - 1)};
  if (esp_lcd_panel_io_tx_param(io_, 0x2A, col, 4) != ESP_OK) return false;
  if (esp_lcd_panel_io_tx_param(io_, 0x2B, page, 4) != ESP_OK) return false;
  // RGB565 is sent most significant byte first; the ESP32 holds the pixel little-endian.
  static std::uint16_t swapped[kMaxBandPixels];
  const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
  if (n > static_cast<std::size_t>(kMaxBandPixels)) return false;
  for (std::size_t i = 0; i < n; ++i) swapped[i] = static_cast<std::uint16_t>((rgb565[i] << 8) | (rgb565[i] >> 8));
  return esp_lcd_panel_io_tx_color(io_, 0x2C, swapped, n * 2) == ESP_OK;
}

}  // namespace phone::esp
