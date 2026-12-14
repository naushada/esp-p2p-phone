#include <gtest/gtest.h>

#include "system/boot_guard.h"

using namespace phone::sys;
using namespace std::chrono_literals;

TEST(BootGuard, FirstBootAfterPowerOnHasNoDelay) {
  BootRecord r;
  const auto d = evaluateBoot(ResetReason::PowerOn, r);
  EXPECT_EQ(d.holdOff, 0s);
  EXPECT_EQ(d.abnormalResets, 0U);
  EXPECT_FALSE(d.resetLoop);
}

TEST(BootGuard, OneBrownoutIsFreeThenDelaysDoubleUpToTheCap) {
  BootRecord r;
  evaluateBoot(ResetReason::PowerOn, r);
  EXPECT_EQ(evaluateBoot(ResetReason::Brownout, r).holdOff, 0s);   // 1st: free retry
  EXPECT_EQ(evaluateBoot(ResetReason::Brownout, r).holdOff, 5s);   // 2nd
  EXPECT_EQ(evaluateBoot(ResetReason::Watchdog, r).holdOff, 10s);  // 3rd
  EXPECT_EQ(evaluateBoot(ResetReason::Panic, r).holdOff, 20s);
  std::chrono::seconds last{};
  for (int i = 0; i < 20; ++i) last = evaluateBoot(ResetReason::Brownout, r).holdOff;
  EXPECT_EQ(last, 300s);  // capped
}

TEST(BootGuard, ResetLoopIsFlaggedFromTheSecondAbnormalReset) {
  BootRecord r;
  EXPECT_FALSE(evaluateBoot(ResetReason::Brownout, r).resetLoop);
  EXPECT_TRUE(evaluateBoot(ResetReason::Brownout, r).resetLoop);
}

TEST(BootGuard, PowerCycleAndDeliberateRestartClearTheHistory) {
  BootRecord r;
  for (int i = 0; i < 5; ++i) evaluateBoot(ResetReason::Brownout, r);
  EXPECT_GT(evaluateBoot(ResetReason::Brownout, r).holdOff, 0s);
  EXPECT_EQ(evaluateBoot(ResetReason::PowerOn, r).abnormalResets, 0U);
  for (int i = 0; i < 3; ++i) evaluateBoot(ResetReason::Brownout, r);
  EXPECT_EQ(evaluateBoot(ResetReason::Software, r).abnormalResets, 0U);
  EXPECT_EQ(evaluateBoot(ResetReason::Other, r).abnormalResets, 0U);
}

TEST(BootGuard, AHealthyRunStartsACleanCount) {
  BootRecord r;
  evaluateBoot(ResetReason::Brownout, r);
  evaluateBoot(ResetReason::Brownout, r);
  markHealthy(r);
  const auto d = evaluateBoot(ResetReason::Brownout, r);
  EXPECT_EQ(d.abnormalResets, 1U);
  EXPECT_EQ(d.holdOff, 0s);
}

TEST(BootGuard, GarbageInTheRecordIsTreatedAsNeverSet) {
  BootRecord r;
  r.magic = 0x12345678;
  r.abnormalResets = 99;
  const auto d = evaluateBoot(ResetReason::Watchdog, r);
  EXPECT_EQ(d.abnormalResets, 1U);
  EXPECT_EQ(d.holdOff, 0s);
  EXPECT_EQ(r.magic, kBootRecordMagic);
}

TEST(BootGuard, PolicyIsConfigurable) {
  BootPolicy p;
  p.freeRetries = 0;
  p.firstHoldOff = 2s;
  p.maxHoldOff = 7s;
  BootRecord r;
  EXPECT_EQ(evaluateBoot(ResetReason::Brownout, r, p).holdOff, 2s);
  EXPECT_EQ(evaluateBoot(ResetReason::Brownout, r, p).holdOff, 4s);
  EXPECT_EQ(evaluateBoot(ResetReason::Brownout, r, p).holdOff, 7s);
}

TEST(BootGuard, ReasonNames) {
  EXPECT_STREQ(resetReasonName(ResetReason::Brownout), "brown-out");
  EXPECT_STREQ(resetReasonName(ResetReason::PowerOn), "power-on");
}
