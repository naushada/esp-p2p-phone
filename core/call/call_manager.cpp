#include "call/call_manager.h"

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

void CallManager::tick() {
  if (media_) media_->tick();
}

std::optional<hal::Clock::TimePoint> CallManager::nextWake() const {
  return media_ ? media_->nextWake() : std::nullopt;
}

void CallManager::setCallVolume(int pct) {
  options_.callVolumePct = pct;
  if (media_) media_->setVolume(pct);
}

void CallManager::onIncoming(const sip::CallInfo& caller) {
  if (outer_) outer_->onIncoming(caller);
}

void CallManager::onRinging() {
  if (outer_) outer_->onRinging();
}

void CallManager::onEstablished(const sip::CallInfo& peer, const sip::MediaInfo& info) {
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
  if (media_) {
    lastStats_ = media_->stats();
    media_->stop();
    media_.reset();
  }
  if (outer_) outer_->onEnded(info);
}

}  // namespace phone::call
