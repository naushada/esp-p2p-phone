// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/udp_multicast_air.h
// Created:     2026-12-14
// Description: AirTransport over UDP multicast. Every unit (process or
//              container on the same network) joins one group:port and sees
//              every datagram, including its own. No thread: the owner polls
//              fd() and calls dispatch().
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "air_transport.h"

namespace phone::emulation {

struct UdpAirOptions {
  std::string group{"239.255.77.77"};
  std::uint16_t port{47077};
  std::string interfaceAddress{"0.0.0.0"};  // 0.0.0.0: let the kernel choose
  int ttl{1};
};

class UdpMulticastAir final : public AirTransport {
 public:
  // Returns nullptr and fills *error (when given) on failure.
  static std::unique_ptr<UdpMulticastAir> create(const UdpAirOptions& options, std::string* error = nullptr);

  ~UdpMulticastAir() override;
  UdpMulticastAir(const UdpMulticastAir&) = delete;
  UdpMulticastAir& operator=(const UdpMulticastAir&) = delete;

  void setHandler(Handler handler) override { handler_ = std::move(handler); }
  bool send(std::string_view datagram) override;
  int fd() const override { return fd_; }
  void dispatch() override;

 private:
  UdpMulticastAir(int fd, std::uint32_t groupAddress, std::uint16_t port) : fd_(fd), group_(groupAddress), port_(port) {}

  int fd_{-1};
  std::uint32_t group_{0};  // network byte order
  std::uint16_t port_{0};   // host byte order
  Handler handler_;
};

}  // namespace phone::emulation
