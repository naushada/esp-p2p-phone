#include <gtest/gtest.h>

#include "net/wifi_channels.h"

using namespace phone::net;

TEST(WifiChannels, CountryCodeFormat) {
  EXPECT_TRUE(isCountryCodeFormat(""));
  EXPECT_TRUE(isCountryCodeFormat("IN"));
  EXPECT_TRUE(isCountryCodeFormat("US"));
  EXPECT_FALSE(isCountryCodeFormat("in"));
  EXPECT_FALSE(isCountryCodeFormat("I"));
  EXPECT_FALSE(isCountryCodeFormat("IND"));
  EXPECT_FALSE(isCountryCodeFormat("1N"));
  EXPECT_FALSE(isCountryCodeFormat("I N"));
}

TEST(WifiChannels, WorldSafeWithoutACountry) {
  const auto r = allowedChannels24("");
  EXPECT_EQ(r.first, 1);
  EXPECT_EQ(r.last, 11);
}

TEST(WifiChannels, NorthAmericaStopsAtEleven) {
  for (const char* c : {"US", "CA", "MX", "PR"}) {
    EXPECT_TRUE(channelAllowed24(c, 11)) << c;
    EXPECT_FALSE(channelAllowed24(c, 12)) << c;
    EXPECT_FALSE(channelAllowed24(c, 13)) << c;
  }
}

TEST(WifiChannels, MostOfTheWorldAllowsThirteen) {
  for (const char* c : {"IN", "DE", "GB", "AU", "JP", "CN"}) {
    EXPECT_TRUE(channelAllowed24(c, 1)) << c;
    EXPECT_TRUE(channelAllowed24(c, 13)) << c;
  }
}

TEST(WifiChannels, ChannelFourteenAndZeroAreNeverAllowed) {
  for (const char* c : {"", "US", "IN", "JP"}) {
    EXPECT_FALSE(channelAllowed24(c, 14)) << c;
    EXPECT_FALSE(channelAllowed24(c, 0)) << c;
    EXPECT_FALSE(channelAllowed24(c, -1)) << c;
  }
}

TEST(WifiChannels, DefaultIsSixAndAlwaysAllowed) {
  for (const char* c : {"", "US", "IN", "DE", "JP"}) {
    EXPECT_EQ(defaultChannel24(c), 6) << c;
    EXPECT_TRUE(channelAllowed24(c, defaultChannel24(c))) << c;
  }
}

TEST(WifiChannels, ResolveUsesTheDefaultOnlyForZero) {
  EXPECT_EQ(resolveChannel24("IN", 0), 6);
  EXPECT_EQ(resolveChannel24("IN", 1), 1);
  EXPECT_EQ(resolveChannel24("IN", 13), 13);
  EXPECT_EQ(resolveChannel24("", 11), 11);
}
