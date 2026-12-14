#include "esp_display.h"

#include <array>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "font5x7.h"
#include "pins.h"

namespace phone::esp {

namespace {
const char* TAG = "lcd";
constexpr int kWidth = 240;
constexpr int kScale = 2;
constexpr int kCell = 11;                   // 5 columns * 2 + 1 gap: 21 characters across 231 px
constexpr int kBandHeight = 8 * kScale;     // 7 rows of the font + 1 gap
constexpr int kRowPitch = 70;               // vertical distance between status rows
constexpr int kTop = 40;
constexpr std::uint16_t kFg = 0xFFFF;       // white
constexpr std::uint16_t kBg = 0x0000;
}  // namespace

bool EspDisplay::init() {
  gpio_config_t bl{};
  bl.pin_bit_mask = 1ULL << kLcdBacklight;
  bl.mode = GPIO_MODE_OUTPUT;
  gpio_config(&bl);
  gpio_set_level(static_cast<gpio_num_t>(kLcdBacklight), 0);

  spi_bus_config_t bus{};
  bus.sclk_io_num = kLcdSclk;
  bus.mosi_io_num = kLcdMosi;
  bus.miso_io_num = -1;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = kWidth * kBandHeight * 2;
  if (spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  esp_lcd_panel_io_handle_t io = nullptr;
  esp_lcd_panel_io_spi_config_t ioc{};
  ioc.dc_gpio_num = kLcdDc;
  ioc.cs_gpio_num = kLcdCs;
  ioc.pclk_hz = 20 * 1000 * 1000;
  ioc.lcd_cmd_bits = 8;
  ioc.lcd_param_bits = 8;
  ioc.spi_mode = 0;
  ioc.trans_queue_depth = 4;
  if (esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(SPI3_HOST), &ioc, &io) != ESP_OK) return false;

  esp_lcd_panel_dev_config_t pc{};
  pc.reset_gpio_num = kLcdRst;
  pc.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  pc.bits_per_pixel = 16;
  if (esp_lcd_new_panel_st7789(io, &pc, &panel_) != ESP_OK) return false;
  esp_lcd_panel_reset(panel_);
  esp_lcd_panel_init(panel_);
  esp_lcd_panel_invert_color(panel_, true);  // IPS ST7789 modules are wired inverted
  esp_lcd_panel_disp_on_off(panel_, true);

  static std::array<std::uint16_t, kWidth * 8> clearBand;
  clearBand.fill(kBg);
  for (int y = 0; y < kWidth; y += 8) esp_lcd_panel_draw_bitmap(panel_, 0, y, kWidth, y + 8, clearBand.data());
  ESP_LOGI(TAG, "ST7789 ready");
  return true;
}

void EspDisplay::setBacklight(bool on) { gpio_set_level(static_cast<gpio_num_t>(kLcdBacklight), on ? 1 : 0); }

void EspDisplay::show(const std::vector<std::string>& rows) {
  if (!panel_) return;
  static std::array<std::uint16_t, kWidth * kBandHeight> band;
  for (std::size_t r = 0; r < rows.size() && r < 3; ++r) {
    band.fill(kBg);
    const auto& text = rows[r];
    for (std::size_t c = 0; c < text.size() && (c + 1) * kCell <= kWidth; ++c) {
      const char ch = text[c];
      if (ch < 0x20 || ch > 0x7E) continue;
      const auto* glyph = kFont5x7[ch - 0x20];
      for (int col = 0; col < 5; ++col) {
        for (int row = 0; row < 7; ++row) {
          if (!(glyph[col] & (1 << row))) continue;
          for (int dy = 0; dy < kScale; ++dy) {
            for (int dx = 0; dx < kScale; ++dx) {
              const int x = static_cast<int>(c) * kCell + col * kScale + dx;
              const int y = row * kScale + dy;
              band[static_cast<std::size_t>(y * kWidth + x)] = kFg;
            }
          }
        }
      }
    }
    const int y0 = kTop + static_cast<int>(r) * kRowPitch;
    esp_lcd_panel_draw_bitmap(panel_, 0, y0, kWidth, y0 + kBandHeight, band.data());
  }
}

}  // namespace phone::esp
