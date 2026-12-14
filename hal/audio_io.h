// ---------------------------------------------------------------------------
// File:        hal/audio_io.h
// Created:     2026-12-14
// Description: HAL interface for 16-bit PCM capture (microphone) and playback (speaker).
//              Calls never block and return the number of samples handled.
// ---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace phone::hal {

struct AudioFormat {
  int sampleRateHz{8000};
  int channels{1};
};

// 16-bit PCM capture and playback. Calls never block: they transfer what is
// available and return the number of samples handled.
class AudioIo {
 public:
  virtual ~AudioIo() = default;
  virtual bool open(const AudioFormat& format) = 0;
  virtual void close() = 0;
  virtual bool isOpen() const = 0;
  virtual std::size_t read(std::span<std::int16_t> out) = 0;
  virtual std::size_t write(std::span<const std::int16_t> in) = 0;
};

}  // namespace phone::hal
