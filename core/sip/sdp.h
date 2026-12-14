// ---------------------------------------------------------------------------
// File:        core/sip/sdp.h
// Created:     2026-12-14
// Description: Minimal SDP for one audio stream: build an offer or answer and
//              parse a peer's, with PCMU/PCMA codec negotiation. No I/O.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phone::sip {

enum class AudioCodec { Pcmu, Pcma };

constexpr int payloadType(AudioCodec c) { return c == AudioCodec::Pcmu ? 0 : 8; }

struct SdpSession {
  std::string address;      // connection address (IPv4 literal or name)
  std::uint16_t rtpPort{0};
  std::vector<AudioCodec> codecs;  // in preference order
  int ptimeMs{20};
  std::uint64_t sessionId{0};
  std::uint64_t sessionVersion{0};

  std::string serialize(const std::string& originUser = "-") const;
  // nullopt when there is no usable audio line (no m=audio, port 0, no PCMU/PCMA, no address).
  static std::optional<SdpSession> parse(std::string_view body);
};

// First codec of `ours` (our preference) that `theirs` also offers.
std::optional<AudioCodec> negotiate(const std::vector<AudioCodec>& ours, const std::vector<AudioCodec>& theirs);

}  // namespace phone::sip
