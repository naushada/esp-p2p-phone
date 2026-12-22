// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_audio.h
// Created:     2026-12-14
// Description: hal::AudioIo: the INMP441 MEMS microphone (32-bit slots, 24-bit
//              data, converted to 16-bit) and the MAX98357A amplifier, 8 kHz
//              mono. Separate clocks (breadboard): I2S0 receives, I2S1 sends
//              16-bit. Shared clocks (carrier): I2S0 does both, full duplex, so
//              the amplifier gets 32-bit slots too. See pins.h.
//              read() and write() never wait for long: a short timeout, then
//              the caller's 20 ms tick tries again.
// ---------------------------------------------------------------------------
#pragma once
#include "driver/i2s_std.h"
#include "hal/audio_io.h"

namespace phone::esp {

class EspAudio final : public hal::AudioIo {
 public:
  ~EspAudio() override { close(); }
  bool open(const hal::AudioFormat& format) override;
  void close() override;
  bool isOpen() const override { return open_; }
  std::size_t read(std::span<std::int16_t> out) override;
  std::size_t write(std::span<const std::int16_t> in) override;

 private:
  i2s_chan_handle_t rx_{nullptr};
  i2s_chan_handle_t tx_{nullptr};
  bool open_{false};
};

}  // namespace phone::esp
