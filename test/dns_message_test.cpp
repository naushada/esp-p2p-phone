#include <gtest/gtest.h>

#include <random>

#include "mdns/dns_message.h"

using namespace phone::mdns;

namespace {
void add(std::vector<std::uint8_t>& v, std::initializer_list<int> bytes) {
  for (int b : bytes) v.push_back(static_cast<std::uint8_t>(b));
}
DnsMessage sample() {
  DnsMessage m;
  m.response = true;
  DnsRecord ptr;
  ptr.name = "_sip._udp.local";
  ptr.type = DnsType::PTR;
  ptr.target = "phone-0a._sip._udp.local";
  DnsRecord srv;
  srv.name = "phone-0a._sip._udp.local";
  srv.type = DnsType::SRV;
  srv.port = 5060;
  srv.target = "phone-0a.local";
  srv.cacheFlush = true;
  DnsRecord txt;
  txt.name = srv.name;
  txt.type = DnsType::TXT;
  txt.txt = {"role=leader", "user=unit"};
  DnsRecord a;
  a.name = "phone-0a.local";
  a.type = DnsType::A;
  a.ip = "10.77.1.1";
  a.ttl = 75;
  m.answers = {ptr, srv};
  m.additional = {txt, a};
  return m;
}
}  // namespace

TEST(DnsMessage, RoundTripsEveryRecordType) {
  const auto m = sample();
  auto bytes = encodeDns(m);
  ASSERT_TRUE(bytes);
  auto back = decodeDns(*bytes);
  ASSERT_TRUE(back);
  EXPECT_TRUE(back->response);
  EXPECT_EQ(back->answers, m.answers);
  EXPECT_EQ(back->additional, m.additional);
}

TEST(DnsMessage, QuestionsRoundTripAndNamesAreLowercased) {
  DnsMessage q;
  q.questions.push_back({"_SIP._udp.LOCAL", DnsType::PTR});
  auto back = decodeDns(*encodeDns(q));
  ASSERT_TRUE(back);
  EXPECT_FALSE(back->response);
  ASSERT_EQ(back->questions.size(), 1U);
  EXPECT_EQ(back->questions[0].name, "_sip._udp.local");
  EXPECT_EQ(back->questions[0].type, DnsType::PTR);
}

TEST(DnsMessage, DecodesCompressedNames) {
  // Header, one A answer named "a.local" and a PTR whose target points back at it.
  std::vector<std::uint8_t> p = {0, 0, 0x84, 0, 0, 0, 0, 2, 0, 0, 0, 0};
  const std::size_t nameAt = p.size();
  add(p, {1, 'a', 5, 'l', 'o', 'c', 'a', 'l', 0});
  add(p, {0, 1, 0, 1, 0, 0, 0, 120, 0, 4, 10, 0, 0, 7});
  add(p, {0xc0, static_cast<int>(nameAt)});
  add(p, {0, 12, 0, 1, 0, 0, 0, 120, 0, 2, 0xc0, static_cast<int>(nameAt)});
  auto m = decodeDns(p);
  ASSERT_TRUE(m);
  ASSERT_EQ(m->answers.size(), 2U);
  EXPECT_EQ(m->answers[0].name, "a.local");
  EXPECT_EQ(m->answers[0].ip, "10.0.0.7");
  EXPECT_EQ(m->answers[1].name, "a.local");
  EXPECT_EQ(m->answers[1].target, "a.local");
}

TEST(DnsMessage, RejectsPointerLoopsAndForwardPointers) {
  std::vector<std::uint8_t> loop = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0xc0, 12, 0, 1, 0, 1};
  EXPECT_FALSE(decodeDns(loop));
  std::vector<std::uint8_t> fwd = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0xc0, 14, 0, 0, 1, 0, 1};
  EXPECT_FALSE(decodeDns(fwd));
}

TEST(DnsMessage, EveryTruncationIsRejectedNotCrashed) {
  const auto bytes = *encodeDns(sample());
  for (std::size_t n = 0; n < bytes.size(); ++n) {
    EXPECT_FALSE(decodeDns(std::span<const std::uint8_t>(bytes.data(), n))) << n;
  }
}

TEST(DnsMessage, RandomGarbageNeverCrashes) {
  std::mt19937 rng(7);
  auto base = *encodeDns(sample());
  for (int i = 0; i < 3000; ++i) {
    auto d = base;
    for (int k = 0; k < 4; ++k) d[rng() % d.size()] = static_cast<std::uint8_t>(rng());
    (void)decodeDns(d);
  }
  for (int i = 0; i < 1000; ++i) {
    std::vector<std::uint8_t> d(rng() % 200);
    for (auto& b : d) b = static_cast<std::uint8_t>(rng());
    (void)decodeDns(d);
  }
  SUCCEED();
}

TEST(DnsMessage, EncoderRefusesBadNamesAndOversizeMessages) {
  DnsMessage m;
  std::string longLabel(64, 'a');
  longLabel.append(".local");
  m.questions.push_back({longLabel, DnsType::A});
  EXPECT_FALSE(encodeDns(m));
  DnsMessage empty;
  empty.questions.push_back({"a..local", DnsType::A});
  EXPECT_FALSE(encodeDns(empty));
  DnsMessage big;
  big.response = true;
  for (int i = 0; i < 40; ++i) {
    DnsRecord r;
    r.name = "h";
    r.name.append(std::to_string(i));
    r.name.append(".local");
    r.type = DnsType::TXT;
    r.txt = {std::string(250, 'x')};
    big.answers.push_back(r);
  }
  EXPECT_FALSE(encodeDns(big));
  DnsRecord badIp;
  badIp.name = "x.local";
  badIp.ip = "not-an-ip";
  DnsMessage b;
  b.response = true;
  b.answers.push_back(badIp);
  EXPECT_FALSE(encodeDns(b));
}

TEST(DnsMessage, SkipsUnknownRecordTypesAndNonStandardOpcodes) {
  // One unknown type 99 record with 3 bytes of rdata, then nothing else.
  std::vector<std::uint8_t> p = {0, 0, 0x84, 0, 0, 0, 0, 1, 0, 0, 0, 0};
  add(p, {1, 'x', 0, 0, 99, 0, 1, 0, 0, 0, 10, 0, 3, 1, 2, 3});
  auto m = decodeDns(p);
  ASSERT_TRUE(m);
  EXPECT_TRUE(m->answers.empty());
  p[2] = 0x28;  // opcode 5
  EXPECT_FALSE(decodeDns(p));
}
