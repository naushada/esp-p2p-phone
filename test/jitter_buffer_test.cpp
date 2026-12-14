#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

#include "media/jitter_buffer.h"

namespace phone::media {
namespace {

using std::chrono::milliseconds;

MediaTime at(std::int64_t ms) { return MediaTime{} + milliseconds(ms); }

struct Arrival {
  std::int64_t ms;
  std::uint16_t seq;
  std::uint32_t ts;
};

struct Lcg {
  std::uint32_t s;
  std::uint32_t next() {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
  }
};

// Packet i is sent at i*20 ms with sequence startSeq+i; delayFn gives the one-way
// delay in ms, negative for lost.
std::vector<Arrival> makeArrivals(int n, std::uint16_t startSeq, const std::function<int(int)>& delayFn) {
  std::vector<Arrival> out;
  for (int i = 0; i < n; ++i) {
    const int d = delayFn(i);
    if (d < 0) continue;
    out.push_back({static_cast<std::int64_t>(i) * 20 + d, static_cast<std::uint16_t>(startSeq + i),
                   static_cast<std::uint32_t>(i) * 160u});
  }
  std::stable_sort(out.begin(), out.end(), [](const Arrival& a, const Arrival& b) { return a.ms < b.ms; });
  return out;
}

struct SimResult {
  std::vector<PopResult> results;
  std::chrono::milliseconds maxDelay{0};
  std::size_t maxDepth{0};
  std::vector<std::int64_t> delayAt;  // currentDelay in ms, sampled every ms
};

SimResult run(JitterBuffer& jb, const std::vector<Arrival>& arrivals, std::int64_t endMs) {
  SimResult r;
  std::size_t idx = 0;
  for (std::int64_t t = 0; t <= endMs; ++t) {
    while (idx < arrivals.size() && arrivals[idx].ms == t) {
      const std::uint8_t b = static_cast<std::uint8_t>(arrivals[idx].seq);
      jb.push(arrivals[idx].seq, arrivals[idx].ts, std::vector<std::uint8_t>{b}, at(t));
      ++idx;
    }
    for (;;) {
      PopResult p = jb.pop(at(t));
      if (p.kind == PopKind::Nothing) break;
      r.results.push_back(std::move(p));
    }
    const auto st = jb.stats();
    // After the last packet the stream is silent and every tick is an underrun (growth);
    // only sample the delay while packets are still arriving.
    if (arrivals.empty() || t < arrivals.back().ms) r.maxDelay = std::max(r.maxDelay, st.currentDelay);
    r.maxDepth = std::max(r.maxDepth, st.depth);
    r.delayAt.push_back(st.currentDelay.count());
  }
  return r;
}

int count(const std::vector<PopResult>& v, PopKind k, std::size_t first) {
  int c = 0;
  for (std::size_t i = 0; i < std::min(first, v.size()); ++i) c += v[i].kind == k ? 1 : 0;
  return c;
}

TEST(JitterBuffer, NothingBeforeFirstPacketAndInitialDelayIsMin) {
  JitterBuffer jb;
  EXPECT_EQ(jb.pop(at(0)).kind, PopKind::Nothing);
  jb.push(10, 1600, std::vector<std::uint8_t>{1}, at(100));
  EXPECT_EQ(jb.currentDelay(), milliseconds(40));
  EXPECT_EQ(jb.pop(at(139)).kind, PopKind::Nothing);
  const auto p = jb.pop(at(140));
  EXPECT_EQ(p.kind, PopKind::Frame);
  EXPECT_EQ(p.rtpTimestamp, 1600u);
  EXPECT_EQ(p.payload, std::vector<std::uint8_t>{1});
  EXPECT_EQ(jb.pop(at(140)).kind, PopKind::Nothing);
}

TEST(JitterBuffer, InOrder) {
  JitterBuffer jb;
  Lcg rng{1};
  const int n = 500;
  auto sim = run(jb, makeArrivals(n, 0, [&](int) { return static_cast<int>(rng.next() % 6); }), n * 20 + 200);
  ASSERT_GE(sim.results.size(), static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    ASSERT_EQ(sim.results[static_cast<std::size_t>(i)].kind, PopKind::Frame) << i;
    EXPECT_EQ(sim.results[static_cast<std::size_t>(i)].rtpTimestamp, static_cast<std::uint32_t>(i) * 160u);
  }
  const auto st = jb.stats();
  EXPECT_EQ(st.received, static_cast<std::uint64_t>(n));
  EXPECT_EQ(st.late, 0u);
  EXPECT_EQ(st.duplicates, 0u);
  EXPECT_EQ(st.played, static_cast<std::uint64_t>(n));
  EXPECT_EQ(sim.maxDelay, milliseconds(40));
}

TEST(JitterBuffer, ReorderedPacketsPlayInOrder) {
  JitterBuffer jb;
  const int n = 400;
  // every 5th packet is 25 ms slower than its successor
  auto sim = run(jb, makeArrivals(n, 0, [](int i) { return i % 5 == 2 ? 25 : 0; }), n * 20 + 200);
  for (int i = 0; i < n; ++i) {
    ASSERT_EQ(sim.results[static_cast<std::size_t>(i)].kind, PopKind::Frame) << i;
    EXPECT_EQ(sim.results[static_cast<std::size_t>(i)].rtpTimestamp, static_cast<std::uint32_t>(i) * 160u);
  }
  EXPECT_EQ(jb.stats().late, 0u);
}

TEST(JitterBuffer, ReorderedFirstPackets) {
  JitterBuffer jb;
  jb.push(1, 160, std::vector<std::uint8_t>{1}, at(0));
  jb.push(0, 0, std::vector<std::uint8_t>{0}, at(5));
  jb.push(2, 320, std::vector<std::uint8_t>{2}, at(20));
  std::vector<std::uint32_t> ts;
  for (int t = 0; t < 200; ++t) {
    for (;;) {
      auto p = jb.pop(at(t));
      if (p.kind == PopKind::Nothing) break;
      ASSERT_EQ(p.kind, PopKind::Frame);
      ts.push_back(p.rtpTimestamp);
    }
    if (ts.size() == 3) break;
  }
  EXPECT_EQ(ts, (std::vector<std::uint32_t>{0, 160, 320}));
  EXPECT_EQ(jb.stats().late, 0u);
}

TEST(JitterBuffer, TenPercentLossIsConcealedExactly) {
  JitterBuffer jb;
  Lcg rng{7};
  const int n = 1000;
  int dropped = 0;
  auto arrivals = makeArrivals(n, 0, [&](int i) {
    if (i != 0 && i != n - 1 && rng.next() % 10 == 0) {
      ++dropped;
      return -1;
    }
    return static_cast<int>(rng.next() % 8);
  });
  auto sim = run(jb, arrivals, n * 20 + 400);
  ASSERT_GE(sim.results.size(), static_cast<std::size_t>(n));
  EXPECT_GT(dropped, 50);
  EXPECT_EQ(count(sim.results, PopKind::Missing, n), dropped);
  EXPECT_EQ(count(sim.results, PopKind::Frame, n), n - dropped);
  EXPECT_EQ(jb.stats().late, 0u);
}

TEST(JitterBuffer, JitterBurstGrowsDelayThenShrinksSlowly) {
  JitterBuffer jb;
  Lcg rng{3};
  const int n = 6000;
  auto sim = run(jb, makeArrivals(n, 0, [&](int i) {
                   const int base = static_cast<int>(rng.next() % 11);
                   return (i >= 100 && i < 105) ? base + 100 : base;
                 }),
                 n * 20 + 300);
  const auto st = jb.stats();
  EXPECT_GE(st.late, 1u);
  EXPECT_GT(sim.maxDelay, milliseconds(40));
  EXPECT_LE(sim.maxDelay, milliseconds(200));
  // slow shrink: 100 frames (2 s) after the first growth the delay is still raised
  std::size_t grewAt = 0;
  while (grewAt < sim.delayAt.size() && sim.delayAt[grewAt] == 40) ++grewAt;
  ASSERT_LT(grewAt + 2000, sim.delayAt.size());
  EXPECT_GT(sim.delayAt[grewAt + 2000], 40);
  // ... and it returns to the floor once the link has been stable long enough
  EXPECT_EQ(sim.delayAt[static_cast<std::size_t>(n - 5) * 20], 40);
  EXPECT_LE(sim.maxDepth, jb.capacity());
  // frames keep coming out in order
  std::uint32_t last = 0;
  bool first = true;
  for (const auto& p : sim.results) {
    if (p.kind != PopKind::Frame) continue;
    if (!first) {
      EXPECT_GT(p.rtpTimestamp, last);
    }
    last = p.rtpTimestamp;
    first = false;
  }
}

TEST(JitterBuffer, DelayNeverExceedsMax) {
  JitterConfig cfg;
  cfg.maxDelay = milliseconds(100);
  JitterBuffer jb(cfg);
  Lcg rng{11};
  auto sim = run(jb, makeArrivals(500, 0, [&](int) { return static_cast<int>(rng.next() % 400); }), 12000);
  EXPECT_LE(sim.maxDelay, milliseconds(100));
  EXPECT_LE(sim.maxDepth, jb.capacity());
}

TEST(JitterBuffer, DuplicatesAreDroppedAndCounted) {
  JitterBuffer jb;
  const int n = 300;
  auto arrivals = makeArrivals(n, 0, [](int) { return 3; });
  // duplicate every 3rd packet: some 2 ms later (still queued), some 100 ms later (already played)
  std::vector<Arrival> all = arrivals;
  int dups = 0;
  for (const auto& a : arrivals) {
    if (a.ts / 160 % 3 == 0) {
      all.push_back({a.ms + ((a.ts / 160) % 2 == 0 ? 2 : 100), a.seq, a.ts});
      ++dups;
    }
  }
  std::stable_sort(all.begin(), all.end(), [](const Arrival& a, const Arrival& b) { return a.ms < b.ms; });
  auto sim = run(jb, all, n * 20 + 300);
  EXPECT_EQ(count(sim.results, PopKind::Frame, n), n);
  EXPECT_EQ(jb.stats().duplicates, static_cast<std::uint64_t>(dups));
  EXPECT_EQ(jb.stats().late, 0u);
  EXPECT_EQ(sim.maxDelay, milliseconds(40));
}

TEST(JitterBuffer, SequenceWraparound) {
  JitterBuffer jb;
  const int n = 300;
  auto sim = run(jb, makeArrivals(n, 65436, [](int i) { return i % 7; }), n * 20 + 200);
  for (int i = 0; i < n; ++i) {
    ASSERT_EQ(sim.results[static_cast<std::size_t>(i)].kind, PopKind::Frame) << i;
    EXPECT_EQ(sim.results[static_cast<std::size_t>(i)].rtpTimestamp, static_cast<std::uint32_t>(i) * 160u);
  }
  EXPECT_EQ(count(sim.results, PopKind::Missing, n), 0);
  EXPECT_EQ(jb.stats().late, 0u);
}

TEST(JitterBuffer, WraparoundWithReorderAcrossTheBoundary) {
  JitterBuffer jb;
  jb.push(65534, 0, std::vector<std::uint8_t>{0}, at(0));
  jb.push(0, 480, std::vector<std::uint8_t>{3}, at(10));  // arrives before 65535
  jb.push(65535, 320, std::vector<std::uint8_t>{2}, at(15));
  jb.push(65535 - 0, 320, std::vector<std::uint8_t>{2}, at(16));  // duplicate
  std::vector<std::uint32_t> ts;
  for (int t = 0; t < 300 && ts.size() < 3; ++t) {
    for (;;) {
      auto p = jb.pop(at(t));
      if (p.kind == PopKind::Nothing) break;
      if (p.kind == PopKind::Frame) ts.push_back(p.rtpTimestamp);
    }
  }
  EXPECT_EQ(ts, (std::vector<std::uint32_t>{0, 320, 480}));
}

TEST(JitterBuffer, LatePacketIsDroppedCountedAndGrowsDelay) {
  JitterBuffer jb;
  jb.push(0, 0, std::vector<std::uint8_t>{0}, at(0));
  jb.push(2, 320, std::vector<std::uint8_t>{2}, at(40));
  EXPECT_EQ(jb.pop(at(40)).kind, PopKind::Frame);
  EXPECT_EQ(jb.pop(at(60)).kind, PopKind::Missing);
  jb.push(1, 160, std::vector<std::uint8_t>{1}, at(70));
  EXPECT_EQ(jb.stats().late, 1u);
  EXPECT_GE(jb.currentDelay(), milliseconds(60));
  EXPECT_EQ(jb.stats().lost, 1u);
}

TEST(JitterBuffer, UnderrunCountedAndGrows) {
  JitterBuffer jb;
  jb.push(0, 0, std::vector<std::uint8_t>{0}, at(0));
  EXPECT_EQ(jb.pop(at(40)).kind, PopKind::Frame);
  EXPECT_EQ(jb.pop(at(60)).kind, PopKind::Missing);
  EXPECT_EQ(jb.stats().underruns, 1u);
  EXPECT_EQ(jb.currentDelay(), milliseconds(60));
}

TEST(JitterBuffer, ResyncsAfterLargeJump) {
  JitterBuffer jb;
  jb.push(0, 0, std::vector<std::uint8_t>{0}, at(0));
  EXPECT_EQ(jb.pop(at(40)).kind, PopKind::Frame);
  jb.push(30000, 999, std::vector<std::uint8_t>{9}, at(1000));
  const auto p = jb.pop(at(1040));
  EXPECT_EQ(p.kind, PopKind::Frame);
  EXPECT_EQ(p.rtpTimestamp, 999u);
}

TEST(JitterBuffer, LongRunKeepsMemoryBounded) {
  JitterBuffer jb;
  // 100000 packets pushed and never popped: queue stays at capacity, oldest dropped.
  for (int i = 0; i < 100000; ++i) {
    jb.push(static_cast<std::uint16_t>(i), static_cast<std::uint32_t>(i) * 160u, std::vector<std::uint8_t>(160, 1),
            at(i));
    ASSERT_LE(jb.stats().depth, jb.capacity());
  }
  EXPECT_GT(jb.stats().overflowed, 90000u);

  // and a long realistic run (10 min) with loss and jitter
  JitterBuffer jb2;
  Lcg rng{99};
  const int n = 30000;
  auto sim = run(jb2, makeArrivals(n, 0, [&](int) {
                   if (rng.next() % 10 == 0) return -1;
                   return static_cast<int>(rng.next() % 30);
                 }),
                 static_cast<std::int64_t>(n) * 20 + 300);
  EXPECT_LE(sim.maxDepth, jb2.capacity());
  EXPECT_LE(sim.maxDelay, milliseconds(200));
}

TEST(Plc, RepeatsLastFrameAttenuatedThenSilence) {
  Plc plc(50, 4);
  const std::vector<std::int16_t> good(8, 1000);
  plc.goodFrame(good);
  std::vector<std::int16_t> out(8, 7);
  plc.conceal(out);
  EXPECT_EQ(out[0], 500);
  plc.conceal(out);
  EXPECT_EQ(out[0], 250);
  plc.conceal(out);
  EXPECT_EQ(out[0], 125);
  plc.conceal(out);  // 4th consecutive loss: silence
  for (auto s : out) EXPECT_EQ(s, 0);
  plc.conceal(out);
  for (auto s : out) EXPECT_EQ(s, 0);
  EXPECT_EQ(plc.consecutiveLosses(), 5);
  plc.goodFrame(good);
  EXPECT_EQ(plc.consecutiveLosses(), 0);
  plc.conceal(out);
  EXPECT_EQ(out[0], 500);
}

TEST(Plc, NoHistoryGivesSilenceAndNeverAmplifies) {
  Plc plc;
  std::vector<std::int16_t> out(4, 5);
  plc.conceal(out);
  for (auto s : out) EXPECT_EQ(s, 0);
  const std::vector<std::int16_t> loud{32767, -32768, 100, -100};
  plc.goodFrame(loud);
  plc.conceal(out);
  EXPECT_LE(out[0], 32767);
  EXPECT_GE(out[1], -32768);
  EXPECT_LT(out[0], 32767);
}

}  // namespace
}  // namespace phone::media
