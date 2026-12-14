#include "media/volume.h"

#include <algorithm>

#include "config/config.h"

namespace phone::media {
namespace {

int clampPct(int pct) { return std::clamp(pct, 0, 100); }

}  // namespace

VolumeState VolumeState::fromConfig(const config::AudioConfig& audio) {
  VolumeState v;
  v.ringPct = clampPct(audio.ringVolumePct);
  v.callPct = clampPct(audio.callVolumePct);
  v.stepPct = std::max(0, audio.volumeStepPct);
  return v;
}

int VolumeState::stepUp(VolumeMode mode) {
  int& level = mode == VolumeMode::Ring ? ringPct : callPct;
  level = clampPct(level + std::max(0, stepPct));
  return level;
}

int VolumeState::stepDown(VolumeMode mode) {
  int& level = mode == VolumeMode::Ring ? ringPct : callPct;
  level = clampPct(level - std::max(0, stepPct));
  return level;
}

int gainFactor(int pct) noexcept {
  const int p = clampPct(pct);
  return p * p;
}

void applyGain(std::span<std::int16_t> samples, int pct) {
  const int factor = gainFactor(pct);
  if (factor == 10000) return;
  if (factor == 0) {
    std::fill(samples.begin(), samples.end(), static_cast<std::int16_t>(0));
    return;
  }
  for (auto& s : samples) {
    const std::int32_t scaled = static_cast<std::int32_t>(s) * factor / 10000;  // |s| * 10000 < 2^31
    s = static_cast<std::int16_t>(std::clamp<std::int32_t>(scaled, -32768, 32767));
  }
}

}  // namespace phone::media
