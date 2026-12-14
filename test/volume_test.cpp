#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#include "config/config.h"
#include "media/volume.h"

namespace phone::media {
namespace {

TEST(Volume, StepsAndClamps) {
  VolumeState v{70, 50, 10};
  EXPECT_EQ(v.stepUp(VolumeMode::Ring), 80);
  EXPECT_EQ(v.callPct, 50);  // other level untouched
  EXPECT_EQ(v.stepDown(VolumeMode::Call), 40);
  EXPECT_EQ(v.ringPct, 80);
  for (int i = 0; i < 20; ++i) v.stepUp(VolumeMode::Ring);
  EXPECT_EQ(v.ringPct, 100);
  for (int i = 0; i < 20; ++i) v.stepDown(VolumeMode::Call);
  EXPECT_EQ(v.callPct, 0);
  EXPECT_EQ(v.pct(VolumeMode::Call), 0);
  VolumeState big{95, 5, 30};
  EXPECT_EQ(big.stepUp(VolumeMode::Ring), 100);
  EXPECT_EQ(big.stepDown(VolumeMode::Call), 0);
}

TEST(Volume, FromConfig) {
  config::AudioConfig a;
  a.ringVolumePct = 120;
  a.callVolumePct = -4;
  a.volumeStepPct = 25;
  const auto v = VolumeState::fromConfig(a);
  EXPECT_EQ(v.ringPct, 100);
  EXPECT_EQ(v.callPct, 0);
  EXPECT_EQ(v.stepPct, 25);
}

TEST(Volume, MuteIsExactSilence) {
  std::vector<std::int16_t> s{1, -1, 32767, -32768, 1000};
  applyGain(s, 0);
  for (auto x : s) EXPECT_EQ(x, 0);
}

TEST(Volume, UnityIsUnchanged) {
  const std::vector<std::int16_t> orig{0, 1, -1, 32767, -32768, 12345, -23456};
  auto s = orig;
  applyGain(s, 100);
  EXPECT_EQ(s, orig);
}

TEST(Volume, ClampsPercent) {
  const std::vector<std::int16_t> orig{32767, -32768, 500};
  auto hi = orig;
  applyGain(hi, 250);
  EXPECT_EQ(hi, orig);
  auto lo = orig;
  applyGain(lo, -5);
  for (auto x : lo) EXPECT_EQ(x, 0);
}

TEST(Volume, CurveIsQuadratic) {
  std::vector<std::int16_t> s{10000, -10000};
  applyGain(s, 50);
  EXPECT_EQ(s[0], 2500);
  EXPECT_EQ(s[1], -2500);
  EXPECT_EQ(gainFactor(50), 2500);
}

TEST(Volume, MonotonicInPercent) {
  for (int sample : {1, 100, 5000, 32767, -32768, -777}) {
    int prev = 0;
    for (int pct = 0; pct <= 100; ++pct) {
      std::vector<std::int16_t> s{static_cast<std::int16_t>(sample)};
      applyGain(s, pct);
      EXPECT_GE(std::abs(static_cast<int>(s[0])), prev) << sample << " " << pct;
      EXPECT_LE(std::abs(static_cast<int>(s[0])), std::abs(sample));
      prev = std::abs(static_cast<int>(s[0]));
    }
  }
}

TEST(Volume, NoOverflowAtExtremes) {
  for (int pct = 0; pct <= 100; ++pct) {
    std::vector<std::int16_t> s{32767, -32768, 32767, -32768};
    applyGain(s, pct);
    EXPECT_GE(s[0], 0);
    EXPECT_LE(s[0], 32767);
    EXPECT_LE(s[1], 0);
    EXPECT_EQ(s[0], s[2]);
    EXPECT_GE(s[1], -32768);
  }
}

}  // namespace
}  // namespace phone::media
