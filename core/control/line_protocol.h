// ---------------------------------------------------------------------------
// File:        core/control/line_protocol.h
// Created:     2026-12-14
// Description: Text line protocol between the core and the UI (DESIGN 9b):
//              parse UI commands, format core events, and parse events on the
//              UI side. Pure functions, no I/O. Protocol version 1; changes
//              within a version are additive only.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "media/volume.h"

namespace phone::control {

constexpr int kProtocolVersion = 1;

enum class CommandType { Call, Hangup, Answer, Decline, VolumeUp, VolumeDown, VolumeSet, Quit };

struct Command {
  CommandType type{CommandType::Hangup};
  std::string target;  // Call: a sip: URI, or "-" for the default peer
  media::VolumeMode mode{media::VolumeMode::Ring};  // VolumeSet
  int pct{0};                                       // VolumeSet
};

struct ParsedCommand {
  std::optional<Command> command;
  std::string error;  // set when command is empty
};

ParsedCommand parseCommand(std::string_view line);

enum class LinkState { Searching, Leader, Connected };
const char* linkStateName(LinkState state);

enum class EventType { Hello, Link, Ringing, Incoming, Connected, Ended, Volume, Error, Peers, Unknown };

// One unit the picker can offer: what to show, and what to dial ("CALL <uri>").
struct PeerChoice {
  std::string label;  // the unit's name, or its host name; no spaces
  std::string uri;    // a sip: URI without spaces
};

struct Event {
  EventType type{EventType::Unknown};
  int version{0};                                   // Hello
  LinkState link{LinkState::Searching};             // Link
  int peers{0};                                     // Link
  std::string uri;                                  // Incoming
  std::string name;                                 // Incoming (may be empty)
  std::string text;                                 // Ended reason, Error text
  media::VolumeMode mode{media::VolumeMode::Ring};  // Volume
  int pct{0};                                       // Volume
  std::vector<PeerChoice> choices;                  // Peers (the whole list; empty means none)
};

std::string formatHello();
std::string formatLink(LinkState state, int peers);
std::string formatRinging();
std::string formatIncoming(const std::string& uri, const std::string& name);
std::string formatConnected();
std::string formatEnded(const std::string& reason);
std::string formatVolume(media::VolumeMode mode, int pct);
std::string formatError(const std::string& text);
// "PEERS label=uri label=uri ..." (additive in version 1). Entries that would push the line past the
// channel limit are dropped, so the line is always valid.
std::string formatPeers(const std::vector<PeerChoice>& choices);

// Unknown or malformed lines come back as EventType::Unknown (the UI ignores them).
Event parseEvent(std::string_view line);

// Command lines for the UI side to send.
std::string formatCall(const std::string& target);
const char* commandWord(CommandType type);

}  // namespace phone::control
