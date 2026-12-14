#include <gtest/gtest.h>

#include "hal/net_types.h"

using namespace phone::hal;

TEST(MacAddress, ParseAndFormatRoundTrip) {
  const auto mac = MacAddress::parse("AA:bb:0c:0D:ee:01");
  ASSERT_TRUE(mac);
  EXPECT_EQ(mac->toString(), "aa:bb:0c:0d:ee:01");
}

TEST(MacAddress, RejectsMalformed) {
  EXPECT_FALSE(MacAddress::parse(""));
  EXPECT_FALSE(MacAddress::parse("aa:bb:cc:dd:ee"));
  EXPECT_FALSE(MacAddress::parse("aa-bb-cc-dd-ee-ff"));
  EXPECT_FALSE(MacAddress::parse("gg:bb:cc:dd:ee:ff"));
  EXPECT_FALSE(MacAddress::parse("aa:bb:cc:dd:ee:ff:"));
}

TEST(MacAddress, OrderingIsByBytes) {
  EXPECT_LT(*MacAddress::parse("00:00:00:00:00:01"), *MacAddress::parse("00:00:00:00:00:02"));
}

TEST(Ipv4Address, ParseAndFormat) {
  const auto a = Ipv4Address::parse("10.77.12.1");
  ASSERT_TRUE(a);
  EXPECT_EQ(a->value, 0x0A4D0C01U);
  EXPECT_EQ(a->toString(), "10.77.12.1");
}

TEST(Ipv4Address, RejectsMalformed) {
  for (const char* bad : {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.", "a.b.c.d", "1..2.3", "1.2.3.4 ", "1111.2.3.4"}) {
    EXPECT_FALSE(Ipv4Address::parse(bad)) << bad;
  }
}

TEST(Ipv4Subnet, ParseClearsHostBits) {
  const auto s = Ipv4Subnet::parse("10.77.12.99/24");
  ASSERT_TRUE(s);
  EXPECT_EQ(s->toString(), "10.77.12.0/24");
}

TEST(Ipv4Subnet, RejectsMalformed) {
  for (const char* bad : {"10.0.0.0", "10.0.0.0/", "10.0.0.0/33", "10.0.0.0/x", "10.0.0/24", "10.0.0.0/123"}) {
    EXPECT_FALSE(Ipv4Subnet::parse(bad)) << bad;
  }
}

TEST(Ipv4Subnet, ContainsAndHost) {
  const auto s = *Ipv4Subnet::parse("10.77.12.0/24");
  EXPECT_TRUE(s.contains(*Ipv4Address::parse("10.77.12.200")));
  EXPECT_FALSE(s.contains(*Ipv4Address::parse("10.77.13.1")));
  EXPECT_EQ(s.host(1)->toString(), "10.77.12.1");
  EXPECT_EQ(s.host(255)->toString(), "10.77.12.255");
  EXPECT_FALSE(s.host(256));
}

TEST(Ipv4Subnet, OverlapsWhenNestedOrEqualNotWhenDisjoint) {
  const auto a = *Ipv4Subnet::parse("192.168.1.0/24");
  EXPECT_TRUE(a.overlaps(a));
  EXPECT_TRUE(a.overlaps(*Ipv4Subnet::parse("192.168.0.0/16")));
  EXPECT_TRUE(Ipv4Subnet::parse("192.168.0.0/16")->overlaps(a));
  EXPECT_FALSE(a.overlaps(*Ipv4Subnet::parse("192.168.2.0/24")));
  EXPECT_FALSE(a.overlaps(*Ipv4Subnet::parse("10.0.0.0/8")));
}

TEST(Ipv4Subnet, ZeroAndFullPrefix) {
  const auto all = *Ipv4Subnet::parse("0.0.0.0/0");
  EXPECT_TRUE(all.contains(*Ipv4Address::parse("1.2.3.4")));
  const auto one = *Ipv4Subnet::parse("1.2.3.4/32");
  EXPECT_TRUE(one.contains(*Ipv4Address::parse("1.2.3.4")));
  EXPECT_FALSE(one.contains(*Ipv4Address::parse("1.2.3.5")));
}

TEST(Ipv4Interface, SubnetOfAddress) {
  const Ipv4Interface i{*Ipv4Address::parse("10.77.12.1"), 24};
  EXPECT_EQ(i.subnet().toString(), "10.77.12.0/24");
}
