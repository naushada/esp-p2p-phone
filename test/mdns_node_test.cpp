#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "hal/fakes/fake_clock.h"
#include "mdns/mdns_node.h"

using namespace phone;
using namespace std::chrono_literals;

namespace {

// A multicast segment: whatever one socket sends is delivered to every other socket in pump().
class Bus {
 public:
  class Sock final : public hal::DatagramSocket {
   public:
    explicit Sock(Bus& bus) : bus_(bus) {}
    bool sendTo(const std::string&, std::uint16_t, std::span<const std::uint8_t> d) override {
      if (bus_.cut) return true;
      bus_.queue.push_back({this, std::vector<std::uint8_t>(d.begin(), d.end())});
      ++bus_.sent;
      return true;
    }
    void setHandler(Handler h) override { handler = std::move(h); }
    Handler handler;
    Bus& bus_;
  };
  struct Item {
    Sock* from;
    std::vector<std::uint8_t> data;
  };
  std::unique_ptr<Sock> make() {
    auto s = std::make_unique<Sock>(*this);
    socks.push_back(s.get());
    return s;
  }
  void pump() {
    while (!queue.empty()) {
      auto item = std::move(queue.front());
      queue.erase(queue.begin());
      for (auto* s : socks) {
        if (s != item.from && s->handler) s->handler("0.0.0.0", 5353, item.data);
      }
    }
  }
  std::vector<Sock*> socks;
  std::vector<Item> queue;
  bool cut{false};
  int sent{0};
};

struct Node {
  std::unique_ptr<Bus::Sock> sock;
  std::unique_ptr<mdns::MdnsNode> node;
  std::vector<std::string> events;
};

struct World {
  hal::FakeClock clock;
  Bus bus;
  std::vector<std::unique_ptr<Node>> nodes;

  Node& add(const std::string& name, const std::string& ip, const std::string& role) {
    auto n = std::make_unique<Node>();
    n->sock = bus.make();
    mdns::MdnsOptions o;
    o.host = name;
    o.instance = name;
    o.localIp = ip;
    o.role = role;
    n->node = std::make_unique<mdns::MdnsNode>(*n->sock, clock, o);
    Node* raw = n.get();
    n->node->setPeerHandler([raw](const mdns::MdnsPeer& p, bool present) {
      raw->events.push_back((present ? "+" : "-") + p.instance + "@" + p.ip + "/" + p.role);
    });
    nodes.push_back(std::move(n));
    return *nodes.back();
  }
  void run(std::chrono::milliseconds d) {
    for (std::chrono::milliseconds t{0}; t < d; t += 50ms) {
      clock.advance(50ms);
      for (auto& n : nodes) n->node->tick();
      bus.pump();
    }
  }
};

}  // namespace

TEST(MdnsNode, TwoNodesFindEachOtherWithRoleAndAddress) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  w.run(500ms);
  ASSERT_EQ(a.node->peers().size(), 1U);
  const auto p = a.node->peers()[0];
  EXPECT_EQ(p.instance, "phone-0b");
  EXPECT_EQ(p.host, "phone-0b.local");
  EXPECT_EQ(p.ip, "10.77.1.10");
  EXPECT_EQ(p.port, 5060);
  EXPECT_EQ(p.role, "follower");
  EXPECT_EQ(p.user, "unit");
  EXPECT_EQ(b.node->peers()[0].ip, "10.77.1.1");
  EXPECT_EQ(b.node->peers()[0].role, "leader");
}

TEST(MdnsNode, NoNodeListsItself) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  a.node->start();
  w.run(2s);
  EXPECT_TRUE(a.node->peers().empty());
}

TEST(MdnsNode, ALateJoinerLearnsExistingPeersFromItsQuery) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  a.node->start();
  w.run(3s);  // a's announcements are long past
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  b.node->start();
  w.run(300ms);
  ASSERT_EQ(b.node->peers().size(), 1U);
  EXPECT_EQ(b.node->peers()[0].instance, "phone-0a");
}

TEST(MdnsNode, ResolvesLocalNamesFromTheCacheAfterAQuery) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  EXPECT_EQ(b.node->resolve("phone-0b.local"), "10.77.1.10");  // own name needs no query
  w.bus.cut = true;  // lose the announcements already queued and the ones that follow
  w.bus.queue.clear();
  w.run(200ms);
  w.bus.cut = false;
  // b has not heard a's A record (everything was cut), so the first resolve is a miss that asks.
  EXPECT_FALSE(b.node->resolve("PHONE-0A.local"));
  w.run(100ms);
  EXPECT_EQ(b.node->resolve("phone-0a.LOCAL"), "10.77.1.1");
}

TEST(MdnsNode, ResolveMissIsRateLimited) {
  World w;
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  b.node->start();
  const int before = w.bus.sent;
  for (int i = 0; i < 20; ++i) b.node->resolve("ghost.local");
  EXPECT_EQ(w.bus.sent - before, 1);
}

TEST(MdnsNode, GoodbyeRemovesThePeerImmediately) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  w.run(500ms);
  ASSERT_EQ(a.node->peers().size(), 1U);
  b.node->stop();
  w.bus.pump();
  EXPECT_TRUE(a.node->peers().empty());
  w.run(100ms);
  EXPECT_EQ(a.events.back(), "-phone-0b@10.77.1.10/follower");
}

TEST(MdnsNode, APeerThatVanishesSilentlyExpiresAfterItsTtl) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  w.run(500ms);
  ASSERT_EQ(a.node->peers().size(), 1U);
  w.bus.cut = true;  // b disappears without a goodbye (Wi-Fi loss)
  w.run(121s);
  EXPECT_TRUE(a.node->peers().empty());
  EXPECT_EQ(a.events.back().substr(0, 1), "-");
}

TEST(MdnsNode, RefreshKeepsAHealthyPeerPastItsTtl) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  w.run(300s);
  EXPECT_EQ(a.node->peers().size(), 1U);
}

TEST(MdnsNode, RoleChangeIsAnnouncedAndReported) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "follower");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  w.run(500ms);
  a.node->setRole("leader");
  w.run(200ms);
  EXPECT_EQ(b.node->peers()[0].role, "leader");
  EXPECT_EQ(b.events.back(), "+phone-0a@10.77.1.1/leader");
}

TEST(MdnsNode, AddressChangeOfAPeerReplacesTheOldAddress) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  b.node->start();
  w.run(500ms);
  // b comes back with a new address under the same name
  b.node->stop();
  w.run(100ms);
  auto& b2 = w.add("phone-0b", "10.77.1.11", "follower");
  b2.node->start();
  w.run(500ms);
  ASSERT_EQ(a.node->peers().size(), 1U);
  EXPECT_EQ(a.node->peers()[0].ip, "10.77.1.11");
}

TEST(MdnsNode, GarbageOnTheGroupIsIgnored) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  a.node->start();
  const std::uint8_t junk[] = {1, 2, 3, 4};
  a.node->onDatagram(junk);
  w.run(100ms);
  EXPECT_TRUE(a.node->peers().empty());
}

TEST(MdnsNode, AStoppedNodeStaysSilentToQueries) {
  World w;
  auto& a = w.add("phone-0a", "10.77.1.1", "leader");
  auto& b = w.add("phone-0b", "10.77.1.10", "follower");
  a.node->start();
  a.node->stop();
  b.node->start();
  w.run(300ms);
  EXPECT_TRUE(b.node->peers().empty());
}
