// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/air_transport.h
// Created:     2026-12-14
// Description: Interface of the shared "air" that emulated Wi-Fi units talk
//              over: broadcast a datagram to everyone, get datagrams from
//              others. Real implementation: UDP multicast between containers.
//              Test implementation: in-memory hub (loopback_air.h).
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <string_view>

namespace phone::emulation {

// A datagram sent here reaches every unit on the air, including the sender
// (receivers ignore messages that name their own MAC as the source). Datagrams
// are delivered only from dispatch(), never from inside send().
class AirTransport {
 public:
  using Handler = std::function<void(std::string_view datagram)>;

  virtual ~AirTransport() = default;
  virtual void setHandler(Handler handler) = 0;
  virtual bool send(std::string_view datagram) = 0;

  // Readable file descriptor for poll()/epoll, or -1 for an in-memory transport.
  virtual int fd() const = 0;
  // Deliver every datagram that is waiting. Never blocks.
  virtual void dispatch() = 0;
};

}  // namespace phone::emulation
