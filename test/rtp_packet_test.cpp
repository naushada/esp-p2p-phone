#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <vector>

#include "media/rtp_packet.h"

namespace phone::media {
namespace {

using std::chrono::milliseconds;

TEST(RtpPacket, SerializeLayout) {
  RtpHeader h{0, true, 0x1234, 0xA1B2C3D4, 0x01020304};
  const std::vector<std::uint8_t> payload{9, 8, 7};
  const auto bytes = serialize(h, payload);
  const std::vector<std::uint8_t> expect{0x80, 0x80, 0x12, 0x34, 0xA1, 0xB2, 0xC3, 0xD4, 1, 2, 3, 4, 9, 8, 7};
  EXPECT_EQ(bytes, expect);
}

TEST(RtpPacket, RoundTrip) {
  RtpHeader h{8, false, 65535, 0xFFFFFFFF, 0xDEADBEEF};
  std::vector<std::uint8_t> payload(160);
  for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<std::uint8_t>(i);
  const auto p = parse(serialize(h, payload));
  ASSERT_TRUE(p.has_value());
  EXPECT_EQ(p->header, h);
  EXPECT_EQ(p->payload, payload);
  const auto empty = parse(serialize(h, {}));
  ASSERT_TRUE(empty.has_value());
  EXPECT_TRUE(empty->payload.empty());
}

TEST(RtpPacket, CsrcExtensionAndPadding) {
  std::vector<std::uint8_t> d{0xB2 /*V2 P X CC=2*/, 0x00, 0, 5, 0, 0, 0, 1, 0, 0, 0, 2};
  d.insert(d.end(), 8, 0xEE);                          // 2 CSRC
  d.insert(d.end(), {0xBE, 0xDE, 0x00, 0x01, 1, 2, 3, 4});  // extension, 1 word
  d.insert(d.end(), {10, 20, 30, 0, 0, 3});            // payload 10,20,30 then 3 pad bytes
  const auto p = parse(d);
  ASSERT_TRUE(p.has_value());
  EXPECT_EQ(p->header.sequence, 5);
  EXPECT_EQ(p->payload, (std::vector<std::uint8_t>{10, 20, 30}));
}

TEST(RtpPacket, RejectsMalformed) {
  const auto good = serialize(RtpHeader{0, false, 1, 2, 3}, std::vector<std::uint8_t>{1, 2, 3});
  EXPECT_FALSE(parse({}).has_value());
  for (std::size_t n = 0; n < kRtpFixedHeaderSize; ++n) {
    EXPECT_FALSE(parse(std::span<const std::uint8_t>(good.data(), n)).has_value());
  }
  for (std::uint8_t v : {0, 1, 3}) {
    auto bad = good;
    bad[0] = static_cast<std::uint8_t>((v << 6) | (bad[0] & 0x3F));
    EXPECT_FALSE(parse(bad).has_value());
  }
  auto pad = good;  // padding larger than packet
  pad[0] |= 0x20;
  pad.back() = 4;
  EXPECT_FALSE(parse(pad).has_value());
  pad.back() = 0;
  EXPECT_FALSE(parse(pad).has_value());
  pad.back() = 3;  // exactly the payload: allowed, empty payload
  EXPECT_TRUE(parse(pad).has_value());
  auto csrc = good;  // CSRC count beyond the data
  csrc[0] |= 0x0F;
  EXPECT_FALSE(parse(csrc).has_value());
  auto ext = good;  // extension flagged but truncated / too long
  ext[0] |= 0x10;
  EXPECT_FALSE(parse(ext).has_value());
  ext.insert(ext.end(), {0, 0, 0xFF, 0xFF});
  EXPECT_FALSE(parse(ext).has_value());
}

TEST(RtpPacket, GarbageFuzzDoesNotCrash) {
  std::uint32_t state = 12345;
  auto rnd = [&state] {
    state = state * 1664525u + 1013904223u;
    return static_cast<std::uint8_t>(state >> 24);
  };
  int accepted = 0;
  for (int i = 0; i < 20000; ++i) {
    std::vector<std::uint8_t> d(rnd() % 40);
    for (auto& b : d) b = rnd();
    if (!d.empty() && (i % 2) == 0) d[0] = static_cast<std::uint8_t>(0x80 | (d[0] & 0x3F));
    if (auto p = parse(d)) {
      ++accepted;
      EXPECT_LE(p->payload.size(), d.size());
    }
  }
  EXPECT_GT(accepted, 0);
}

TEST(RtpPacketizer, SequenceTimestampMarker) {
  RtpPacketizer pk(0xAABBCCDD, kPayloadTypePcmu, milliseconds(20), 100, 5000);
  EXPECT_EQ(pk.samplesPerPacket(), 160u);
  const auto a = pk.nextHeader();
  const auto b = pk.nextHeader();
  EXPECT_TRUE(a.marker);
  EXPECT_FALSE(b.marker);
  EXPECT_EQ(a.sequence, 100);
  EXPECT_EQ(b.sequence, 101);
  EXPECT_EQ(a.timestamp, 5000u);
  EXPECT_EQ(b.timestamp, 5160u);
  EXPECT_EQ(a.ssrc, 0xAABBCCDDu);
  pk.reset(7, 9);
  const auto c = pk.nextHeader();
  EXPECT_TRUE(c.marker);
  EXPECT_EQ(c.sequence, 7);
  EXPECT_EQ(c.timestamp, 9u);
}

TEST(RtpPacketizer, Wraparound) {
  RtpPacketizer pk(1, kPayloadTypePcma, milliseconds(20), 65534, 0xFFFFFFF0u);
  const auto a = pk.nextHeader();
  const auto b = pk.nextHeader();
  const auto c = pk.nextHeader();
  EXPECT_EQ(a.sequence, 65534);
  EXPECT_EQ(b.sequence, 65535);
  EXPECT_EQ(c.sequence, 0);
  EXPECT_EQ(b.timestamp, 0xFFFFFFF0u + 160u);
  EXPECT_EQ(c.timestamp, 0xFFFFFFF0u + 320u);
  EXPECT_LT(c.timestamp, 1000u);
}

TEST(RtpPacketizer, PtimeAndSerializedRoundTrip) {
  RtpPacketizer pk(5, 0, milliseconds(30), 0, 0);
  EXPECT_EQ(pk.samplesPerPacket(), 240u);
  const std::vector<std::uint8_t> payload(240, 0x55);
  const auto p = parse(pk.next(payload));
  ASSERT_TRUE(p.has_value());
  EXPECT_TRUE(p->header.marker);
  EXPECT_EQ(p->payload, payload);
  EXPECT_EQ(pk.nextSequence(), 1);
  EXPECT_EQ(pk.nextTimestamp(), 240u);
}

}  // namespace
}  // namespace phone::media
