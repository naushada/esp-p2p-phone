// ---------------------------------------------------------------------------
// File:        core/media/rtp_packet.h
// Created:     2026-12-14
// Description: RTP (RFC 3550) fixed header serialize/parse (version 2; CSRC list, header
//              extension and padding are skipped on parse) and an RtpPacketizer that
//              numbers outgoing packets (sequence, timestamp, marker). Pure, no sockets.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace phone::media {

constexpr std::uint8_t kPayloadTypePcmu = 0;
constexpr std::uint8_t kPayloadTypePcma = 8;
constexpr std::size_t kRtpFixedHeaderSize = 12;

struct RtpHeader {
  std::uint8_t payloadType{0};  // 7 bits
  bool marker{false};
  std::uint16_t sequence{0};
  std::uint32_t timestamp{0};   // RTP media clock (protocol field), 8 kHz ticks for G.711
  std::uint32_t ssrc{0};
  bool operator==(const RtpHeader&) const = default;
};

struct RtpPacket {
  RtpHeader header;
  std::vector<std::uint8_t> payload;  // CSRC/extension/padding already removed
};

// 12-byte header (no CSRC, extension or padding) followed by the payload.
std::vector<std::uint8_t> serialize(const RtpHeader& header, std::span<const std::uint8_t> payload);

// nullopt for: shorter than the header, version != 2, truncated CSRC list or extension,
// padding count of 0 or larger than the bytes that remain.
std::optional<RtpPacket> parse(std::span<const std::uint8_t> data);

class RtpPacketizer {
 public:
  RtpPacketizer(std::uint32_t ssrc, std::uint8_t payloadType, std::chrono::milliseconds ptime,
                std::uint16_t initialSequence, std::uint32_t initialTimestamp, int sampleRate = 8000);

  // Header for the next packet; advances sequence (mod 2^16) and timestamp (mod 2^32).
  // The first packet after construction or reset() carries the marker bit.
  RtpHeader nextHeader();
  std::vector<std::uint8_t> next(std::span<const std::uint8_t> payload);

  // Restart a talkspurt with new random-initial values; the next packet has the marker.
  void reset(std::uint16_t initialSequence, std::uint32_t initialTimestamp);

  std::uint32_t samplesPerPacket() const noexcept { return samplesPerPacket_; }
  std::uint32_t ssrc() const noexcept { return ssrc_; }
  std::uint16_t nextSequence() const noexcept { return sequence_; }
  std::uint32_t nextTimestamp() const noexcept { return timestamp_; }

 private:
  std::uint32_t ssrc_;
  std::uint8_t payloadType_;
  std::uint32_t samplesPerPacket_;
  std::uint16_t sequence_;
  std::uint32_t timestamp_;
  bool first_{true};
};

}  // namespace phone::media
