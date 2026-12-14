// ---------------------------------------------------------------------------
// File:        core/media/ring_tone.h
// Created:     2026-12-14
// Description: Ring tone generator: classic two-tone (440 + 480 Hz) 16-bit PCM during the
//              ON period, exact silence during OFF. Phase-accumulator and table based, so
//              it is deterministic; the cadence is exact to the sample and the tone is
//              faded in/out over 5 ms at each edge to avoid clicks.
// ---------------------------------------------------------------------------
#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

namespace phone::media {

class RingToneGenerator {
 public:
  // freqB == 0 gives a single tone. Peak level is about -6 dBFS (full volume is applied
  // later with applyGain()).
  RingToneGenerator(std::chrono::milliseconds ringOn, std::chrono::milliseconds ringOff, int sampleRate = 8000,
                    int freqA = 440, int freqB = 480);

  // Writes exactly out.size() samples, continuing where the last call stopped.
  void fill(std::span<std::int16_t> out);
  // Back to the first sample of an ON period (phase 0).
  void reset();

  std::size_t onSamples() const noexcept { return onSamples_; }
  std::size_t offSamples() const noexcept { return offSamples_; }
  std::size_t fadeSamples() const noexcept { return fadeSamples_; }

 private:
  static constexpr std::size_t kTableSize = 1024;
  std::int16_t next();

  std::size_t onSamples_;
  std::size_t offSamples_;
  std::size_t fadeSamples_;
  std::uint32_t stepA_;
  std::uint32_t stepB_;
  bool twoTones_;
  std::uint32_t phaseA_{0};
  std::uint32_t phaseB_{0};
  std::size_t pos_{0};  // position inside the ON+OFF cycle
  std::array<std::int16_t, kTableSize> table_;
};

}  // namespace phone::media
