// Several units on one fake radio, each running the real RoleController, with the
// real subnet selector. Checks the property that matters: after things settle
// there is exactly one leader and everyone else is a joined follower.
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <random>
#include <vector>

#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_net.h"
#include "hal/fakes/fake_wifi.h"
#include "net/subnet_selector.h"
#include "role/role_controller.h"

using namespace phone;
using namespace phone::hal;
using namespace phone::role;
using namespace std::chrono_literals;

namespace {

struct SimNode {
  FakeWifi wifi;
  FakeNetIf net;
  RoleController ctl;
  Clock::TimePoint startAt;
  bool started{false};
  bool dead{false};  // powered off for good: skipped by the simulation and the checks

  SimNode(FakeAir& air, const FakeClock& clock, MacAddress mac, RoleParams params, Clock::TimePoint start)
      : wifi(air, mac),
        ctl(std::move(params), wifi, net, clock, [this] {
          net::SubnetRequest req;
          req.ssid = "net";
          return net::chooseSubnet(req);
        }),
        startAt(start) {}
};

class Sim {
 public:
  Sim() = default;

  SimNode& add(std::uint8_t macLast, RoleParams params, std::chrono::milliseconds startOffset) {
    params.apMac = MacAddress{{0x02, 0, 0, 0, 0, macLast}};
    params.ssid = "net";
    nodes_.push_back(std::make_unique<SimNode>(air_, clock_, params.apMac, std::move(params), Clock::TimePoint{} + startOffset));
    return *nodes_.back();
  }

  void step(std::chrono::milliseconds dt) {
    clock_.advance(dt);
    for (auto& n : nodes_) {
      if (!n->dead && !n->started && clock_.now() >= n->startAt) {
        n->started = true;
        n->ctl.start();
      }
    }
    for (auto& n : nodes_) {
      if (!n->dead) n->ctl.tick();
    }
    air_.pump();
  }
  void run(std::chrono::milliseconds total, std::chrono::milliseconds dt = 50ms) {
    for (std::chrono::milliseconds t{0}; t < total; t += dt) step(dt);
  }

  int leaders() const {
    int n = 0;
    for (const auto& node : nodes_) n += node->started && !node->dead && node->ctl.status().role == Role::Leader ? 1 : 0;
    return n;
  }
  static void kill(SimNode& node) {
    node.wifi.powerOff();
    node.dead = true;
  }
  int apsOnAir() const {
    int n = 0;
    for (const auto& node : nodes_) n += node->wifi.isApActive() ? 1 : 0;
    return n;
  }
  std::vector<std::unique_ptr<SimNode>>& nodes() { return nodes_; }
  FakeClock& clock() { return clock_; }

 private:
  FakeClock clock_;
  FakeAir air_;
  std::vector<std::unique_ptr<SimNode>> nodes_;
};

RoleParams defaults() {
  RoleParams p;
  p.psk = "secret-psk";
  return p;
}

// One leader, every other started node a follower that is really joined to it.
void expectSettled(Sim& sim, const std::string& context) {
  EXPECT_EQ(sim.leaders(), 1) << context;
  EXPECT_EQ(sim.apsOnAir(), 1) << context;
  int followers = 0;
  for (auto& n : sim.nodes()) {
    if (!n->started || n->dead) continue;
    const auto st = n->ctl.status();
    if (st.role == Role::Follower) {
      ++followers;
      EXPECT_TRUE(n->wifi.isStaConnected()) << context;
      EXPECT_TRUE(n->net.dhcpClientRunning()) << context;
    } else if (st.role == Role::Leader) {
      EXPECT_EQ(st.peers, static_cast<int>(sim.nodes().size()) - 1) << context;
      EXPECT_TRUE(n->net.dhcpPool().has_value()) << context;
    } else {
      ADD_FAILURE() << context << ": a node is neither leader nor follower: " << stateName(st.state);
    }
  }
  EXPECT_EQ(followers, static_cast<int>(sim.nodes().size()) - 1) << context;
}

}  // namespace

TEST(RoleElection, TwoUnitsStaggeredBootGiveOneLeaderOneFollower) {
  Sim sim;
  sim.add(1, defaults(), 0ms);
  sim.add(2, defaults(), 1500ms);
  sim.run(30s);
  expectSettled(sim, "staggered");
}

TEST(RoleElection, SimultaneousBootWithNoBackoffSplitsThenTheTiebreakRepairsIt) {
  Sim sim;
  RoleParams p = defaults();
  p.backoff = 0ms;  // both rescan at the same instant, so both become leader
  sim.add(7, p, 0ms);
  sim.add(3, p, 0ms);
  sim.run(1s);
  EXPECT_EQ(sim.leaders(), 2) << "this test needs the split to actually happen";
  sim.run(30s);
  expectSettled(sim, "split brain");
  EXPECT_EQ(sim.nodes()[1]->ctl.status().role, Role::Leader);  // the lower MAC (3) won
}

TEST(RoleElection, ALeaderOnACallIsNotInterruptedAndTheSplitHealsAfterwards) {
  Sim sim;
  RoleParams p = defaults();
  p.backoff = 0ms;
  sim.add(7, p, 0ms);
  sim.add(3, p, 0ms);
  sim.run(1s);
  for (auto& n : sim.nodes()) n->ctl.setCallActive(true);
  sim.run(30s);
  EXPECT_EQ(sim.leaders(), 2);  // no scanning during calls, so no repair yet
  for (auto& n : sim.nodes()) n->ctl.setCallActive(false);
  sim.run(30s);
  expectSettled(sim, "after call");
}

TEST(RoleElection, LateJoinerBecomesAFollowerNotASecondLeader) {
  Sim sim;
  sim.add(1, defaults(), 0ms);
  sim.run(20s);
  ASSERT_EQ(sim.leaders(), 1);
  sim.add(2, defaults(), 21s);
  sim.add(3, defaults(), 22s);
  sim.run(40s);
  expectSettled(sim, "late joiners");
}

TEST(RoleElection, LeaderDiesAndOneSurvivorTakesOver) {
  Sim sim;
  sim.add(1, defaults(), 0ms);
  sim.add(2, defaults(), 100ms);
  sim.add(3, defaults(), 200ms);
  sim.run(30s);
  expectSettled(sim, "before the failure");

  SimNode* leader = nullptr;
  for (auto& n : sim.nodes()) {
    if (n->ctl.status().role == Role::Leader) leader = n.get();
  }
  ASSERT_NE(leader, nullptr);
  Sim::kill(*leader);
  sim.run(60s);
  EXPECT_EQ(sim.leaders(), 1);
  int followers = 0;
  for (auto& n : sim.nodes()) {
    if (n->dead) continue;
    followers += n->ctl.status().role == Role::Follower ? 1 : 0;
  }
  EXPECT_EQ(followers, 1);
}

TEST(RoleElection, FullNetworkLeavesTheExtraUnitWaitingNeverLeading) {
  Sim sim;
  RoleParams p = defaults();
  p.maxFollowers = 1;  // leader + one follower only
  sim.add(1, p, 0ms);
  sim.add(2, p, 500ms);
  sim.run(20s);
  sim.add(3, p, 21s);
  sim.run(60s);
  EXPECT_EQ(sim.leaders(), 1);
  EXPECT_EQ(sim.apsOnAir(), 1);
  EXPECT_EQ(sim.nodes()[2]->ctl.status().role, Role::None);  // still trying, never started a network
}

TEST(RoleElection, UnitWithTheWrongKeyNeverStartsASecondNetwork) {
  Sim sim;
  sim.add(1, defaults(), 0ms);
  sim.run(20s);
  RoleParams wrong = defaults();
  wrong.psk = "not-the-psk";
  sim.add(2, wrong, 21s);
  sim.run(60s);
  EXPECT_EQ(sim.leaders(), 1);
  EXPECT_EQ(sim.apsOnAir(), 1);
}

TEST(RoleElection, PinnedRolesAreRespected) {
  Sim sim;
  RoleParams leader = defaults();
  leader.pinned = config::Role::Leader;
  RoleParams follower = defaults();
  follower.pinned = config::Role::Follower;
  sim.add(9, leader, 0ms);  // a high MAC, but pinned: it must not yield
  sim.add(2, follower, 0ms);
  sim.run(30s);
  expectSettled(sim, "pinned");
  EXPECT_EQ(sim.nodes()[0]->ctl.status().role, Role::Leader);
}

TEST(RoleElection, PinnedFollowerAloneWaitsForever) {
  Sim sim;
  RoleParams follower = defaults();
  follower.pinned = config::Role::Follower;
  sim.add(2, follower, 0ms);
  sim.run(60s);
  EXPECT_EQ(sim.leaders(), 0);
  EXPECT_EQ(sim.apsOnAir(), 0);
}

// The property test: random unit counts, MACs, start times and backoffs
// (including simultaneous starts with no backoff) always end with one leader.
TEST(RoleElection, ThousandRandomBootOrdersAlwaysEndWithExactlyOneLeader) {
  int runsWithASplit = 0;       // two or more leaders at the same moment, later repaired
  int runsWithAFollower = 0;
  std::int64_t totalSteps = 0;
  for (std::uint32_t seed = 0; seed < 1000; ++seed) {
    std::mt19937 rng(seed);
    const int count = 2 + static_cast<int>(rng() % 3);  // 2..4 units
    const bool simultaneous = rng() % 3 == 0;
    const bool noBackoff = rng() % 3 == 0;

    Sim sim;
    std::vector<std::uint8_t> macs;
    while (static_cast<int>(macs.size()) < count) {
      const auto m = static_cast<std::uint8_t>(1 + rng() % 200);
      if (std::find(macs.begin(), macs.end(), m) == macs.end()) macs.push_back(m);
    }
    for (int i = 0; i < count; ++i) {
      RoleParams p = defaults();
      p.seed = rng();
      p.backoff = noBackoff ? 0ms : std::chrono::milliseconds(rng() % 2500);
      p.scanTimeout = std::chrono::milliseconds(1000 + rng() % 3000);
      sim.add(macs[static_cast<std::size_t>(i)], p, simultaneous ? 0ms : std::chrono::milliseconds(rng() % 4000));
    }
    bool split = false;
    for (int step = 0; step < 900; ++step) {  // 90 s in 100 ms steps
      sim.step(100ms);
      ++totalSteps;
      split = split || sim.leaders() >= 2;
    }
    runsWithASplit += split ? 1 : 0;
    expectSettled(sim, "seed " + std::to_string(seed));
    for (auto& n : sim.nodes()) runsWithAFollower += n->ctl.status().role == Role::Follower ? 1 : 0;
    if (::testing::Test::HasFailure()) {
      FAIL() << "first failing seed: " << seed;
    }
  }
  // Prove the runs were real: they stepped, they met split brains, and they repaired them.
  EXPECT_EQ(totalSteps, 900 * 1000);
  EXPECT_GE(runsWithASplit, 50) << "the random setups should hit split brain often";
  EXPECT_GE(runsWithAFollower, 1000);
  RecordProperty("runs_with_a_split", runsWithASplit);
}

TEST(RoleElection, TwoHundredRandomLeaderFailuresAlwaysRecoverWithOneLeader) {
  for (std::uint32_t seed = 0; seed < 200; ++seed) {
    std::mt19937 rng(seed + 5000);
    Sim sim;
    const int count = 3 + static_cast<int>(rng() % 2);  // 3..4 units
    for (int i = 0; i < count; ++i) {
      RoleParams p = defaults();
      p.seed = rng();
      p.backoff = std::chrono::milliseconds(rng() % 2500);
      sim.add(static_cast<std::uint8_t>(1 + i * 7 + rng() % 5), p, std::chrono::milliseconds(rng() % 3000));
    }
    sim.run(40s, 100ms);
    ASSERT_EQ(sim.leaders(), 1) << "seed " << seed << " did not settle before the failure";

    for (auto& n : sim.nodes()) {
      if (n->ctl.status().role == Role::Leader) {
        Sim::kill(*n);
        break;
      }
    }
    sim.run(90s, 100ms);
    ASSERT_EQ(sim.leaders(), 1) << "seed " << seed << " after the leader died";
    int followers = 0;
    for (auto& n : sim.nodes()) {
      if (!n->started || n->dead) continue;
      if (n->ctl.status().role == Role::Follower) {
        ++followers;
        ASSERT_TRUE(n->wifi.isStaConnected()) << "seed " << seed;
      }
    }
    ASSERT_EQ(followers, count - 2) << "seed " << seed;
  }
}

TEST(RoleElection, ThreeFollowersJoinOneLeaderWhenTheLimitAllowsIt) {
  Sim sim;
  RoleParams p = defaults();
  p.maxFollowers = 4;
  sim.add(1, p, 0ms);
  sim.run(20s);
  ASSERT_EQ(sim.leaders(), 1);
  sim.add(2, p, 21s);
  sim.add(3, p, 22s);
  sim.add(4, p, 23s);
  sim.run(60s);
  expectSettled(sim, "three followers");
}
