#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "emulation/air_messages.h"
#include "emulation/air_mux.h"
#include "emulation/command_runner.h"
#include "emulation/emulated_net_if.h"
#include "emulation/loopback_air.h"
#include "hal/fakes/fake_clock.h"

using namespace phone::emulation;
using namespace std::chrono_literals;
using phone::hal::DhcpPool;
using phone::hal::FakeClock;
using phone::hal::Ipv4Address;
using phone::hal::Ipv4Interface;
using phone::hal::Ipv4Subnet;
using phone::hal::MacAddress;

namespace {
MacAddress mac(std::uint8_t last) { return MacAddress{{0x02, 0, 0, 0, 0, last}}; }
Ipv4Address ip(const char* text) { return *Ipv4Address::parse(text); }
Ipv4Interface itf(const char* text, int prefix = 24) { return Ipv4Interface{ip(text), prefix}; }
using Argv = std::vector<std::string>;

class FakeCommandRunner final : public CommandRunner {
 public:
  bool run(const Argv& argv) override {
    calls.push_back(argv);
    if (failAll) return false;
    if (failNext > 0) {
      --failNext;
      return false;
    }
    return true;
  }
  std::vector<Argv> calls;
  bool failAll{false};
  int failNext{0};
};

struct Node {
  Node(LoopbackAirHub& hub, FakeClock& clock, MacAddress m, EmulatedNetIfOptions options = {},
       EmulatedNetIf::InterfaceLister lister = {})
      : transport(hub.attach()), mux(*transport), net(mux, clock, m, runner, options, std::move(lister)) {}
  std::unique_ptr<AirTransport> transport;
  AirMux mux;
  FakeCommandRunner runner;
  EmulatedNetIf net;
};

struct Rig {
  LoopbackAirHub hub;
  FakeClock clock;
  Node server{hub, clock, mac(1)};
  Rig() {
    server.net.setStaticAddress(itf("10.0.0.1"));
    server.net.startDhcpServer(DhcpPool{ip("10.0.0.10"), ip("10.0.0.12")});
  }
};
}  // namespace

TEST(ExecCommandRunner, ReportsExitStatus) {
  ExecCommandRunner r;
  EXPECT_TRUE(r.run({"/bin/true"}));
  EXPECT_FALSE(r.run({"/bin/false"}));
  EXPECT_FALSE(r.run({"/nonexistent/program"}));
  EXPECT_FALSE(r.run({}));
}

TEST(ExecCommandRunner, NeverUsesAShell) {
  std::string marker = "/tmp/emulated_net_if_test_marker_";
  marker += std::to_string(::getpid());
  std::filesystem::remove(marker);
  ExecCommandRunner r;
  std::string arg = "; touch ";
  arg += marker;
  EXPECT_TRUE(r.run({"/bin/true", arg}));
  EXPECT_FALSE(std::filesystem::exists(marker));
  EXPECT_FALSE(r.run({"/bin/false", arg}));
  EXPECT_FALSE(std::filesystem::exists(marker));
}

TEST(EmulatedNetIf, StaticAddressIssuesExpectedCommand) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node n(hub, clock, mac(1), EmulatedNetIfOptions{"wlan0", 1000ms});
  n.net.setStaticAddress(itf("10.1.2.3", 16));
  ASSERT_EQ(n.runner.calls.size(), 1u);
  EXPECT_EQ(n.runner.calls[0], (Argv{"ip", "addr", "replace", "10.1.2.3/16", "dev", "wlan0"}));
  EXPECT_EQ(n.net.address(), itf("10.1.2.3", 16));
}

TEST(EmulatedNetIf, ReplacingAddressDeletesTheOldOneAfterwards) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node n(hub, clock, mac(1));
  n.net.setStaticAddress(itf("10.0.0.1"));
  n.net.setStaticAddress(itf("10.0.1.1"));
  ASSERT_EQ(n.runner.calls.size(), 3u);
  EXPECT_EQ(n.runner.calls[1], (Argv{"ip", "addr", "replace", "10.0.1.1/24", "dev", "eth0"}));
  EXPECT_EQ(n.runner.calls[2], (Argv{"ip", "addr", "del", "10.0.0.1/24", "dev", "eth0"}));
  EXPECT_EQ(n.net.address(), itf("10.0.1.1"));
}

TEST(EmulatedNetIf, FailedCommandLeavesNoAddress) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node n(hub, clock, mac(1));
  n.runner.failAll = true;
  n.net.setStaticAddress(itf("10.0.0.1"));
  EXPECT_FALSE(n.net.address());
}

TEST(EmulatedNetIf, ServerLeasesLowestFreeAndKeepsLeases) {
  Rig rig;
  Node c1(rig.hub, rig.clock, mac(2)), c2(rig.hub, rig.clock, mac(3));
  c1.net.startDhcpClient();
  rig.hub.pump();
  EXPECT_EQ(c1.net.address(), itf("10.0.0.10"));
  c2.net.startDhcpClient();
  rig.hub.pump();
  EXPECT_EQ(c2.net.address(), itf("10.0.0.11"));

  // The same station asking again gets the same lease.
  rig.hub.pump();
  const std::size_t before = rig.hub.sent().size();
  rig.hub.setCut(false);
  c1.net.stopDhcpClient();
  c1.net.startDhcpClient();
  rig.hub.pump();
  EXPECT_GT(rig.hub.sent().size(), before);
  EXPECT_EQ(c1.net.address(), itf("10.0.0.10"));
  // The ack carries gateway and prefix.
  const auto ack = decode(rig.hub.sent().back());
  ASSERT_TRUE(ack);
  EXPECT_EQ(std::get<DhcpAck>(*ack), (DhcpAck{mac(2), mac(1), ip("10.0.0.10"), 24, ip("10.0.0.1")}));
}

TEST(EmulatedNetIf, ServerSkipsItsOwnAddressAndStaysInPool) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node server(hub, clock, mac(1));
  server.net.setStaticAddress(itf("10.0.0.10"));
  server.net.startDhcpServer(DhcpPool{ip("10.0.0.10"), ip("10.0.0.11")});
  Node c1(hub, clock, mac(2)), c2(hub, clock, mac(3));
  c1.net.startDhcpClient();
  hub.pump();
  EXPECT_EQ(c1.net.address(), itf("10.0.0.11"));
  // Pool exhausted: no reply.
  c2.net.startDhcpClient();
  hub.pump();
  EXPECT_FALSE(c2.net.address());
  EXPECT_TRUE(c2.net.nextWake());
}

TEST(EmulatedNetIf, ServerIgnoresOtherApAnswersZeroMacAndStops) {
  Rig rig;
  rig.hub.pump();
  auto raw = rig.hub.attach();
  AirMux mux(*raw);
  std::vector<DhcpAck> acks;
  mux.subscribe([&](const Message& m) {
    if (const auto* a = std::get_if<DhcpAck>(&m)) acks.push_back(*a);
  });

  mux.send(DhcpRequest{mac(9), mac(77)});  // another AP
  rig.hub.pump();
  EXPECT_TRUE(acks.empty());

  mux.send(DhcpRequest{mac(9), mac(1)});  // addressed to us
  rig.hub.pump();
  ASSERT_EQ(acks.size(), 1u);
  EXPECT_EQ(acks[0].ip, ip("10.0.0.10"));

  mux.send(DhcpRequest{mac(8), MacAddress{}});  // any server
  rig.hub.pump();
  ASSERT_EQ(acks.size(), 2u);
  EXPECT_EQ(acks[1].ip, ip("10.0.0.11"));

  rig.server.net.stopDhcpServer();
  mux.send(DhcpRequest{mac(9), mac(1)});
  rig.hub.pump();
  EXPECT_EQ(acks.size(), 2u);

  // Leases are forgotten on stop.
  rig.server.net.startDhcpServer(DhcpPool{ip("10.0.0.10"), ip("10.0.0.12")});
  mux.send(DhcpRequest{mac(8), mac(1)});
  rig.hub.pump();
  ASSERT_EQ(acks.size(), 3u);
  EXPECT_EQ(acks[2].ip, ip("10.0.0.10"));
}

TEST(EmulatedNetIf, ClientRetriesUntilAckThenStops) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node client(hub, clock, mac(2), EmulatedNetIfOptions{"eth0", 500ms});
  auto raw = hub.attach();
  AirMux mux(*raw);

  EXPECT_FALSE(client.net.nextWake());
  client.net.startDhcpClient();
  hub.pump();
  EXPECT_EQ(hub.sent().size(), 1u);
  EXPECT_EQ(client.net.nextWake(), clock.now() + 500ms);

  client.net.tick();  // too early
  EXPECT_EQ(hub.sent().size(), 1u);
  clock.advance(500ms);
  client.net.tick();
  EXPECT_EQ(hub.sent().size(), 2u);
  clock.advance(500ms);
  client.net.tick();
  EXPECT_EQ(hub.sent().size(), 3u);

  // An ack for another station is ignored.
  mux.send(DhcpAck{mac(5), mac(1), ip("10.0.0.10"), 24, ip("10.0.0.1")});
  hub.pump();
  EXPECT_FALSE(client.net.address());
  EXPECT_TRUE(client.net.nextWake());
  EXPECT_TRUE(client.runner.calls.empty());

  mux.send(DhcpAck{mac(2), mac(1), ip("10.0.0.10"), 24, ip("10.0.0.1")});
  hub.pump();
  EXPECT_EQ(client.net.address(), itf("10.0.0.10"));
  EXPECT_FALSE(client.net.nextWake());
  ASSERT_EQ(client.runner.calls.size(), 1u);
  EXPECT_EQ(client.runner.calls[0], (Argv{"ip", "addr", "replace", "10.0.0.10/24", "dev", "eth0"}));

  const std::size_t sent = hub.sent().size();
  clock.advance(5s);
  client.net.tick();
  EXPECT_EQ(hub.sent().size(), sent);

  client.net.stopDhcpClient();
  EXPECT_FALSE(client.net.address());
  ASSERT_EQ(client.runner.calls.size(), 2u);
  EXPECT_EQ(client.runner.calls[1], (Argv{"ip", "addr", "del", "10.0.0.10/24", "dev", "eth0"}));
}

TEST(EmulatedNetIf, ClientRetriesWhenIpCommandFails) {
  Rig rig;
  Node client(rig.hub, rig.clock, mac(2), EmulatedNetIfOptions{"eth0", 1000ms});
  client.runner.failNext = 1;
  client.net.startDhcpClient();
  rig.hub.pump();
  EXPECT_FALSE(client.net.address());
  EXPECT_TRUE(client.net.nextWake());
  rig.clock.advance(1000ms);
  client.net.tick();
  rig.hub.pump();
  EXPECT_EQ(client.net.address(), itf("10.0.0.10"));
  EXPECT_FALSE(client.net.nextWake());
}

TEST(EmulatedNetIf, StopClientKeepsStaticAddress) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node n(hub, clock, mac(1));
  n.net.setStaticAddress(itf("10.0.0.1"));
  n.net.startDhcpClient();
  n.net.stopDhcpClient();
  EXPECT_EQ(n.net.address(), itf("10.0.0.1"));
  EXPECT_EQ(n.runner.calls.size(), 1u);
}

TEST(EmulatedNetIf, VisibleSubnetsExcludeManagedAndLoopback) {
  LoopbackAirHub hub;
  FakeClock clock;
  Node n(hub, clock, mac(1), {}, [] {
    return std::vector<Ipv4Interface>{itf("127.0.0.1", 8), itf("10.0.0.1"), itf("192.168.5.7"), itf("172.16.0.2", 16)};
  });
  n.net.setStaticAddress(itf("10.0.0.1"));
  const auto subnets = n.net.visibleSubnets();
  EXPECT_EQ(subnets, (std::vector<Ipv4Subnet>{*Ipv4Subnet::parse("192.168.5.0/24"), *Ipv4Subnet::parse("172.16.0.0/16")}));
}
