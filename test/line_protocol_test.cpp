#include <gtest/gtest.h>

#include "control/line_protocol.h"

using namespace phone::control;
using phone::media::VolumeMode;

TEST(LineProtocol, ParsesEveryCommand) {
  EXPECT_EQ(parseCommand("CALL sip:unit@10.0.0.1:5060").command->type, CommandType::Call);
  EXPECT_EQ(parseCommand("CALL sip:unit@10.0.0.1:5060").command->target, "sip:unit@10.0.0.1:5060");
  EXPECT_EQ(parseCommand("CALL -").command->target, "-");
  EXPECT_EQ(parseCommand("HANGUP").command->type, CommandType::Hangup);
  EXPECT_EQ(parseCommand("ANSWER").command->type, CommandType::Answer);
  EXPECT_EQ(parseCommand("DECLINE").command->type, CommandType::Decline);
  EXPECT_EQ(parseCommand("QUIT").command->type, CommandType::Quit);
  EXPECT_EQ(parseCommand("VOLUME UP").command->type, CommandType::VolumeUp);
  EXPECT_EQ(parseCommand("VOLUME DOWN").command->type, CommandType::VolumeDown);
  auto set = parseCommand("VOLUME call 35");
  ASSERT_TRUE(set.command);
  EXPECT_EQ(set.command->type, CommandType::VolumeSet);
  EXPECT_EQ(set.command->mode, VolumeMode::Call);
  EXPECT_EQ(set.command->pct, 35);
}

TEST(LineProtocol, RejectsMalformedCommands) {
  for (const char* bad : {"", " ", "CALL", "CALL a b", "CALL  x", "CALL x ", " HANGUP", "HANGUP now", "hangup",
                          "VOLUME", "VOLUME LOUD", "VOLUME ring", "VOLUME ring 101", "VOLUME ring -1",
                          "VOLUME ring 5x", "VOLUME mic 5", "HANGUP\r", "FLY"}) {
    auto p = parseCommand(bad);
    EXPECT_FALSE(p.command) << bad;
    EXPECT_FALSE(p.error.empty()) << bad;
  }
  EXPECT_EQ(parseCommand("FLY").error, "unknown command");
}

TEST(LineProtocol, RejectsOverlongLines) {
  const std::string longUri = "CALL sip:" + std::string(600, 'a');
  EXPECT_FALSE(parseCommand(longUri).command);
  EXPECT_TRUE(parseCommand("CALL sip:" + std::string(400, 'a')).command);
}

TEST(LineProtocol, EventsRoundTrip) {
  auto h = parseEvent(formatHello());
  EXPECT_EQ(h.type, EventType::Hello);
  EXPECT_EQ(h.version, kProtocolVersion);

  auto l = parseEvent(formatLink(LinkState::Connected, 2));
  EXPECT_EQ(l.type, EventType::Link);
  EXPECT_EQ(l.link, LinkState::Connected);
  EXPECT_EQ(l.peers, 2);

  EXPECT_EQ(parseEvent(formatRinging()).type, EventType::Ringing);
  EXPECT_EQ(parseEvent(formatConnected()).type, EventType::Connected);

  auto i = parseEvent(formatIncoming("sip:unit@10.0.0.2", "Alice"));
  EXPECT_EQ(i.type, EventType::Incoming);
  EXPECT_EQ(i.uri, "sip:unit@10.0.0.2");
  EXPECT_EQ(i.name, "Alice");
  EXPECT_EQ(parseEvent(formatIncoming("sip:unit@10.0.0.2", "")).name, "");

  auto e = parseEvent(formatEnded("peer hung up"));
  EXPECT_EQ(e.type, EventType::Ended);
  EXPECT_EQ(e.text, "peer hung up");

  auto v = parseEvent(formatVolume(VolumeMode::Call, 40));
  EXPECT_EQ(v.type, EventType::Volume);
  EXPECT_EQ(v.mode, VolumeMode::Call);
  EXPECT_EQ(v.pct, 40);

  auto er = parseEvent(formatError("no peer"));
  EXPECT_EQ(er.type, EventType::Error);
  EXPECT_EQ(er.text, "no peer");
}

TEST(LineProtocol, NewerCoreAddsTrailingWordsWithoutBreakingAnOldUi) {
  // Additive-only rule: trailing words on known events are ignored.
  EXPECT_EQ(parseEvent("HELLO 1 extra").version, 1);
  EXPECT_EQ(parseEvent("LINK leader 0 more").type, EventType::Link);
  EXPECT_EQ(parseEvent("VOLUME call 50 note").pct, 50);
  // New events are ignored, not errors.
  EXPECT_EQ(parseEvent("BATTERY 80").type, EventType::Unknown);
  EXPECT_EQ(parseEvent("").type, EventType::Unknown);
  EXPECT_EQ(parseEvent("LINK sideways 1").type, EventType::Unknown);
}

TEST(LineProtocol, NewerUiVersionNumberIsVisibleToTheUi) {
  EXPECT_EQ(parseEvent("HELLO 2").version, 2);  // a UI that supports only 1 shows "update firmware"
}

TEST(LineProtocol, PeersRoundTripsTheWholeList) {
  const std::vector<PeerChoice> in{{"kitchen", "sip:kitchen@10.0.0.2:5060"}, {"phone-00000b", "sip:10.0.0.3:5060"}};
  const auto line = formatPeers(in);
  EXPECT_EQ(line, "PEERS kitchen=sip:kitchen@10.0.0.2:5060 phone-00000b=sip:10.0.0.3:5060");
  const auto e = parseEvent(line);
  ASSERT_EQ(e.type, EventType::Peers);
  ASSERT_EQ(e.choices.size(), 2u);
  EXPECT_EQ(e.choices[0].label, "kitchen");
  EXPECT_EQ(e.choices[1].uri, "sip:10.0.0.3:5060");
}

TEST(LineProtocol, EmptyPeersListIsAValidEvent) {
  EXPECT_EQ(formatPeers({}), "PEERS");
  const auto e = parseEvent("PEERS");
  EXPECT_EQ(e.type, EventType::Peers);
  EXPECT_TRUE(e.choices.empty());
}

TEST(LineProtocol, PeersSkipsMalformedEntriesAndKeepsTheRest) {
  const auto e = parseEvent("PEERS bad =sip:x nouri= ok=sip:y@1.2.3.4:5060  also=sip:z");
  ASSERT_EQ(e.type, EventType::Peers);
  ASSERT_EQ(e.choices.size(), 2u);
  EXPECT_EQ(e.choices[0].label, "ok");
  EXPECT_EQ(e.choices[1].label, "also");
}

TEST(LineProtocol, PeersLineNeverExceedsTheChannelLimit) {
  std::vector<PeerChoice> many;
  for (int i = 0; i < 100; ++i) many.push_back({"unit" + std::to_string(i), "sip:unit" + std::to_string(i) + "@10.0.0.9:5060"});
  const auto line = formatPeers(many);
  EXPECT_LE(line.size(), 512u);
  const auto e = parseEvent(line);
  ASSERT_EQ(e.type, EventType::Peers);
  EXPECT_GT(e.choices.size(), 5u);
  EXPECT_EQ(e.choices.front().label, "unit0");  // the front of the list is what survives
}
