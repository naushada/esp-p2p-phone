#include "hal/fakes/fake_audio.h"

#include <cmath>

namespace phone::hal {

bool FakeAudio::open(const AudioFormat& format) {
  if (format.sampleRateHz <= 0 || format.channels <= 0) return false;
  format_ = format;
  phase_ = 0;
  open_ = true;
  return true;
}

std::size_t FakeAudio::read(std::span<std::int16_t> out) {
  if (!open_) return 0;
  constexpr double kPi = 3.14159265358979323846;
  constexpr double kToneHz = 440.0;
  for (auto& sample : out) {
    const double t = static_cast<double>(phase_++) / static_cast<double>(format_.sampleRateHz);
    sample = static_cast<std::int16_t>(8000.0 * std::sin(2.0 * kPi * kToneHz * t));
  }
  return out.size();
}

std::size_t FakeAudio::write(std::span<const std::int16_t> in) {
  if (!open_) return 0;
  played_.insert(played_.end(), in.begin(), in.end());
  return in.size();
}

}  // namespace phone::hal
