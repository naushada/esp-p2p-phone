#include "call/call_manager.h"

#include <array>
#include <string_view>

namespace phone::call {

CallManager::CallManager(sip::UserAgent& ua, hal::AudioIo& audio, hal::DatagramSocket& sipSocket,
                         hal::DatagramSocket& rtpSocket, const hal::Clock& clock, CallManagerOptions options)
    : ua_(ua), audio_(audio), sipSocket_(sipSocket), rtp_(rtpSocket), clock_(clock), options_(std::move(options)) {
  ua_.setListener(this);
  sipSocket_.setHandler([this](const std::string& host, std::uint16_t port, std::span<const std::uint8_t> data) {
    ua_.onDatagram(sip::Endpoint{host, port}, std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
  });
  rtp_.setHandler([this](const std::string&, std::uint16_t, std::span<const std::uint8_t> data) {
    if (media_) media_->onPacket(data);
  });
}

void CallManager::startRinger() {
  if (ringing_ || media_) return;
  ringerOpened_ = audio_.open(hal::AudioFormat{8000, 1});  // no speaker: the call still rings on the UI
  ringTone_ = std::make_unique<media::RingToneGenerator>(options_.ringOn, options_.ringOff);
  ringing_ = true;
  nextRing_ = clock_.now();
}

void CallManager::stopRinger() {
  if (!ringing_) return;
  ringing_ = false;
  ringTone_.reset();
  if (ringerOpened_) audio_.close();
  ringerOpened_ = false;
}

void CallManager::tick() {
  if (media_) media_->tick();
  if (!ringing_) return;
  const auto now = clock_.now();
  while (nextRing_ <= now) {
    if (ringerOpened_) {
      std::array<std::int16_t, 160> frame{};  // 20 ms at 8 kHz
      ringTone_->fill(frame);
      media::applyGain(frame, options_.ringVolumePct);
      audio_.write(frame);
    }
    nextRing_ += std::chrono::milliseconds(20);
  }
}

std::optional<hal::Clock::TimePoint> CallManager::nextWake() const {
  if (ringing_) return nextRing_;
  return media_ ? media_->nextWake() : std::nullopt;
}

void CallManager::setCallVolume(int pct) {
  options_.callVolumePct = pct;
  if (media_) media_->setVolume(pct);
}

void CallManager::onIncoming(const sip::CallInfo& caller) {
  startRinger();
  if (outer_) outer_->onIncoming(caller);
}

void CallManager::onRinging() {
  if (outer_) outer_->onRinging();
}

void CallManager::onEstablished(const sip::CallInfo& peer, const sip::MediaInfo& info) {
  stopRinger();  // the speaker is handed to the call audio, never shared
  MediaSessionOptions m;
  m.codec = info.codec;
  m.ptime = options_.ptime;
  m.jitter = options_.jitter;
  m.volumePct = options_.callVolumePct;
  m.ssrc = options_.ssrcSeed * 2654435761u + ++calls_;
  m.remoteHost = info.remote.address;
  m.remotePort = info.remote.rtpPort;
  media_ = std::make_unique<MediaSession>(m, audio_, rtp_, clock_);
  if (!media_->start()) {
    media_.reset();
    ua_.hangup();  // no audio device: end the call instead of staying silently connected
    return;
  }
  if (outer_) outer_->onEstablished(peer, info);
}

void CallManager::onEnded(const sip::EndInfo& info) {
  stopRinger();
  if (media_) {
    lastStats_ = media_->stats();
    media_->stop();
    media_.reset();
  }
  if (outer_) outer_->onEnded(info);
}

}  // namespace phone::call
