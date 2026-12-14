#include <gtest/gtest.h>

#include <array>

#include "call/conference_bridge.h"

using namespace phone::call;

TEST(ConferenceBridge, NullBridgeRefusesEveryLeg) {
  NullConferenceBridge b;
  EXPECT_FALSE(b.addLeg(1));
  EXPECT_EQ(b.legCount(), 0U);
  std::array<std::int16_t, 4> out{};
  EXPECT_FALSE(b.mixFor(1, out));
}

TEST(ConferenceBridge, EachLegHearsTheOthersButNotItself) {
  MixingConferenceBridge b;
  for (LegId id : {1U, 2U, 3U}) ASSERT_TRUE(b.addLeg(id));
  const std::array<std::int16_t, 3> f1{100, 100, 100}, f2{20, -20, 0}, f3{3, 3, 3};
  b.pushFrame(1, f1);
  b.pushFrame(2, f2);
  b.pushFrame(3, f3);
  std::array<std::int16_t, 3> out{};
  ASSERT_TRUE(b.mixFor(1, out));
  EXPECT_EQ(out, (std::array<std::int16_t, 3>{23, -17, 3}));
  ASSERT_TRUE(b.mixFor(3, out));
  EXPECT_EQ(out, (std::array<std::int16_t, 3>{120, 80, 100}));
}

TEST(ConferenceBridge, TwoLegsSimplyHearEachOther) {
  MixingConferenceBridge b;
  b.addLeg(1);
  b.addLeg(2);
  const std::array<std::int16_t, 2> f1{5, 6}, f2{7, 8};
  b.pushFrame(1, f1);
  b.pushFrame(2, f2);
  std::array<std::int16_t, 2> out{};
  b.mixFor(1, out);
  EXPECT_EQ(out, f2);
}

TEST(ConferenceBridge, MixSaturatesInsteadOfWrapping) {
  MixingConferenceBridge b;
  for (LegId id : {1U, 2U, 3U}) b.addLeg(id);
  const std::array<std::int16_t, 1> loud{30000}, quiet{-30000};
  b.pushFrame(2, loud);
  b.pushFrame(3, loud);
  std::array<std::int16_t, 1> out{};
  b.mixFor(1, out);
  EXPECT_EQ(out[0], 32767);
  b.pushFrame(2, quiet);
  b.pushFrame(3, quiet);
  b.mixFor(1, out);
  EXPECT_EQ(out[0], -32768);
}

TEST(ConferenceBridge, LegLimitUnknownLegsAndRemoval) {
  MixingConferenceBridge b(2);
  EXPECT_TRUE(b.addLeg(1));
  EXPECT_TRUE(b.addLeg(1));  // adding twice is harmless
  EXPECT_TRUE(b.addLeg(2));
  EXPECT_FALSE(b.addLeg(3));
  EXPECT_EQ(b.legCount(), 2U);
  std::array<std::int16_t, 1> out{};
  EXPECT_FALSE(b.mixFor(9, out));
  b.removeLeg(2);
  EXPECT_TRUE(b.addLeg(3));
  const std::array<std::int16_t, 1> f{9};
  b.pushFrame(42, f);  // unknown leg: ignored
  EXPECT_EQ(b.legCount(), 2U);
}
