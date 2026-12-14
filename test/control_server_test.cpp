#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "call/call_manager.h"
#include "control/control_server.h"
#include "hal/fakes/fake_audio.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_datagram.h"
#include "hal/fakes/fake_line_channel.h"

using namespace phone;
using namespace std::chrono_literals;

namespace {

struct Tx final : sip::SipTransport {
  hal::DatagramSocket* sock{nullptr};
  bool send(const sip::Endpoint& to, std::string_view d) override {
    return sock->sendTo(to.host, to.port, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(d.data()), d.size()));
  }
};

struct Unit {
  std::unique_ptr<hal::DatagramSocket> sipSock, rtpSock;
  hal::FakeAudio audio;
  Tx tx;
  std::unique_ptr<sip::UserAgent> ua;
  std::unique_ptr<call::CallManager> mgr;
  hal::FakeLinePair lines;
  std::unique_ptr<control::ControlServer> server;
  std::vector<std::string> fromCore;  // what the UI end received
};

struct World {
  hal::FakeClock clock;
  hal::FakeDatagramHub hub;
  Unit a, b;
  bool quit{false};

  World() {
    setup(a, "10.0.0.1", 1);
    setup(b, "10.0.0.2", 2);
  }
  void setup(Unit& u, const std::string& host, std::uint64_t seed) {
    u.sipSock = hub.bind(host, 5060);
    u.rtpSock = hub.bind(host, 16384);
    u.tx.sock = u.sipSock.get();
    sip::UaOptions o;
    o.localHost = host;
    o.seed = seed;
    u.ua = std::make_unique<sip::UserAgent>(o, u.tx, clock);
    call::CallManagerOptions mo;
    mo.ssrcSeed = static_cast<std::uint32_t>(seed);
    u.mgr = std::make_unique<call::CallManager>(*u.ua, u.audio, *u.sipSock, *u.rtpSock, clock, mo);
    control::ControlOptions co;
    const std::string peer = host == "10.0.0.1" ? "sip:unit@10.0.0.2:5060" : "sip:unit@10.0.0.1:5060";
    co.defaultPeer = [peer] { return sip::SipUri::parse(peer); };
    co.onQuit = [this] { quit = true; };
    u.server = std::make_unique<control::ControlServer>(*u.ua, *u.mgr, u.lines.core(), co);
    Unit* up = &u;
    u.lines.ui().setHandler([up](const std::string& l) { up->fromCore.push_back(l); });
  }
  void run(std::chrono::milliseconds d) {
    for (std::chrono::milliseconds t{0}; t < d; t += 5ms) {
      clock.advance(5ms);
      for (Unit* u : {&a, &b}) {
        u->ua->tick();
        u->mgr->tick();
        u->lines.pump();
      }
      hub.pump();
    }
  }
  static void send(Unit& u, const std::string& line) { u.lines.ui().send(line); }
};

bool has(const std::vector<std::string>& v, const std::string& s) {
  for (const auto& x : v) {
    if (x == s) return true;
  }
  return false;
}

}  // namespace

TEST(ControlServer, SendsHelloFirstWhenAttached) {
  World w;
  w.run(10ms);
  ASSERT_FALSE(w.a.fromCore.empty());
  EXPECT_EQ(w.a.fromCore.front(), "HELLO 1");
}

TEST(ControlServer, LinkIsSentOnlyWhenItChanges) {
  World w;
  w.a.server->setLink(control::LinkState::Leader, 0);
  w.a.server->setLink(control::LinkState::Leader, 0);
  w.a.server->setLink(control::LinkState::Connected, 1);
  w.run(10ms);
  EXPECT_EQ((std::vector<std::string>{"HELLO 1", "LINK leader 0", "LINK connected 1"}), w.a.fromCore);
}

TEST(ControlServer, CallAnswerAndHangupWalkThroughTheEvents) {
  World w;
  World::send(w.a, "CALL -");
  w.run(300ms);
  EXPECT_TRUE(has(w.a.fromCore, "RINGING"));
  ASSERT_TRUE(has(w.b.fromCore, "INCOMING sip:unit@10.0.0.1:5060"));
  World::send(w.b, "ANSWER");
  w.run(300ms);
  EXPECT_TRUE(has(w.a.fromCore, "CONNECTED"));
  EXPECT_TRUE(has(w.b.fromCore, "CONNECTED"));
  World::send(w.a, "HANGUP");
  w.run(300ms);
  EXPECT_TRUE(has(w.a.fromCore, "ENDED finished"));
  EXPECT_TRUE(has(w.b.fromCore, "ENDED peer hung up"));
}

TEST(ControlServer, DeclineEndsTheCallerSideAsDeclined) {
  World w;
  World::send(w.a, "CALL sip:unit@10.0.0.2:5060");
  w.run(300ms);
  World::send(w.b, "DECLINE");
  w.run(500ms);
  EXPECT_TRUE(has(w.a.fromCore, "ENDED declined"));
  EXPECT_TRUE(has(w.b.fromCore, "ENDED finished"));
}

TEST(ControlServer, CallerGivingUpStopsTheRingingOnTheOtherSide) {
  World w;
  World::send(w.a, "CALL -");
  w.run(300ms);
  World::send(w.a, "HANGUP");
  w.run(500ms);
  EXPECT_TRUE(has(w.b.fromCore, "ENDED cancelled"));
  EXPECT_FALSE(w.b.mgr->ringing());
}

TEST(ControlServer, BadCommandsGetErrorsAndChangeNothing) {
  World w;
  for (const char* line : {"FLY", "CALL", "CALL http://x", "ANSWER", "DECLINE", "HANGUP", "VOLUME LOUD"}) {
    World::send(w.a, line);
  }
  w.run(50ms);
  int errors = 0;
  for (const auto& l : w.a.fromCore) {
    if (l.rfind("ERROR ", 0) == 0) ++errors;
  }
  EXPECT_EQ(errors, 7);
  EXPECT_TRUE(has(w.a.fromCore, "ERROR unknown command"));
  EXPECT_TRUE(has(w.a.fromCore, "ERROR bad uri"));
  EXPECT_TRUE(has(w.a.fromCore, "ERROR no incoming call"));
  EXPECT_TRUE(has(w.a.fromCore, "ERROR no call"));
  EXPECT_EQ(w.a.ua->state(), sip::CallState::Idle);
}

TEST(ControlServer, SecondCallWhileBusyIsRefused) {
  World w;
  World::send(w.a, "CALL -");
  w.run(100ms);
  World::send(w.a, "CALL -");
  w.run(50ms);
  EXPECT_TRUE(has(w.a.fromCore, "ERROR busy"));
}

TEST(ControlServer, CallWithoutAKnownPeerIsAnError) {
  World w;
  control::ControlOptions co;  // no defaultPeer
  hal::FakeLinePair lines;
  std::vector<std::string> got;
  lines.ui().setHandler([&](const std::string& l) { got.push_back(l); });
  control::ControlServer s(*w.a.ua, *w.a.mgr, lines.core(), co);
  lines.ui().send("CALL -");
  lines.pump();
  EXPECT_TRUE(has(got, "ERROR no peer"));
}

TEST(ControlServer, VolumeStepsRingWhileIdleAndCallDuringACall) {
  World w;
  World::send(w.a, "VOLUME UP");
  w.run(20ms);
  EXPECT_TRUE(has(w.a.fromCore, "VOLUME ring 80"));
  World::send(w.a, "CALL -");
  w.run(100ms);
  World::send(w.b, "ANSWER");
  w.run(300ms);
  World::send(w.a, "VOLUME DOWN");
  w.run(20ms);
  EXPECT_TRUE(has(w.a.fromCore, "VOLUME call 60"));
  EXPECT_EQ(w.a.server->volume().ringPct, 80);
  EXPECT_EQ(w.a.server->volume().callPct, 60);
}

TEST(ControlServer, VolumeSetAndClampAtTheEnds) {
  World w;
  World::send(w.a, "VOLUME ring 95");
  World::send(w.a, "VOLUME UP");
  World::send(w.a, "VOLUME UP");
  World::send(w.a, "VOLUME ring 5");
  World::send(w.a, "VOLUME DOWN");
  w.run(20ms);
  EXPECT_TRUE(has(w.a.fromCore, "VOLUME ring 95"));
  EXPECT_TRUE(has(w.a.fromCore, "VOLUME ring 100"));
  EXPECT_TRUE(has(w.a.fromCore, "VOLUME ring 5"));
  EXPECT_TRUE(has(w.a.fromCore, "VOLUME ring 0"));
}

TEST(ControlServer, ClosedChannelEndsTheCall) {
  World w;
  World::send(w.a, "CALL -");
  w.run(100ms);
  World::send(w.b, "ANSWER");
  w.run(300ms);
  ASSERT_EQ(w.a.ua->state(), sip::CallState::Established);
  w.a.lines.ui().close();
  w.run(500ms);
  EXPECT_EQ(w.a.ua->state(), sip::CallState::Idle);
  EXPECT_EQ(w.b.ua->state(), sip::CallState::Idle);
}

TEST(ControlServer, QuitEndsTheCallAndAsksTheOwnerToStop) {
  World w;
  World::send(w.a, "CALL -");
  w.run(100ms);
  World::send(w.b, "ANSWER");
  w.run(300ms);
  World::send(w.a, "QUIT");
  w.run(300ms);
  EXPECT_TRUE(w.quit);
  EXPECT_EQ(w.b.ua->state(), sip::CallState::Idle);
}

TEST(ControlServer, EventsAreChainedToTheOuterListener) {
  World w;
  struct Outer final : sip::UaListener {
    int n{0};
    void onIncoming(const sip::CallInfo&) override { ++n; }
    void onRinging() override { ++n; }
    void onEstablished(const sip::CallInfo&, const sip::MediaInfo&) override { ++n; }
    void onEnded(const sip::EndInfo&) override { ++n; }
  } outer;
  w.b.server->setListener(&outer);
  World::send(w.a, "CALL -");
  w.run(100ms);
  World::send(w.b, "ANSWER");
  w.run(200ms);
  World::send(w.a, "HANGUP");
  w.run(200ms);
  EXPECT_EQ(outer.n, 3);  // incoming, established, ended
}

TEST(ControlServer, NamesAreResolvedBeforeCallingAndUnknownNamesAreRefused) {
  World w;
  hal::FakeLinePair lines;
  std::vector<std::string> got;
  lines.ui().setHandler([&](const std::string& l) { got.push_back(l); });
  std::optional<std::string> known;
  std::vector<std::string> asked;
  control::ControlOptions co;
  co.resolve = [&](const std::string& host) {
    asked.push_back(host);
    return known;
  };
  control::ControlServer s(*w.a.ua, *w.a.mgr, lines.core(), co);
  lines.ui().send("CALL sip:unit@phone-0b.local:5060");
  lines.pump();
  EXPECT_TRUE(has(got, "ERROR unresolved"));
  EXPECT_EQ(w.a.ua->state(), sip::CallState::Idle);
  known = "10.0.0.2";
  lines.ui().send("CALL sip:unit@phone-0b.local:5060");
  lines.pump();
  w.run(300ms);
  EXPECT_TRUE(has(w.b.fromCore, "INCOMING sip:unit@10.0.0.1:5060"));
  // numeric hosts never go through the resolver
  asked.clear();
  lines.ui().send("HANGUP");
  lines.pump();
  w.run(300ms);
  lines.ui().send("CALL sip:unit@10.0.0.2:5060");
  lines.pump();
  EXPECT_TRUE(asked.empty());
}

TEST(ControlServer, EndReasonTextDistinguishesBusyFromDeclined) {
  auto text = [](int status) {
    sip::EndInfo info;
    info.reason = sip::EndReason::Rejected;
    info.status = status;
    return control::endReasonText(info);
  };
  EXPECT_EQ(text(486), "busy");
  EXPECT_EQ(text(600), "busy");
  EXPECT_EQ(text(603), "declined");
  EXPECT_EQ(text(404), "failed");
  EXPECT_EQ(text(500), "failed");
}

TEST(ControlServer, CallingAPhoneThatIsAlreadyInACallEndsAsBusyAndDoesNotDisturbIt) {
  World w;
  // b is busy: it is calling somebody who does not exist (it stays in the Calling state)
  World::send(w.b, "CALL sip:nobody@10.0.0.9:5060");
  w.run(300ms);
  World::send(w.a, "CALL -");
  w.run(1s);
  EXPECT_TRUE(has(w.a.fromCore, "ENDED busy"));
  EXPECT_FALSE(has(w.a.fromCore, "ENDED declined"));
  EXPECT_FALSE(has(w.b.fromCore, "INCOMING"));  // the busy phone is not rung
  EXPECT_FALSE(w.b.mgr->ringing());
}

TEST(ControlServer, PeersAreSentOnlyWhenTheListChanges) {
  World w;
  const std::vector<control::PeerChoice> one{{"kitchen", "sip:kitchen@10.0.0.2:5060"}};
  w.a.server->setPeers(one);
  w.a.server->setPeers(one);
  w.a.server->setPeers({});
  w.run(10ms);
  EXPECT_EQ((std::vector<std::string>{"HELLO 1", "PEERS kitchen=sip:kitchen@10.0.0.2:5060", "PEERS"}), w.a.fromCore);
}

TEST(ControlServer, ChoicesFromMdnsUseTheUnitNameElseTheHostName) {
  mdns::MdnsPeer named;
  named.host = "phone-00000b.local";
  named.ip = "10.0.0.2";
  named.port = 5060;
  named.user = "kitchen";
  mdns::MdnsPeer anonymous;
  anonymous.host = "phone-00000c.local";
  anonymous.ip = "10.0.0.3";
  anonymous.port = 5062;
  mdns::MdnsPeer incomplete;  // no address yet: not offered
  incomplete.host = "phone-00000d.local";
  const auto c = control::choicesFromMdns({named, anonymous, incomplete});
  ASSERT_EQ(c.size(), 2u);
  EXPECT_EQ(c[0].label, "kitchen");
  EXPECT_EQ(c[0].uri, "sip:kitchen@10.0.0.2:5060");
  EXPECT_EQ(c[1].label, "phone-00000c");
  EXPECT_EQ(c[1].uri, "sip:10.0.0.3:5062");
}
