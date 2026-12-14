// ---------------------------------------------------------------------------
// File:        core/call/media_session.h
// Created:     2026-12-14
// Description: The voice path of one call: every ptime it reads a frame from
//              the microphone, G.711-encodes, RTP-packetises and sends it;
//              received RTP goes through the jitter buffer, is decoded,
//              concealed when lost, volume-scaled and written to the speaker.
//              Driven by tick() and onPacket(); time comes from the clock.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "hal/audio_io.h"
#include "hal/clock.h"
#include "hal/datagram_socket.h"
#include "media/g711.h"
#include "media/jitter_buffer.h"
#include "media/rtp_packet.h"
#include "sip/sdp.h"

namespace phone::call {

struct MediaSessionOptions {
  sip::AudioCodec codec{sip::AudioCodec::Pcmu};
  std::chrono::milliseconds ptime{20};
  media::JitterConfig jitter;
  int volumePct{70};
  std::uint32_t ssrc{1};
  std::uint16_t initialSequence{0};
  std::uint32_t initialTimestamp{0};
  std::string remoteHost;
  std::uint16_t remotePort{0};
};

struct MediaStats {
  std::uint64_t sent{0};
  std::uint64_t received{0};       // RTP packets accepted
  std::uint64_t rejected{0};       // not RTP, wrong payload type
  std::uint64_t concealed{0};      // frames replaced by concealment
  std::uint64_t played{0};         // frames written to the speaker (good + concealed)
  media::JitterStats jitter;
};

class MediaSession {
 public:
  MediaSession(MediaSessionOptions options, hal::AudioIo& audio, hal::DatagramSocket& rtp, const hal::Clock& clock);
  ~MediaSession();
  MediaSession(const MediaSession&) = delete;
  MediaSession& operator=(const MediaSession&) = delete;

  bool start();   // opens the audio device; false when it cannot be opened
  void stop();

  void onPacket(std::span<const std::uint8_t> data);
  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const;

  bool running() const noexcept { return running_; }
  MediaStats stats() const;
  void setVolume(int pct) { options_.volumePct = pct; }

 private:
  void captureAndSend();
  void playout();

  MediaSessionOptions options_;
  hal::AudioIo& audio_;
  hal::DatagramSocket& rtp_;
  const hal::Clock& clock_;
  bool running_{false};
  bool openedAudio_{false};
  hal::Clock::TimePoint next_{};
  std::size_t frameSamples_;
  media::RtpPacketizer packetizer_;
  media::JitterBuffer jitter_;
  media::Plc plc_;
  MediaStats stats_;
};

}  // namespace phone::call
