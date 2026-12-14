#include "media/rtp_packet.h"

namespace phone::media {

std::vector<std::uint8_t> serialize(const RtpHeader& h, std::span<const std::uint8_t> payload) {
  std::vector<std::uint8_t> out;
  out.reserve(kRtpFixedHeaderSize + payload.size());
  out.push_back(0x80);  // V=2, P=0, X=0, CC=0
  out.push_back(static_cast<std::uint8_t>((h.marker ? 0x80 : 0x00) | (h.payloadType & 0x7F)));
  out.push_back(static_cast<std::uint8_t>(h.sequence >> 8));
  out.push_back(static_cast<std::uint8_t>(h.sequence & 0xFF));
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>((h.timestamp >> shift) & 0xFF));
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>((h.ssrc >> shift) & 0xFF));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

std::optional<RtpPacket> parse(std::span<const std::uint8_t> d) {
  if (d.size() < kRtpFixedHeaderSize) return std::nullopt;
  if ((d[0] >> 6) != 2) return std::nullopt;
  const bool padding = (d[0] & 0x20) != 0;
  const bool extension = (d[0] & 0x10) != 0;
  const std::size_t csrcCount = d[0] & 0x0F;

  RtpPacket pkt;
  pkt.header.marker = (d[1] & 0x80) != 0;
  pkt.header.payloadType = d[1] & 0x7F;
  pkt.header.sequence = static_cast<std::uint16_t>((d[2] << 8) | d[3]);
  pkt.header.timestamp = (static_cast<std::uint32_t>(d[4]) << 24) | (static_cast<std::uint32_t>(d[5]) << 16) |
                         (static_cast<std::uint32_t>(d[6]) << 8) | d[7];
  pkt.header.ssrc = (static_cast<std::uint32_t>(d[8]) << 24) | (static_cast<std::uint32_t>(d[9]) << 16) |
                    (static_cast<std::uint32_t>(d[10]) << 8) | d[11];

  std::size_t offset = kRtpFixedHeaderSize + csrcCount * 4;
  if (offset > d.size()) return std::nullopt;
  if (extension) {
    if (offset + 4 > d.size()) return std::nullopt;
    const std::size_t words = static_cast<std::size_t>((d[offset + 2] << 8) | d[offset + 3]);
    offset += 4 + words * 4;
    if (offset > d.size()) return std::nullopt;
  }
  std::size_t end = d.size();
  if (padding) {
    if (end <= offset) return std::nullopt;
    const std::size_t pad = d[end - 1];
    if (pad == 0 || pad > end - offset) return std::nullopt;
    end -= pad;
  }
  pkt.payload.assign(d.begin() + static_cast<std::ptrdiff_t>(offset), d.begin() + static_cast<std::ptrdiff_t>(end));
  return pkt;
}

RtpPacketizer::RtpPacketizer(std::uint32_t ssrc, std::uint8_t payloadType, std::chrono::milliseconds ptime,
                             std::uint16_t initialSequence, std::uint32_t initialTimestamp, int sampleRate)
    : ssrc_(ssrc),
      payloadType_(payloadType),
      samplesPerPacket_(static_cast<std::uint32_t>(ptime.count() * sampleRate / 1000)),
      sequence_(initialSequence),
      timestamp_(initialTimestamp) {}

RtpHeader RtpPacketizer::nextHeader() {
  RtpHeader h;
  h.payloadType = payloadType_;
  h.marker = first_;
  h.sequence = sequence_;
  h.timestamp = timestamp_;
  h.ssrc = ssrc_;
  first_ = false;
  sequence_ = static_cast<std::uint16_t>(sequence_ + 1);
  timestamp_ += samplesPerPacket_;  // unsigned: wraps modulo 2^32
  return h;
}

std::vector<std::uint8_t> RtpPacketizer::next(std::span<const std::uint8_t> payload) {
  return serialize(nextHeader(), payload);
}

void RtpPacketizer::reset(std::uint16_t initialSequence, std::uint32_t initialTimestamp) {
  sequence_ = initialSequence;
  timestamp_ = initialTimestamp;
  first_ = true;
}

}  // namespace phone::media
