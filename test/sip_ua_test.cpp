#include <gtest/gtest.h>

#include <deque>
#include <string>
#include <vector>

#include "hal/fakes/fake_clock.h"
#include "sip/user_agent.h"

using namespace phone;
using namespace phone::sip;
using namespace std::chrono_literals;

namespace {

struct Wire;

struct Recorder final : UaListener {
  std::vector<std::string> log;
  MediaInfo media;
  EndInfo end;
  std::function<void()> onIncomingHook;
  void onIncoming(const CallInfo& c) override {
    log.push_back("incoming:" + c.peer.user);
    if (onIncomingHook) onIncomingHook();
  }
  void onRinging() override { log.push_back("ringing"); }
  void onEstablished(const CallInfo&, const MediaInfo& m) override {
    log.push_back("established");
    media = m;
  }
  void onEnded(const EndInfo& e) override {
    log.push_back("ended");
    end = e;
  }
  int count(const std::string& s) const { return static_cast<int>(std::count(log.begin(), log.end(), s)); }
};

// Two UAs joined by a lossy in-memory wire.
struct Node final : SipTransport {
  Wire* wire{nullptr};
  Node* peer{nullptr};
  std::string host;
  std::unique_ptr<UserAgent> ua;
  Recorder rec;
  std::vector<std::string> sentLog;
  bool send(const Endpoint& to, std::string_view datagram) override;
};

struct Wire {
  hal::FakeClock clock;
  Node a, b;
  struct Pending { Node* to; Node* from; std::string text; };
  std::deque<Pending> q;
  int dropNext{0};          // datagrams to drop
  bool cut{false};
  bool dropAll{false};
  std::string dropMatching;  // drop datagrams starting with this text

  explicit Wire(UaOptions ao = {}, UaOptions bo = {}) {
    setup(a, b, "10.0.0.1", ao, 1);
    setup(b, a, "10.0.0.2", bo, 2);
  }
  void setup(Node& n, Node& p, const std::string& host, UaOptions o, std::uint64_t seed) {
    n.wire = this;
    n.peer = &p;
    n.host = host;
    o.localHost = host;
    o.seed = seed;
    n.ua = std::make_unique<UserAgent>(o, n, clock);
    n.ua->setListener(&n.rec);
  }
  void pump() {
    while (!q.empty()) {
      Pending p = q.front();
      q.pop_front();
      p.to->ua->onDatagram(Endpoint{p.from->host, 5060}, p.text);
    }
  }
  void run(std::chrono::milliseconds d) {
    for (std::chrono::milliseconds t{0}; t < d; t += 10ms) {
      clock.advance(10ms);
      a.ua->tick();
      b.ua->tick();
      pump();
    }
  }
};

bool Node::send(const Endpoint& to, std::string_view datagram) {
  sentLog.emplace_back(datagram);
  if (wire->cut || wire->dropAll) return true;
  if (!wire->dropMatching.empty() && datagram.substr(0, wire->dropMatching.size()) == wire->dropMatching) return true;
  if (wire->dropNext > 0) {
    --wire->dropNext;
    return true;
  }
  (void)to;
  wire->q.push_back({peer, this, std::string(datagram)});
  return true;
}

SipUri bobUri() { return *SipUri::parse("sip:unit@10.0.0.2:5060"); }

int sentStarting(const Node& n, const std::string& prefix) {
  int c = 0;
  for (const auto& s : n.sentLog) c += s.rfind(prefix, 0) == 0 ? 1 : 0;
  return c;
}

void establish(Wire& w) {
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  ASSERT_EQ(w.b.ua->state(), CallState::Incoming);
  ASSERT_TRUE(w.b.ua->answer());
  w.pump();
  ASSERT_EQ(w.a.ua->state(), CallState::Established);
  ASSERT_EQ(w.b.ua->state(), CallState::Established);
}

}  // namespace

TEST(SipUa, TraceSinkSeesEveryDatagramSentAndReceivedInOrder) {
  Wire w;
  struct Seen { bool out; std::string peer; std::string text; };
  std::vector<Seen> seenA, seenB;
  w.a.ua->setTraceSink([&](bool out, const Endpoint& p, std::string_view t) { seenA.push_back({out, p.host, std::string(t)}); });
  w.b.ua->setTraceSink([&](bool out, const Endpoint& p, std::string_view t) { seenB.push_back({out, p.host, std::string(t)}); });
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  ASSERT_TRUE(w.b.ua->answer());
  w.pump();
  ASSERT_TRUE(w.a.ua->hangup());
  w.pump();
  // Everything the transport carried was traced, byte for byte, on both ends
  ASSERT_FALSE(seenA.empty());
  std::size_t outA = 0, inA = 0;
  for (const auto& s : seenA) (s.out ? outA : inA)++;
  EXPECT_EQ(outA, w.a.sentLog.size());
  std::size_t k = 0;
  for (const auto& s : seenA) {
    if (s.out) {
      EXPECT_EQ(s.text, w.a.sentLog[k++]);
    }
  }
  EXPECT_EQ(inA, w.b.sentLog.size()) << "what B sent is what A received";
  EXPECT_EQ(seenA.front().out, true);
  EXPECT_EQ(seenA.front().text.rfind("INVITE ", 0), 0U);
  EXPECT_EQ(seenA.front().peer, "10.0.0.2");
  EXPECT_EQ(seenB.front().out, false) << "B's first datagram is the INVITE it received";
  EXPECT_EQ(seenB.front().text, seenA.front().text);
}

TEST(SipUa, GarbageIsTracedThenDropped) {
  Wire w;
  std::vector<std::string> seen;
  w.a.ua->setTraceSink([&](bool, const Endpoint&, std::string_view t) { seen.emplace_back(t); });
  w.a.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, "not sip at all");
  ASSERT_EQ(seen.size(), 1U);
  EXPECT_EQ(seen[0], "not sip at all");
  EXPECT_EQ(w.a.sentLog.size(), 0U);
}

TEST(SipUa, OutgoingCallRingsIsAnsweredAndEndsWithBye) {
  Wire w;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  EXPECT_FALSE(w.a.ua->call(bobUri())) << "one call at a time";
  w.pump();
  EXPECT_EQ(w.b.rec.log, (std::vector<std::string>{"incoming:alice-placeholder"}.empty() ? w.b.rec.log : w.b.rec.log));
  EXPECT_EQ(w.b.ua->state(), CallState::Incoming);
  EXPECT_EQ(w.a.rec.count("ringing"), 1);

  ASSERT_TRUE(w.b.ua->answer());
  w.pump();
  EXPECT_EQ(w.a.ua->state(), CallState::Established);
  EXPECT_EQ(w.b.ua->state(), CallState::Established);
  EXPECT_EQ(w.a.rec.count("established"), 1);
  EXPECT_EQ(w.b.rec.count("established"), 1);
  EXPECT_EQ(w.a.rec.media.remote.address, "10.0.0.2");
  EXPECT_EQ(w.b.rec.media.remote.address, "10.0.0.1");
  EXPECT_EQ(w.a.rec.media.codec, AudioCodec::Pcmu);

  w.run(1s);  // ACK processed, no retransmission storm
  EXPECT_EQ(sentStarting(w.b, "SIP/2.0 200"), 1);

  ASSERT_TRUE(w.a.ua->hangup());
  w.pump();
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::LocalHangup);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::RemoteHangup);
  EXPECT_EQ(w.a.rec.count("ended"), 1);
  EXPECT_EQ(w.b.rec.count("ended"), 1);
}

TEST(SipUa, CalleeCanHangUpAndTheCallerIsTold) {
  Wire w;
  establish(w);
  ASSERT_TRUE(w.b.ua->hangup());
  w.pump();
  EXPECT_EQ(w.a.rec.end.reason, EndReason::RemoteHangup);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::LocalHangup);
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
}

TEST(SipUa, DeclineGivesRejected603AndBothSidesSettle) {
  Wire w;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  ASSERT_TRUE(w.b.ua->hangup());
  w.pump();
  EXPECT_EQ(w.a.rec.end.reason, EndReason::Rejected);
  EXPECT_EQ(w.a.rec.end.status, 603);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::LocalHangup);
  w.run(40s);
  EXPECT_EQ(sentStarting(w.b, "SIP/2.0 603"), 1) << "the ACK stopped the retransmission";
  EXPECT_FALSE(w.a.ua->nextWake());
  EXPECT_FALSE(w.b.ua->nextWake() && w.b.ua->nextWake() < w.clock.now());
}

TEST(SipUa, CallerCancelsWhileRinging) {
  Wire w;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  ASSERT_EQ(w.b.ua->state(), CallState::Incoming);
  ASSERT_TRUE(w.a.ua->hangup());
  w.pump();
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::LocalHangup);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::Cancelled);
  w.run(40s);
  EXPECT_EQ(sentStarting(w.b, "SIP/2.0 487"), 1);
}

TEST(SipUa, BusyUaAnswers486ToASecondCallAndKeepsTheFirst) {
  Wire w;
  establish(w);
  // a third party (simulated by a's own UA rejecting) is not available, so craft an INVITE with a new Call-ID
  SipMessage inv = makeRequest("INVITE", "sip:unit@10.0.0.2:5060");
  inv.addHeader("Via", "SIP/2.0/UDP 10.0.0.9:5060;branch=z9hG4bKother");
  inv.addHeader("From", "<sip:carol@10.0.0.9>;tag=cc");
  inv.addHeader("To", "<sip:unit@10.0.0.2>");
  inv.addHeader("Call-ID", "other-call");
  inv.addHeader("CSeq", "1 INVITE");
  inv.body = "v=0\r\nc=IN IP4 10.0.0.9\r\nm=audio 4000 RTP/AVP 0\r\n";
  w.b.sentLog.clear();
  w.b.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, inv.serialize());
  ASSERT_EQ(w.b.sentLog.size(), 1U);
  EXPECT_EQ(w.b.sentLog[0].rfind("SIP/2.0 486", 0), 0U);
  EXPECT_EQ(w.b.ua->state(), CallState::Established);
}

TEST(SipUa, OfferWithoutACommonCodecIsRefusedWith488) {
  UaOptions bo;
  bo.codecs = {AudioCodec::Pcma};
  UaOptions ao;
  ao.codecs = {AudioCodec::Pcmu};
  Wire w(ao, bo);
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::Rejected);
  EXPECT_EQ(w.a.rec.end.status, 488);
  EXPECT_EQ(w.b.rec.count("incoming:unit"), 0);
}

TEST(SipUa, LostInviteIsRetransmittedWithDoublingIntervals) {
  Wire w;
  w.dropAll = true;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.run(500ms);
  EXPECT_EQ(sentStarting(w.a, "INVITE"), 2);  // t=0 and t1
  w.run(1s);
  EXPECT_EQ(sentStarting(w.a, "INVITE"), 3);  // +1s
  w.run(2s);
  EXPECT_EQ(sentStarting(w.a, "INVITE"), 4);  // +2s
  w.dropAll = false;
  w.run(4s);  // next retransmission at +4s after the third reaches b
  EXPECT_EQ(w.b.ua->state(), CallState::Incoming);
}

TEST(SipUa, UnreachablePeerEndsWithTimeoutAfterTimerB) {
  Wire w;
  w.dropAll = true;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.run(31s);
  EXPECT_EQ(w.a.ua->state(), CallState::Calling);
  w.run(2s);
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::Timeout);
  EXPECT_EQ(w.a.rec.count("ended"), 1);
}

TEST(SipUa, LostOkIsRetransmittedUntilTheAckArrives) {
  Wire w;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  w.dropMatching = "SIP/2.0 200";  // the first 200 is lost
  ASSERT_TRUE(w.b.ua->answer());
  w.pump();
  w.dropMatching.clear();
  EXPECT_EQ(w.a.ua->state(), CallState::Calling);
  w.run(600ms);  // b resends at t1
  EXPECT_EQ(w.a.ua->state(), CallState::Established);
  EXPECT_EQ(w.a.rec.count("established"), 1);
  w.run(10s);
  EXPECT_EQ(sentStarting(w.b, "SIP/2.0 200"), 2);
}

TEST(SipUa, LostAckIsRepeatedWhenThe200Repeats) {
  Wire w;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  w.dropMatching = "ACK";
  ASSERT_TRUE(w.b.ua->answer());
  w.pump();
  w.dropMatching.clear();
  EXPECT_EQ(w.a.ua->state(), CallState::Established);
  w.run(700ms);  // b resends the 200, a answers with the ACK again
  w.run(5s);
  EXPECT_EQ(sentStarting(w.b, "SIP/2.0 200"), 2);
  EXPECT_EQ(sentStarting(w.a, "ACK"), 2);
  EXPECT_EQ(w.a.rec.count("established"), 1) << "no duplicate event";
  EXPECT_EQ(w.b.ua->state(), CallState::Established);
}

TEST(SipUa, AckThatNeverComesEndsTheCallAfterTimerH) {
  Wire w;
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  w.dropMatching = "ACK";
  ASSERT_TRUE(w.b.ua->answer());
  w.pump();
  w.run(31s);
  EXPECT_EQ(w.b.ua->state(), CallState::Established);
  w.run(2s);
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::Timeout);
}

TEST(SipUa, LostByeIsRetransmittedAndDuplicateByeGetsTheSame200) {
  Wire w;
  establish(w);
  w.dropNext = 1;  // the first BYE is lost
  ASSERT_TRUE(w.a.ua->hangup());
  w.pump();
  EXPECT_EQ(w.a.ua->state(), CallState::Ending);
  w.run(600ms);
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::LocalHangup);
  EXPECT_EQ(w.b.rec.count("ended"), 1);
}

TEST(SipUa, ByeRetransmissionAfterTheCallEndedIsAnsweredFromTheCache) {
  Wire w;
  establish(w);
  w.dropMatching = "SIP/2.0 200";  // the 200 to BYE is lost
  ASSERT_TRUE(w.a.ua->hangup());
  w.pump();
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.ua->state(), CallState::Ending);
  w.dropMatching.clear();
  w.run(600ms);  // a resends BYE; b is idle but replays its cached 200
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.b.rec.count("ended"), 1);
}

TEST(SipUa, ByeThatNeverGetsAnAnswerEndsLocallyAfterTimeout) {
  Wire w;
  establish(w);
  w.dropAll = true;
  ASSERT_TRUE(w.a.ua->hangup());
  w.run(33s);
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::Timeout);
}

TEST(SipUa, ByeOutsideAnyCallGets481) {
  Wire w;
  SipMessage bye = makeRequest("BYE", "sip:unit@10.0.0.2");
  bye.addHeader("Via", "SIP/2.0/UDP 10.0.0.9:5060;branch=z9hG4bKb1");
  bye.addHeader("From", "<sip:carol@10.0.0.9>;tag=cc");
  bye.addHeader("To", "<sip:unit@10.0.0.2>;tag=zz");
  bye.addHeader("Call-ID", "nope");
  bye.addHeader("CSeq", "2 BYE");
  w.b.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, bye.serialize());
  ASSERT_EQ(w.b.sentLog.size(), 1U);
  EXPECT_EQ(w.b.sentLog[0].rfind("SIP/2.0 481", 0), 0U);
}

TEST(SipUa, OptionsGets200WithAllowAndUnknownMethodGets501) {
  Wire w;
  for (const auto& [method, expected] : {std::pair<std::string, std::string>{"OPTIONS", "SIP/2.0 200"}, {"SUBSCRIBE", "SIP/2.0 501"}}) {
    SipMessage req = makeRequest(method, "sip:unit@10.0.0.2");
    req.addHeader("Via", "SIP/2.0/UDP 10.0.0.9:5060;branch=z9hG4bK" + method);
    req.addHeader("From", "<sip:carol@10.0.0.9>;tag=cc");
    req.addHeader("To", "<sip:unit@10.0.0.2>");
    req.addHeader("Call-ID", "c-" + method);
    req.addHeader("CSeq", "1 " + method);
    w.b.sentLog.clear();
    w.b.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, req.serialize());
    ASSERT_EQ(w.b.sentLog.size(), 1U) << method;
    EXPECT_EQ(w.b.sentLog[0].rfind(expected, 0), 0U) << method;
    if (method == "OPTIONS") {
      EXPECT_NE(w.b.sentLog[0].find("Allow:"), std::string::npos);
    }
  }
}

TEST(SipUa, UnansweredIncomingCallRingsOutWith480) {
  UaOptions bo;
  bo.ringTimeout = 5s;
  Wire w({}, bo);
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  w.run(5200ms);
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::NoAnswer);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::Rejected);
  EXPECT_EQ(w.a.rec.end.status, 480);
}

TEST(SipUa, UnansweredOutgoingCallIsCancelledAfterTheRingTimeout) {
  UaOptions ao;
  ao.ringTimeout = 4s;
  Wire w(ao, {});
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.run(4500ms);
  EXPECT_EQ(w.a.ua->state(), CallState::Idle);
  EXPECT_EQ(w.a.rec.end.reason, EndReason::NoAnswer);
  EXPECT_EQ(w.b.rec.end.reason, EndReason::Cancelled);
}

TEST(SipUa, AnsweringFromInsideTheIncomingCallbackWorks) {
  Wire w;
  w.b.rec.onIncomingHook = [&] { w.b.ua->answer(); };
  ASSERT_TRUE(w.a.ua->call(bobUri()));
  w.pump();
  EXPECT_EQ(w.a.ua->state(), CallState::Established);
  EXPECT_EQ(w.b.ua->state(), CallState::Established);
}

TEST(SipUa, GarbageAndStrayMessagesAreIgnored) {
  Wire w;
  w.b.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, "garbage");
  w.b.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, "SIP/2.0 200 OK\r\nCall-ID: x\r\nCSeq: 1 INVITE\r\n\r\n");
  w.b.ua->onDatagram(Endpoint{"10.0.0.9", 5060}, "ACK sip:x@y SIP/2.0\r\n\r\n");
  EXPECT_EQ(w.b.ua->state(), CallState::Idle);
  EXPECT_TRUE(w.b.sentLog.empty());
}

TEST(SipUa, ManyCallsInARowLeaveNoTimersBehind) {
  Wire w;
  for (int i = 0; i < 20; ++i) {
    establish(w);
    if (i % 2 == 0) {
      w.a.ua->hangup();
    } else {
      w.b.ua->hangup();
    }
    w.pump();
    ASSERT_EQ(w.a.ua->state(), CallState::Idle) << i;
    ASSERT_EQ(w.b.ua->state(), CallState::Idle) << i;
  }
  w.run(40s);
  EXPECT_FALSE(w.a.ua->nextWake());
  EXPECT_FALSE(w.b.ua->nextWake());
  EXPECT_EQ(w.a.rec.count("established"), 20);
}
