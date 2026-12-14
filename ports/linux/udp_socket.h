// ---------------------------------------------------------------------------
// File:        ports/linux/udp_socket.h
// Created:     2026-12-14
// Description: Linux implementation of hal::DatagramSocket: one non-blocking
//              UDP socket bound to a port on all interfaces. The owner polls
//              fd() and calls dispatch() when it is readable; dispatch() never
//              blocks and is where the handler runs.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "hal/datagram_socket.h"

namespace phone::linux_port {

class UdpSocket final : public hal::DatagramSocket {
 public:
  // nullptr (and *error filled) when the socket cannot be created or bound.
  static std::unique_ptr<UdpSocket> create(std::uint16_t port, std::string* error = nullptr);
  ~UdpSocket() override;
  UdpSocket(const UdpSocket&) = delete;
  UdpSocket& operator=(const UdpSocket&) = delete;

  bool sendTo(const std::string& host, std::uint16_t port, std::span<const std::uint8_t> data) override;
  void setHandler(Handler handler) override { handler_ = std::move(handler); }

  int fd() const noexcept { return fd_; }
  void dispatch();
  std::uint16_t port() const noexcept { return port_; }

 private:
  UdpSocket(int fd, std::uint16_t port) : fd_(fd), port_(port) {}
  int fd_;
  std::uint16_t port_;
  Handler handler_;
};

}  // namespace phone::linux_port
