#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <vector>

#include "hal/fakes/fake_audio.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_identity.h"
#include "hal/fakes/fake_net.h"
#include "hal/fakes/fake_ui.h"

using namespace phone::hal;
using namespace std::chrono_literals;

TEST(FakeClock, StartsAtEpochAndOnlyMovesWhenAdvanced) {
  FakeClock c;
  const auto t0 = c.now();
  EXPECT_EQ(c.now(), t0);
  c.advance(1500ms);
  EXPECT_EQ(c.now() - t0, 1500ms);
}

TEST(FakeIdentity, NodeIdIsDerivedFromMac) {
  FakeIdentity id(*MacAddress::parse("02:aa:00:0b:cc:ff"));
  EXPECT_EQ(id.nodeId(), "node-02aa000bccff");
  EXPECT_EQ(id.mac().toString(), "02:aa:00:0b:cc:ff");
}

TEST(FakeNetIf, StoresAddressPoolAndVisibleSubnets) {
  FakeNetIf n;
  EXPECT_FALSE(n.address());
  const Ipv4Interface addr{*Ipv4Address::parse("10.77.12.1"), 24};
  n.setStaticAddress(addr);
  EXPECT_EQ(n.address(), addr);

  n.startDhcpServer({*Ipv4Address::parse("10.77.12.10"), *Ipv4Address::parse("10.77.12.60")});
  ASSERT_TRUE(n.dhcpPool());
  EXPECT_EQ(n.dhcpPool()->first.toString(), "10.77.12.10");
  n.stopDhcpServer();
  EXPECT_FALSE(n.dhcpPool());

  n.setVisibleSubnets({*Ipv4Subnet::parse("192.168.1.0/24")});
  EXPECT_EQ(n.visibleSubnets().size(), 1U);
}

TEST(FakeAudio, ClosedDeviceTransfersNothing) {
  FakeAudio a;
  std::array<std::int16_t, 4> buf{};
  EXPECT_FALSE(a.isOpen());
  EXPECT_EQ(a.read(buf), 0U);
  EXPECT_EQ(a.write(buf), 0U);
}

TEST(FakeAudio, RejectsBadFormat) {
  FakeAudio a;
  EXPECT_FALSE(a.open({0, 1}));
  EXPECT_FALSE(a.open({8000, 0}));
  EXPECT_FALSE(a.isOpen());
}

TEST(FakeAudio, CaptureIsContinuousToneAcrossReads) {
  FakeAudio a;
  ASSERT_TRUE(a.open({8000, 1}));
  std::array<std::int16_t, 80> first{}, second{};
  EXPECT_EQ(a.read(first), 80U);
  EXPECT_EQ(a.read(second), 80U);

  FakeAudio b;
  b.open({8000, 1});
  std::array<std::int16_t, 160> whole{};
  b.read(whole);
  for (std::size_t i = 0; i < 80; ++i) {
    EXPECT_EQ(first[i], whole[i]);
    EXPECT_EQ(second[i], whole[80 + i]);
  }
  // 440 Hz at 8 kHz: peak magnitude close to the 8000 amplitude.
  std::int16_t peak = 0;
  for (auto s : whole) peak = std::max<std::int16_t>(peak, static_cast<std::int16_t>(std::abs(s)));
  EXPECT_GT(peak, 7500);
  EXPECT_LE(peak, 8000);
}

TEST(FakeAudio, PlaybackIsRecorded) {
  FakeAudio a;
  a.open({8000, 1});
  const std::array<std::int16_t, 3> in{1, 2, 3};
  EXPECT_EQ(a.write(in), 3U);
  EXPECT_EQ(a.played(), (std::vector<std::int16_t>{1, 2, 3}));
  a.close();
  EXPECT_EQ(a.write(in), 0U);
}

TEST(FakeInput, DeliversEdgesInOrder) {
  FakeInput in;
  std::vector<ButtonEvent> got;
  in.setHandler([&](const ButtonEvent& e) { got.push_back(e); });
  in.tap(Button::Call);
  in.press(Button::End);
  ASSERT_EQ(got.size(), 3U);
  EXPECT_EQ(got[0].button, Button::Call);
  EXPECT_EQ(got[0].edge, ButtonEdge::Pressed);
  EXPECT_EQ(got[1].edge, ButtonEdge::Released);
  EXPECT_EQ(got[2].button, Button::End);
}

TEST(FakeInput, NoHandlerIsSafe) {
  FakeInput in;
  in.tap(Button::Call);
}

TEST(FakeRinger, TracksStateAndStarts) {
  FakeRinger r;
  EXPECT_FALSE(r.isRinging());
  r.start();
  EXPECT_TRUE(r.isRinging());
  r.stop();
  EXPECT_FALSE(r.isRinging());
  r.start();
  EXPECT_EQ(r.startCount(), 2);
}

TEST(FakeDisplay, KeepsLastRowsAndBacklight) {
  FakeDisplay d;
  d.show({"Connected", "Ready"});
  d.setBacklight(false);
  EXPECT_EQ(d.rows(), (std::vector<std::string>{"Connected", "Ready"}));
  EXPECT_FALSE(d.backlight());
  EXPECT_EQ(d.showCount(), 1);
}

TEST(FakePower, ReportsWhatTheTestSets) {
  FakePower p;
  EXPECT_EQ(p.read().millivolts, 4800);
  p.set({4100, true, 55});
  EXPECT_EQ(p.read().millivolts, 4100);
  EXPECT_TRUE(p.read().charging);
  EXPECT_EQ(p.read().percent, 55);
}
