// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/emulated_net_if.h
// Created:     2026-12-14
// Description: NetIf for the container test rig. Addresses are applied with
//              `ip addr` through a CommandRunner; the DHCP server and client
//              exchange DhcpRequest/DhcpAck messages over the emulated air.
//              Driven by the event loop through tick() and nextWake().
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "air_mux.h"
#include "command_runner.h"
#include "hal/clock.h"
#include "hal/net_if.h"
#include "hal/net_types.h"

namespace phone::emulation {

struct EmulatedNetIfOptions {
  std::string interfaceName{"eth0"};
  std::chrono::milliseconds dhcpRetry{1000};
};

// Real interface list from getifaddrs: IPv4 only, no loopback, no down interfaces.
std::vector<hal::Ipv4Interface> listSystemInterfaces();

class EmulatedNetIf final : public hal::NetIf {
 public:
  using InterfaceLister = std::function<std::vector<hal::Ipv4Interface>()>;

  EmulatedNetIf(AirMux& air, const hal::Clock& clock, hal::MacAddress selfMac, CommandRunner& runner,
                EmulatedNetIfOptions options = {}, InterfaceLister interfaceLister = {});
  EmulatedNetIf(const EmulatedNetIf&) = delete;
  EmulatedNetIf& operator=(const EmulatedNetIf&) = delete;

  void setStaticAddress(const hal::Ipv4Interface& address) override;
  std::optional<hal::Ipv4Interface> address() const override { return managed_; }
  void startDhcpServer(const hal::DhcpPool& pool) override;
  void stopDhcpServer() override;
  void startDhcpClient() override;
  void stopDhcpClient() override;
  std::vector<hal::Ipv4Subnet> visibleSubnets() const override;

  // Resend the DHCP request when the retry time has come.
  void tick();
  // When tick() next has work, or nullopt when nothing is pending.
  std::optional<hal::Clock::TimePoint> nextWake() const;

 private:
  void onMessage(const Message& message);
  void onRequest(const DhcpRequest& request);
  void onAck(const DhcpAck& ack);
  bool applyAddress(const hal::Ipv4Interface& address);
  bool removeAddress(const hal::Ipv4Interface& address);
  void sendDhcpRequest();
  std::vector<std::string> addrCommand(const char* verb, const hal::Ipv4Interface& address) const;

  AirMux& air_;
  const hal::Clock& clock_;
  hal::MacAddress self_;
  CommandRunner& runner_;
  EmulatedNetIfOptions options_;
  InterfaceLister lister_;

  std::optional<hal::Ipv4Interface> managed_;
  bool managedFromDhcp_{false};

  std::optional<hal::DhcpPool> pool_;
  std::map<hal::MacAddress, hal::Ipv4Address> leases_;

  bool clientActive_{false};
  hal::Clock::TimePoint nextRequest_{};
};

}  // namespace phone::emulation
