#include "call/media_session.h"

#include "media/volume.h"

namespace phone::call {

namespace {
std::uint8_t payloadFor(sip::AudioCodec c) {
  return c == sip::AudioCodec::Pcmu ? media::kPayloadTypePcmu : media::kPayloadTypePcma;
}
}  // namespace

MediaSession::MediaSession(MediaSessionOptions options, hal::AudioIo& audio, hal::DatagramSocket& rtp,
                           const hal::Clock& clock)
    : options_(std::move(options)),
      audio_(audio),
      rtp_(rtp),
      clock_(clock),
      frameSamples_(static_cast<std::size_t>(8 * options_.ptime.count())),
      packetizer_(options_.ssrc, payloadFor(options_.codec), options_.ptime, options_.initialSequence,
                  options_.initialTimestamp),
      jitter_([&] {
        media::JitterConfig j = options_.jitter;
        j.ptime = options_.ptime;
        return j;
      }()) {}

MediaSession::~MediaSession() { stop(); }

bool MediaSession::start() {
  if (running_) return true;
  if (!audio_.isOpen()) {
    if (!audio_.open(hal::AudioFormat{8000, 1})) return false;
    openedAudio_ = true;
  }
  running_ = true;
  next_ = clock_.now();
  return true;
}

void MediaSession::stop() {
  if (!running_) return;
  running_ = false;
  if (openedAudio_) {
    audio_.close();
    openedAudio_ = false;
  }
}

void MediaSession::onPacket(std::span<const std::uint8_t> data) {
  if (!running_) return;
  const auto packet = media::parse(data);
  if (!packet || packet->header.payloadType != payloadFor(options_.codec) ||
      packet->payload.size() != frameSamples_) {
    ++stats_.rejected;
    return;
  }
  ++stats_.received;
  jitter_.push(packet->header.sequence, packet->header.timestamp, packet->payload, clock_.now());
}

void MediaSession::captureAndSend() {
  std::vector<std::int16_t> pcm(frameSamples_);
  if (audio_.read(pcm) != frameSamples_) return;  // microphone had nothing: send nothing
  std::vector<std::uint8_t> coded(frameSamples_);
  if (options_.codec == sip::AudioCodec::Pcmu) media::encodeUlaw(pcm, coded);
  else media::encodeAlaw(pcm, coded);
  const auto bytes = packetizer_.next(coded);
  if (rtp_.sendTo(options_.remoteHost, options_.remotePort, bytes)) ++stats_.sent;
}

void MediaSession::playout() {
  std::vector<std::int16_t> pcm(frameSamples_);
  while (true) {
    const media::PopResult r = jitter_.pop(clock_.now());
    if (r.kind == media::PopKind::Nothing) break;
    if (r.kind == media::PopKind::Frame && r.payload.size() == frameSamples_) {
      if (options_.codec == sip::AudioCodec::Pcmu) media::decodeUlaw(r.payload, pcm);
      else media::decodeAlaw(r.payload, pcm);
      plc_.goodFrame(pcm);
    } else {
      plc_.conceal(pcm);
      ++stats_.concealed;
    }
    media::applyGain(pcm, options_.volumePct);
    audio_.write(pcm);
    ++stats_.played;
  }
}

void MediaSession::tick() {
  if (!running_) return;
  const auto now = clock_.now();
  if (now - next_ > options_.ptime * 10) next_ = now;  // we were stalled: do not burst
  while (now >= next_) {
    captureAndSend();
    next_ += options_.ptime;
  }
  playout();
}

std::optional<hal::Clock::TimePoint> MediaSession::nextWake() const {
  if (!running_) return std::nullopt;
  return next_;
}

MediaStats MediaSession::stats() const {
  MediaStats s = stats_;
  s.jitter = jitter_.stats();
  return s;
}

}  // namespace phone::call
