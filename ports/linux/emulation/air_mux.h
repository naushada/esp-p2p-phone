// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/air_mux.h
// Created:     2026-12-14
// Description: Fans one AirTransport out to several listeners (the emulated
//              Wi-Fi and the emulated DHCP both need every datagram). Decodes
//              each datagram once; malformed datagrams are counted and dropped.
// ---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <functional>
#include <vector>

#include "air_messages.h"
#include "air_transport.h"

namespace phone::emulation {

class AirMux {
 public:
  using Listener = std::function<void(const Message&)>;

  // Installs itself as the transport's handler. The transport must outlive the mux.
  explicit AirMux(AirTransport& transport);
  ~AirMux();
  AirMux(const AirMux&) = delete;
  AirMux& operator=(const AirMux&) = delete;

  // Listeners are called in subscription order for every valid message, including
  // messages this unit sent itself (listeners ignore their own MAC).
  void subscribe(Listener listener);
  bool send(const Message& message);

  std::size_t malformedCount() const noexcept { return malformed_; }

 private:
  AirTransport& transport_;
  std::vector<Listener> listeners_;
  std::size_t malformed_{0};
};

}  // namespace phone::emulation
