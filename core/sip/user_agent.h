// ---------------------------------------------------------------------------
// File:        core/sip/user_agent.h
// Created:     2026-12-14
// Description: The sip-lite user agent: one call at a time, UDP, no registrar
//              and no proxy. Handles INVITE/ACK/BYE/CANCEL/OPTIONS with the
//              RFC 3261 UDP retransmit timers, SDP offer/answer, and reports
//              call events to a listener. Driven by onDatagram(), tick() and
//              nextWake(); never blocks and never reads a real clock.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hal/clock.h"
#include "sip/sdp.h"
#include "sip/sip_message.h"
#include "sip/sip_transport.h"

namespace phone::sip {

struct UaOptions {
  std::string user{"unit"};
  std::string localHost;                  // address the peer can reach: Via, Contact, SDP
  std::uint16_t port{5060};
  std::uint16_t rtpPort{16384};
  std::vector<AudioCodec> codecs{AudioCodec::Pcmu, AudioCodec::Pcma};
  int ptimeMs{20};
  std::chrono::milliseconds ringTimeout{30000};  // unanswered incoming: 480; unanswered outgoing: CANCEL
  std::chrono::milliseconds t1{500};
  std::chrono::milliseconds t2{4000};
  std::uint64_t seed{1};                  // tags, branches and Call-IDs derive from it
};

enum class CallState { Idle, Calling, Incoming, Established, Ending };

struct CallInfo {
  SipUri peer;
  std::string display;
};

struct MediaInfo {
  SdpSession remote;
  AudioCodec codec{AudioCodec::Pcmu};
  std::uint16_t localRtpPort{0};
};

enum class EndReason {
  LocalHangup,   // we ended it (BYE answered, CANCEL answered, or declined)
  RemoteHangup,  // BYE from the peer
  Cancelled,     // peer cancelled an incoming call
  Rejected,      // peer answered our INVITE with a final failure (status says which)
  NoAnswer,      // nobody answered in time
  Timeout,       // no response at all, or the ACK never came
  Failed,        // unusable SDP or similar
};

struct EndInfo {
  EndReason reason{EndReason::Failed};
  int status{0};
};

class UaListener {
 public:
  virtual ~UaListener() = default;
  virtual void onIncoming(const CallInfo& caller) = 0;   // ringing: answer() or hangup()
  virtual void onRinging() = 0;                           // outgoing call: the peer is ringing
  virtual void onEstablished(const CallInfo& peer, const MediaInfo& media) = 0;
  virtual void onEnded(const EndInfo& info) = 0;
};

class UserAgent {
 public:
  UserAgent(UaOptions options, SipTransport& transport, const hal::Clock& clock);

  void setListener(UaListener* listener) { listener_ = listener; }

  // Called for every datagram that arrives and every one that is sent (retransmissions included),
  // with the exact text. Used for the SIP trace log; empty (the default) costs nothing.
  using TraceSink = std::function<void(bool outgoing, const Endpoint& peer, std::string_view text)>;
  void setTraceSink(TraceSink sink) { trace_ = std::move(sink); }

  // Commands. Each returns false when it does not apply in the current state.
  bool call(const SipUri& target);
  bool answer();
  bool hangup();  // cancels, declines (603) or sends BYE, depending on the state

  void onDatagram(const Endpoint& from, std::string_view datagram);
  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const;

  CallState state() const noexcept { return state_; }
  const UaOptions& options() const noexcept { return options_; }

 private:
  using Time = hal::Clock::TimePoint;
  using Ms = std::chrono::milliseconds;

  struct Retransmit {  // one datagram resent with doubling interval until stopped
    Endpoint to;
    std::string text;
    Time next{};
    Ms interval{};
    Ms cap{};
    Time giveUp{};
  };
  struct ClientTx {  // non-INVITE request we sent
    std::string branch;
    std::string method;
    Retransmit rtx;
  };
  struct CachedReply {
    std::string key;
    Endpoint to;
    std::string text;
    Time expires{};
  };

  // incoming
  void onRequest(const Endpoint& from, const SipMessage& m);
  void onResponse(const Endpoint& from, const SipMessage& m);
  void onInvite(const Endpoint& from, const SipMessage& m);
  void onAck(const SipMessage& m);
  void onBye(const Endpoint& from, const SipMessage& m);
  void onCancel(const Endpoint& from, const SipMessage& m);
  void onInviteResponse(const SipMessage& m);
  void onNonInviteResponse(const SipMessage& m);

  // outgoing
  SipMessage reply(const SipMessage& request, int status, const std::string& toTag, bool withContact) const;
  void sendReplyCached(const Endpoint& to, const SipMessage& request, const SipMessage& response);
  void sendFinalInviteReply(const Endpoint& to, const SipMessage& response, bool is2xx);
  SipMessage newRequest(const std::string& method, const std::string& uri, const std::string& branch,
                        std::uint32_t cseq) const;
  void sendClientRequest(const std::string& method, const std::string& uri, const Endpoint& to, std::uint32_t cseq);
  void sendAck2xx();
  void send(const Endpoint& to, const std::string& text) {
    if (trace_) trace_(true, to, text);
    transport_.send(to, text);
  }
  void arm(Retransmit& r, const Endpoint& to, std::string text, Ms cap);

  void endCall(EndReason reason, int status);
  std::string contactHeader() const;
  std::string randomToken(std::size_t hexDigits);
  std::string newBranch() {
    std::string b = "z9hG4bK";
    b += randomToken(10);
    return b;
  }
  std::optional<SdpSession> ourOffer() const;
  Time now() const { return clock_.now(); }
  Endpoint peerEndpoint(const SipUri& u) const { return Endpoint{u.host, u.port != 0 ? u.port : std::uint16_t{5060}}; }

  UaOptions options_;
  SipTransport& transport_;
  const hal::Clock& clock_;
  TraceSink trace_;
  UaListener* listener_{nullptr};
  std::uint64_t rng_;

  CallState state_{CallState::Idle};
  bool outgoing_{false};
  bool ringing_{false};         // outgoing: peer has signalled ringing
  bool cancelSent_{false};
  bool noAnswer_{false};
  CallInfo peer_;

  // dialog
  std::string callId_, localHeader_, remoteHeader_, localTag_, remoteTag_;
  Endpoint remote_;                // where in-dialog requests go
  std::string remoteTargetUri_;    // Request-URI of in-dialog requests
  std::uint32_t localCseq_{0}, remoteCseq_{0};
  MediaInfo media_;

  // INVITE client transaction
  std::string inviteBranch_;
  std::uint32_t inviteCseq_{0};
  std::string inviteText_;
  Endpoint inviteTo_;
  std::optional<Retransmit> inviteRtx_;   // stops on the first provisional response
  Time inviteGiveUp_{};
  std::optional<Time> ringDeadline_;      // outgoing no-answer / incoming ring timeout
  std::string ackText_;                   // the ACK for the 2xx, resent if the 2xx repeats

  // INVITE server transaction
  std::optional<SipMessage> inviteRequest_;  // pending incoming INVITE (state Incoming)
  Endpoint inviteFrom_;
  std::string inviteReplyTag_;
  struct ServerFinal {                    // final reply being retransmitted until ACK
    std::string branch, callId;
    Retransmit rtx;
    bool is2xx{false};
  };
  std::optional<ServerFinal> serverFinal_;
  std::string lastProvisional_;

  std::vector<ClientTx> clientTx_;
  std::vector<CachedReply> cache_;
};

}  // namespace phone::sip
