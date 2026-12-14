#include "media/jitter_buffer.h"

#include <algorithm>

namespace phone::media {
namespace {

// A packet this many frames away from the playout position means the stream restarted
// (new SSRC, long silence, sender reboot) rather than ordinary reordering.
constexpr std::int64_t kResyncFrames = 250;

}  // namespace

JitterBuffer::JitterBuffer(const JitterConfig& config)
    : cfg_(config),
      capacity_(static_cast<std::size_t>(std::max<std::int64_t>(2, cfg_.ptime.count() > 0 ? cfg_.maxDelay / cfg_.ptime : 2))),
      delay_(cfg_.minDelay) {
  if (cfg_.ptime.count() <= 0) cfg_.ptime = std::chrono::milliseconds(20);
  if (cfg_.maxDelay < cfg_.minDelay) cfg_.maxDelay = cfg_.minDelay;
}

void JitterBuffer::reset() {
  started_ = false;
  played_ = false;
  queue_.clear();
  delay_ = cfg_.minDelay;
  stableFrames_ = 0;
  playedMask_ = 0;
}

std::int64_t JitterBuffer::unwrap(std::uint16_t sequence) const {
  if (!started_) return sequence;
  const auto ref = static_cast<std::uint16_t>(highest_ & 0xFFFF);
  const auto diff = static_cast<std::int16_t>(static_cast<std::uint16_t>(sequence - ref));
  return highest_ + diff;
}

MediaTime JitterBuffer::dueTime(std::int64_t ext) const {
  return baseTime_ + std::chrono::duration_cast<MediaClock::duration>(cfg_.ptime * (ext - baseSeq_));
}

void JitterBuffer::grow(std::chrono::milliseconds by) {
  stableFrames_ = 0;
  by = std::min(by, cfg_.maxDelay - delay_);
  if (by.count() <= 0) return;
  delay_ += by;
  baseTime_ += by;
}

void JitterBuffer::startStream(std::int64_t ext, MediaTime arrival) {
  queue_.clear();
  started_ = true;
  played_ = false;
  baseSeq_ = next_ = highest_ = ext;
  baseTime_ = arrival + delay_;
  stableFrames_ = 0;
  playedMask_ = 0;
}

void JitterBuffer::push(std::uint16_t sequence, std::uint32_t rtpTimestamp, std::span<const std::uint8_t> payload,
                        MediaTime arrival) {
  ++stats_.received;
  std::int64_t ext = unwrap(sequence);
  if (!started_) {
    startStream(ext, arrival);
  } else if (ext > highest_ + kResyncFrames || ext < next_ - kResyncFrames) {
    startStream(ext, arrival);
  } else if (ext < next_) {
    if (!played_) {
      // Reordered ahead of the first packet before playout began: re-anchor on it.
      baseSeq_ = next_ = ext;
    } else {
      const std::int64_t back = next_ - 1 - ext;
      if (back < 64 && ((playedMask_ >> back) & 1U) != 0) {
        ++stats_.duplicates;  // a copy of a frame we already played
        return;
      }
      ++stats_.late;
      const auto lateness = std::chrono::duration_cast<std::chrono::milliseconds>(arrival - dueTime(ext));
      const auto steps = std::max<std::int64_t>(1, (lateness.count() + cfg_.ptime.count() - 1) / cfg_.ptime.count());
      grow(cfg_.ptime * steps);
      return;
    }
  }
  if (queue_.count(ext) != 0) {
    ++stats_.duplicates;
    return;
  }
  queue_.emplace(ext, Entry{rtpTimestamp, std::vector<std::uint8_t>(payload.begin(), payload.end())});
  highest_ = std::max(highest_, ext);
  while (queue_.size() > capacity_) {
    queue_.erase(queue_.begin());
    ++stats_.overflowed;
  }
}

PopResult JitterBuffer::pop(MediaTime now) {
  PopResult result;
  if (!started_ || now < dueTime(next_)) return result;
  played_ = true;
  ++stableFrames_;
  const auto it = queue_.find(next_);
  bool good = false;
  if (it != queue_.end()) {
    result.kind = PopKind::Frame;
    result.payload = std::move(it->second.payload);
    result.rtpTimestamp = it->second.rtpTimestamp;
    queue_.erase(it);
    ++stats_.played;
    good = true;
  } else {
    result.kind = PopKind::Missing;
    ++stats_.lost;
    if (queue_.empty()) {
      ++stats_.underruns;
      grow(cfg_.ptime);
    }
  }
  playedMask_ = (playedMask_ << 1) | (good ? 1U : 0U);
  ++next_;
  if (stableFrames_ >= cfg_.shrinkAfterFrames && delay_ > cfg_.minDelay) {
    const auto step = std::min(cfg_.shrinkStep, delay_ - cfg_.minDelay);
    delay_ -= step;
    baseTime_ -= step;
    stableFrames_ = 0;
  }
  return result;
}

JitterStats JitterBuffer::stats() const {
  JitterStats s = stats_;
  s.currentDelay = delay_;
  s.depth = queue_.size();
  return s;
}

Plc::Plc(int attenuationPct, int maxLosses)
    : attenuationPct_(std::clamp(attenuationPct, 0, 100)), maxLosses_(std::max(0, maxLosses)) {}

void Plc::goodFrame(std::span<const std::int16_t> frame) {
  last_.assign(frame.begin(), frame.end());
  losses_ = 0;
  gainQ15_ = 32768;
}

void Plc::conceal(std::span<std::int16_t> out) {
  ++losses_;
  gainQ15_ = gainQ15_ * attenuationPct_ / 100;
  std::fill(out.begin(), out.end(), static_cast<std::int16_t>(0));
  if (losses_ >= maxLosses_ || last_.empty()) return;
  const std::size_t n = std::min(out.size(), last_.size());
  for (std::size_t i = 0; i < n; ++i) {
    out[i] = static_cast<std::int16_t>((static_cast<std::int32_t>(last_[i]) * gainQ15_) >> 15);
  }
}

void Plc::reset() {
  last_.clear();
  losses_ = 0;
  gainQ15_ = 32768;
}

}  // namespace phone::media
