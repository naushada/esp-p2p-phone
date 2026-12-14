// ---------------------------------------------------------------------------
// File:        ports/linux/multicast_socket.h
// Created:     2026-12-14
// Description: Linux hal::DatagramSocket joined to an IPv4 multicast group on
//              the interface that owns a given local address (used for mDNS:
//              224.0.0.251:5353). Address and port reuse are on so it can
//              coexist with other responders. Own packets are not looped
//              back. The owner polls fd() and calls dispatch().
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "hal/datagram_socket.h"

namespace phone::linux_port {

class MulticastSocket final : public hal::DatagramSocket {
 public:
  static std::unique_ptr<MulticastSocket> create(const std::string& group, std::uint16_t port,
                                                 const std::string& localAddress, std::string* error = nullptr);
  ~MulticastSocket() override;
  MulticastSocket(const MulticastSocket&) = delete;
  MulticastSocket& operator=(const MulticastSocket&) = delete;

  bool sendTo(const std::string& host, std::uint16_t port, std::span<const std::uint8_t> data) override;
  void setHandler(Handler handler) override { handler_ = std::move(handler); }

  int fd() const noexcept { return fd_; }
  void dispatch();  // never blocks

 private:
  explicit MulticastSocket(int fd) : fd_(fd) {}
  int fd_{-1};
  Handler handler_;
};

}  // namespace phone::linux_port
