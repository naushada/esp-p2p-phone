#include "control/line_protocol.h"

#include <charconv>
#include <vector>

#include "hal/line_channel.h"

namespace phone::control {

namespace {

std::string join(std::initializer_list<std::string_view> parts) {
  std::string out;
  for (auto p : parts) {
    if (!out.empty()) out.push_back(' ');
    out.append(p);
  }
  return out;
}

// Splits on single spaces; empty tokens (double, leading or trailing spaces) make it invalid.
bool split(std::string_view line, std::vector<std::string_view>& out, std::size_t maxTokens) {
  std::size_t pos = 0;
  while (true) {
    if (out.size() + 1 == maxTokens) {  // last token takes the rest of the line (free text)
      std::string_view rest = line.substr(pos);
      if (rest.empty()) return false;
      out.push_back(rest);
      return true;
    }
    auto sp = line.find(' ', pos);
    std::string_view tok = line.substr(pos, sp == std::string_view::npos ? sp : sp - pos);
    if (tok.empty()) return false;
    out.push_back(tok);
    if (sp == std::string_view::npos) return true;
    pos = sp + 1;
  }
}

bool parsePct(std::string_view s, int& out) {
  int v = 0;
  auto r = std::from_chars(s.data(), s.data() + s.size(), v);
  if (r.ec != std::errc() || r.ptr != s.data() + s.size() || v < 0 || v > 100) return false;
  out = v;
  return true;
}

bool validLine(std::string_view line) {
  return !line.empty() && line.size() <= hal::kMaxLineBytes && line.find_first_of("\r\n") == std::string_view::npos;
}

ParsedCommand fail(const char* text) {
  ParsedCommand p;
  p.error = text;
  return p;
}

ParsedCommand ok(Command c) {
  ParsedCommand p;
  p.command = std::move(c);
  return p;
}

}  // namespace

const char* linkStateName(LinkState state) {
  switch (state) {
    case LinkState::Searching: return "searching";
    case LinkState::Leader: return "leader";
    case LinkState::Connected: return "connected";
  }
  return "searching";
}

const char* commandWord(CommandType type) {
  switch (type) {
    case CommandType::Call: return "CALL";
    case CommandType::Hangup: return "HANGUP";
    case CommandType::Answer: return "ANSWER";
    case CommandType::Decline: return "DECLINE";
    case CommandType::VolumeUp: return "VOLUME UP";
    case CommandType::VolumeDown: return "VOLUME DOWN";
    case CommandType::VolumeSet: return "VOLUME";
    case CommandType::Quit: return "QUIT";
  }
  return "";
}

ParsedCommand parseCommand(std::string_view line) {
  if (!validLine(line)) return fail("bad line");
  std::vector<std::string_view> t;
  if (!split(line, t, 3)) return fail("bad line");
  const auto word = t[0];
  auto noArgs = [&](CommandType type) -> ParsedCommand {
    if (t.size() != 1) return fail("unexpected argument");
    Command c;
    c.type = type;
    return ok(c);
  };
  if (word == "CALL") {
    if (t.size() != 2 || t[1].find(' ') != std::string_view::npos) return fail("usage: CALL <sip-uri or ->");
    Command c;
    c.type = CommandType::Call;
    c.target = std::string(t[1]);
    return ok(c);
  }
  if (word == "HANGUP") return noArgs(CommandType::Hangup);
  if (word == "ANSWER") return noArgs(CommandType::Answer);
  if (word == "DECLINE") return noArgs(CommandType::Decline);
  if (word == "QUIT") return noArgs(CommandType::Quit);
  if (word == "VOLUME") {
    static const char* const usage = "usage: VOLUME UP|DOWN|<ring|call> <percent>";
    Command c;
    if (t.size() == 2 && (t[1] == "UP" || t[1] == "DOWN")) {
      c.type = t[1] == "UP" ? CommandType::VolumeUp : CommandType::VolumeDown;
      return ok(c);
    }
    if (t.size() == 3 && (t[1] == "ring" || t[1] == "call") && parsePct(t[2], c.pct)) {
      c.type = CommandType::VolumeSet;
      c.mode = t[1] == "ring" ? media::VolumeMode::Ring : media::VolumeMode::Call;
      return ok(c);
    }
    return fail(usage);
  }
  return fail("unknown command");
}

std::string formatHello() { return "HELLO " + std::to_string(kProtocolVersion); }
std::string formatLink(LinkState state, int peers) {
  return join({"LINK", linkStateName(state), std::to_string(peers)});
}
std::string formatRinging() { return "RINGING"; }
std::string formatIncoming(const std::string& uri, const std::string& name) {
  return name.empty() ? join({"INCOMING", uri}) : join({"INCOMING", uri, name});
}
std::string formatConnected() { return "CONNECTED"; }
std::string formatEnded(const std::string& reason) { return join({"ENDED", reason}); }
std::string formatVolume(media::VolumeMode mode, int pct) {
  return join({"VOLUME", mode == media::VolumeMode::Ring ? "ring" : "call", std::to_string(pct)});
}
std::string formatError(const std::string& text) { return join({"ERROR", text}); }
std::string formatPeers(const std::vector<PeerChoice>& choices) {
  std::string out = "PEERS";
  for (const auto& c : choices) {
    if (c.label.empty() || c.uri.empty()) continue;
    const std::size_t add = 1 + c.label.size() + 1 + c.uri.size();
    if (out.size() + add > hal::kMaxLineBytes) break;
    out.push_back(' ');
    out.append(c.label).push_back('=');
    out.append(c.uri);
  }
  return out;
}
std::string formatCall(const std::string& target) { return join({"CALL", target}); }

Event parseEvent(std::string_view line) {
  Event e;
  if (!validLine(line)) return e;
  std::vector<std::string_view> t;
  if (line.find(' ') == std::string_view::npos) {
    t.push_back(line);
  } else if (!split(line, t, 3)) {
    return e;
  }
  const auto word = t[0];
  if (word == "PEERS") {
    e.type = EventType::Peers;
    std::string_view rest = line.substr(5);
    while (!rest.empty()) {
      if (rest.front() == ' ') {
        rest.remove_prefix(1);
        continue;
      }
      const auto sp = rest.find(' ');
      const auto tok = rest.substr(0, sp);
      rest = sp == std::string_view::npos ? std::string_view() : rest.substr(sp + 1);
      const auto eq = tok.find('=');
      if (eq == std::string_view::npos || eq == 0 || eq + 1 == tok.size()) continue;  // malformed: skip it
      e.choices.push_back({std::string(tok.substr(0, eq)), std::string(tok.substr(eq + 1))});
    }
    return e;
  }
  auto toInt = [](std::string_view s, int& v) {
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  if (word == "HELLO" && t.size() >= 2) {
    // t[1] may carry trailing words (additive changes): take the number up to the next space
    auto num = t[1].substr(0, t[1].find(' '));
    if (toInt(num, e.version)) e.type = EventType::Hello;
  } else if (word == "LINK" && t.size() >= 3) {
    int peers = 0;
    auto cnt = t[2].substr(0, t[2].find(' '));
    if (!toInt(cnt, peers)) return e;
    if (t[1] == "searching") e.link = LinkState::Searching;
    else if (t[1] == "leader") e.link = LinkState::Leader;
    else if (t[1] == "connected") e.link = LinkState::Connected;
    else return e;
    e.peers = peers;
    e.type = EventType::Link;
  } else if (word == "RINGING") {
    e.type = EventType::Ringing;
  } else if (word == "CONNECTED") {
    e.type = EventType::Connected;
  } else if (word == "INCOMING" && t.size() >= 2) {
    e.type = EventType::Incoming;
    e.uri = std::string(t[1]);
    if (t.size() >= 3) e.name = std::string(t[2]);
  } else if (word == "ENDED" && t.size() >= 2) {
    e.type = EventType::Ended;
    e.text = std::string(line.substr(6));
  } else if (word == "ERROR" && t.size() >= 2) {
    e.type = EventType::Error;
    e.text = std::string(line.substr(6));
  } else if (word == "VOLUME" && t.size() >= 3) {
    auto pctTok = t[2].substr(0, t[2].find(' '));
    int pct = 0;
    if (!parsePct(pctTok, pct)) return e;
    if (t[1] == "ring") e.mode = media::VolumeMode::Ring;
    else if (t[1] == "call") e.mode = media::VolumeMode::Call;
    else return e;
    e.pct = pct;
    e.type = EventType::Volume;
  }
  return e;
}

}  // namespace phone::control
