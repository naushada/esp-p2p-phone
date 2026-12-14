#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#include "media/g711.h"

namespace phone::media {
namespace {

TEST(G711, UlawKnownVectors) {
  EXPECT_EQ(ulawToLinear(0xFF), 0);
  EXPECT_EQ(ulawToLinear(0x7F), 0);
  EXPECT_EQ(ulawToLinear(0x00), -32124);
  EXPECT_EQ(ulawToLinear(0x80), 32124);
  EXPECT_EQ(linearToUlaw(0), 0xFF);
  EXPECT_EQ(linearToUlaw(32767), 0x80);
  EXPECT_EQ(linearToUlaw(-32768), 0x00);
}

TEST(G711, AlawKnownVectors) {
  EXPECT_EQ(alawToLinear(0xD5), 8);
  EXPECT_EQ(alawToLinear(0x55), -8);
  EXPECT_EQ(linearToAlaw(8), 0xD5);
  EXPECT_EQ(linearToAlaw(0), 0xD5);
  EXPECT_EQ(alawToLinear(0xAA), 32256);
  EXPECT_EQ(alawToLinear(0x2A), -32256);
}

TEST(G711, RoundTripErrorBounded) {
  for (int x = -32768; x <= 32767; ++x) {
    const auto s = static_cast<std::int16_t>(x);
    const int bound = std::abs(x) / 16 + 16;
    EXPECT_LE(std::abs(ulawToLinear(linearToUlaw(s)) - x), bound) << x;
    EXPECT_LE(std::abs(alawToLinear(linearToAlaw(s)) - x), bound) << x;
  }
}

TEST(G711, AllCodesStable) {
  for (int c = 0; c < 256; ++c) {
    const auto code = static_cast<std::uint8_t>(c);
    const std::int16_t u = ulawToLinear(code);
    EXPECT_EQ(ulawToLinear(linearToUlaw(u)), u) << c;
    const std::int16_t a = alawToLinear(code);
    EXPECT_EQ(alawToLinear(linearToAlaw(a)), a) << c;
  }
}

TEST(G711, Symmetry) {
  for (int c = 0; c < 256; ++c) {
    const auto code = static_cast<std::uint8_t>(c);
    EXPECT_EQ(ulawToLinear(static_cast<std::uint8_t>(code ^ 0x80)), -ulawToLinear(code));
    EXPECT_EQ(alawToLinear(static_cast<std::uint8_t>(code ^ 0x80)), -alawToLinear(code));
  }
  for (int x = 1; x <= 32767; ++x) {
    const auto p = static_cast<std::int16_t>(x);
    const auto n = static_cast<std::int16_t>(-x);
    EXPECT_EQ(linearToUlaw(n), linearToUlaw(p) ^ 0x80) << x;
  }
}

TEST(G711, Monotonic) {
  int prevU = -100000;
  int prevA = -100000;
  for (int x = -32768; x <= 32767; ++x) {
    const int u = ulawToLinear(linearToUlaw(static_cast<std::int16_t>(x)));
    const int a = alawToLinear(linearToAlaw(static_cast<std::int16_t>(x)));
    EXPECT_GE(u, prevU) << x;
    EXPECT_GE(a, prevA) << x;
    prevU = u;
    prevA = a;
  }
}

TEST(G711, SpanHelpers) {
  std::vector<std::int16_t> pcm;
  for (int i = 0; i < 160; ++i) pcm.push_back(static_cast<std::int16_t>((i - 80) * 300));
  std::vector<std::uint8_t> enc(pcm.size());
  std::vector<std::int16_t> dec(pcm.size());
  encodeUlaw(pcm, enc);
  decodeUlaw(enc, dec);
  for (std::size_t i = 0; i < pcm.size(); ++i) {
    EXPECT_EQ(enc[i], linearToUlaw(pcm[i]));
    EXPECT_EQ(dec[i], ulawToLinear(enc[i]));
  }
  encodeAlaw(pcm, enc);
  decodeAlaw(enc, dec);
  for (std::size_t i = 0; i < pcm.size(); ++i) {
    EXPECT_EQ(enc[i], linearToAlaw(pcm[i]));
    EXPECT_EQ(dec[i], alawToLinear(enc[i]));
  }
}

}  // namespace
}  // namespace phone::media
