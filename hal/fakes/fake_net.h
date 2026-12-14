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
  std::vector<Ipv4Subnet> visibleSubnets() const override { return visible_; }

  // Test controls and observers.
  void setVisibleSubnets(std::vector<Ipv4Subnet> subnets) { visible_ = std::move(subnets); }
  const std::optional<DhcpPool>& dhcpPool() const { return pool_; }

 private:
  std::optional<Ipv4Interface> address_;
  std::optional<DhcpPool> pool_;
  std::vector<Ipv4Subnet> visible_;
};

}  // namespace phone::hal
