#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <vector>

#include "call/call_manager.h"
#include "hal/fakes/fake_audio.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_datagram.h"

using namespace phone;
using namespace std::chrono_literals;

namespace {

struct Outer final : sip::UaListener {
  int incoming{0}, ringing{0}, established{0}, ended{0};
  sip::EndInfo end;
  void onIncoming(const sip::CallInfo&) override { ++incoming; }
  void onRinging() override { ++ringing; }
  void onEstablished(const sip::CallInfo&, const sip::MediaInfo&) override { ++established; }
  void onEnded(const sip::EndInfo& e) override {
    ++ended;
    end = e;
  }
};

struct Unit {
  std::string host;
  std::unique_ptr<hal::DatagramSocket> sipSock, rtpSock;
  hal::FakeAudio audio;
  std::unique_ptr<sip::UserAgent> ua;
  std::unique_ptr<call::CallManager> mgr;
  Outer outer;
};

struct World {
  hal::FakeClock clock;
  hal::FakeDatagramHub hub;
  Unit a, b;

  World() {
    setup(a, "10.0.0.1", 1);
    setup(b, "10.0.0.2", 2);
  }
  void setup(Unit& u, const std::string& host, std::uint64_t seed) {
    u.host = host;
    u.sipSock = hub.bind(host, 5060);
    u.rtpSock = hub.bind(host, 16384);
    sip::UaOptions o;
    o.localHost = host;
    o.seed = seed;
    u.ua = std::make_unique<sip::UserAgent>(o, transport(u), clock);
    call::CallManagerOptions mo;
    mo.ssrcSeed = static_cast<std::uint32_t>(seed);
    u.mgr = std::make_unique<call::CallManager>(*u.ua, u.audio, *u.sipSock, *u.rtpSock, clock, mo);
    u.mgr->setListener(&u.outer);
  }
  struct Tx final : sip::SipTransport {
    hal::DatagramSocket* sock{nullptr};
    bool send(const sip::Endpoint& to, std::string_view d) override {
      return sock->sendTo(to.host, to.port, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(d.data()), d.size()));
    }
  };
  std::vector<std::unique_ptr<Tx>> txs;
  sip::SipTransport& transport(Unit& u) {
    txs.push_back(std::make_unique<Tx>());
    txs.back()->sock = u.sipSock.get();
    return *txs.back();
  }
  void run(std::chrono::milliseconds d) {
    for (std::chrono::milliseconds t{0}; t < d; t += 5ms) {
      clock.advance(5ms);
      for (Unit* u : {&a, &b}) {
        u->ua->tick();
        u->mgr->tick();
      }
      hub.pump();
    }
  }
};

// Dominant frequency of mono 8 kHz samples by counting zero crossings in the second half (steady state).
double toneHz(const std::vector<std::int16_t>& s) {
  if (s.size() < 4000) return 0;
  const std::size_t from = s.size() / 2;
  int crossings = 0;
  for (std::size_t i = from + 1; i < s.size(); ++i) {
    if ((s[i - 1] < 0) != (s[i] < 0)) ++crossings;
  }
  const double seconds = static_cast<double>(s.size() - from) / 8000.0;
  return crossings / 2.0 / seconds;
}

sip::SipUri target() { return *sip::SipUri::parse("sip:unit@10.0.0.2:5060"); }

}  // namespace

TEST(CallManager, ACallCarriesAToneBothWays) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(100ms);
  ASSERT_EQ(w.b.ua->state(), sip::CallState::Incoming);
  EXPECT_EQ(w.b.outer.incoming, 1);
  EXPECT_EQ(w.a.outer.ringing, 1);
  ASSERT_TRUE(w.b.ua->answer());
  w.run(3s);
  EXPECT_EQ(w.a.outer.established, 1);
  EXPECT_EQ(w.b.outer.established, 1);
  ASSERT_NE(w.a.mgr->media(), nullptr);

  for (Unit* u : {&w.a, &w.b}) {
    EXPECT_NEAR(toneHz(u->audio.played()), 440.0, 15.0) << u->host;
    const auto st = u->mgr->media()->stats();
    EXPECT_GT(st.sent, 140U) << u->host;
    EXPECT_GT(st.received, 140U) << u->host;
    EXPECT_EQ(st.concealed, 0U) << "clean network, nothing to conceal: " << u->host;
    EXPECT_EQ(st.jitter.lost, 0U);
    EXPECT_EQ(st.rejected, 0U);
  }
  EXPECT_GT(w.a.audio.played().size(), 8000U * 2);

  ASSERT_TRUE(w.a.ua->hangup());
  w.run(200ms);
  EXPECT_EQ(w.a.mgr->media(), nullptr);
  EXPECT_EQ(w.b.mgr->media(), nullptr);
  EXPECT_FALSE(w.a.audio.isOpen());
  EXPECT_GT(w.a.mgr->lastStats().sent, 140U);
  EXPECT_EQ(w.b.outer.end.reason, sip::EndReason::RemoteHangup);

  const auto sentAfter = w.hub.sent();
  w.run(2s);
  EXPECT_EQ(w.hub.sent(), sentAfter) << "nothing is sent after the call, and no timers are left running";
}

TEST(CallManager, TenPercentLossIsConcealedAndTheToneSurvives) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(100ms);
  ASSERT_TRUE(w.b.ua->answer());
  w.run(300ms);  // signalling done on a clean network
  w.hub.setDropEvery(10);
  w.run(5s);
  const auto st = w.b.mgr->media()->stats();
  EXPECT_GT(st.concealed, 15U);
  EXPECT_LT(st.concealed, 80U);
  EXPECT_GT(st.jitter.lost, 15U);
  EXPECT_NEAR(toneHz(w.b.audio.played()), 440.0, 40.0);
  EXPECT_EQ(w.b.ua->state(), sip::CallState::Established);
}

TEST(CallManager, TheCallerStaysSilentWhileTheCalleeRings) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(2s);
  EXPECT_TRUE(w.a.audio.played().empty());
  EXPECT_FALSE(w.a.audio.isOpen());
  EXPECT_EQ(w.a.mgr->media(), nullptr);
  EXPECT_FALSE(w.a.mgr->ringing());
  EXPECT_TRUE(w.b.mgr->ringing());
  EXPECT_EQ(w.b.mgr->media(), nullptr);
}

TEST(CallManager, TheCalleeRingsWithTheConfiguredCadenceAndVolume) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(2500ms);
  const auto& pcm = w.b.audio.played();
  ASSERT_GE(pcm.size(), 8000U * 2);
  auto peak = [&](std::size_t from, std::size_t to) {
    int m = 0;
    for (auto i = from; i < to; ++i) m = std::max(m, std::abs(static_cast<int>(pcm[i])));
    return m;
  };
  EXPECT_GT(peak(1000, 7000), 1000);   // inside the 1 s ring burst
  EXPECT_EQ(peak(9000, 15000), 0);     // inside the 2 s pause
}

TEST(CallManager, AnsweringStopsTheRingerBeforeCallAudioStarts) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(300ms);
  ASSERT_TRUE(w.b.mgr->ringing());
  ASSERT_TRUE(w.b.ua->answer());
  w.run(200ms);
  EXPECT_FALSE(w.b.mgr->ringing());
  ASSERT_NE(w.b.mgr->media(), nullptr);
  EXPECT_TRUE(w.b.audio.isOpen());
}

TEST(CallManager, TheRingerStopsWhenTheCallerGivesUp) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(300ms);
  ASSERT_TRUE(w.b.mgr->ringing());
  ASSERT_TRUE(w.a.ua->hangup());
  w.run(500ms);
  EXPECT_FALSE(w.b.mgr->ringing());
  EXPECT_FALSE(w.b.audio.isOpen());
}

TEST(CallManager, DeclinedCallNeverStartsMedia) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(100ms);
  ASSERT_TRUE(w.b.ua->hangup());
  w.run(500ms);
  EXPECT_EQ(w.a.outer.ended, 1);
  EXPECT_EQ(w.a.outer.end.reason, sip::EndReason::Rejected);
  EXPECT_FALSE(w.a.audio.isOpen());
  EXPECT_FALSE(w.b.audio.isOpen());
  EXPECT_FALSE(w.b.mgr->ringing());
}

TEST(CallManager, StrayAndMalformedRtpIsRejectedNotPlayed) {
  World w;
  ASSERT_TRUE(w.a.ua->call(target()));
  w.run(100ms);
  ASSERT_TRUE(w.b.ua->answer());
  w.run(500ms);
  auto intruder = w.hub.bind("10.0.0.9", 4000);
  const std::uint8_t junk[] = {1, 2, 3};
  intruder->sendTo("10.0.0.2", 16384, junk);
  w.run(100ms);
  EXPECT_GE(w.b.mgr->media()->stats().rejected, 1U);
}

TEST(CallManager, TwoCallsInARowEachGetFreshMedia) {
  World w;
  for (int i = 0; i < 2; ++i) {
    ASSERT_TRUE(w.a.ua->call(target()));
    w.run(100ms);
    ASSERT_TRUE(w.b.ua->answer());
    w.run(1500ms);
    ASSERT_TRUE(w.b.ua->hangup());
    w.run(200ms);
    EXPECT_GT(w.a.mgr->lastStats().received, 50U) << i;
    EXPECT_EQ(w.a.mgr->media(), nullptr);
  }
  EXPECT_EQ(w.a.outer.established, 2);
}
