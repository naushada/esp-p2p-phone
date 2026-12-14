#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "net/subnet_selector.h"

namespace phone::net {
namespace {

hal::Ipv4Subnet sn(const char* text) {
  auto s = hal::Ipv4Subnet::parse(text);
  EXPECT_TRUE(s.has_value()) << text;
  return s.value_or(hal::Ipv4Subnet{});
}

std::uint32_t ip(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return (a << 24) | (b << 16) | (c << 8) | d;
}

// Independent hand-coded FNV-1a start point.
void expectedStart(const std::string& ssid, std::uint32_t& a, std::uint32_t& b) {
  std::uint32_t h = 2166136261u;
  for (unsigned char c : ssid) {
    h = h ^ static_cast<std::uint32_t>(c);
    h = static_cast<std::uint32_t>((static_cast<std::uint64_t>(h) * 16777619ull) & 0xffffffffull);
  }
  a = 16 + h % 200;
  b = (h >> 8) % 256;
}

SubnetRequest base() {
  SubnetRequest r;
  r.ssid = "p2p-phone-net";
  return r;
}

TEST(SubnetSelector, FirstConfigCandidateWinsWhenFree) {
  auto r = base();
  r.candidates = {sn("192.168.50.0/24"), sn("192.168.60.0/24")};
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.50.0/24"));
}

TEST(SubnetSelector, SkipsCandidateOverlappingAvoid) {
  auto r = base();
  r.candidates = {sn("192.168.50.0/24"), sn("192.168.60.0/24"), sn("172.16.0.0/16"),
                  sn("192.168.70.0/24")};
  r.avoid = {sn("192.168.50.0/24"),   // equal
             sn("192.168.60.0/25"),   // inside candidate
             sn("172.0.0.0/8")};      // contains candidate
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.70.0/24"));
}

TEST(SubnetSelector, SkipsCandidateOverlappingVisible) {
  auto r = base();
  r.candidates = {sn("192.168.50.0/24"), sn("192.168.60.0/24")};
  r.visible = {sn("192.168.50.128/25")};
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.60.0/24"));
}

TEST(SubnetSelector, FallsThroughToGeneratedWhenAllCandidatesCollide) {
  auto r = base();
  r.candidates = {sn("192.168.50.0/24")};
  r.avoid = {sn("192.168.0.0/16")};
  std::uint32_t a = 0, b = 0;
  expectedStart(r.ssid, a, b);
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet.network.value, ip(10, a, b, 0));
}

TEST(SubnetSelector, GeneratedStartMatchesFnv1a) {
  auto r = base();
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  // FNV-1a("p2p-phone-net") = 1607703374 -> A = 16 + 174 = 190, B = 155.
  std::uint32_t a = 0, b = 0;
  expectedStart(r.ssid, a, b);
  EXPECT_EQ(a, 190u);
  EXPECT_EQ(b, 155u);
  EXPECT_EQ(c->subnet, sn("10.190.155.0/24"));
}

TEST(SubnetSelector, GenerationStepsPastBlockedEntries) {
  auto r = base();
  r.avoid = {sn("10.190.155.0/24")};  // the very first generated subnet
  r.visible = {sn("10.190.156.0/25")};
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("10.190.157.0/24"));
}

TEST(SubnetSelector, GenerationWrapsBFromFfToZero) {
  auto r = base();
  r.avoid = {sn("10.190.128.0/17")};  // B 128..255 of A=190
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("10.191.0.0/24"));
}

TEST(SubnetSelector, GenerationWrapsAFrom215To16) {
  auto r = base();
  // Everything from 10.190.128.0 up to 10.255.255.255.
  r.avoid = {sn("10.190.128.0/17"), sn("10.191.0.0/16"), sn("10.192.0.0/10")};
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("10.16.0.0/24"));
}

TEST(SubnetSelector, SameRequestTwiceGivesSameResult) {
  auto r = base();
  r.avoid = {sn("10.190.155.0/24")};
  auto x = chooseSubnet(r);
  auto y = chooseSubnet(r);
  ASSERT_TRUE(x.has_value());
  ASSERT_TRUE(y.has_value());
  EXPECT_EQ(x->subnet, y->subnet);
  EXPECT_EQ(x->leaderAddress, y->leaderAddress);
  EXPECT_EQ(x->pool.first, y->pool.first);
  EXPECT_EQ(x->pool.last, y->pool.last);
}

TEST(SubnetSelector, LeaderAndPoolFor24) {
  auto r = base();
  r.candidates = {sn("192.168.50.0/24")};
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->leaderAddress.address.value, ip(192, 168, 50, 1));
  EXPECT_EQ(c->leaderAddress.prefix, 24);
  EXPECT_EQ(c->pool.first.value, ip(192, 168, 50, 10));
  EXPECT_EQ(c->pool.last.value, ip(192, 168, 50, 60));
}

TEST(SubnetSelector, SmallSubnetPoolsStayInsideUsableRange) {
  auto r = base();
  r.maxFollowers = 4;
  r.candidates = {sn("192.168.50.0/30"), sn("192.168.51.0/29")};  // /30 too small
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.51.0/29"));
  EXPECT_EQ(c->leaderAddress.address.value, ip(192, 168, 51, 1));
  EXPECT_EQ(c->pool.first.value, ip(192, 168, 51, 2));
  EXPECT_EQ(c->pool.last.value, ip(192, 168, 51, 6));

  r.maxFollowers = 20;  // /28 too small, falls to the next
  r.candidates = {sn("192.168.52.0/28"), sn("192.168.53.0/26")};
  c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.53.0/26"));

  r.maxFollowers = 2;
  r.candidates = {sn("192.168.52.0/28")};
  c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->pool.first.value, ip(192, 168, 52, 2));
  EXPECT_EQ(c->pool.last.value, ip(192, 168, 52, 14));

  r.maxFollowers = 1;
  r.candidates = {sn("192.168.54.0/30")};
  c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->pool.first.value, ip(192, 168, 54, 2));
  EXPECT_EQ(c->pool.last.value, ip(192, 168, 54, 2));
}

TEST(SubnetSelector, PoolNeverIncludesNetworkBroadcastOrLeader) {
  for (int prefix = 16; prefix <= 30; ++prefix) {
    auto r = base();
    r.maxFollowers = 1;
    r.candidates = {hal::Ipv4Subnet{hal::Ipv4Address{ip(172, 20, 0, 0)}, prefix}};
    auto c = chooseSubnet(r);
    ASSERT_TRUE(c.has_value()) << prefix;
    const std::uint32_t net = c->subnet.network.value;
    const std::uint32_t bcast = net | ~c->subnet.mask();
    EXPECT_GT(c->pool.first.value, net + 1) << prefix;
    EXPECT_LT(c->pool.last.value, bcast) << prefix;
    EXPECT_LE(c->pool.first.value, c->pool.last.value) << prefix;
  }
}

TEST(SubnetSelector, MaxFollowersLargerThanPoolSkipsCandidate) {
  auto r = base();
  r.maxFollowers = 52;  // a /24 pool holds 51; generated /24s hold 51 too
  r.candidates = {sn("192.168.50.0/24"), sn("192.168.0.0/16")};
  EXPECT_FALSE(chooseSubnet(r).has_value());

  r.maxFollowers = 51;
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.50.0/24"));

  r.maxFollowers = 0;  // clamped to 1
  c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
}

TEST(SubnetSelector, NulloptWhenEverythingBlocked) {
  auto r = base();
  r.avoid = {sn("10.0.0.0/8")};
  EXPECT_FALSE(chooseSubnet(r).has_value());
}

TEST(SubnetSelector, OutOfRangePrefixCandidatesSkipped) {
  auto r = base();
  r.candidates = {hal::Ipv4Subnet{hal::Ipv4Address{ip(128, 0, 0, 0)}, 4},
                  hal::Ipv4Subnet{hal::Ipv4Address{ip(192, 168, 1, 0)}, 31},
                  hal::Ipv4Subnet{hal::Ipv4Address{ip(192, 168, 2, 0)}, 32},
                  sn("192.168.3.0/24")};
  auto c = chooseSubnet(r);
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(c->subnet, sn("192.168.3.0/24"));
}

}  // namespace
}  // namespace phone::net
