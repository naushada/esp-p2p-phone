// ---------------------------------------------------------------------------
// File:        hal/net_if.h
// Created:     2026-12-14
// Description: HAL interface for the IP layer of the Wi-Fi interface: static address,
//              DHCP server and client, and the subnets already in use elsewhere.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <vector>

#include "hal/net_types.h"

namespace phone::hal {

struct DhcpPool {
  Ipv4Address first;
  Ipv4Address last;
};

// IP layer of the Wi-Fi interface (lwIP on ESP32, the container NIC on Linux).
class NetIf {
 public:
  virtual ~NetIf() = default;
  virtual void setStaticAddress(const Ipv4Interface& address) = 0;
  virtual std::optional<Ipv4Interface> address() const = 0;
  virtual void startDhcpServer(const DhcpPool& pool) = 0;
  virtual void stopDhcpServer() = 0;
  // Follower side: ask the leader's DHCP server for an address.
  virtual void startDhcpClient() = 0;
  virtual void stopDhcpClient() = 0;
  // Subnets already in use by other interfaces or routes, for collision avoidance.
  virtual std::vector<Ipv4Subnet> visibleSubnets() const = 0;
};

}  // namespace phone::hal
