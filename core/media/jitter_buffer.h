// ---------------------------------------------------------------------------
// File:        core/media/jitter_buffer.h
// Created:     2026-12-14
// Description: Adaptive jitter buffer for fixed-duration frames (one RTP packet per ptime)
//              plus a Plc helper that conceals lost frames. Deterministic: all behaviour
//              is driven by the time points passed in; no threads, no clocks read.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace phone::media {

using MediaClock = std::chrono::steady_clock;
using MediaTime = MediaClock::time_point;

struct JitterConfig {
  std::chrono::milliseconds ptime{20};
  std::chrono::milliseconds minDelay{40};   // initial playout delay and the floor
  std::chrono::milliseconds maxDelay{200};  // ceiling; also bounds memory (maxDelay/ptime frames)
  int shrinkAfterFrames{250};               // stable frames (no late/underrun) before shrinking one step
  std::chrono::milliseconds shrinkStep{10};
};

struct JitterStats {
  std::uint64_t received{0};     // every push() call
  std::uint64_t lost{0};         // sequence numbers declared missing at their playout time
  std::uint64_t late{0};         // arrived after their playout time (dropped)
  std::uint64_t duplicates{0};   // same sequence still queued (dropped)
  std::uint64_t underruns{0};    // playout time reached with nothing queued at all
  std::uint64_t overflowed{0};   // oldest frames dropped because the buffer was full
  std::uint64_t played{0};       // frames returned to the caller
  std::chrono::milliseconds currentDelay{0};
  std::size_t depth{0};          // frames queued now
};

enum class PopKind { Nothing, Frame, Missing };

struct PopResult {
  PopKind kind{PopKind::Nothing};
  std::vector<std::uint8_t> payload;  // valid for Frame
  std::uint32_t rtpTimestamp{0};      // valid for Frame
};

class JitterBuffer {
 public:
  explicit JitterBuffer(const JitterConfig& config = {});

  // Offer a received packet. 16-bit sequence wraparound is handled internally.
  void push(std::uint16_t sequence, std::uint32_t rtpTimestamp, std::span<const std::uint8_t> payload,
            MediaTime arrival);

  // Call at (or after) each playout tick; call repeatedly until Nothing to catch up.
  //   Nothing : the next frame is not due yet (or no packet has arrived)
  //   Frame   : the next frame in sequence
  //   Missing : the next frame is due but absent: conceal it (PLC)
  PopResult pop(MediaTime now);

  // Forget everything (new stream); statistics are kept, delay returns to minDelay.
  void reset();

  JitterStats stats() const;
  std::chrono::milliseconds currentDelay() const noexcept { return delay_; }
  std::size_t capacity() const noexcept { return capacity_; }

 private:
  struct Entry {
    std::uint32_t rtpTimestamp;
    std::vector<std::uint8_t> payload;
  };

  std::int64_t unwrap(std::uint16_t sequence) const;
  MediaTime dueTime(std::int64_t ext) const;
  void grow(std::chrono::milliseconds by);
  void startStream(std::int64_t ext, MediaTime arrival);

  JitterConfig cfg_;
  std::size_t capacity_;
  std::chrono::milliseconds delay_;
  bool started_{false};
  bool played_{false};           // pop() has advanced past the first sequence
  std::int64_t next_{0};         // extended sequence due next
  std::int64_t baseSeq_{0};
  MediaTime baseTime_{};         // playout time of baseSeq_
  std::int64_t highest_{0};      // highest extended sequence seen
  int stableFrames_{0};
  std::uint64_t playedMask_{0};  // bit i: sequence (next_-1-i) was played as a Frame
  std::map<std::int64_t, Entry> queue_;
  JitterStats stats_;
};

// Packet-loss concealment on decoded PCM: repeat the last good frame, attenuated more
// at each consecutive loss, and output silence once `maxLosses` frames in a row were
// concealed. A good frame resets the run.
class Plc {
 public:
  explicit Plc(int attenuationPct = 70, int maxLosses = 5);

  void goodFrame(std::span<const std::int16_t> frame);
  // Fill `out` with the concealment for one lost frame.
  void conceal(std::span<std::int16_t> out);
  int consecutiveLosses() const noexcept { return losses_; }
  void reset();

 private:
  int attenuationPct_;
  int maxLosses_;
  int losses_{0};
  int gainQ15_{32768};
  std::vector<std::int16_t> last_;
};

}  // namespace phone::media
