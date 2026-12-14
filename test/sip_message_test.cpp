#include <gtest/gtest.h>

#include <string>

#include "sip/sdp.h"
#include "sip/sip_message.h"

using namespace phone::sip;

namespace {
const char* kInvite =
    "INVITE sip:bob@10.190.155.10:5060 SIP/2.0\r\n"
    "Via: SIP/2.0/UDP 10.190.155.1:5060;branch=z9hG4bKabc123\r\n"
    "Max-Forwards: 70\r\n"
    "From: \"Alice A\" <sip:alice@10.190.155.1:5060>;tag=1928\r\n"
    "To: <sip:bob@10.190.155.10:5060>\r\n"
    "Call-ID: a84b4c76e66710@10.190.155.1\r\n"
    "CSeq: 314159 INVITE\r\n"
    "Contact: <sip:alice@10.190.155.1:5060>\r\n"
    "Content-Type: application/sdp\r\n"
    "Content-Length: 4\r\n"
    "\r\n"
    "v=0\n";
}  // namespace

TEST(SipMessage, ParsesARequest) {
  const auto m = SipMessage::parse(kInvite);
  ASSERT_TRUE(m);
  EXPECT_TRUE(m->isRequest);
  EXPECT_EQ(m->method, "INVITE");
  EXPECT_EQ(m->requestUri, "sip:bob@10.190.155.10:5060");
  EXPECT_EQ(m->body, "v=0\n");
  EXPECT_EQ(m->header("call-id"), "a84b4c76e66710@10.190.155.1");
  EXPECT_EQ(m->header("CALL-ID"), m->header("i"));
  EXPECT_EQ(m->header("f"), m->header("From"));
  const auto cseq = CSeq::parse(*m->header("cseq"));
  ASSERT_TRUE(cseq);
  EXPECT_EQ(cseq->number, 314159U);
  EXPECT_EQ(cseq->method, "INVITE");
}

TEST(SipMessage, ParsesAResponseAndRoundTrips) {
  const std::string text =
      "SIP/2.0 180 Ringing\r\nVia: SIP/2.0/UDP 10.0.0.1:5060;branch=z9hG4bKx\r\nTo: <sip:b@h>;tag=t\r\n"
      "From: <sip:a@h>;tag=f\r\nCall-ID: c\r\nCSeq: 1 INVITE\r\nContent-Length: 0\r\n\r\n";
  const auto m = SipMessage::parse(text);
  ASSERT_TRUE(m);
  EXPECT_FALSE(m->isRequest);
  EXPECT_EQ(m->status, 180);
  EXPECT_EQ(m->reason, "Ringing");
  const auto again = SipMessage::parse(m->serialize());
  ASSERT_TRUE(again);
  EXPECT_EQ(again->status, 180);
  EXPECT_EQ(again->headers.size(), m->headers.size());
}

TEST(SipMessage, SerializeComputesContentLength) {
  SipMessage m = makeRequest("MESSAGE", "sip:x@y");
  m.addHeader("Content-Length", "999");  // wrong on purpose
  m.body = "hello";
  const auto back = SipMessage::parse(m.serialize());
  ASSERT_TRUE(back);
  EXPECT_EQ(back->body, "hello");
}

TEST(SipMessage, AcceptsBareLfAndFoldedHeaders) {
  const auto m = SipMessage::parse("OPTIONS sip:x@y SIP/2.0\nSubject: part one\n part two\nCSeq: 1 OPTIONS\n\n");
  ASSERT_TRUE(m);
  EXPECT_EQ(m->header("subject"), "part one part two");
}

TEST(SipMessage, RejectsMalformedMessages) {
  const char* bad[] = {
      "",
      "garbage",
      "INVITE sip:x@y\r\n\r\n",                          // no version
      "INVITE sip:x@y SIP/3.0\r\n\r\n",
      "INVITE  SIP/2.0\r\n\r\n",
      "SIP/2.0 99 Low\r\n\r\n",
      "SIP/2.0 abc Bad\r\n\r\n",
      "SIP/2.0 700 Big\r\n\r\n",
      "OPTIONS sip:x@y SIP/2.0\r\nNoColonHere\r\n\r\n",
      "OPTIONS sip:x@y SIP/2.0\r\n bad: fold-first\r\n\r\n",
      "OPTIONS sip:x@y SIP/2.0\r\nContent-Length: 10\r\n\r\nshort",   // body shorter than declared
      "OPTIONS sip:x@y SIP/2.0\r\nContent-Length: abc\r\n\r\n",
      "OPTIONS sip:x@y SIP/2.0\r\nCSeq: 1 OPTIONS\r\n",             // no blank line
      "OPT IONS sip:x@y SIP/2.0\r\n\r\n",
  };
  for (const char* b : bad) EXPECT_FALSE(SipMessage::parse(b)) << b;
}

TEST(SipMessage, RejectsOversizedAndTooManyHeaders) {
  EXPECT_FALSE(SipMessage::parse(std::string(kMaxMessageBytes + 1, 'x')));
  std::string many = "OPTIONS sip:x@y SIP/2.0\r\n";
  for (int i = 0; i < 70; ++i) many += "X-H" + std::to_string(i) + ": v\r\n";
  many += "\r\n";
  EXPECT_FALSE(SipMessage::parse(many));
}

TEST(SipMessage, BodyBeyondContentLengthIsIgnored) {
  const auto m = SipMessage::parse("OPTIONS sip:x@y SIP/2.0\r\nContent-Length: 3\r\n\r\nabcdef");
  ASSERT_TRUE(m);
  EXPECT_EQ(m->body, "abc");
}

TEST(SipMessage, GarbageNeverCrashesTheParser) {
  std::uint32_t x = 99;
  std::string base = kInvite;
  for (int i = 0; i < 3000; ++i) {
    std::string s = base;
    for (int k = 0; k < 4; ++k) {
      x = x * 1664525u + 1013904223u;
      s[(x >> 8) % s.size()] = static_cast<char>(x >> 24);
    }
    x = x * 1664525u + 1013904223u;
    s.resize(s.size() - (x >> 8) % 40);
    (void)SipMessage::parse(s);
  }
  SUCCEED();
}

TEST(SipUri, ParsesAndFormats) {
  const auto u = SipUri::parse("sip:alice@10.0.0.1:5070;transport=udp");
  ASSERT_TRUE(u);
  EXPECT_EQ(u->user, "alice");
  EXPECT_EQ(u->host, "10.0.0.1");
  EXPECT_EQ(u->port, 5070);
  EXPECT_EQ(u->toString(), "sip:alice@10.0.0.1:5070");
  const auto n = SipUri::parse("sip:unit-a.local");
  ASSERT_TRUE(n);
  EXPECT_EQ(n->user, "");
  EXPECT_EQ(n->host, "unit-a.local");
  EXPECT_EQ(n->toString(), "sip:unit-a.local");
}

TEST(SipUri, RejectsBadUris) {
  for (const char* b : {"", "sips:a@b", "http://x", "sip:", "sip:@host", "sip:a@", "sip:a@host:0", "sip:a@host:99999",
                        "sip:a@ho st", "sip:a@host:port"})
    EXPECT_FALSE(SipUri::parse(b)) << b;
}

TEST(NameAddr, ParsesBothForms) {
  const auto a = NameAddr::parse("\"Alice A\" <sip:alice@h:5060>;tag=1928");
  ASSERT_TRUE(a);
  EXPECT_EQ(a->display, "Alice A");
  EXPECT_EQ(a->uri.user, "alice");
  EXPECT_EQ(a->tag, "1928");
  const auto b = NameAddr::parse("sip:bob@h;tag=xyz");
  ASSERT_TRUE(b);
  EXPECT_EQ(b->tag, "xyz");
  EXPECT_EQ(b->uri.host, "h");
  EXPECT_FALSE(NameAddr::parse("<sip:bob@h"));
  EXPECT_FALSE(NameAddr::parse("<mailto:bob@h>"));
}

TEST(ViaAndCSeq, Parse) {
  const auto v = Via::parse("SIP/2.0/UDP 10.0.0.1:5061;branch=z9hG4bKq;rport");
  ASSERT_TRUE(v);
  EXPECT_EQ(v->host, "10.0.0.1");
  EXPECT_EQ(v->port, 5061);
  EXPECT_EQ(v->branch, "z9hG4bKq");
  EXPECT_FALSE(Via::parse("SIP/2.0/TCP h;branch=x"));
  EXPECT_FALSE(Via::parse("garbage"));
  EXPECT_FALSE(CSeq::parse("abc INVITE"));
  EXPECT_FALSE(CSeq::parse("1"));
  EXPECT_FALSE(CSeq::parse("99999999999 INVITE"));
}

TEST(Sdp, RoundTripAndNegotiation) {
  SdpSession s;
  s.address = "10.190.155.1";
  s.rtpPort = 16384;
  s.codecs = {AudioCodec::Pcma, AudioCodec::Pcmu};
  s.ptimeMs = 20;
  s.sessionId = 7;
  s.sessionVersion = 1;
  const auto back = SdpSession::parse(s.serialize("unit"));
  ASSERT_TRUE(back);
  EXPECT_EQ(back->address, s.address);
  EXPECT_EQ(back->rtpPort, 16384);
  EXPECT_EQ(back->codecs, s.codecs);
  EXPECT_EQ(back->ptimeMs, 20);
  EXPECT_EQ(negotiate({AudioCodec::Pcmu, AudioCodec::Pcma}, back->codecs), AudioCodec::Pcmu);  // our preference wins
  EXPECT_EQ(negotiate({AudioCodec::Pcmu}, {AudioCodec::Pcma}), std::nullopt);
}

TEST(Sdp, ParsesAForeignOfferWithExtras) {
  const std::string body =
      "v=0\r\no=- 1 1 IN IP4 10.0.0.5\r\ns=-\r\nc=IN IP4 10.0.0.5\r\nt=0 0\r\n"
      "m=video 5000 RTP/AVP 96\r\na=rtpmap:96 H264/90000\r\n"
      "m=audio 4000 RTP/AVP 96 8 0 101\r\na=rtpmap:101 telephone-event/8000\r\na=ptime:30\r\n";
  const auto s = SdpSession::parse(body);
  ASSERT_TRUE(s);
  EXPECT_EQ(s->rtpPort, 4000);
  EXPECT_EQ(s->address, "10.0.0.5");
  EXPECT_EQ(s->codecs, (std::vector<AudioCodec>{AudioCodec::Pcma, AudioCodec::Pcmu}));
  EXPECT_EQ(s->ptimeMs, 30);
}

TEST(Sdp, MediaLevelConnectionOverridesSessionLevel) {
  const auto s = SdpSession::parse("v=0\r\nc=IN IP4 1.1.1.1\r\nm=audio 4000 RTP/AVP 0\r\nc=IN IP4 2.2.2.2\r\n");
  ASSERT_TRUE(s);
  EXPECT_EQ(s->address, "2.2.2.2");
}

TEST(Sdp, RejectsUnusableOffers) {
  for (const char* b : {"", "junk", "v=0\r\nc=IN IP4 1.1.1.1\r\n",                     // no media
                        "v=0\r\nc=IN IP4 1.1.1.1\r\nm=audio 0 RTP/AVP 0\r\n",           // port 0: stream refused
                        "v=0\r\nc=IN IP4 1.1.1.1\r\nm=audio 4000 RTP/AVP 18\r\n",        // only G.729
                        "v=0\r\nm=audio 4000 RTP/AVP 0\r\n",                             // no address
                        "v=0\r\nc=IN IP6 ::1\r\nm=audio 4000 RTP/AVP 0\r\n",
                        "v=0\r\nc=IN IP4 1.1.1.1\r\nm=audio 70000 RTP/AVP 0\r\n"})
    EXPECT_FALSE(SdpSession::parse(b)) << b;
}
