// ---------------------------------------------------------------------------
// File:        hal/datagram_socket.h
// Created:     2026-12-14
// Description: A bound UDP socket as the core sees it: send a datagram to a
//              host and port, and get received datagrams through a handler.
//              Used for SIP and RTP. The port owns the descriptor and calls
//              the handler from its event loop, never from inside sendTo().
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace phone::hal {

class DatagramSocket {
 public:
  using Handler = std::function<void(const std::string& fromHost, std::uint16_t fromPort,
                                     std::span<const std::uint8_t> data)>;

  virtual ~DatagramSocket() = default;
  // Never blocks. `host` is an IPv4 literal or a name the port can resolve.
  virtual bool sendTo(const std::string& host, std::uint16_t port, std::span<const std::uint8_t> data) = 0;
  virtual void setHandler(Handler handler) = 0;
};

}  // namespace phone::hal
