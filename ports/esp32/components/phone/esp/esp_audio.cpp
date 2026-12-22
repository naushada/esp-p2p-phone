#include "esp_audio.h"

#include <array>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "pins.h"

namespace phone::esp {

namespace {
const char* TAG = "audio";
constexpr TickType_t kIoWait = pdMS_TO_TICKS(5);

template <typename Config>
void fillGpio(Config& cfg, int bclk, int ws, int dout, int din) {
  cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  cfg.gpio_cfg.bclk = static_cast<gpio_num_t>(bclk);
  cfg.gpio_cfg.ws = static_cast<gpio_num_t>(ws);
  cfg.gpio_cfg.dout = dout < 0 ? I2S_GPIO_UNUSED : static_cast<gpio_num_t>(dout);
  cfg.gpio_cfg.din = din < 0 ? I2S_GPIO_UNUSED : static_cast<gpio_num_t>(din);
  cfg.gpio_cfg.invert_flags.mclk_inv = false;
  cfg.gpio_cfg.invert_flags.bclk_inv = false;
  cfg.gpio_cfg.invert_flags.ws_inv = false;
}
}  // namespace

bool EspAudio::open(const hal::AudioFormat& format) {
  if (open_) return true;
  if (format.channels != 1) return false;
  const auto rate = static_cast<std::uint32_t>(format.sampleRateHz);

  i2s_chan_config_t rxc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  rxc.dma_desc_num = 4;
  rxc.dma_frame_num = 160;
  rxc.auto_clear = kAudioSharedClock;  // full duplex: this config also serves the sender
  // Shared clocks: both directions must come from one call on one port.
  if (i2s_new_channel(&rxc, kAudioSharedClock ? &tx_ : nullptr, &rx_) != ESP_OK) return false;
  i2s_std_config_t rxs = {};
  rxs.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);
  rxs.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
  rxs.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;  // INMP441 L/R pin to GND
  fillGpio(rxs, kMicBclk, kMicWs, kAudioSharedClock ? kAmpDout : -1, kMicDin);

  i2s_chan_config_t txc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  txc.dma_desc_num = 4;
  txc.dma_frame_num = 160;
  txc.auto_clear = true;  // silence, not a repeated buffer, on underrun
  if (!kAudioSharedClock && i2s_new_channel(&txc, &tx_, nullptr) != ESP_OK) {
    close();
    return false;
  }
  i2s_std_config_t txs = {};
  txs.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);
  if constexpr (kAudioSharedClock) {  // both directions need the same slot width
    txs.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
  } else {
    txs.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
  }
  txs.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;  // the same mono sample on left and right: a MAX98357A in right-channel mode (SD pin) stays audible
  fillGpio(txs, kAmpBclk, kAmpLrc, kAmpDout, kAudioSharedClock ? kMicDin : -1);

  if (i2s_channel_init_std_mode(rx_, &rxs) != ESP_OK || i2s_channel_init_std_mode(tx_, &txs) != ESP_OK ||
      i2s_channel_enable(rx_) != ESP_OK || i2s_channel_enable(tx_) != ESP_OK) {
    ESP_LOGE(TAG, "I2S setup failed");
    close();
    return false;
  }
  open_ = true;
  return true;
}

void EspAudio::close() {
  for (auto* ch : {&rx_, &tx_}) {
    if (*ch) {
      i2s_channel_disable(*ch);
      i2s_del_channel(*ch);
      *ch = nullptr;
    }
  }
  open_ = false;
}

std::size_t EspAudio::read(std::span<std::int16_t> out) {
  if (!open_) return 0;
  std::array<std::int32_t, 160> raw;
  std::size_t done = 0;
  while (done < out.size()) {
    const std::size_t want = std::min(raw.size(), out.size() - done);
    std::size_t bytes = 0;
    if (i2s_channel_read(rx_, raw.data(), want * sizeof(std::int32_t), &bytes, kIoWait) != ESP_OK || bytes == 0) break;
    const std::size_t got = bytes / sizeof(std::int32_t);
    for (std::size_t i = 0; i < got; ++i) out[done + i] = static_cast<std::int16_t>(raw[i] >> 14);  // 24-bit data to 16-bit with 2 bits headroom
    done += got;
    if (got < want) break;
  }
  return done;
}

std::size_t EspAudio::write(std::span<const std::int16_t> in) {
  if (!open_) return 0;
  if constexpr (!kAudioSharedClock) {
    std::size_t bytes = 0;
    if (i2s_channel_write(tx_, in.data(), in.size() * sizeof(std::int16_t), &bytes, kIoWait) != ESP_OK) return 0;
    return bytes / sizeof(std::int16_t);
  }
  // 32-bit slots: the sample goes in the top half.
  std::array<std::int32_t, 160> raw;
  std::size_t done = 0;
  while (done < in.size()) {
    const std::size_t want = std::min(raw.size(), in.size() - done);
    for (std::size_t i = 0; i < want; ++i) raw[i] = static_cast<std::int32_t>(in[done + i]) * 65536;
    std::size_t bytes = 0;
    const esp_err_t err = i2s_channel_write(tx_, raw.data(), want * sizeof(std::int32_t), &bytes, kIoWait);
    done += bytes / sizeof(std::int32_t);  // a timeout may still have taken part of the buffer
    if (err != ESP_OK || bytes < want * sizeof(std::int32_t)) break;
  }
  return done;
}

}  // namespace phone::esp
