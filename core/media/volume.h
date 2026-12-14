// ---------------------------------------------------------------------------
// File:        core/media/volume.h
// Created:     2026-12-14
// Description: Ring and call volume state (0-100 %, stepped by the hold-CALL / hold-END
//              gestures) and a software gain with a perceptual-ish curve for PCM buffers.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <span>

namespace phone::config {
struct AudioConfig;
}

namespace phone::media {

enum class VolumeMode { Ring, Call };

struct VolumeState {
  int ringPct{70};
  int callPct{70};
  int stepPct{10};

  static VolumeState fromConfig(const config::AudioConfig& audio);

  int pct(VolumeMode mode) const noexcept { return mode == VolumeMode::Ring ? ringPct : callPct; }
  // Both clamp the selected level to 0..100 and return the new level.
  int stepUp(VolumeMode mode);
  int stepDown(VolumeMode mode);
};

// Scales samples in place. The percentage maps to a linear factor of (pct/100)^2, i.e.
// 50 % is a quarter of the amplitude (-12 dB), which tracks loudness better than a
// straight linear scale. pct is clamped to 0..100; 0 gives exact silence, 100 leaves
// the samples untouched. Integer arithmetic only; results are clamped to int16 range.
void applyGain(std::span<std::int16_t> samples, int pct);

// The linear factor applied by applyGain(), in 1/10000 units (0..10000).
int gainFactor(int pct) noexcept;

}  // namespace phone::media
