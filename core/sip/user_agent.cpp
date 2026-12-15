#include "sip/user_agent.h"

#include <algorithm>

namespace phone::sip {

namespace {

constexpr std::chrono::milliseconds kCacheLife{32000};

// GCC 12 reports false -Wrestrict warnings for "literal" + temporary string, so build by appending.
std::string angle(const std::string& uri) {
  std::string s = "<";
  s += uri;
  s += ">";
  return s;
}

std::string joined(const std::string& a, const char* sep, const std::string& b) {
  std::string s = a;
  s += sep;
  s += b;
  return s;
}

std::string viaHeaderOf(const std::string& host, std::uint16_t port, const std::string& branch) {
  std::string v = "SIP/2.0/UDP ";
  v += host;
  v += ':';
  v += std::to_string(port);
  v += ";branch=";
  v += branch;
  return v;
}

std::string withTag(const std::string& header, const std::string& tag) {
  std::string h = header;
  h += ";tag=";
  h += tag;
  return h;
}

std::string topViaBranch(const SipMessage& m) {
  const auto via = m.header("via");
  if (!via) return {};
  const auto parsed = Via::parse(*via);
  return parsed ? parsed->branch : std::string();
}

}  // namespace

UserAgent::UserAgent(UaOptions options, SipTransport& transport, const hal::Clock& clock)
    : options_(std::move(options)), transport_(transport), clock_(clock), rng_(options_.seed * 0x9E3779B97F4A7C15ULL + 1) {}

std::string UserAgent::randomToken(std::size_t digits) {
  static const char kHex[] = "0123456789abcdef";
  std::string s;
  for (std::size_t i = 0; i < digits; ++i) {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 7;
    rng_ ^= rng_ << 17;
    s.push_back(kHex[(rng_ >> 20) & 0xF]);
  }
  return s;
}

std::string UserAgent::contactHeader() const {
  SipUri u;
  u.user = options_.user;
  u.host = options_.localHost;
  u.port = options_.port;
  return angle(u.toString());
}

std::optional<SdpSession> UserAgent::ourOffer() const {
  SdpSession s;
  s.address = options_.localHost;
  s.rtpPort = options_.rtpPort;
  s.codecs = options_.codecs;
  s.ptimeMs = options_.ptimeMs;
  s.sessionId = 1;
  s.sessionVersion = 1;
  return s;
}

void UserAgent::arm(Retransmit& r, const Endpoint& to, std::string text, Ms cap) {
  r.to = to;
  r.text = std::move(text);
  r.interval = options_.t1;
  r.cap = cap;
  r.next = now() + r.interval;
  r.giveUp = now() + options_.t1 * 64;
  send(to, r.text);
}

// ---- building ---------------------------------------------------------------

SipMessage UserAgent::reply(const SipMessage& request, int status, const std::string& toTag, bool withContact) const {
  SipMessage r = makeResponse(status, defaultReason(status));
  for (const auto& v : request.headerAll("via")) r.addHeader("Via", v);
  if (const auto f = request.header("from")) r.addHeader("From", *f);
  if (auto t = request.header("to")) {
    if (!toTag.empty() && t->find("tag=") == std::string::npos) *t = withTag(*t, toTag);
    r.addHeader("To", *t);
  }
  if (const auto c = request.header("call-id")) r.addHeader("Call-ID", *c);
  if (const auto c = request.header("cseq")) r.addHeader("CSeq", *c);
  if (withContact) r.addHeader("Contact", contactHeader());
  return r;
}

SipMessage UserAgent::newRequest(const std::string& method, const std::string& uri, const std::string& branch,
                                 std::uint32_t cseq) const {
  SipMessage m = makeRequest(method, uri);
  m.addHeader("Via", viaHeaderOf(options_.localHost, options_.port, branch));
  m.addHeader("Max-Forwards", "70");
  m.addHeader("From", localHeader_);
  m.addHeader("To", remoteHeader_);
  m.addHeader("Call-ID", callId_);
  m.addHeader("CSeq", joined(std::to_string(cseq), " ", method));
  m.addHeader("User-Agent", "esp-p2p-phone");
  return m;
}

void UserAgent::sendReplyCached(const Endpoint& to, const SipMessage& request, const SipMessage& response) {
  const std::string text = response.serialize();
  send(to, text);
  const auto cs = CSeq::parse(request.header("cseq").value_or(""));
  cache_.push_back(CachedReply{joined(topViaBranch(request), "|", cs ? cs->method : request.method), to, text, now() + kCacheLife});
  if (cache_.size() > 8) cache_.erase(cache_.begin());
}

void UserAgent::sendFinalInviteReply(const Endpoint& to, const SipMessage& response, bool is2xx) {
  ServerFinal f;
  f.branch = inviteRequest_ ? topViaBranch(*inviteRequest_) : std::string();
  f.callId = callId_;
  f.is2xx = is2xx;
  arm(f.rtx, to, response.serialize(), options_.t2);
  serverFinal_ = std::move(f);
}

void UserAgent::sendClientRequest(const std::string& method, const std::string& uri, const Endpoint& to,
                                  std::uint32_t cseq) {
  ClientTx tx;
  tx.branch = newBranch();
  tx.method = method;
  arm(tx.rtx, to, newRequest(method, uri, tx.branch, cseq).serialize(), options_.t2);
  clientTx_.push_back(std::move(tx));
}

void UserAgent::sendAck2xx() {
  SipMessage ack = newRequest("ACK", remoteTargetUri_, newBranch(), inviteCseq_);
  ackText_ = ack.serialize();
  send(remote_, ackText_);
}

void UserAgent::endCall(EndReason reason, int status) {
  state_ = CallState::Idle;
  inviteRtx_.reset();
  ringDeadline_.reset();
  inviteRequest_.reset();
  clientTx_.erase(std::remove_if(clientTx_.begin(), clientTx_.end(),
                                 [](const ClientTx& t) { return t.method == "BYE" || t.method == "CANCEL"; }),
                  clientTx_.end());
  if (listener_) listener_->onEnded(EndInfo{reason, status});
}

// ---- commands -----------------------------------------------------------------

bool UserAgent::call(const SipUri& target) {
  if (state_ != CallState::Idle) return false;
  const auto offer = ourOffer();
  outgoing_ = true;
  ringing_ = cancelSent_ = noAnswer_ = false;
  peer_ = CallInfo{target, {}};
  callId_ = joined(randomToken(16), "@", options_.localHost);
  localTag_ = randomToken(10);
  remoteTag_.clear();
  SipUri me;
  me.user = options_.user;
  me.host = options_.localHost;
  me.port = options_.port;
  localHeader_ = withTag(angle(me.toString()), localTag_);
  remoteHeader_ = angle(target.toString());
  remote_ = peerEndpoint(target);
  remoteTargetUri_ = target.toString();
  inviteTo_ = remote_;
  localCseq_ = inviteCseq_ = 1;
  inviteBranch_ = newBranch();

  SipMessage invite = newRequest("INVITE", target.toString(), inviteBranch_, inviteCseq_);
  invite.addHeader("Contact", contactHeader());
  invite.addHeader("Content-Type", "application/sdp");
  invite.body = offer->serialize(options_.user);
  inviteText_ = invite.serialize();
  Retransmit r;
  arm(r, inviteTo_, inviteText_, options_.t2 * 100);  // INVITE interval keeps doubling (no cap before Timer B)
  inviteRtx_ = r;
  inviteGiveUp_ = r.giveUp;
  state_ = CallState::Calling;  // the ring deadline starts at the first provisional response
  return true;
}

bool UserAgent::answer() {
  if (state_ != CallState::Incoming || !inviteRequest_) return false;
  const auto offer = SdpSession::parse(inviteRequest_->body);
  const auto codec = offer ? negotiate(options_.codecs, offer->codecs) : std::nullopt;
  if (!codec) return hangup();  // cannot happen: checked at INVITE time

  SdpSession ours;
  ours.address = options_.localHost;
  ours.rtpPort = options_.rtpPort;
  ours.codecs = {*codec};
  ours.ptimeMs = options_.ptimeMs;
  ours.sessionId = offer->sessionId + 1;
  ours.sessionVersion = 1;
  SipMessage ok = reply(*inviteRequest_, 200, inviteReplyTag_, true);
  ok.addHeader("Content-Type", "application/sdp");
  ok.body = ours.serialize(options_.user);

  media_ = MediaInfo{*offer, *codec, options_.rtpPort};
  state_ = CallState::Established;
  ringDeadline_.reset();
  sendFinalInviteReply(inviteFrom_, ok, true);
  inviteRequest_.reset();
  if (listener_) listener_->onEstablished(peer_, media_);
  return true;
}

bool UserAgent::hangup() {
  switch (state_) {
    case CallState::Calling: {
      if (cancelSent_) return true;
      cancelSent_ = true;
      inviteRtx_.reset();
      // CANCEL repeats the INVITE's branch and CSeq number.
      SipMessage c = newRequest("CANCEL", remoteTargetUri_, inviteBranch_, inviteCseq_);
      ClientTx tx;
      tx.branch = inviteBranch_;
      tx.method = "CANCEL";
      arm(tx.rtx, inviteTo_, c.serialize(), options_.t2);
      clientTx_.push_back(std::move(tx));
      return true;
    }
    case CallState::Incoming: {
      if (!inviteRequest_) return false;
      const SipMessage decline = reply(*inviteRequest_, 603, inviteReplyTag_, false);
      sendFinalInviteReply(inviteFrom_, decline, false);
      endCall(EndReason::LocalHangup, 603);
      return true;
    }
    case CallState::Established: {
      state_ = CallState::Ending;
      sendClientRequest("BYE", remoteTargetUri_, remote_, ++localCseq_);
      return true;
    }
    case CallState::Ending:
      return true;
    case CallState::Idle:
      return false;
  }
  return false;
}

// ---- incoming -------------------------------------------------------------------

void UserAgent::onDatagram(const Endpoint& from, std::string_view datagram) {
  if (trace_) trace_(false, from, datagram);  // before parsing: a message we drop is worth seeing too
  const auto m = SipMessage::parse(datagram);
  if (!m) return;  // garbage is dropped silently
  if (m->isRequest) onRequest(from, *m);
  else onResponse(from, *m);
}

void UserAgent::onRequest(const Endpoint& from, const SipMessage& m) {
  if (!m.header("via") || !m.header("call-id") || !m.header("cseq") || !m.header("from") || !m.header("to")) {
    return;  // cannot even answer it properly
  }
  if (m.method == "ACK") return onAck(m);

  // A retransmitted non-INVITE request gets the cached reply again.
  if (m.method != "INVITE") {
    const std::string key = joined(topViaBranch(m), "|", m.method);
    for (const auto& c : cache_) {
      if (c.key == key) {
        send(c.to, c.text);
        return;
      }
    }
  }
  if (m.method == "INVITE") return onInvite(from, m);
  if (m.method == "BYE") return onBye(from, m);
  if (m.method == "CANCEL") return onCancel(from, m);
  if (m.method == "OPTIONS") {
    SipMessage ok = reply(m, 200, randomToken(10), false);
    ok.addHeader("Allow", "INVITE, ACK, CANCEL, BYE, OPTIONS");
    ok.addHeader("Accept", "application/sdp");
    sendReplyCached(from, m, ok);
    return;
  }
  sendReplyCached(from, m, reply(m, 501, randomToken(10), false));
}

void UserAgent::onInvite(const Endpoint& from, const SipMessage& m) {
  const std::string branch = topViaBranch(m);
  const std::string callId = *m.header("call-id");

  // A retransmission of the INVITE we are already handling: repeat our latest reply.
  if (serverFinal_ && serverFinal_->branch == branch) {
    send(serverFinal_->rtx.to, serverFinal_->rtx.text);
    return;
  }
  if (state_ == CallState::Incoming && inviteRequest_ && topViaBranch(*inviteRequest_) == branch) {
    if (!lastProvisional_.empty()) send(inviteFrom_, lastProvisional_);
    return;
  }

  const auto fromHdr = NameAddr::parse(*m.header("from"));
  if (!fromHdr || fromHdr->tag.empty()) {
    send(from, reply(m, 400, randomToken(10), false).serialize());
    return;
  }
  if (state_ != CallState::Idle) {  // one call at a time (also covers a re-INVITE in a live dialog)
    send(from, reply(m, callId == callId_ ? 488 : 486, randomToken(10), false).serialize());
    return;
  }
  const auto offer = SdpSession::parse(m.body);
  if (!offer || !negotiate(options_.codecs, offer->codecs)) {
    send(from, reply(m, 488, randomToken(10), false).serialize());
    return;
  }

  outgoing_ = false;
  callId_ = callId;
  inviteReplyTag_ = randomToken(10);
  localTag_ = inviteReplyTag_;
  remoteTag_ = fromHdr->tag;
  localHeader_ = withTag(*m.header("to"), inviteReplyTag_);
  if (m.header("to")->find("tag=") != std::string::npos) localHeader_ = *m.header("to");
  remoteHeader_ = *m.header("from");
  const auto cs = CSeq::parse(*m.header("cseq"));
  remoteCseq_ = cs ? cs->number : 0;
  localCseq_ = 100;
  peer_ = CallInfo{fromHdr->uri, fromHdr->display};
  inviteRequest_ = m;
  inviteFrom_ = from;
  remote_ = from;
  remoteTargetUri_ = fromHdr->uri.toString();
  if (const auto contact = m.header("contact")) {
    if (const auto c = NameAddr::parse(*contact)) {
      remote_ = peerEndpoint(c->uri);
      remoteTargetUri_ = c->uri.toString();
    }
  }
  state_ = CallState::Incoming;
  ringDeadline_ = now() + options_.ringTimeout;

  SipMessage ringing = reply(m, 180, inviteReplyTag_, true);
  lastProvisional_ = ringing.serialize();
  send(from, lastProvisional_);
  if (listener_) listener_->onIncoming(peer_);
}

void UserAgent::onAck(const SipMessage& m) {
  if (!serverFinal_) return;
  const auto cid = m.header("call-id");
  if (cid && *cid == serverFinal_->callId) serverFinal_.reset();
}

void UserAgent::onBye(const Endpoint& from, const SipMessage& m) {
  const auto cid = m.header("call-id");
  const auto fromHdr = NameAddr::parse(*m.header("from"));
  const bool inDialog = (state_ == CallState::Established || state_ == CallState::Ending) && cid && *cid == callId_ &&
                        fromHdr && fromHdr->tag == remoteTag_;
  if (!inDialog) {
    sendReplyCached(from, m, reply(m, 481, randomToken(10), false));
    return;
  }
  sendReplyCached(from, m, reply(m, 200, localTag_, false));
  serverFinal_.reset();
  endCall(EndReason::RemoteHangup, 0);
}

void UserAgent::onCancel(const Endpoint& from, const SipMessage& m) {
  if (state_ != CallState::Incoming || !inviteRequest_ || topViaBranch(*inviteRequest_) != topViaBranch(m)) {
    sendReplyCached(from, m, reply(m, 481, randomToken(10), false));
    return;
  }
  sendReplyCached(from, m, reply(m, 200, inviteReplyTag_, false));
  sendFinalInviteReply(inviteFrom_, reply(*inviteRequest_, 487, inviteReplyTag_, false), false);
  endCall(EndReason::Cancelled, 487);
}

void UserAgent::onResponse(const Endpoint&, const SipMessage& m) {
  const auto cid = m.header("call-id");
  const auto cs = CSeq::parse(m.header("cseq").value_or(""));
  if (!cid || !cs || *cid != callId_) return;
  if (cs->method == "INVITE") onInviteResponse(m);
  else onNonInviteResponse(m);
}

void UserAgent::onInviteResponse(const SipMessage& m) {
  if (topViaBranch(m) != inviteBranch_) return;

  if (state_ == CallState::Established || state_ == CallState::Ending) {
    // A repeated 2xx means our ACK was lost.
    if (m.status >= 200 && m.status < 300 && !ackText_.empty()) send(remote_, ackText_);
    return;
  }
  if (state_ != CallState::Calling) return;

  if (m.status < 200) {
    inviteRtx_.reset();  // the peer has it; Timer B no longer applies either
    if (!ringDeadline_ && !cancelSent_) ringDeadline_ = now() + options_.ringTimeout;
    if (m.status != 100 && !ringing_) {
      ringing_ = true;
      if (listener_) listener_->onRinging();
    }
    return;
  }

  const auto to = NameAddr::parse(m.header("to").value_or(""));
  if (to && !to->tag.empty()) {
    remoteTag_ = to->tag;
    remoteHeader_ = withTag(angle(to->uri.toString()), to->tag);
  }

  if (m.status < 300) {
    inviteRtx_.reset();
    ringDeadline_.reset();
    if (const auto contact = m.header("contact")) {
      if (const auto c = NameAddr::parse(*contact)) {
        remote_ = peerEndpoint(c->uri);
        remoteTargetUri_ = c->uri.toString();
      }
    }
    sendAck2xx();
    const auto answer = SdpSession::parse(m.body);
    const auto codec = answer ? negotiate(options_.codecs, answer->codecs) : std::nullopt;
    if (!codec) {
      state_ = CallState::Ending;  // acknowledge, then hang up: the answer is unusable
      sendClientRequest("BYE", remoteTargetUri_, remote_, ++localCseq_);
      endCall(EndReason::Failed, m.status);
      return;
    }
    media_ = MediaInfo{*answer, *codec, options_.rtpPort};
    state_ = CallState::Established;
    if (listener_) listener_->onEstablished(peer_, media_);
    return;
  }

  // 3xx-6xx: acknowledge with the INVITE's own branch and finish.
  SipMessage ack = newRequest("ACK", remoteTargetUri_, inviteBranch_, inviteCseq_);
  send(inviteTo_, ack.serialize());
  const bool ours = cancelSent_;
  const bool noAnswer = noAnswer_;
  endCall(ours ? (noAnswer ? EndReason::NoAnswer : EndReason::LocalHangup) : EndReason::Rejected, m.status);
}

void UserAgent::onNonInviteResponse(const SipMessage& m) {
  if (m.status < 200) return;
  const std::string branch = topViaBranch(m);
  const auto cs = CSeq::parse(*m.header("cseq"));
  const auto it = std::find_if(clientTx_.begin(), clientTx_.end(),
                               [&](const ClientTx& t) { return t.branch == branch && t.method == cs->method; });
  if (it == clientTx_.end()) return;
  const std::string method = it->method;
  clientTx_.erase(it);
  if (method == "BYE" && state_ == CallState::Ending) endCall(EndReason::LocalHangup, m.status);
  // CANCEL: the INVITE's 487 ends the call; nothing to do on the CANCEL reply.
}

// ---- time ---------------------------------------------------------------------

void UserAgent::tick() {
  const Time t = now();

  cache_.erase(std::remove_if(cache_.begin(), cache_.end(), [&](const CachedReply& c) { return t >= c.expires; }), cache_.end());

  if (inviteRtx_ && state_ == CallState::Calling) {
    if (t >= inviteRtx_->giveUp) {
      endCall(EndReason::Timeout, 408);
      return;
    }
    if (t >= inviteRtx_->next) {
      send(inviteRtx_->to, inviteRtx_->text);
      inviteRtx_->interval *= 2;
      inviteRtx_->next = t + inviteRtx_->interval;
    }
  }

  if (ringDeadline_ && t >= *ringDeadline_) {
    ringDeadline_.reset();
    if (state_ == CallState::Calling) {
      noAnswer_ = true;
      hangup();
    } else if (state_ == CallState::Incoming && inviteRequest_) {
      sendFinalInviteReply(inviteFrom_, reply(*inviteRequest_, 480, inviteReplyTag_, false), false);
      endCall(EndReason::NoAnswer, 480);
    }
  }

  if (serverFinal_) {
    Retransmit& r = serverFinal_->rtx;
    if (t >= r.giveUp) {
      const bool was2xx = serverFinal_->is2xx;
      serverFinal_.reset();
      if (was2xx && state_ == CallState::Established) endCall(EndReason::Timeout, 0);  // the ACK never came
    } else if (t >= r.next) {
      send(r.to, r.text);
      r.interval = std::min(r.interval * 2, r.cap);
      r.next = t + r.interval;
    }
  }

  for (std::size_t i = clientTx_.size(); i > 0; --i) {
    if (i > clientTx_.size()) i = clientTx_.size();  // endCall() below may have erased entries
    if (i == 0) break;
    ClientTx& tx = clientTx_[i - 1];
    if (t >= tx.rtx.giveUp) {
      const std::string method = tx.method;
      clientTx_.erase(clientTx_.begin() + static_cast<std::ptrdiff_t>(i - 1));
      if (method == "BYE" && state_ == CallState::Ending) {
        endCall(EndReason::Timeout, 408);
      } else if (method == "CANCEL" && state_ == CallState::Calling) {
        endCall(noAnswer_ ? EndReason::NoAnswer : EndReason::Timeout, 408);  // peer vanished: nobody will send the 487
      }
    } else if (t >= tx.rtx.next) {
      send(tx.rtx.to, tx.rtx.text);
      tx.rtx.interval = std::min(tx.rtx.interval * 2, tx.rtx.cap);
      tx.rtx.next = t + tx.rtx.interval;
    }
  }
}

std::optional<hal::Clock::TimePoint> UserAgent::nextWake() const {
  std::optional<Time> wake;
  auto consider = [&](Time t) {
    if (!wake || t < *wake) wake = t;
  };
  if (inviteRtx_ && state_ == CallState::Calling) {
    consider(inviteRtx_->next);
    consider(inviteRtx_->giveUp);
  }
  if (ringDeadline_) consider(*ringDeadline_);
  if (serverFinal_) {
    consider(serverFinal_->rtx.next);
    consider(serverFinal_->rtx.giveUp);
  }
  for (const auto& tx : clientTx_) {
    consider(tx.rtx.next);
    consider(tx.rtx.giveUp);
  }
  for (const auto& c : cache_) consider(c.expires);
  return wake;
}

}  // namespace phone::sip
