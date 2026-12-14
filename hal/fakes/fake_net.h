// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_net.h
// Created:     2026-12-14
// Description: Fake NetIf for tests: stores the interface address, DHCP server pool, DHCP
//              client state and the subnets the test says are visible.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <vector>

#include "hal/net_if.h"

namespace phone::hal {

class FakeNetIf final : public NetIf {
 public:
  void setStaticAddress(const Ipv4Interface& address) override { address_ = address; }
  std::optional<Ipv4Interface> address() const override { return address_; }
  void startDhcpServer(const DhcpPool& pool) override { pool_ = pool; }
  void stopDhcpServer() override { pool_.reset(); }
  void startDhcpClient() override { dhcpClient_ = true; }
  void stopDhcpClient() override { dhcpClient_ = false; }
  std::vector<Ipv4Subnet> visibleSubnets() const override { return visible_; }

  // Test controls and observers.
  void setVisibleSubnets(std::vector<Ipv4Subnet> subnets) { visible_ = std::move(subnets); }
  const std::optional<DhcpPool>& dhcpPool() const { return pool_; }
  bool dhcpClientRunning() const { return dhcpClient_; }

 private:
  std::optional<Ipv4Interface> address_;
  std::optional<DhcpPool> pool_;
  bool dhcpClient_{false};
  std::vector<Ipv4Subnet> visible_;
};

}  // namespace phone::hal
