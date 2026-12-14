#include "net/peer_directory.h"

namespace phone::net {

void PeerDirectory::dropIfUnused(hal::Ipv4Address ip) {
  auto it = entries_.find(ip);
  if (it != entries_.end() && !it->second.leased && !it->second.advertised) entries_.erase(it);
}

void PeerDirectory::leaseGranted(const hal::MacAddress& mac, hal::Ipv4Address ip) {
  // The same MAC on a new address moves the lease.
  for (auto& [addr, e] : entries_) {
    if (e.mac == mac && addr != ip) {
      e.mac.reset();
      e.leased = false;
    }
  }
  for (auto it = entries_.begin(); it != entries_.end();) {
    const bool stale = !it->second.leased && !it->second.advertised;
    it = stale ? entries_.erase(it) : std::next(it);
  }
  auto& e = entries_[ip];
  e.ip = ip;
  e.mac = mac;
  e.leased = true;
}

void PeerDirectory::leaseEnded(const hal::MacAddress& mac) {
  std::vector<hal::Ipv4Address> touched;
  for (auto& [addr, e] : entries_) {
    if (e.mac == mac) {
      e.mac.reset();
      e.leased = false;
      touched.push_back(addr);
    }
  }
  for (auto a : touched) dropIfUnused(a);
}

void PeerDirectory::advertised(const std::string& name, hal::Ipv4Address ip, const std::string& role,
                               std::uint16_t sipPort) {
  for (auto& [addr, e] : entries_) {  // the same name on a new address replaces the old one
    if (e.name == name && addr != ip) {
      e.name.clear();
      e.advertised = false;
    }
  }
  for (auto it = entries_.begin(); it != entries_.end();) {
    const bool stale = !it->second.leased && !it->second.advertised;
    it = stale ? entries_.erase(it) : std::next(it);
  }
  auto& e = entries_[ip];
  e.ip = ip;
  e.name = name;
  e.role = role;
  e.sipPort = sipPort;
  e.advertised = true;
}

void PeerDirectory::advertisementGone(const std::string& name) {
  std::vector<hal::Ipv4Address> touched;
  for (auto& [addr, e] : entries_) {
    if (e.advertised && e.name == name) {
      e.advertised = false;
      e.name.clear();
      e.role.clear();
      e.sipPort = 0;
      touched.push_back(addr);
    }
  }
  for (auto a : touched) dropIfUnused(a);
}

std::vector<PeerEntry> PeerDirectory::peers() const {
  std::vector<PeerEntry> out;
  for (const auto& [addr, e] : entries_) out.push_back(e);
  return out;
}

std::optional<PeerEntry> PeerDirectory::byName(const std::string& name) const {
  for (const auto& [addr, e] : entries_) {
    if (e.advertised && e.name == name) return e;
  }
  return std::nullopt;
}

std::optional<PeerEntry> PeerDirectory::byIp(hal::Ipv4Address ip) const {
  auto it = entries_.find(ip);
  if (it == entries_.end()) return std::nullopt;
  return it->second;
}

}  // namespace phone::net
