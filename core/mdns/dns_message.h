// ---------------------------------------------------------------------------
// File:        core/mdns/dns_message.h
// Created:     2026-12-14
// Description: DNS wire codec for multicast DNS: header, questions and the
//              record types the phone uses (A, PTR, SRV, TXT). Decoding
//              follows name-compression pointers with loop and bounds checks
//              and never reads past the datagram; unknown record types are
//              skipped. Encoding writes plain (uncompressed) names. Names are
//              lowercase, dotted, without the trailing dot. No I/O.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace phone::mdns {

constexpr std::size_t kMaxDnsPacket = 1472;  // one Ethernet frame of UDP payload

enum class DnsType : std::uint16_t { A = 1, PTR = 12, TXT = 16, SRV = 33, Any = 255 };

struct DnsQuestion {
  std::string name;
  DnsType type{DnsType::A};
  bool operator==(const DnsQuestion&) const = default;
};

struct DnsRecord {
  std::string name;
  DnsType type{DnsType::A};
  std::uint32_t ttl{120};
  bool cacheFlush{false};
  std::string ip;                    // A: dotted quad
  std::string target;                // PTR: instance name; SRV: host name
  std::uint16_t port{0};             // SRV
  std::uint16_t priority{0};         // SRV
  std::uint16_t weight{0};           // SRV
  std::vector<std::string> txt;      // TXT: "key=value" strings
  bool operator==(const DnsRecord&) const = default;
};

struct DnsMessage {
  std::uint16_t id{0};
  bool response{false};
  std::vector<DnsQuestion> questions;
  std::vector<DnsRecord> answers;
  std::vector<DnsRecord> additional;
};

// Empty result when a name or string is too long, or the packet would exceed kMaxDnsPacket.
std::optional<std::vector<std::uint8_t>> encodeDns(const DnsMessage& message);
// nullopt for anything malformed or truncated.
std::optional<DnsMessage> decodeDns(std::span<const std::uint8_t> data);

std::string lowerCase(std::string s);

}  // namespace phone::mdns
