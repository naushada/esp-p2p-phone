#include "control/control_server.h"

#include "hal/net_types.h"

namespace phone::control {

std::string endReasonText(const sip::EndInfo& info) {
  switch (info.reason) {
    case sip::EndReason::LocalHangup: return "finished";
    case sip::EndReason::RemoteHangup: return "peer hung up";
    case sip::EndReason::Cancelled: return "cancelled";
    case sip::EndReason::Rejected:
      // 486 Busy Here / 600 Busy Everywhere: the other phone is in a call. 603: its user pressed decline.
      if (info.status == 486 || info.status == 600) return "busy";
      return info.status == 603 ? "declined" : "failed";
    case sip::EndReason::NoAnswer: return "not answered";
    case sip::EndReason::Timeout:
    case sip::EndReason::Failed: return "failed";
  }
  return "failed";
}

std::vector<PeerChoice> choicesFromMdns(const std::vector<mdns::MdnsPeer>& peers) {
  std::vector<PeerChoice> out;
  for (const auto& p : peers) {
    if (p.ip.empty() || p.port == 0) continue;
    PeerChoice c;
    c.label = p.user;
    if (c.label.empty()) {
      c.label = p.host;
      if (c.label.size() > 6 && c.label.compare(c.label.size() - 6, 6, ".local") == 0) c.label.resize(c.label.size() - 6);
    }
    if (c.label.empty()) continue;
    sip::SipUri u;
    u.user = p.user;
    u.host = p.ip;
    u.port = p.port;
    c.uri = u.toString();
    out.push_back(std::move(c));
  }
  return out;
}

ControlServer::ControlServer(sip::UserAgent& ua, call::CallManager& calls, hal::LineChannel& channel,
                             ControlOptions options)
    : ua_(ua), calls_(calls), channel_(channel), options_(std::move(options)) {
  calls_.setListener(this);
  calls_.setRingVolume(options_.volume.ringPct);
  calls_.setCallVolume(options_.volume.callPct);
  channel_.setHandler([this](const std::string& line) { onLine(line); });
  channel_.setClosedHandler([this] { onClosed(); });
  channel_.send(formatHello());
}

ControlServer::~ControlServer() {
  channel_.setHandler(nullptr);
  channel_.setClosedHandler(nullptr);
  calls_.setListener(nullptr);
}

void ControlServer::setLink(LinkState state, int peers) {
  if (linkSent_ && state == link_ && peers == peers_) return;
  link_ = state;
  peers_ = peers;
  linkSent_ = true;
  channel_.send(formatLink(state, peers));
}

void ControlServer::setPeers(const std::vector<PeerChoice>& choices) {
  auto line = formatPeers(choices);
  if (line == peersSent_) return;
  peersSent_ = line;
  channel_.send(line);
}

void ControlServer::error(const std::string& text) { channel_.send(formatError(text)); }

media::VolumeMode ControlServer::activeMode() const {
  const auto s = ua_.state();
  return (s == sip::CallState::Established || s == sip::CallState::Ending) ? media::VolumeMode::Call
                                                                          : media::VolumeMode::Ring;
}

void ControlServer::changeVolume(media::VolumeMode mode, bool up) {
  const int pct = up ? options_.volume.stepUp(mode) : options_.volume.stepDown(mode);
  if (mode == media::VolumeMode::Call) {
    calls_.setCallVolume(pct);
  } else {
    calls_.setRingVolume(pct);
  }
  channel_.send(formatVolume(mode, pct));
}

void ControlServer::onLine(const std::string& line) {
  auto parsed = parseCommand(line);
  if (!parsed.command) {
    error(parsed.error);
    return;
  }
  handle(*parsed.command);
}

void ControlServer::handle(const Command& c) {
  const auto state = ua_.state();
  switch (c.type) {
    case CommandType::Call: {
      if (state != sip::CallState::Idle) {
        error("busy");
        return;
      }
      std::optional<sip::SipUri> uri;
      if (c.target == "-") {
        if (options_.defaultPeer) uri = options_.defaultPeer();
        if (!uri) {
          error("no peer");
          return;
        }
      } else {
        uri = sip::SipUri::parse(c.target);
        if (!uri) {
          error("bad uri");
          return;
        }
      }
      if (options_.resolve && !hal::Ipv4Address::parse(uri->host)) {
        const auto ip = options_.resolve(uri->host);
        if (!ip) {
          error("unresolved");
          return;
        }
        uri->host = *ip;
      }
      if (!ua_.call(*uri)) error("cannot call");
      return;
    }
    case CommandType::Hangup:
      if (state == sip::CallState::Idle || !ua_.hangup()) error("no call");
      return;
    case CommandType::Answer:
      if (state != sip::CallState::Incoming || !ua_.answer()) error("no incoming call");
      return;
    case CommandType::Decline:
      if (state != sip::CallState::Incoming || !ua_.hangup()) error("no incoming call");
      return;
    case CommandType::VolumeUp: changeVolume(activeMode(), true); return;
    case CommandType::VolumeDown: changeVolume(activeMode(), false); return;
    case CommandType::VolumeSet: {
      auto& pct = c.mode == media::VolumeMode::Ring ? options_.volume.ringPct : options_.volume.callPct;
      pct = c.pct;
      if (c.mode == media::VolumeMode::Call) {
        calls_.setCallVolume(pct);
      } else {
        calls_.setRingVolume(pct);
      }
      channel_.send(formatVolume(c.mode, pct));
      return;
    }
    case CommandType::Quit:
      if (state != sip::CallState::Idle) ua_.hangup();
      if (options_.onQuit) options_.onQuit();
      return;
  }
}

void ControlServer::onClosed() {
  if (ua_.state() != sip::CallState::Idle) ua_.hangup();  // no call that nobody can end
}

void ControlServer::onIncoming(const sip::CallInfo& caller) {
  channel_.send(formatIncoming(caller.peer.toString(), ""));
  if (outer_) outer_->onIncoming(caller);
}

void ControlServer::onRinging() {
  channel_.send(formatRinging());
  if (outer_) outer_->onRinging();
}

void ControlServer::onEstablished(const sip::CallInfo& peer, const sip::MediaInfo& media) {
  channel_.send(formatConnected());
  if (outer_) outer_->onEstablished(peer, media);
}

void ControlServer::onEnded(const sip::EndInfo& info) {
  channel_.send(formatEnded(endReasonText(info)));
  if (outer_) outer_->onEnded(info);
}

}  // namespace phone::control
