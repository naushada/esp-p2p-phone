// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_audio.h
// Created:     2026-12-14
// Description: Fake AudioIo for tests: captures a continuous 440 Hz tone and records
//              everything played.
// ---------------------------------------------------------------------------
#pragma once
#include <vector>

#include "hal/audio_io.h"

namespace phone::hal {

// Capture is a 440 Hz sine tone (continuous across reads); playback is recorded.
class FakeAudio final : public AudioIo {
 public:
  bool open(const AudioFormat& format) override;
  void close() override { open_ = false; }
  bool isOpen() const override { return open_; }
  std::size_t read(std::span<std::int16_t> out) override;
  std::size_t write(std::span<const std::int16_t> in) override;

  const std::vector<std::int16_t>& played() const { return played_; }
  const AudioFormat& format() const { return format_; }

 private:
  bool open_{false};
  AudioFormat format_{};
  std::size_t phase_{0};  // samples produced so far
  std::vector<std::int16_t> played_;
};

}  // namespace phone::hal
