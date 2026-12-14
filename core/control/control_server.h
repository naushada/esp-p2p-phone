// ---------------------------------------------------------------------------
// File:        core/control/control_server.h
// Created:     2026-12-14
// Description: Core side of the UI protocol. Maps UI commands (CALL, HANGUP,
//              ANSWER, DECLINE, VOLUME, QUIT) onto the SIP user agent and the
//              call manager, and call events and link changes onto event
//              lines. Sends HELLO when attached. A closed channel ends any
//              call. The UI module never links against this class.
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "call/call_manager.h"
#include "control/line_protocol.h"
#include "hal/line_channel.h"
#include "mdns/mdns_node.h"
#include "media/volume.h"
#include "sip/sip_message.h"
#include "sip/user_agent.h"

namespace phone::control {

struct ControlOptions {
  media::VolumeState volume;
  // Peer used by "CALL -"; empty result: no peer known.
  std::function<std::optional<sip::SipUri>()> defaultPeer;
  // Turns a non-numeric host (such as "phone-0b.local") into an address. nullopt: not known (yet);
  // the call is refused with "unresolved" and the UI may retry. Absent: the host is used as given.
  std::function<std::optional<std::string>(const std::string& host)> resolve;
  std::function<void()> onQuit;
};

// The picker's list from what mDNS found: label = the unit's name (else its host name), uri = where to dial.
std::vector<PeerChoice> choicesFromMdns(const std::vector<mdns::MdnsPeer>& peers);

class ControlServer final : public sip::UaListener {
 public:
  ControlServer(sip::UserAgent& ua, call::CallManager& calls, hal::LineChannel& channel, ControlOptions options = {});

  ~ControlServer() override;

  // Chained: events are forwarded after the UI line is sent.
  void setListener(sip::UaListener* outer) { outer_ = outer; }

  void setLink(LinkState state, int peers);  // sends LINK when it changed
  void setPeers(const std::vector<PeerChoice>& choices);  // sends PEERS when the list changed
  const media::VolumeState& volume() const noexcept { return options_.volume; }

  void onIncoming(const sip::CallInfo& caller) override;
  void onRinging() override;
  void onEstablished(const sip::CallInfo& peer, const sip::MediaInfo& media) override;
  void onEnded(const sip::EndInfo& info) override;

 private:
  void onLine(const std::string& line);
  void onClosed();
  void handle(const Command& c);
  void error(const std::string& text);
  void changeVolume(media::VolumeMode mode, bool up);
  media::VolumeMode activeMode() const;

  sip::UserAgent& ua_;
  call::CallManager& calls_;
  hal::LineChannel& channel_;
  ControlOptions options_;
  sip::UaListener* outer_{nullptr};
  LinkState link_{LinkState::Searching};
  int peers_{0};
  std::string peersSent_{"?"};  // last PEERS line ("?": none sent yet)
  bool linkSent_{false};
};

std::string endReasonText(const sip::EndInfo& info);

}  // namespace phone::control
