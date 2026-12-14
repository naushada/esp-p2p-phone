// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/esp_net_if.h
// Created:     2026-12-14
// Description: hal::NetIf on esp_netif: the leader gives the AP interface a
//              static address and runs the built-in DHCP server with the
//              planned lease range; the follower runs the DHCP client on the
//              station interface. There is no uplink, so no other subnets are
//              visible.
// ---------------------------------------------------------------------------
#pragma once
#include "esp_netif.h"
#include "hal/net_if.h"

namespace phone::esp {

class EspNetIf final : public hal::NetIf {
 public:
  void setStaticAddress(const hal::Ipv4Interface& address) override;
  std::optional<hal::Ipv4Interface> address() const override;
  void startDhcpServer(const hal::DhcpPool& pool) override;
  void stopDhcpServer() override;
  void startDhcpClient() override;
  void stopDhcpClient() override;
  std::vector<hal::Ipv4Subnet> visibleSubnets() const override { return {}; }

 private:
  static esp_netif_t* ap();
  static esp_netif_t* sta();
  bool staticSet_{false};
  hal::Ipv4Interface static_{};
};

}  // namespace phone::esp
