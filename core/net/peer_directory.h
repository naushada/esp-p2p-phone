// ---------------------------------------------------------------------------
// File:        core/net/peer_directory.h
// Created:     2026-12-14
// Description: Who else is on the network (DESIGN 10). Merges what the
//              leader's DHCP leases know (MAC, IP) with what mDNS knows
//              (name, role, SIP port) into one entry per address. An entry
//              lives while either source still reports it. Pure logic.
// ---------------------------------------------------------------------------
#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "hal/net_types.h"

namespace phone::net {

struct PeerEntry {
  hal::Ipv4Address ip;
  std::optional<hal::MacAddress> mac;  // from a DHCP lease
  std::string name;                    // "phone-00000b.local", from mDNS; empty until seen
  std::string role;                    // "leader" / "follower", from mDNS
  std::uint16_t sipPort{0};            // from mDNS; 0 until seen
  bool leased{false};
  bool advertised{false};
};

class PeerDirectory {
 public:
  void leaseGranted(const hal::MacAddress& mac, hal::Ipv4Address ip);
  void leaseEnded(const hal::MacAddress& mac);
  void advertised(const std::string& name, hal::Ipv4Address ip, const std::string& role, std::uint16_t sipPort);
  void advertisementGone(const std::string& name);

  // Ordered by address.
  std::vector<PeerEntry> peers() const;
  std::optional<PeerEntry> byName(const std::string& name) const;
  std::optional<PeerEntry> byIp(hal::Ipv4Address ip) const;
  std::size_t size() const { return entries_.size(); }

 private:
  void dropIfUnused(hal::Ipv4Address ip);
  std::map<hal::Ipv4Address, PeerEntry> entries_;
};

}  // namespace phone::net
