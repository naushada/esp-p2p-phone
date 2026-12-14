#include <gtest/gtest.h>

#include "net/peer_directory.h"

using namespace phone;
using namespace phone::net;

namespace {
hal::Ipv4Address ip(const char* t) { return *hal::Ipv4Address::parse(t); }
hal::MacAddress mac(std::uint8_t last) { return hal::MacAddress{{2, 0, 0, 0, 0, last}}; }
}  // namespace

TEST(PeerDirectory, LeaseAndAdvertisementMergeIntoOneEntry) {
  PeerDirectory d;
  d.leaseGranted(mac(0xb), ip("10.0.0.10"));
  EXPECT_EQ(d.size(), 1U);
  EXPECT_TRUE(d.peers()[0].name.empty());
  d.advertised("phone-00000b.local", ip("10.0.0.10"), "follower", 5060);
  ASSERT_EQ(d.size(), 1U);
  const auto e = d.peers()[0];
  EXPECT_EQ(e.mac, mac(0xb));
  EXPECT_EQ(e.name, "phone-00000b.local");
  EXPECT_EQ(e.role, "follower");
  EXPECT_EQ(e.sipPort, 5060);
  EXPECT_TRUE(e.leased && e.advertised);
}

TEST(PeerDirectory, TwoFollowersAreTwoEntriesOrderedByAddress) {
  PeerDirectory d;
  d.advertised("phone-00000c.local", ip("10.0.0.11"), "follower", 5060);
  d.leaseGranted(mac(0xb), ip("10.0.0.10"));
  d.leaseGranted(mac(0xc), ip("10.0.0.11"));
  d.advertised("phone-00000b.local", ip("10.0.0.10"), "follower", 5060);
  const auto p = d.peers();
  ASSERT_EQ(p.size(), 2U);
  EXPECT_EQ(p[0].name, "phone-00000b.local");
  EXPECT_EQ(p[1].name, "phone-00000c.local");
  EXPECT_TRUE(d.byName("phone-00000c.local"));
  EXPECT_EQ(d.byIp(ip("10.0.0.10"))->mac, mac(0xb));
  EXPECT_FALSE(d.byName("nobody.local"));
}

TEST(PeerDirectory, EntryLivesWhileEitherSourceReportsIt) {
  PeerDirectory d;
  d.leaseGranted(mac(0xb), ip("10.0.0.10"));
  d.advertised("phone-00000b.local", ip("10.0.0.10"), "follower", 5060);
  d.advertisementGone("phone-00000b.local");
  ASSERT_EQ(d.size(), 1U);
  EXPECT_TRUE(d.peers()[0].name.empty());
  d.leaseEnded(mac(0xb));
  EXPECT_EQ(d.size(), 0U);
}

TEST(PeerDirectory, MovedNameOrMacLeavesNoStaleEntry) {
  PeerDirectory d;
  d.advertised("phone-00000b.local", ip("10.0.0.10"), "follower", 5060);
  d.advertised("phone-00000b.local", ip("10.0.0.11"), "follower", 5060);
  ASSERT_EQ(d.size(), 1U);
  EXPECT_EQ(d.peers()[0].ip, ip("10.0.0.11"));
  PeerDirectory m;
  m.leaseGranted(mac(0xb), ip("10.0.0.10"));
  m.leaseGranted(mac(0xb), ip("10.0.0.12"));
  ASSERT_EQ(m.size(), 1U);
  EXPECT_EQ(m.peers()[0].ip, ip("10.0.0.12"));
}

TEST(PeerDirectory, UnknownRemovalsAreHarmless) {
  PeerDirectory d;
  d.leaseEnded(mac(9));
  d.advertisementGone("ghost.local");
  EXPECT_EQ(d.size(), 0U);
}
