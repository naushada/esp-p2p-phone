#include "esp_net_if.h"

#include <arpa/inet.h>

#include "dhcpserver/dhcpserver.h"
#include "esp_log.h"

namespace phone::esp {

namespace {
const char* TAG = "netif";
std::uint32_t toNet(hal::Ipv4Address a) { return htonl(a.value); }
hal::Ipv4Address fromNet(std::uint32_t v) { return hal::Ipv4Address{ntohl(v)}; }
int prefixOf(std::uint32_t netMask) {
  std::uint32_t m = ntohl(netMask);
  int n = 0;
  while (m & 0x80000000u) {
    ++n;
    m <<= 1;
  }
  return n;
}
}  // namespace

esp_netif_t* EspNetIf::ap() { return esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"); }
esp_netif_t* EspNetIf::sta() { return esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"); }

void EspNetIf::setStaticAddress(const hal::Ipv4Interface& address) {
  esp_netif_dhcps_stop(ap());  // the server must be stopped to change the address; the error if it was off is fine
  esp_netif_ip_info_t info{};
  info.ip.addr = toNet(address.address);
  info.gw.addr = info.ip.addr;
  info.netmask.addr = htonl(address.subnet().mask());
  const auto err = esp_netif_set_ip_info(ap(), &info);
  if (err != ESP_OK) ESP_LOGW(TAG, "set_ip_info failed: %s", esp_err_to_name(err));
  static_ = address;
  staticSet_ = err == ESP_OK;
}

std::optional<hal::Ipv4Interface> EspNetIf::address() const {
  if (staticSet_) return static_;
  esp_netif_ip_info_t info{};
  if (esp_netif_get_ip_info(sta(), &info) == ESP_OK && info.ip.addr != 0) {
    return hal::Ipv4Interface{fromNet(info.ip.addr), prefixOf(info.netmask.addr)};
  }
  return std::nullopt;
}

void EspNetIf::startDhcpServer(const hal::DhcpPool& pool) {
  esp_netif_dhcps_stop(ap());
  dhcps_lease_t lease{};
  lease.enable = true;
  lease.start_ip.addr = toNet(pool.first);
  lease.end_ip.addr = toNet(pool.last);
  auto err = esp_netif_dhcps_option(ap(), ESP_NETIF_OP_SET, ESP_NETIF_REQUESTED_IP_ADDRESS, &lease, sizeof lease);
  if (err != ESP_OK) ESP_LOGW(TAG, "dhcps lease range failed: %s", esp_err_to_name(err));
  err = esp_netif_dhcps_start(ap());
  if (err != ESP_OK) ESP_LOGW(TAG, "dhcps start failed: %s", esp_err_to_name(err));
}

void EspNetIf::stopDhcpServer() { esp_netif_dhcps_stop(ap()); }

void EspNetIf::startDhcpClient() {
  staticSet_ = false;  // a follower's address comes from the leader
  esp_netif_dhcpc_stop(sta());
  const auto err = esp_netif_dhcpc_start(sta());
  if (err != ESP_OK) ESP_LOGW(TAG, "dhcpc start failed: %s", esp_err_to_name(err));
}

void EspNetIf::stopDhcpClient() { esp_netif_dhcpc_stop(sta()); }

}  // namespace phone::esp
