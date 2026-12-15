#include <gtest/gtest.h>

#include <memory>
#include <random>
#include <vector>

#include "emulation/air_mux.h"
#include "emulation/emulated_wifi.h"
#include "emulation/loopback_air.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_net.h"
#include "net/subnet_selector.h"
#include "role/role_controller.h"

using namespace phone;
using namespace phone::emulation;
using namespace phone::hal;
using namespace std::chrono_literals;

namespace {

MacAddress mac(std::uint8_t last) { return MacAddress{{0x02, 0, 0, 0, 0, last}}; }

struct Unit {
  std::unique_ptr<AirTransport> transport;
  std::unique_ptr<AirMux> mux;
  std::unique_ptr<EmulatedWifi> wifi;
  std::vector<WifiEvent> events;
  bool alive{true};

  template <typename T>
  int count() const {
    int n = 0;
    for (const auto& e : events) n += std::holds_alternative<T>(e) ? 1 : 0;
    return n;
  }
  template <typename T>
  const T& last() const {
    for (auto it = events.rbegin(); it != events.rend(); ++it)
      if (const T* p = std::get_if<T>(&*it)) return *p;
    throw std::runtime_error("no such event");
  }
};

struct World {
  FakeClock clock;
  LoopbackAirHub hub;
  std::vector<std::unique_ptr<Unit>> units;

  Unit& add(std::uint8_t last, EmulatedWifiOptions options = {}) {
    auto u = std::make_unique<Unit>();
    u->transport = hub.attach();
    u->mux = std::make_unique<AirMux>(*u->transport);
    u->wifi = std::make_unique<EmulatedWifi>(*u->mux, clock, mac(last), options);
    Unit* raw = u.get();
    u->wifi->setEventHandler([raw](const WifiEvent& e) { raw->events.push_back(e); });
    units.push_back(std::move(u));
    return *units.back();
  }
  // Let `duration` of fake time pass, in 50 ms steps, running timers and the air.
  void run(std::chrono::milliseconds duration) {
    for (std::chrono::milliseconds t{0}; t < duration; t += 50ms) {
      clock.advance(50ms);
      for (auto& u : units) {
        if (u->alive) u->wifi->tick();
      }
      hub.pump();
    }
  }
};

ApConfig ap(const std::string& ssid = "net", const std::string& psk = "secret", int max = 4, bool hidden = true) {
  ApConfig c;
  c.ssid = ssid;
  c.psk = psk;
  c.maxClients = max;
  c.hidden = hidden;
  c.channel = 6;
  return c;
}

std::vector<ScanResult> lastScan(const Unit& u) { return u.last<wifi_event::ScanDone>().results; }

}  // namespace

TEST(EmulatedWifi, CommandsDeliverEventsOnlyFromTheLoop) {
  World w;
  auto& a = w.add(1);
  a.wifi->startAp(ap());
  EXPECT_TRUE(a.events.empty());  // not re-entrant: nothing from inside the command
  w.run(100ms);
  EXPECT_EQ(a.count<wifi_event::ApStarted>(), 1);
  EXPECT_TRUE(a.wifi->isApActive());
}

TEST(EmulatedWifi, OneChannelScanIgnoresOtherChannelsAndStopScanEndsItEarly) {
  World w;
  auto& leader = w.add(1);
  auto& other = w.add(2);
  leader.wifi->startAp(ap());  // channel 6
  w.run(100ms);

  other.wifi->startScan("net", 1);
  w.run(600ms);
  ASSERT_EQ(other.count<wifi_event::ScanDone>(), 1);
  EXPECT_TRUE(lastScan(other).empty()) << "the AP is on channel 6, the scan listened on 1";

  other.wifi->startScan("net", 6);
  w.run(100ms);  // inside the scan window
  EXPECT_EQ(other.count<wifi_event::ScanDone>(), 1);
  other.wifi->stopScan();
  w.run(20ms);
  ASSERT_EQ(other.count<wifi_event::ScanDone>(), 2) << "stopScan reports at once";
  EXPECT_EQ(lastScan(other).size(), 1U);
}

TEST(EmulatedWifi, DirectedScanFindsAHiddenApAndBroadcastDoesNot) {
  World w;
  auto& leader = w.add(1);
  auto& other = w.add(2);
  leader.wifi->startAp(ap());
  w.run(100ms);

  other.wifi->startScan("");
  w.run(600ms);
  ASSERT_EQ(other.count<wifi_event::ScanDone>(), 1);
  EXPECT_TRUE(lastScan(other).empty());

  other.wifi->startScan("net");
  w.run(400ms);
  EXPECT_EQ(other.count<wifi_event::ScanDone>(), 1) << "results only after the scan window";
  w.run(200ms);
  ASSERT_EQ(other.count<wifi_event::ScanDone>(), 2);
  ASSERT_EQ(lastScan(other).size(), 1U);
  EXPECT_EQ(lastScan(other)[0].ssid, "net");
  EXPECT_EQ(lastScan(other)[0].bssid, mac(1));
  EXPECT_EQ(lastScan(other)[0].channel, 6);

  other.wifi->startScan("someone-else");
  w.run(600ms);
  EXPECT_TRUE(lastScan(other).empty());
}

TEST(EmulatedWifi, VisibleApAppearsInABroadcastScan) {
  World w;
  auto& leader = w.add(1);
  auto& other = w.add(2);
  leader.wifi->startAp(ap("net", "secret", 4, /*hidden=*/false));
  other.wifi->startScan("");
  w.run(600ms);
  EXPECT_EQ(lastScan(other).size(), 1U);
}

TEST(EmulatedWifi, ScanNeverListsTheUnitsOwnAp) {
  World w;
  auto& a = w.add(1);
  a.wifi->startAp(ap());
  a.wifi->startScan("net");
  w.run(600ms);
  EXPECT_TRUE(lastScan(a).empty());
}

TEST(EmulatedWifi, AnApUnitSeesAnotherApWithTheSameSsid) {
  World w;
  auto& a = w.add(1);
  auto& b = w.add(2);
  a.wifi->startAp(ap());
  b.wifi->startAp(ap());
  w.run(100ms);
  a.wifi->startScan("net");
  w.run(600ms);
  ASSERT_EQ(lastScan(a).size(), 1U);
  EXPECT_EQ(lastScan(a)[0].bssid, mac(2));
}

TEST(EmulatedWifi, ConnectSucceedsAndBothSidesAreNotified) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap());
  w.run(100ms);
  f.wifi->connect({"net", "secret"});
  w.run(200ms);
  EXPECT_TRUE(f.wifi->isStaConnected());
  EXPECT_EQ(leader.wifi->clientCount(), 1U);
  EXPECT_EQ(f.last<wifi_event::StaConnected>().bssid, mac(1));
  EXPECT_EQ(leader.last<wifi_event::ApClientJoined>().mac, mac(2));
}

TEST(EmulatedWifi, ConnectFailureReasons) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  auto& g = w.add(3);

  f.wifi->connect({"net", "secret"});  // nobody there yet
  w.run(900ms);
  EXPECT_EQ(f.count<wifi_event::StaDisconnected>(), 0);
  w.run(200ms);
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::NotFound);

  leader.wifi->startAp(ap("net", "secret", 1));
  w.run(100ms);
  f.wifi->connect({"net", "wrong"});
  w.run(200ms);
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::AuthFailed);

  f.wifi->connect({"net", "secret"});
  w.run(200ms);
  ASSERT_TRUE(f.wifi->isStaConnected());
  g.wifi->connect({"net", "secret"});
  w.run(200ms);
  EXPECT_EQ(g.last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApFull);
  EXPECT_EQ(leader.wifi->clientCount(), 1U);
}

TEST(EmulatedWifi, AReconnectingClientDoesNotCountTwice) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap("net", "secret", 1));
  w.run(100ms);
  f.wifi->connect({"net", "secret"});
  w.run(200ms);
  f.wifi->connect({"net", "secret"});  // restarts the join: leaves and joins again
  w.run(300ms);
  EXPECT_TRUE(f.wifi->isStaConnected());
  EXPECT_EQ(leader.wifi->clientCount(), 1U);
}

TEST(EmulatedWifi, ALongHealthyConnectionProducesNoEvents) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap());
  f.wifi->connect({"net", "secret"});
  w.run(300ms);
  const auto leaderEvents = leader.events.size();
  const auto fEvents = f.events.size();
  w.run(60s);  // beacons and keepalives only
  EXPECT_EQ(leader.events.size(), leaderEvents);
  EXPECT_EQ(f.events.size(), fEvents);
  EXPECT_TRUE(f.wifi->isStaConnected());
  EXPECT_EQ(leader.wifi->clientCount(), 1U);
}

TEST(EmulatedWifi, StopApDisconnectsClientsAtOnce) {
  World w;
  auto& leader = w.add(1);
  auto& f1 = w.add(2);
  auto& f2 = w.add(3);
  leader.wifi->startAp(ap());
  f1.wifi->connect({"net", "secret"});
  f2.wifi->connect({"net", "secret"});
  w.run(300ms);
  ASSERT_EQ(leader.wifi->clientCount(), 2U);

  leader.wifi->stopAp();
  w.run(100ms);
  EXPECT_FALSE(leader.wifi->isApActive());
  EXPECT_EQ(leader.count<wifi_event::ApStopped>(), 1);
  for (Unit* f : {&f1, &f2}) {
    EXPECT_FALSE(f->wifi->isStaConnected());
    EXPECT_EQ(f->last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApLost);
  }
}

TEST(EmulatedWifi, AnApThatVanishesSilentlyIsNoticedBySilence) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap());
  f.wifi->connect({"net", "secret"});
  w.run(300ms);

  leader.alive = false;  // power cut: no more beacons, no goodbye
  w.run(3s);
  EXPECT_TRUE(f.wifi->isStaConnected()) << "silence shorter than the timeout is tolerated";
  w.run(1s);
  EXPECT_FALSE(f.wifi->isStaConnected());
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApLost);
}

TEST(EmulatedWifi, AClientThatVanishesSilentlyIsDroppedByTheAp) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap());
  f.wifi->connect({"net", "secret"});
  w.run(300ms);

  f.alive = false;
  w.run(5s);
  EXPECT_EQ(leader.wifi->clientCount(), 0U);
  EXPECT_EQ(leader.last<wifi_event::ApClientLeft>().mac, mac(2));
}

TEST(EmulatedWifi, ADroppedClientThatComesBackIsToldItIsNotJoined) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap());
  f.wifi->connect({"net", "secret"});
  w.run(300ms);

  w.hub.setCut(true);  // the unit moves out of range for a while
  w.run(5s);
  EXPECT_EQ(leader.wifi->clientCount(), 0U);  // AP forgot it
  w.hub.setCut(false);
  w.run(2s);  // its next keepalive reaches an AP that does not know it
  EXPECT_FALSE(f.wifi->isStaConnected());
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApLost);
}

TEST(EmulatedWifi, DisconnectNotifiesBothSides) {
  World w;
  auto& leader = w.add(1);
  auto& f = w.add(2);
  leader.wifi->startAp(ap());
  f.wifi->connect({"net", "secret"});
  w.run(300ms);
  f.wifi->disconnect();
  w.run(100ms);
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::Requested);
  EXPECT_EQ(leader.wifi->clientCount(), 0U);
  EXPECT_EQ(leader.last<wifi_event::ApClientLeft>().mac, mac(2));
}

TEST(EmulatedWifi, TwoApsWithTheSameSsidGiveTheClientToOneOfThem) {
  World w;
  auto& a = w.add(1);
  auto& b = w.add(2);
  auto& f = w.add(3);
  a.wifi->startAp(ap());
  b.wifi->startAp(ap());
  w.run(100ms);
  f.wifi->connect({"net", "secret"});
  w.run(300ms);
  EXPECT_TRUE(f.wifi->isStaConnected());
  // Both APs accepted the auth; the one that is not the client's AP drops it by silence.
  w.run(6s);
  EXPECT_EQ(a.wifi->clientCount() + b.wifi->clientCount(), 1U);
}

TEST(EmulatedWifi, NextWakeCoversTimersAndPendingEvents) {
  World w;
  auto& a = w.add(1);
  EXPECT_FALSE(a.wifi->nextWake());
  a.wifi->startAp(ap());
  ASSERT_TRUE(a.wifi->nextWake());
  EXPECT_EQ(*a.wifi->nextWake(), w.clock.now());  // the ApStarted event is waiting
  w.run(50ms);
  EXPECT_EQ(*a.wifi->nextWake(), Clock::TimePoint{} + 1000ms);  // next beacon
  a.wifi->startScan("net");
  EXPECT_EQ(*a.wifi->nextWake(), w.clock.now() + 500ms);
}

// The real RoleController on the emulated radio, with real scan windows, auth
// round trips and beacons: the election must still end with exactly one leader.
namespace {
struct Node {
  std::unique_ptr<AirTransport> transport;
  std::unique_ptr<AirMux> mux;
  std::unique_ptr<EmulatedWifi> wifi;
  FakeNetIf net;
  std::unique_ptr<role::RoleController> ctl;
  Clock::TimePoint startAt{};
  bool started{false};
  bool dead{false};
};
}  // namespace

TEST(EmulatedWifiElection, RandomBootsOnTheEmulatedRadioAlwaysEndWithOneLeader) {
  int runsWithASplit = 0;
  for (std::uint32_t seed = 0; seed < 100; ++seed) {
    std::mt19937 rng(seed);
    FakeClock clock;
    LoopbackAirHub hub;
    std::vector<std::unique_ptr<Node>> nodes;
    const int count = 2 + static_cast<int>(rng() % 3);
    const bool simultaneous = rng() % 2 == 0;
    for (int i = 0; i < count; ++i) {
      auto n = std::make_unique<Node>();
      n->transport = hub.attach();
      n->mux = std::make_unique<AirMux>(*n->transport);
      const auto m = mac(static_cast<std::uint8_t>(10 + i * 3 + rng() % 3));
      n->wifi = std::make_unique<EmulatedWifi>(*n->mux, clock, m);
      role::RoleParams p;
      p.ssid = "net";
      p.psk = "secret-psk";
      p.apMac = m;
      p.seed = rng();
      p.backoff = std::chrono::milliseconds(rng() % 2500);
      p.scanTimeout = 3000ms;
      n->ctl = std::make_unique<role::RoleController>(p, *n->wifi, n->net, clock, [] {
        net::SubnetRequest req;
        req.ssid = "net";
        return net::chooseSubnet(req);
      });
      n->startAt = Clock::TimePoint{} + (simultaneous ? 0ms : std::chrono::milliseconds(rng() % 4000));
      nodes.push_back(std::move(n));
    }

    bool split = false;
    for (int step = 0; step < 1800; ++step) {  // 90 s in 50 ms steps
      clock.advance(50ms);
      for (auto& n : nodes) {
        if (!n->started && clock.now() >= n->startAt) {
          n->started = true;
          n->ctl->start();
        }
        if (n->started) {
          n->ctl->tick();
          n->wifi->tick();
        }
      }
      hub.pump();
      int leaders = 0;
      for (auto& n : nodes) leaders += n->ctl->status().role == role::Role::Leader ? 1 : 0;
      split = split || leaders >= 2;
    }
    runsWithASplit += split ? 1 : 0;

    int leaders = 0, followers = 0;
    for (auto& n : nodes) {
      leaders += n->ctl->status().role == role::Role::Leader ? 1 : 0;
      if (n->ctl->status().role == role::Role::Follower) {
        ++followers;
        EXPECT_TRUE(n->wifi->isStaConnected()) << "seed " << seed;
      }
    }
    ASSERT_EQ(leaders, 1) << "seed " << seed;
    ASSERT_EQ(followers, count - 1) << "seed " << seed;
  }
  RecordProperty("runs_with_a_split", runsWithASplit);
}
