#include <gtest/gtest.h>

#include <string>

#include "emulation/air_messages.h"
#include "emulation/air_mux.h"
#include "emulation/loopback_air.h"

using namespace phone::emulation;
using phone::hal::Ipv4Address;
using phone::hal::MacAddress;

namespace {
MacAddress mac(std::uint8_t last) { return MacAddress{{0x02, 0, 0, 0, 0, last}}; }

template <typename T>
void roundTrip(const T& m) {
  const std::string wire = encode(Message{m});
  EXPECT_LE(wire.size(), kMaxDatagram) << wire;
  const auto back = decode(wire);
  ASSERT_TRUE(back) << wire;
  ASSERT_TRUE(std::holds_alternative<T>(*back)) << wire;
  EXPECT_EQ(std::get<T>(*back), m) << wire;
}
}  // namespace

TEST(AirMessages, EveryMessageRoundTrips) {
  roundTrip(Probe{"p2p-phone-net", mac(1)});
  roundTrip(Probe{"", mac(1)});
  roundTrip(ProbeResp{mac(2), "net", mac(1), 6, -40});
  roundTrip(Auth{"net", mac(2), pskDigest("secret-psk")});
  for (auto r : {AuthResult::Ok, AuthResult::BadKey, AuthResult::Full}) roundTrip(AuthResp{mac(2), mac(1), r});
  roundTrip(Keepalive{mac(2), mac(1)});
  roundTrip(Beacon{mac(1), 11});
  roundTrip(Disassoc{mac(1), mac(2), "ap_stopped"});
  roundTrip(DhcpRequest{mac(2), mac(1)});
  roundTrip(DhcpAck{mac(2), mac(1), *Ipv4Address::parse("10.190.155.10"), 24, *Ipv4Address::parse("10.190.155.1")});
}

TEST(AirMessages, WireFormatIsTheDocumentedText) {
  EXPECT_EQ(encode(Probe{"ab", mac(1)}), "PROBE 6162 02:00:00:00:00:01");
  EXPECT_EQ(encode(Probe{"", mac(1)}), "PROBE - 02:00:00:00:00:01");
  EXPECT_EQ(encode(Beacon{mac(1), 6}), "BEACON 02:00:00:00:00:01 6");
  EXPECT_EQ(encode(AuthResp{mac(2), mac(1), AuthResult::BadKey}), "AUTH_RESP 02:00:00:00:00:02 02:00:00:00:00:01 bad_key");
}

TEST(AirMessages, SsidMayHoldAnyBytesIncludingSpacesAndZero) {
  roundTrip(Probe{std::string("a b\0c\xff", 6), mac(1)});
  roundTrip(Probe{std::string(32, 'x'), mac(1)});
}

TEST(AirMessages, RejectsMalformedInput) {
  const char* bad[] = {
      "",
      "HELLO",
      "PROBE",
      "PROBE 6162",
      "PROBE 6162 02:00:00:00:00:01 extra",
      "PROBE 616 02:00:00:00:00:01",         // odd hex
      "PROBE 61zz 02:00:00:00:00:01",        // not hex
      "PROBE 6162 not-a-mac",
      "PROBE  6162 02:00:00:00:00:01",       // double space
      " PROBE 6162 02:00:00:00:00:01",       // leading space
      "PROBE 6162 02:00:00:00:00:01 ",       // trailing space
      "probe 6162 02:00:00:00:00:01",        // case matters
      "PROBE 6A62 02:00:00:00:00:01",        // upper-case hex
      "PROBE_RESP 02:00:00:00:00:02 6e6574 02:00:00:00:00:01 0 -40",      // channel 0
      "PROBE_RESP 02:00:00:00:00:02 6e6574 02:00:00:00:00:01 6 40",       // rssi positive
      "PROBE_RESP 02:00:00:00:00:02 6e6574 02:00:00:00:00:01 six -40",
      "AUTH - 02:00:00:00:00:02 0123456789abcdef",                        // empty ssid not allowed
      "AUTH 6e6574 02:00:00:00:00:02 short",
      "AUTH 6e6574 02:00:00:00:00:02 0123456789abcdeg",
      "AUTH_RESP 02:00:00:00:00:02 02:00:00:00:00:01 maybe",
      "DISASSOC 02:00:00:00:00:01 02:00:00:00:00:02 Bad-Reason",
      "DISASSOC 02:00:00:00:00:01 02:00:00:00:00:02 aaaaaaaaaaaaaaaaa",   // 17 chars
      "DHCP_ACK 02:00:00:00:00:02 02:00:00:00:00:01 10.0.0.9 24",         // missing gateway
      "DHCP_ACK 02:00:00:00:00:02 02:00:00:00:00:01 10.0.0.999 24 10.0.0.1",
      "DHCP_ACK 02:00:00:00:00:02 02:00:00:00:00:01 10.0.0.9 31 10.0.0.1",
      "BEACON 02:00:00:00:00:01 99999",
  };
  for (const char* line : bad) EXPECT_FALSE(decode(line)) << line;
}

TEST(AirMessages, RejectsOversizedDatagram) {
  std::string big = "PROBE ";
  big.append(600, 'a');
  EXPECT_FALSE(decode(big));
  EXPECT_FALSE(decode(std::string(kMaxDatagram + 1, 'x')));
}

TEST(AirMessages, GarbageBytesNeverCrashTheDecoder) {
  std::uint32_t x = 12345;
  for (int i = 0; i < 2000; ++i) {
    std::string junk;
    const int len = static_cast<int>(x % 80);
    for (int j = 0; j < len; ++j) {
      x = x * 1664525u + 1013904223u;
      junk.push_back(static_cast<char>(x >> 24));
    }
    (void)decode(junk);
  }
  SUCCEED();
}

TEST(AirMessages, PskDigestIsStableAndKeySensitive) {
  EXPECT_EQ(pskDigest("secret-psk"), pskDigest("secret-psk"));
  EXPECT_NE(pskDigest("secret-psk"), pskDigest("secret-psK"));
  EXPECT_EQ(pskDigest("secret-psk").size(), 16U);
  EXPECT_EQ(pskDigest(""), "cbf29ce484222325");  // FNV-1a 64 offset basis
}

TEST(LoopbackAir, DeliversToEveryEndpointIncludingTheSenderOnlyOnPump) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  auto b = hub.attach();
  std::vector<std::string> gotA, gotB;
  a->setHandler([&](std::string_view d) { gotA.emplace_back(d); });
  b->setHandler([&](std::string_view d) { gotB.emplace_back(d); });

  EXPECT_TRUE(a->send("one"));
  EXPECT_TRUE(gotA.empty());
  EXPECT_EQ(hub.pending(), 1U);
  hub.pump();
  EXPECT_EQ(gotA, std::vector<std::string>{"one"});
  EXPECT_EQ(gotB, std::vector<std::string>{"one"});
  EXPECT_EQ(hub.sent(), std::vector<std::string>{"one"});
  EXPECT_EQ(a->fd(), -1);
}

TEST(LoopbackAir, HandlersMaySendAndTheReplyIsDeliveredInTheSamePump) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  auto b = hub.attach();
  std::vector<std::string> gotA;
  a->setHandler([&](std::string_view d) { gotA.emplace_back(d); });
  b->setHandler([&](std::string_view d) {
    if (d == "ping") b->send("pong");
  });
  a->send("ping");
  hub.pump();
  EXPECT_EQ(gotA, (std::vector<std::string>{"ping", "pong"}));
}

TEST(LoopbackAir, CutHubDropsTraffic) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  int n = 0;
  a->setHandler([&](std::string_view) { ++n; });
  hub.setCut(true);
  a->send("lost");
  hub.pump();
  EXPECT_EQ(n, 0);
  hub.setCut(false);
  a->send("kept");
  hub.pump();
  EXPECT_EQ(n, 1);
}

TEST(LoopbackAir, DestroyedEndpointStopsReceivingAndHubOutlivingIsSafe) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  int n = 0;
  {
    auto b = hub.attach();
    b->setHandler([&](std::string_view) { ++n; });
    a->send("x");
  }  // b destroyed with a datagram still queued for it
  hub.pump();
  EXPECT_EQ(n, 0);

  std::unique_ptr<AirTransport> orphan;
  {
    LoopbackAirHub shortLived;
    orphan = shortLived.attach();
  }
  EXPECT_FALSE(orphan->send("nobody home"));  // hub gone: refused, no crash
}

TEST(AirMux, DecodesOnceAndFansOutToEveryListenerInOrder) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  auto b = hub.attach();
  AirMux muxA(*a);
  AirMux muxB(*b);
  std::vector<std::string> order;
  muxB.subscribe([&](const Message& m) { order.push_back(std::string("first:").append(encode(m))); });
  muxB.subscribe([&](const Message& m) { order.push_back(std::string("second:").append(encode(m))); });

  EXPECT_TRUE(muxA.send(Beacon{mac(1), 6}));
  hub.pump();
  ASSERT_EQ(order.size(), 2U);
  EXPECT_EQ(order[0], "first:BEACON 02:00:00:00:00:01 6");
  EXPECT_EQ(order[1], "second:BEACON 02:00:00:00:00:01 6");
}

TEST(AirMux, CountsAndDropsMalformedDatagrams) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  auto b = hub.attach();
  AirMux muxB(*b);
  int calls = 0;
  muxB.subscribe([&](const Message&) { ++calls; });
  a->send("garbage");
  a->send(encode(Beacon{mac(1), 1}));
  hub.pump();
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(muxB.malformedCount(), 1U);
}

TEST(AirMux, SenderHearsItsOwnMessages) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  AirMux mux(*a);
  int calls = 0;
  mux.subscribe([&](const Message&) { ++calls; });
  mux.send(Beacon{mac(1), 1});
  hub.pump();
  EXPECT_EQ(calls, 1);
}

TEST(AirMux, DestroyingTheMuxStopsDelivery) {
  LoopbackAirHub hub;
  auto a = hub.attach();
  auto b = hub.attach();
  int calls = 0;
  {
    AirMux mux(*b);
    mux.subscribe([&](const Message&) { ++calls; });
  }
  a->send(encode(Beacon{mac(1), 1}));
  hub.pump();
  EXPECT_EQ(calls, 0);
}
