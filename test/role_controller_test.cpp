#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_net.h"
#include "role/role_controller.h"

using namespace phone;
using namespace phone::hal;
using namespace phone::role;
using namespace std::chrono_literals;

namespace {

// Records commands and lets the test deliver events by hand, so every timing is exact.
class ScriptedWifi final : public WifiHal {
 public:
  void setEventHandler(EventHandler h) override { handler = std::move(h); }
  void startScan(const std::string& ssid, int channel) override {
    log.push_back(std::string("scan:").append(ssid));
    scanChannels.push_back(channel);
  }
  void stopScan() override { log.push_back("stopscan"); }
  void startAp(const ApConfig& c) override {
    std::string entry = "ap:";
    entry.append(c.ssid).append(":").append(c.psk).append(c.hidden ? ":hidden" : ":visible");
    entry.append(":ch").append(std::to_string(c.channel)).append(":max").append(std::to_string(c.maxClients));
    log.push_back(entry);
  }
  void stopAp() override { log.push_back("stopap"); }
  void connect(const StaConfig& c) override { log.push_back(std::string("connect:").append(c.ssid)); }
  void disconnect() override { log.push_back("disconnect"); }

  void emit(const WifiEvent& e) {
    if (handler) handler(e);
  }
  int count(const std::string& prefix) const {
    int n = 0;
    for (const auto& l : log) n += l.compare(0, prefix.size(), prefix) == 0 ? 1 : 0;
    return n;
  }
  std::vector<std::string> log;
  std::vector<int> scanChannels;  // the channel of every startScan, in order
  EventHandler handler;
};

MacAddress mac(std::uint8_t last) { return MacAddress{{0x02, 0, 0, 0, 0, last}}; }

ScanResult found(std::uint8_t apLast, int rssi = -40) { return ScanResult{"net", mac(apLast), 6, rssi}; }

struct Rig {
  FakeClock clock;
  ScriptedWifi wifi;
  FakeNetIf net;
  RoleParams params;
  std::vector<RoleStatus> statuses;
  int planCalls = 0;
  bool planAvailable = true;
  std::unique_ptr<RoleController> ctl;

  explicit Rig(std::uint8_t myLast = 5, config::Role pinned = config::Role::Auto, int channel = 6) {
    params.ssid = "net";
    params.psk = "secret-psk";
    params.pinned = pinned;
    params.channel = channel;
    params.apMac = mac(myLast);
    params.scanTimeout = 3000ms;
    params.backoff = 2000ms;
    params.lostTimeout = 5000ms;
    params.retryDelay = 1000ms;
    params.leaderCheck = 5000ms;
    ctl = std::make_unique<RoleController>(params, wifi, net, clock, [this]() -> std::optional<net::SubnetChoice> {
      ++planCalls;
      if (!planAvailable) return std::nullopt;
      return net::SubnetChoice{*Ipv4Subnet::parse("10.77.12.0/24"),
                               Ipv4Interface{*Ipv4Address::parse("10.77.12.1"), 24},
                               DhcpPool{*Ipv4Address::parse("10.77.12.10"), *Ipv4Address::parse("10.77.12.60")}};
    });
    ctl->setStatusListener([this](const RoleStatus& s) { statuses.push_back(s); });
  }
  void rebuild(RoleParams p) {
    ctl = std::make_unique<RoleController>(p, wifi, net, clock, [] { return std::nullopt; });
  }
  void advanceToWake() {
    ASSERT_TRUE(ctl->nextWake());
    if (*ctl->nextWake() > clock.now()) clock.advance(*ctl->nextWake() - clock.now());
    ctl->tick();
  }
  void scanDone(std::vector<ScanResult> r = {}) { wifi.emit(wifi_event::ScanDone{std::move(r)}); }
  State state() const { return ctl->status().state; }
};

}  // namespace

TEST(RoleController, StartScansForTheSsid) {
  Rig r;
  r.ctl->start();
  EXPECT_EQ(r.wifi.log, std::vector<std::string>{"scan:net"});
  EXPECT_EQ(r.state(), State::Scanning);
  EXPECT_EQ(r.ctl->nextWake(), Clock::TimePoint{} + 3000ms);
  EXPECT_EQ(r.ctl->status().role, Role::None);
}

TEST(RoleController, FoundNetworkLeadsToFollower) {
  Rig r;
  r.ctl->start();
  r.scanDone({found(1)});
  EXPECT_EQ(r.state(), State::Connecting);
  EXPECT_EQ(r.wifi.log.back(), "connect:net");
  EXPECT_FALSE(r.net.dhcpClientRunning());

  r.wifi.emit(wifi_event::StaConnected{mac(1)});
  EXPECT_EQ(r.state(), State::Follower);
  EXPECT_EQ(r.ctl->status().role, Role::Follower);
  EXPECT_EQ(r.ctl->status().peers, 1);
  EXPECT_TRUE(r.net.dhcpClientRunning());
  EXPECT_EQ(r.wifi.count("ap:"), 0);
  EXPECT_FALSE(r.ctl->nextWake());  // a follower sets no timers
  EXPECT_EQ(r.planCalls, 0);
}

TEST(RoleController, NothingFoundMeansBackoffThenSecondScanThenLeader) {
  Rig r(5);
  r.ctl->start();
  r.scanDone();  // first scan empty
  EXPECT_EQ(r.state(), State::Backoff);
  ASSERT_TRUE(r.ctl->nextWake());
  EXPECT_LE(*r.ctl->nextWake() - r.clock.now(), 2000ms);
  EXPECT_EQ(r.wifi.count("scan:"), 1);

  r.advanceToWake();  // backoff over: scan again
  EXPECT_EQ(r.state(), State::Scanning);
  EXPECT_EQ(r.wifi.count("scan:"), 2);

  r.scanDone();  // still nothing: lead
  EXPECT_EQ(r.state(), State::Leader);
  EXPECT_EQ(r.wifi.log.back(), "ap:net:secret-psk:hidden:ch6:max4");
  EXPECT_EQ(r.net.address(), (Ipv4Interface{*Ipv4Address::parse("10.77.12.1"), 24}));
  ASSERT_TRUE(r.net.dhcpPool());
  EXPECT_EQ(r.net.dhcpPool()->last.toString(), "10.77.12.60");
  EXPECT_EQ(r.ctl->status().role, Role::Leader);
  EXPECT_EQ(r.ctl->status().subnet->toString(), "10.77.12.0/24");
  EXPECT_EQ(r.planCalls, 1);
}

TEST(RoleController, NetworkAppearingDuringBackoffIsJoinedAtTheSecondScan) {
  Rig r;
  r.ctl->start();
  r.scanDone();
  r.advanceToWake();
  r.scanDone({found(1)});
  EXPECT_EQ(r.state(), State::Connecting);
  EXPECT_EQ(r.wifi.count("ap:"), 0);
}

TEST(RoleController, ZeroBackoffRescansAtOnce) {
  Rig r;
  r.params.backoff = 0ms;
  r.rebuild(r.params);
  r.wifi.log.clear();
  r.ctl = std::make_unique<RoleController>(r.params, r.wifi, r.net, r.clock, [] { return std::nullopt; });
  r.ctl->start();
  r.scanDone();
  EXPECT_EQ(*r.ctl->nextWake(), r.clock.now());
}

TEST(RoleController, ScanThatNeverAnswersCountsAsEmpty) {
  Rig r;
  r.ctl->start();
  r.clock.advance(2999ms);
  r.ctl->tick();
  EXPECT_EQ(r.state(), State::Scanning);
  r.clock.advance(1ms);
  r.ctl->tick();
  EXPECT_EQ(r.state(), State::Scanning) << "the scan is stopped first and its last word awaited";
  EXPECT_EQ(r.wifi.count("stopscan"), 1);
  r.clock.advance(500ms);  // scanStopGrace
  r.ctl->tick();
  EXPECT_EQ(r.state(), State::Backoff);
}

TEST(RoleController, ScansAreRestrictedToTheApChannel) {
  Rig r(5, config::Role::Auto, 11);
  r.ctl->start();
  r.scanDone();
  r.advanceToWake();
  r.scanDone();  // second scan found nothing: leader on channel 11
  ASSERT_EQ(r.state(), State::Leader);
  r.advanceToWake();  // the leader's rival check
  ASSERT_EQ(r.wifi.scanChannels.size(), 3U);
  for (int ch : r.wifi.scanChannels) EXPECT_EQ(ch, 11);
  EXPECT_EQ(r.wifi.count("ap:net:secret-psk:hidden:ch11"), 1);
}

TEST(RoleController, DefaultChannelIsTheSameForTheApAndForScans) {
  Rig r;
  r.ctl->start();
  ASSERT_EQ(r.wifi.scanChannels.size(), 1U);
  EXPECT_EQ(r.wifi.scanChannels[0], r.params.channel);
}

TEST(RoleController, NoNewScanStartsWhileTheStoppedOneIsUnanswered) {
  // The bug seen on the boards: the first scan outlived its time, the second began, and the first
  // one's late ScanDone was taken for the second one's (empty) answer, so both boards became leader.
  Rig r;
  r.ctl->start();
  r.clock.advance(3000ms);
  r.ctl->tick();  // deadline: stop, do not move on
  EXPECT_EQ(r.wifi.count("scan:"), 1);
  r.clock.advance(499ms);
  r.ctl->tick();
  EXPECT_EQ(r.state(), State::Scanning);
  EXPECT_EQ(r.wifi.count("scan:"), 1) << "still no second scan inside the grace time";
}

TEST(RoleController, ScanResultThatArrivesAfterTheStopIsUsed) {
  Rig r;
  r.ctl->start();
  r.clock.advance(3000ms);
  r.ctl->tick();
  EXPECT_EQ(r.wifi.count("stopscan"), 1);
  r.scanDone({found(1)});  // the stopped scan reports what it had heard
  EXPECT_EQ(r.state(), State::Connecting);
  EXPECT_EQ(r.wifi.count("connect:"), 1);
  EXPECT_EQ(r.wifi.count("scan:"), 1);
}

TEST(RoleController, EmptyResultAfterTheStopMovesOnWithoutWaitingOutTheGrace) {
  Rig r;
  r.ctl->start();
  r.clock.advance(3000ms);
  r.ctl->tick();
  r.scanDone();  // empty
  EXPECT_EQ(r.state(), State::Backoff);
  r.advanceToWake();  // backoff over
  EXPECT_EQ(r.wifi.count("scan:"), 2);
}

TEST(RoleController, StrayResultAfterTheGraceTimeIsDropped) {
  // After the grace time the controller moves on; one stray ScanDone while it is in Backoff is dropped.
  Rig r;
  r.ctl->start();
  r.clock.advance(3000ms);
  r.ctl->tick();
  r.clock.advance(500ms);
  r.ctl->tick();
  ASSERT_EQ(r.state(), State::Backoff);
  r.scanDone({found(1)});
  EXPECT_EQ(r.state(), State::Backoff);
  EXPECT_EQ(r.wifi.count("connect:"), 0);
}

TEST(RoleController, LateScanResultIsIgnoredOutsideAScan) {
  Rig r;
  r.ctl->start();
  r.scanDone({found(1)});
  r.wifi.emit(wifi_event::StaConnected{mac(1)});
  r.scanDone({found(9)});  // stray
  EXPECT_EQ(r.state(), State::Follower);
  EXPECT_EQ(r.wifi.count("connect:"), 1);
}

TEST(RoleController, PinnedLeaderStartsTheApAtOnceWithoutScanning) {
  Rig r(5, config::Role::Leader);
  r.ctl->start();
  EXPECT_EQ(r.wifi.count("scan:"), 0);
  EXPECT_EQ(r.state(), State::Leader);
  EXPECT_EQ(r.wifi.count("ap:"), 1);
  EXPECT_FALSE(r.ctl->nextWake());  // never looks for rivals, never yields
}

TEST(RoleController, PinnedFollowerNeverStartsANetwork) {
  Rig r(5, config::Role::Follower);
  r.ctl->start();
  for (int i = 0; i < 12; ++i) {
    r.scanDone();
    r.advanceToWake();  // retry delay, then scan again
  }
  EXPECT_EQ(r.wifi.count("ap:"), 0);
  EXPECT_EQ(r.planCalls, 0);
  EXPECT_GE(r.wifi.count("scan:"), 12);
  r.scanDone({found(1)});  // when the network appears it joins
  EXPECT_EQ(r.state(), State::Connecting);
}

TEST(RoleController, JoinFailureNeverStartsASecondNetwork) {
  for (auto reason : {DisconnectReason::ApFull, DisconnectReason::AuthFailed, DisconnectReason::NotFound}) {
    Rig r;
    r.ctl->start();
    r.scanDone({found(1)});
    r.wifi.emit(wifi_event::StaDisconnected{reason});
    EXPECT_EQ(r.state(), State::Retry);
    EXPECT_EQ(*r.ctl->nextWake() - r.clock.now(), 1000ms);
    r.advanceToWake();
    EXPECT_EQ(r.state(), State::Scanning);
    r.scanDone({found(1)});  // still there: try to join again, do not lead
    EXPECT_EQ(r.state(), State::Connecting);
    EXPECT_EQ(r.wifi.count("ap:"), 0);
  }
}

TEST(RoleController, NetworkThatVanishesAfterBeingFoundIsReplacedAfterARetry) {
  Rig r;
  r.ctl->start();
  r.scanDone({found(1)});
  r.wifi.emit(wifi_event::StaDisconnected{DisconnectReason::NotFound});
  r.advanceToWake();
  r.scanDone();  // really gone now
  EXPECT_EQ(r.state(), State::Leader);
}

TEST(RoleController, ConnectThatNeverFinishesIsAbandoned) {
  Rig r;
  r.ctl->start();
  r.scanDone({found(1)});
  r.clock.advance(3000ms);
  r.ctl->tick();
  EXPECT_EQ(r.wifi.log.back(), "disconnect");
  EXPECT_EQ(r.state(), State::Retry);
}

TEST(RoleController, FollowerLosingTheLeaderWaitsThenRunsAFullElection) {
  Rig r;
  r.ctl->start();
  r.scanDone({found(1)});
  r.wifi.emit(wifi_event::StaConnected{mac(1)});

  r.wifi.emit(wifi_event::StaDisconnected{DisconnectReason::ApLost});
  EXPECT_EQ(r.state(), State::Lost);
  EXPECT_EQ(r.ctl->status().role, Role::None);
  EXPECT_FALSE(r.net.dhcpClientRunning());
  EXPECT_EQ(r.wifi.log.back(), "connect:net");  // one quick reconnect try
  EXPECT_EQ(*r.ctl->nextWake() - r.clock.now(), 5000ms);

  r.wifi.emit(wifi_event::StaDisconnected{DisconnectReason::NotFound});  // that try failed: keep waiting
  EXPECT_EQ(r.state(), State::Lost);

  const int scansBefore = r.wifi.count("scan:");
  r.advanceToWake();
  EXPECT_EQ(r.state(), State::Scanning);
  EXPECT_EQ(r.wifi.count("scan:"), scansBefore + 1);
  r.scanDone();
  EXPECT_EQ(r.state(), State::Backoff);  // first scan of a new election, not an immediate takeover
}

TEST(RoleController, FollowerThatReconnectsInTimeStaysAFollower) {
  Rig r;
  r.ctl->start();
  r.scanDone({found(1)});
  r.wifi.emit(wifi_event::StaConnected{mac(1)});
  r.wifi.emit(wifi_event::StaDisconnected{DisconnectReason::ApLost});
  r.clock.advance(2s);
  r.wifi.emit(wifi_event::StaConnected{mac(1)});
  EXPECT_EQ(r.state(), State::Follower);
  EXPECT_TRUE(r.net.dhcpClientRunning());
  EXPECT_FALSE(r.ctl->nextWake());
  r.clock.advance(10s);
  r.ctl->tick();
  EXPECT_EQ(r.state(), State::Follower);
}

namespace {
void makeLeader(Rig& r) {
  r.ctl->start();
  r.scanDone();
  r.advanceToWake();
  r.scanDone();
  ASSERT_EQ(r.state(), State::Leader);
}
}  // namespace

TEST(RoleController, LeaderCountsFollowers) {
  Rig r;
  makeLeader(r);
  r.wifi.emit(wifi_event::ApClientJoined{mac(7)});
  r.wifi.emit(wifi_event::ApClientJoined{mac(8)});
  EXPECT_EQ(r.ctl->status().peers, 2);
  r.wifi.emit(wifi_event::ApClientLeft{mac(7)});
  EXPECT_EQ(r.ctl->status().peers, 1);
  r.wifi.emit(wifi_event::ApClientLeft{mac(8)});
  r.wifi.emit(wifi_event::ApClientLeft{mac(9)});  // stray: never below zero
  EXPECT_EQ(r.ctl->status().peers, 0);
}

TEST(RoleController, IdleLeaderChecksForARivalPeriodically) {
  Rig r;
  makeLeader(r);
  const int scans = r.wifi.count("scan:");
  EXPECT_EQ(*r.ctl->nextWake() - r.clock.now(), 5000ms);
  r.advanceToWake();
  EXPECT_EQ(r.wifi.count("scan:"), scans + 1);
  EXPECT_EQ(r.state(), State::Leader);  // still the leader while scanning
  r.scanDone();                         // nobody else
  EXPECT_EQ(r.state(), State::Leader);
  EXPECT_EQ(*r.ctl->nextWake() - r.clock.now(), 5000ms);
}

TEST(RoleController, LeaderSkipsTheCheckWhileACallIsActive) {
  Rig r;
  makeLeader(r);
  r.ctl->setCallActive(true);
  const int scans = r.wifi.count("scan:");
  r.advanceToWake();
  EXPECT_EQ(r.wifi.count("scan:"), scans);
  r.ctl->setCallActive(false);
  r.advanceToWake();
  EXPECT_EQ(r.wifi.count("scan:"), scans + 1);
}

TEST(RoleController, LeaderWithLowerBssidThanTheRivalStays) {
  Rig r(5);
  makeLeader(r);
  r.advanceToWake();
  r.scanDone({found(9)});  // rival is 02:..:09, we are 02:..:05
  EXPECT_EQ(r.state(), State::Leader);
  EXPECT_EQ(r.wifi.count("stopap"), 0);
}

TEST(RoleController, LeaderWithHigherBssidThanARivalYieldsAndRejoins) {
  Rig r(9);
  makeLeader(r);
  r.wifi.emit(wifi_event::ApClientJoined{mac(7)});
  r.advanceToWake();
  r.scanDone({found(9 + 10), found(5)});  // the lowest rival (5) beats us (9)
  EXPECT_EQ(r.state(), State::Yielding);
  EXPECT_EQ(r.wifi.log.back(), "stopap");
  EXPECT_FALSE(r.net.dhcpPool());
  EXPECT_FALSE(r.ctl->status().subnet);
  EXPECT_EQ(r.ctl->status().role, Role::None);
  EXPECT_EQ(r.ctl->status().peers, 0);

  EXPECT_LE(*r.ctl->nextWake() - r.clock.now(), 2000ms);
  r.advanceToWake();
  EXPECT_EQ(r.state(), State::Scanning);  // a full election: it will find the winner and join
  r.scanDone({found(5)});
  EXPECT_EQ(r.state(), State::Connecting);
}

TEST(RoleController, LeaderCheckScanThatNeverAnswersIsRescheduled) {
  Rig r;
  makeLeader(r);
  r.advanceToWake();  // check scan started
  r.advanceToWake();  // scan timeout: stop it
  EXPECT_EQ(r.wifi.count("stopscan"), 1);
  EXPECT_EQ(r.state(), State::Leader);
  EXPECT_EQ(*r.ctl->nextWake() - r.clock.now(), 500ms);  // wait for its last word
  r.advanceToWake();  // grace time over
  EXPECT_EQ(r.state(), State::Leader);
  EXPECT_EQ(*r.ctl->nextWake() - r.clock.now(), 5000ms);
}

TEST(RoleController, LeaderCheckResultAfterTheStopIsStillUsed) {
  Rig r(9);
  makeLeader(r);
  r.advanceToWake();
  r.advanceToWake();  // scan timeout: stop
  r.scanDone({found(5)});  // the stopped check heard a rival with a lower BSSID
  EXPECT_EQ(r.state(), State::Yielding);
}

TEST(RoleController, NoFreeSubnetMeansNoNetworkAndARetry) {
  Rig r;
  r.planAvailable = false;
  r.ctl->start();
  r.scanDone();
  r.advanceToWake();
  r.scanDone();
  EXPECT_EQ(r.state(), State::Retry);
  EXPECT_EQ(r.wifi.count("ap:"), 0);
  EXPECT_EQ(r.planCalls, 1);
}

TEST(RoleController, StatusListenerFiresOnlyOnChange) {
  Rig r;
  r.ctl->start();
  const auto afterStart = r.statuses.size();
  r.scanDone({});               // Scanning -> Backoff
  r.wifi.emit(wifi_event::ApStarted{});  // irrelevant event: no change
  r.wifi.emit(wifi_event::ApStopped{});
  EXPECT_EQ(r.statuses.size(), afterStart + 1);
  EXPECT_EQ(r.statuses.back().state, State::Backoff);
}

TEST(RoleController, StartIsIdempotent) {
  Rig r;
  r.ctl->start();
  r.ctl->start();
  EXPECT_EQ(r.wifi.count("scan:"), 1);
}

TEST(RoleController, BackoffIsDeterministicPerMacAndDiffersAcrossMacs) {
  auto firstBackoff = [](std::uint8_t last, std::uint64_t seed) {
    Rig r(last);
    r.params.seed = seed;
    r.ctl = std::make_unique<RoleController>(r.params, r.wifi, r.net, r.clock, [] { return std::nullopt; });
    r.ctl->start();
    r.scanDone();
    return *r.ctl->nextWake() - r.clock.now();
  };
  EXPECT_EQ(firstBackoff(5, 0), firstBackoff(5, 0));
  int different = 0;
  for (std::uint8_t m = 1; m <= 20; ++m) different += firstBackoff(m, 0) != firstBackoff(5, 0) ? 1 : 0;
  EXPECT_GE(different, 15);  // spread across the 0..2000 ms window
  for (std::uint8_t m = 1; m <= 20; ++m) EXPECT_LE(firstBackoff(m, 0), 2000ms);
}

TEST(RoleController, ParamsFromConfig) {
  config::NetworkConfig n;
  n.ssid = "x";
  n.psk = "12345678";
  n.hidden = false;
  n.maxFollowers = 3;
  n.role = config::Role::Follower;
  n.scanTime = 1500ms;
  n.backoff = 100ms;
  n.lostTimeout = 4000ms;
  const auto p = RoleParams::fromConfig(n, mac(3));
  EXPECT_EQ(p.channel, 6) << "no channel configured: the default";
  EXPECT_EQ(p.ssid, "x");
  EXPECT_FALSE(p.hidden);
  EXPECT_EQ(p.maxFollowers, 3);
  EXPECT_EQ(p.pinned, config::Role::Follower);
  EXPECT_EQ(p.scanTimeout, 1500ms);
  EXPECT_EQ(p.backoff, 100ms);
  EXPECT_EQ(p.lostTimeout, 4000ms);
  EXPECT_EQ(p.apMac, mac(3));
}

TEST(RoleController, ChannelFromConfigAndTheCountryDefault) {
  config::NetworkConfig n;
  n.country = "IN";
  n.channel = 13;
  EXPECT_EQ(RoleParams::fromConfig(n, mac(3)).channel, 13);
  n.channel = 0;
  EXPECT_EQ(RoleParams::fromConfig(n, mac(3)).channel, 6);
  n.country = "US";
  n.channel = 1;
  EXPECT_EQ(RoleParams::fromConfig(n, mac(3)).channel, 1);
}

TEST(RoleController, StateNames) {
  EXPECT_EQ(stateName(State::Leader), "leader");
  EXPECT_EQ(stateName(State::Yielding), "yielding");
  EXPECT_EQ(stateName(State::Idle), "idle");
}
