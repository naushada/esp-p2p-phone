// ---------------------------------------------------------------------------
// File:        core/sip/sip_transport.h
// Created:     2026-12-14
// Description: Where SIP datagrams go. The core hands a serialised message and
//              a destination to a SipTransport; the port (UDP on Linux, lwIP on
//              the chip) sends it and feeds received datagrams back to the UA.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace phone::sip {

struct Endpoint {
  std::string host;  // IPv4 literal or a name such as unit-a.local (resolved by the transport)
  std::uint16_t port{5060};
  bool operator==(const Endpoint&) const = default;
};

class SipTransport {
 public:
  virtual ~SipTransport() = default;
  // Never blocks. Returns false when the datagram could not be sent.
  virtual bool send(const Endpoint& to, std::string_view datagram) = 0;
};

}  // namespace phone::sip
