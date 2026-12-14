// ---------------------------------------------------------------------------
// File:        core/call/call_manager.h
// Created:     2026-12-14
// Description: Joins the SIP user agent to the voice path: when a call is
//              established it starts a MediaSession toward the address in the
//              peer's SDP, when the call ends it stops it. Routes RTP and SIP
//              datagrams from their sockets, and passes call events on to an
//              outer listener (the control layer).
// ---------------------------------------------------------------------------
#pragma once
#include <memory>
#include <optional>

#include "call/media_session.h"
#include "hal/audio_io.h"
#include "hal/clock.h"
#include "hal/datagram_socket.h"
#include "sip/user_agent.h"

namespace phone::call {

struct CallManagerOptions {
  std::chrono::milliseconds ptime{20};
  media::JitterConfig jitter;
  int callVolumePct{70};
  std::uint32_t ssrcSeed{1};
};

class CallManager final : public sip::UaListener {
 public:
  // Installs itself as the user agent's listener and as the handler of both sockets.
  CallManager(sip::UserAgent& ua, hal::AudioIo& audio, hal::DatagramSocket& sipSocket, hal::DatagramSocket& rtpSocket,
              const hal::Clock& clock, CallManagerOptions options = {});

  void setListener(sip::UaListener* outer) { outer_ = outer; }

  void tick();  // media timers only; the owner ticks the user agent
  std::optional<hal::Clock::TimePoint> nextWake() const;

  const MediaSession* media() const { return media_.get(); }
  // Statistics of the call that ended last (zeroes before the first call).
  const MediaStats& lastStats() const noexcept { return lastStats_; }
  void setCallVolume(int pct);

  // sip::UaListener
  void onIncoming(const sip::CallInfo& caller) override;
  void onRinging() override;
  void onEstablished(const sip::CallInfo& peer, const sip::MediaInfo& media) override;
  void onEnded(const sip::EndInfo& info) override;

 private:
  sip::UserAgent& ua_;
  hal::AudioIo& audio_;
  hal::DatagramSocket& sipSocket_;
  hal::DatagramSocket& rtp_;
  const hal::Clock& clock_;
  CallManagerOptions options_;
  sip::UaListener* outer_{nullptr};
  std::unique_ptr<MediaSession> media_;
  MediaStats lastStats_;
  std::uint32_t calls_{0};
};

}  // namespace phone::call
