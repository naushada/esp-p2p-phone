#include <gtest/gtest.h>

#include <vector>

#include "hal/fakes/fake_wifi.h"

using namespace phone::hal;

namespace {

MacAddress mac(std::uint8_t last) { return MacAddress{{0x02, 0, 0, 0, 0, last}}; }

struct Node {
  FakeWifi wifi;
  std::vector<WifiEvent> events;
  Node(FakeAir& air, std::uint8_t id) : wifi(air, mac(id)) {
    wifi.setEventHandler([this](const WifiEvent& e) { events.push_back(e); });
  }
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

ApConfig ap(const std::string& ssid = "net", const std::string& psk = "secret", int max = 4) {
  ApConfig c;
  c.ssid = ssid;
  c.psk = psk;
  c.hidden = true;
  c.channel = 6;
  c.maxClients = max;
  return c;
}

}  // namespace

TEST(FakeWifi, CommandsDoNotDeliverEventsUntilPumped) {
  FakeAir air;
  Node a(air, 1);
  a.wifi.startAp(ap());
  EXPECT_TRUE(a.events.empty());
  EXPECT_EQ(air.pending(), 1U);
  air.pump();
  EXPECT_EQ(a.count<wifi_event::ApStarted>(), 1);
}

TEST(FakeWifi, DirectedScanFindsHiddenApButBroadcastDoesNot) {
  FakeAir air;
  Node leader(air, 1), other(air, 2);
  leader.wifi.startAp(ap());
  air.pump();

  other.wifi.startScan("");
  other.wifi.startScan("net");
  other.wifi.startScan("different");
  air.pump();

  ASSERT_EQ(other.count<wifi_event::ScanDone>(), 3);
  std::vector<std::size_t> sizes;
  for (const auto& e : other.events)
    if (const auto* s = std::get_if<wifi_event::ScanDone>(&e)) sizes.push_back(s->results.size());
  EXPECT_EQ(sizes, (std::vector<std::size_t>{0, 1, 0}));
  const auto& found = std::get<wifi_event::ScanDone>(other.events[1]).results.front();
  EXPECT_EQ(found.ssid, "net");
  EXPECT_EQ(found.bssid, mac(1));
  EXPECT_EQ(found.channel, 6);
}

TEST(FakeWifi, VisibleApAppearsInBroadcastScan) {
  FakeAir air;
  Node leader(air, 1), other(air, 2);
  ApConfig c = ap();
  c.hidden = false;
  leader.wifi.startAp(c);
  other.wifi.startScan("");
  air.pump();
  EXPECT_EQ(other.last<wifi_event::ScanDone>().results.size(), 1U);
}

TEST(FakeWifi, ScanDoesNotListOwnAp) {
  FakeAir air;
  Node a(air, 1);
  a.wifi.startAp(ap());
  a.wifi.startScan("net");
  air.pump();
  EXPECT_TRUE(a.last<wifi_event::ScanDone>().results.empty());
}

TEST(FakeWifi, OneChannelScanOnlyHearsAPsOnThatChannel) {
  FakeAir air;
  Node leader(air, 1), other(air, 2);
  ApConfig c = ap();
  c.channel = 6;
  leader.wifi.startAp(c);
  other.wifi.startScan("net", 1);
  air.pump();
  EXPECT_TRUE(other.last<wifi_event::ScanDone>().results.empty());
  other.wifi.startScan("net", 6);
  air.pump();
  EXPECT_EQ(other.last<wifi_event::ScanDone>().results.size(), 1U);
  other.wifi.startScan("net", 0);  // 0: every channel
  air.pump();
  EXPECT_EQ(other.last<wifi_event::ScanDone>().results.size(), 1U);
}

TEST(FakeWifi, ApNodeSeesAnotherApWithSameSsid) {
  // The split-brain precondition used by the leader tiebreak.
  FakeAir air;
  Node a(air, 1), b(air, 2);
  a.wifi.startAp(ap());
  b.wifi.startAp(ap());
  a.wifi.startScan("net");
  air.pump();
  ASSERT_EQ(a.last<wifi_event::ScanDone>().results.size(), 1U);
  EXPECT_EQ(a.last<wifi_event::ScanDone>().results[0].bssid, mac(2));
}

TEST(FakeWifi, ConnectSucceedsAndBothSidesAreNotified) {
  FakeAir air;
  Node leader(air, 1), follower(air, 2);
  leader.wifi.startAp(ap());
  follower.wifi.connect({"net", "secret"});
  air.pump();

  EXPECT_TRUE(follower.wifi.isStaConnected());
  EXPECT_EQ(leader.wifi.clientCount(), 1U);
  EXPECT_EQ(follower.last<wifi_event::StaConnected>().bssid, mac(1));
  EXPECT_EQ(leader.last<wifi_event::ApClientJoined>().mac, mac(2));
}

TEST(FakeWifi, ConnectFailureReasons) {
  FakeAir air;
  Node leader(air, 1), f(air, 2);
  leader.wifi.startAp(ap("net", "secret", 1));
  air.pump();

  f.wifi.connect({"nothing", "secret"});
  air.pump();
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::NotFound);

  f.wifi.connect({"net", "wrong"});
  air.pump();
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::AuthFailed);

  Node g(air, 3);
  f.wifi.connect({"net", "secret"});
  g.wifi.connect({"net", "secret"});
  air.pump();
  EXPECT_TRUE(f.wifi.isStaConnected());
  EXPECT_EQ(g.last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApFull);
  EXPECT_EQ(leader.wifi.clientCount(), 1U);
}

TEST(FakeWifi, StopApDisconnectsClientsWithApLost) {
  FakeAir air;
  Node leader(air, 1), f1(air, 2), f2(air, 3);
  leader.wifi.startAp(ap());
  f1.wifi.connect({"net", "secret"});
  f2.wifi.connect({"net", "secret"});
  air.pump();

  leader.wifi.stopAp();
  air.pump();

  EXPECT_FALSE(leader.wifi.isApActive());
  EXPECT_EQ(leader.count<wifi_event::ApStopped>(), 1);
  for (Node* f : {&f1, &f2}) {
    EXPECT_FALSE(f->wifi.isStaConnected());
    EXPECT_EQ(f->last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApLost);
  }
}

TEST(FakeWifi, DisconnectNotifiesApAndSelf) {
  FakeAir air;
  Node leader(air, 1), f(air, 2);
  leader.wifi.startAp(ap());
  f.wifi.connect({"net", "secret"});
  air.pump();

  f.wifi.disconnect();
  air.pump();
  EXPECT_EQ(leader.wifi.clientCount(), 0U);
  EXPECT_EQ(leader.last<wifi_event::ApClientLeft>().mac, mac(2));
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::Requested);
}

TEST(FakeWifi, PowerOffLeaderDropsFollowersSilentlyForItself) {
  FakeAir air;
  Node leader(air, 1), f(air, 2);
  leader.wifi.startAp(ap());
  f.wifi.connect({"net", "secret"});
  air.pump();
  const auto leaderEvents = leader.events.size();

  leader.wifi.powerOff();
  air.pump();

  EXPECT_EQ(leader.events.size(), leaderEvents);
  EXPECT_FALSE(f.wifi.isStaConnected());
  EXPECT_EQ(f.last<wifi_event::StaDisconnected>().reason, DisconnectReason::ApLost);

  f.wifi.startScan("net");
  air.pump();
  EXPECT_TRUE(f.last<wifi_event::ScanDone>().results.empty());
}

TEST(FakeWifi, PowerOffFollowerFreesApSlot) {
  FakeAir air;
  Node leader(air, 1), f(air, 2);
  leader.wifi.startAp(ap("net", "secret", 1));
  f.wifi.connect({"net", "secret"});
  air.pump();

  f.wifi.powerOff();
  air.pump();
  EXPECT_EQ(leader.wifi.clientCount(), 0U);
  EXPECT_EQ(leader.last<wifi_event::ApClientLeft>().mac, mac(2));
}

TEST(FakeWifi, PoweredOffNodeIgnoresCommandsUntilPowerOn) {
  FakeAir air;
  Node a(air, 1);
  a.wifi.powerOff();
  a.wifi.startAp(ap());
  air.pump();
  EXPECT_FALSE(a.wifi.isApActive());
  a.wifi.powerOn();
  a.wifi.startAp(ap());
  air.pump();
  EXPECT_TRUE(a.wifi.isApActive());
}

TEST(FakeWifi, DestroyedNodeLeavesNoDanglingEvents) {
  FakeAir air;
  Node leader(air, 1);
  leader.wifi.startAp(ap());
  {
    Node f(air, 2);
    f.wifi.connect({"net", "secret"});
  }
  air.pump();  // must not touch the destroyed node
  EXPECT_EQ(leader.wifi.clientCount(), 0U);
}

TEST(FakeWifi, SecondApStartReplacesFirstAndDropsClients) {
  FakeAir air;
  Node leader(air, 1), f(air, 2);
  leader.wifi.startAp(ap("net", "secret"));
  f.wifi.connect({"net", "secret"});
  air.pump();
  leader.wifi.startAp(ap("net2", "secret"));
  air.pump();
  EXPECT_FALSE(f.wifi.isStaConnected());
  EXPECT_TRUE(leader.wifi.isApActive());
}
