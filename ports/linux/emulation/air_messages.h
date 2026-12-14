// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/air_messages.h
// Created:     2026-12-14
// Description: Wire messages of the emulated Wi-Fi "air" used in containers:
//              probe, probe response, auth, keepalive, beacon, disassociate and
//              the DHCP exchange. One text line per datagram; encode() and
//              decode() convert to and from the typed messages.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "hal/net_types.h"

namespace phone::emulation {

// Wire format: one datagram is one line of single-space separated words, at most
// 512 bytes. The first word names the message. An SSID is written as lower-case
// hex ("-" when empty) so it can hold any bytes. A MAC is "aa:bb:cc:dd:ee:ff".
//
//   PROBE <ssid> <srcMac>
//   PROBE_RESP <dstMac> <ssid> <apMac> <channel> <rssi>
//   AUTH <ssid> <staMac> <pskDigest>
//   AUTH_RESP <staMac> <apMac> <ok|bad_key|full>
//   KEEPALIVE <staMac> <apMac>
//   BEACON <apMac> <channel>
//   DISASSOC <fromMac> <toMac> <reason>
//   DHCP_REQ <staMac> <apMac>         (apMac 00:00:00:00:00:00 = any server)
//   DHCP_ACK <staMac> <apMac> <ip> <prefix> <gateway>

struct Probe {
  std::string ssid;  // empty: broadcast probe (hidden networks stay silent)
  hal::MacAddress src;
  bool operator==(const Probe&) const = default;
};
struct ProbeResp {
  hal::MacAddress dst;
  std::string ssid;
  hal::MacAddress ap;
  int channel{1};
  int rssi{-40};
  bool operator==(const ProbeResp&) const = default;
};
struct Auth {
  std::string ssid;
  hal::MacAddress sta;
  std::string pskDigest;  // see pskDigest(); emulation only, not security
  bool operator==(const Auth&) const = default;
};
enum class AuthResult { Ok, BadKey, Full };
struct AuthResp {
  hal::MacAddress sta;
  hal::MacAddress ap;
  AuthResult result{AuthResult::Ok};
  bool operator==(const AuthResp&) const = default;
};
struct Keepalive {
  hal::MacAddress sta;
  hal::MacAddress ap;
  bool operator==(const Keepalive&) const = default;
};
struct Beacon {
  hal::MacAddress ap;
  int channel{1};
  bool operator==(const Beacon&) const = default;
};
struct Disassoc {
  hal::MacAddress from;
  hal::MacAddress to;
  std::string reason;  // one word of [a-z_], at most 16 characters, e.g. "ap_stopped", "leave"
  bool operator==(const Disassoc&) const = default;
};
struct DhcpRequest {
  hal::MacAddress sta;
  hal::MacAddress ap;  // all zero: any DHCP server may answer (a follower's NetIf does not know the AP's MAC)
  bool operator==(const DhcpRequest&) const = default;
};
struct DhcpAck {
  hal::MacAddress sta;
  hal::MacAddress ap;
  hal::Ipv4Address ip;
  int prefix{24};
  hal::Ipv4Address gateway;
  bool operator==(const DhcpAck&) const = default;
};

using Message = std::variant<Probe, ProbeResp, Auth, AuthResp, Keepalive, Beacon, Disassoc, DhcpRequest, DhcpAck>;

constexpr std::size_t kMaxDatagram = 512;

std::string encode(const Message& message);
// nullopt for anything malformed: unknown name, wrong word count, bad MAC/hex/number, too long.
std::optional<Message> decode(std::string_view datagram);

// 16 hex digits of a 64-bit FNV-1a hash of the PSK. Lets the emulated AP check the
// key without sending it. Not a security feature.
std::string pskDigest(std::string_view psk);

}  // namespace phone::emulation
