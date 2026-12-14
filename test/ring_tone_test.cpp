#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "media/ring_tone.h"

namespace phone::media {
namespace {

using std::chrono::milliseconds;

std::vector<std::int16_t> generate(RingToneGenerator& g, std::size_t n) {
  std::vector<std::int16_t> v(n);
  g.fill(v);
  return v;
}

// Power of the signal at `freq` (single-bin DFT).
double power(const std::vector<std::int16_t>& x, std::size_t from, std::size_t to, double freq, double rate) {
  double re = 0;
  double im = 0;
  for (std::size_t i = from; i < to; ++i) {
    const double w = 6.283185307179586 * freq * static_cast<double>(i) / rate;
    re += x[i] * std::cos(w);
    im -= x[i] * std::sin(w);
  }
  return re * re + im * im;
}

TEST(RingTone, CadenceExactToTheSample) {
  RingToneGenerator g(milliseconds(1000), milliseconds(2000));
  EXPECT_EQ(g.onSamples(), 8000u);
  EXPECT_EQ(g.offSamples(), 16000u);
  const auto x = generate(g, 24000 * 3);
  for (std::size_t cycle = 0; cycle < 3; ++cycle) {
    const std::size_t base = cycle * 24000;
    for (std::size_t i = 8000; i < 24000; ++i) ASSERT_EQ(x[base + i], 0) << base + i;
    std::size_t first = 0;
    while (x[base + first] == 0) ++first;
    std::size_t last = 7999;
    while (x[base + last] == 0) --last;
    EXPECT_LE(first, 8u);
    EXPECT_GE(last, 8000u - 9u);
    int peak = 0;
    for (std::size_t i = 0; i < 8000; ++i) peak = std::max(peak, std::abs(static_cast<int>(x[base + i])));
    EXPECT_GT(peak, 10000);
    EXPECT_LE(peak, 16100);
  }
}

TEST(RingTone, BlockSizeDoesNotChangeTheStream) {
  RingToneGenerator a(milliseconds(300), milliseconds(100));
  RingToneGenerator b(milliseconds(300), milliseconds(100));
  const auto whole = generate(a, 8000);
  std::vector<std::int16_t> pieces;
  std::size_t sizes[] = {1, 7, 160, 333, 5, 64};
  std::size_t k = 0;
  while (pieces.size() < whole.size()) {
    const std::size_t n = std::min(sizes[k++ % 6], whole.size() - pieces.size());
    const auto part = generate(b, n);
    pieces.insert(pieces.end(), part.begin(), part.end());
  }
  EXPECT_EQ(pieces, whole);
}

TEST(RingTone, NoClicksAtEdges) {
  RingToneGenerator g(milliseconds(1000), milliseconds(2000));
  const auto x = generate(g, 24000 * 4);
  int maxStep = 0;
  for (std::size_t i = 1; i < x.size(); ++i) {
    maxStep = std::max(maxStep, std::abs(static_cast<int>(x[i]) - static_cast<int>(x[i - 1])));
  }
  // The steepest slope of two tones (440 + 480 Hz, 8000 each) is about 5780 per sample.
  EXPECT_LE(maxStep, 6000);
  EXPECT_LE(std::abs(x[0]), 1);
  EXPECT_LE(std::abs(x[7999]), 1);
}

TEST(RingTone, SingleToneFrequencyByZeroCrossings) {
  RingToneGenerator g(milliseconds(1000), milliseconds(0), 8000, 440, 0);
  const auto x = generate(g, 8000);
  int crossings = 0;
  for (std::size_t i = 801; i < 7200; ++i) {
    if (x[i - 1] < 0 && x[i] >= 0) ++crossings;
  }
  // 6400 samples = 0.8 s -> 352 cycles
  EXPECT_NEAR(crossings, 352, 2);
}

TEST(RingTone, TwoToneSpectrum) {
  RingToneGenerator g(milliseconds(1000), milliseconds(1000));
  const auto x = generate(g, 8000);
  const double p440 = power(x, 400, 7600, 440, 8000);
  const double p480 = power(x, 400, 7600, 480, 8000);
  const double p300 = power(x, 400, 7600, 300, 8000);
  const double p700 = power(x, 400, 7600, 700, 8000);
  EXPECT_GT(p440, 20 * p300);
  EXPECT_GT(p480, 20 * p300);
  EXPECT_GT(p440, 20 * p700);
  EXPECT_GT(p480, 20 * p700);
}

TEST(RingTone, ResetRestartsTheCadence) {
  RingToneGenerator g(milliseconds(100), milliseconds(100));
  const auto first = generate(g, 4000);
  generate(g, 123);
  g.reset();
  EXPECT_EQ(generate(g, 4000), first);
}

TEST(RingTone, DegenerateCadences) {
  RingToneGenerator off(milliseconds(0), milliseconds(1000));
  for (auto s : generate(off, 3000)) EXPECT_EQ(s, 0);
  RingToneGenerator none(milliseconds(0), milliseconds(0));
  for (auto s : generate(none, 100)) EXPECT_EQ(s, 0);
  RingToneGenerator cont(milliseconds(1000), milliseconds(0));
  const auto x = generate(cont, 16000);
  EXPECT_NE(x[4000], 0);
  int nonzero = 0;
  for (auto s : x) nonzero += s != 0;
  EXPECT_GT(nonzero, 15000);
}

}  // namespace
}  // namespace phone::media
