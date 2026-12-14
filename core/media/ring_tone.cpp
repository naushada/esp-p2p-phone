#include "media/ring_tone.h"

#include <algorithm>
#include <cmath>

namespace phone::media {
namespace {

constexpr int kToneAmplitude = 8000;  // per tone; two tones peak at 16000 (-6 dBFS)
constexpr int kFadeMs = 5;

std::size_t samplesFor(std::chrono::milliseconds d, int rate) {
  const std::int64_t ms = std::max<std::int64_t>(0, d.count());
  return static_cast<std::size_t>(ms * rate / 1000);
}

std::uint32_t stepFor(int freq, int rate) {
  return static_cast<std::uint32_t>((static_cast<std::uint64_t>(std::max(freq, 0)) << 32) /
                                    static_cast<std::uint64_t>(std::max(rate, 1)));
}

}  // namespace

RingToneGenerator::RingToneGenerator(std::chrono::milliseconds ringOn, std::chrono::milliseconds ringOff,
                                     int sampleRate, int freqA, int freqB)
    : onSamples_(samplesFor(ringOn, sampleRate)),
      offSamples_(samplesFor(ringOff, sampleRate)),
      fadeSamples_(std::min(static_cast<std::size_t>(kFadeMs * sampleRate / 1000), onSamples_ / 2)),
      stepA_(stepFor(freqA, sampleRate)),
      stepB_(stepFor(freqB, sampleRate)),
      twoTones_(freqB > 0) {
  const double twoPi = 6.283185307179586;
  for (std::size_t i = 0; i < kTableSize; ++i) {
    table_[i] = static_cast<std::int16_t>(std::lround(32767.0 * std::sin(twoPi * static_cast<double>(i) / kTableSize)));
  }
}

void RingToneGenerator::reset() {
  phaseA_ = phaseB_ = 0;
  pos_ = 0;
}

std::int16_t RingToneGenerator::next() {
  const std::size_t cycle = onSamples_ + offSamples_;
  if (cycle == 0) return 0;
  const std::size_t pos = pos_;
  pos_ = (pos_ + 1 == cycle) ? 0 : pos_ + 1;
  if (pos >= onSamples_) return 0;  // OFF period: exact silence, phase frozen

  std::int32_t s = (table_[phaseA_ >> 22] * kToneAmplitude) >> 15;
  phaseA_ += stepA_;
  if (twoTones_) {
    s += (table_[phaseB_ >> 22] * kToneAmplitude) >> 15;
    phaseB_ += stepB_;
  }
  // Linear fade over the first / last fadeSamples_ of the ON period.
  if (fadeSamples_ > 0) {
    const std::size_t fromEnd = onSamples_ - 1 - pos;
    const std::size_t edge = std::min(pos, fromEnd);
    if (edge < fadeSamples_) {
      s = static_cast<std::int32_t>((static_cast<std::int64_t>(s) * static_cast<std::int64_t>(edge)) /
                                    static_cast<std::int64_t>(fadeSamples_));
    }
  }
  return static_cast<std::int16_t>(s);
}

void RingToneGenerator::fill(std::span<std::int16_t> out) {
  for (auto& sample : out) sample = next();
}

}  // namespace phone::media
