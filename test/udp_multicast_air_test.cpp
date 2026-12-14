#include <gtest/gtest.h>
#include <poll.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "emulation/udp_multicast_air.h"

using namespace phone::emulation;

namespace {
constexpr std::uint16_t kTestPort = 47099;

// Environment without a multicast-capable interface: the only case we skip.
bool isNoMulticastEnvironment(const std::string& error) {
  return error.find("IP_ADD_MEMBERSHIP") != std::string::npos &&
         (error.find("No such device") != std::string::npos ||
          error.find("Network is unreachable") != std::string::npos);
}

struct Node {
  std::unique_ptr<UdpMulticastAir> air;
  std::vector<std::string> got;
};

// Creates `count` nodes. Returns an empty string on success, otherwise the
// skip reason (environment lacks multicast); real failures are recorded with ADD_FAILURE.
std::string makeNodes(std::vector<Node>& nodes, std::size_t count) {
  nodes.clear();
  nodes.resize(count);
  for (auto& n : nodes) {
    UdpAirOptions options;
    options.port = kTestPort;
    std::string error;
    n.air = UdpMulticastAir::create(options, &error);
    if (!n.air) {
      if (isNoMulticastEnvironment(error)) {
        std::string reason = "multicast unavailable in this environment: ";
        reason += error;
        return reason;
      }
      ADD_FAILURE() << "create failed: " << error;
      return "create failed";
    }
    Node* self = &n;
    n.air->setHandler([self](std::string_view d) { self->got.emplace_back(d); });
  }
  return {};
}

// Poll all nodes until done() or about one second has passed.
template <typename Done>
bool waitUntil(std::vector<Node>& nodes, Done done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (!done()) {
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    if (left.count() <= 0) return false;
    std::vector<pollfd> fds;
    for (auto& n : nodes) fds.push_back({n.air->fd(), POLLIN, 0});
    if (poll(fds.data(), fds.size(), static_cast<int>(left.count())) > 0)
      for (auto& n : nodes) n.air->dispatch();
  }
  return true;
}

bool has(const Node& n, const std::string& s) { return std::find(n.got.begin(), n.got.end(), s) != n.got.end(); }

#define SETUP_NODES(nodes, count)                                   \
  std::vector<Node> nodes;                                          \
  {                                                                 \
    const std::string skipReason = makeNodes(nodes, count);         \
    if (!skipReason.empty()) {                                      \
      if (skipReason == "create failed") return;                    \
      GTEST_SKIP() << skipReason;                                   \
    }                                                               \
  }
}  // namespace

TEST(UdpMulticastAir, EveryoneIncludingSenderReceives) {
  SETUP_NODES(nodes, 3);
  for (auto& n : nodes) EXPECT_GE(n.air->fd(), 0);
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    std::string msg = "hello-";
    msg += std::to_string(i);
    ASSERT_TRUE(nodes[i].air->send(msg));
  }
  ASSERT_TRUE(waitUntil(nodes, [&] {
    for (auto& n : nodes)
      if (n.got.size() < 3) return false;
    return true;
  }));
  for (auto& n : nodes) {
    EXPECT_EQ(n.got.size(), 3u);
    for (std::size_t i = 0; i < 3; ++i) {
      std::string msg = "hello-";
      msg += std::to_string(i);
      EXPECT_TRUE(has(n, msg)) << msg;
    }
  }
}

TEST(UdpMulticastAir, OrderFromOneSenderIsPreserved) {
  SETUP_NODES(nodes, 3);
  for (int i = 0; i < 20; ++i) {
    std::string msg = "seq-";
    msg += std::to_string(i);
    ASSERT_TRUE(nodes[0].air->send(msg));
  }
  ASSERT_TRUE(waitUntil(nodes, [&] {
    for (auto& n : nodes)
      if (n.got.size() < 20) return false;
    return true;
  }));
  for (auto& n : nodes) {
    for (int i = 0; i < 20; ++i) {
      std::string msg = "seq-";
      msg += std::to_string(i);
      EXPECT_EQ(n.got[static_cast<std::size_t>(i)], msg);
    }
  }
}

TEST(UdpMulticastAir, EmptyAndOversizedAreRefused) {
  SETUP_NODES(nodes, 1);
  EXPECT_FALSE(nodes[0].air->send(""));
  EXPECT_FALSE(nodes[0].air->send(std::string(513, 'x')));
  EXPECT_TRUE(nodes[0].air->send(std::string(512, 'x')));
}

TEST(UdpMulticastAir, DispatchWithNothingPendingReturnsAtOnce) {
  SETUP_NODES(nodes, 1);
  const auto start = std::chrono::steady_clock::now();
  nodes[0].air->dispatch();
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(200));
  EXPECT_TRUE(nodes[0].got.empty());
}

TEST(UdpMulticastAir, HandlerMaySendFromInsideDispatch) {
  SETUP_NODES(nodes, 2);
  bool replied = false;
  Node* first = &nodes[0];
  first->air->setHandler([&replied, first](std::string_view d) {
    first->got.emplace_back(d);
    if (d == "ping" && !replied) {
      replied = true;
      EXPECT_TRUE(first->air->send("pong"));
    }
  });
  ASSERT_TRUE(nodes[1].air->send("ping"));
  ASSERT_TRUE(waitUntil(nodes, [&] { return has(nodes[0], "pong") && has(nodes[1], "pong"); }));
}

TEST(UdpMulticastAir, InvalidGroupFailsWithMessage) {
  UdpAirOptions options;
  options.group = "not-an-ip";
  options.port = kTestPort;
  std::string error;
  EXPECT_EQ(UdpMulticastAir::create(options, &error), nullptr);
  EXPECT_FALSE(error.empty());
}
