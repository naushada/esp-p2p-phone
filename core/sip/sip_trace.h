// ---------------------------------------------------------------------------
// File:        core/sip/sip_trace.h
// Created:     2026-12-15
// Description: One log line per SIP message, as a single-line JSON record in the format of the stun
//              project: {"uptime_ms":..,"level":"debug","module":"sip","unit":..,"peer":..,
//              "message":"SIP OUT text=<text> hex=<bytes>"}. The text is the message with CR LF
//              escaped and digest responses masked, so it stays on one line; hex is the exact bytes,
//              unmasked, and only present when asked for (it is what makes a call replayable).
//              Pure functions: no I/O, no clock. The wall-clock timestamp is added by the host tool
//              that collects the serial log (the units have no real-time clock).
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace phone::sip {

struct TraceRecord {
  bool outgoing{false};
  std::int64_t uptimeMs{0};
  std::string unit;      // our unit name (the SIP user)
  std::string peer;      // "host:port" of the other end
  std::string_view bytes;  // the datagram, exactly as sent or received
  bool withHex{false};
};

// The datagram with the value of every digest `response="..."` replaced by `***`.
std::string maskDigestResponse(std::string_view message);

// JSON string content (no surrounding quotes): `"` `\` and control characters escaped, bytes above 0x7f
// written as \u00XX so the line is valid UTF-8 whatever the datagram held.
std::string jsonEscape(std::string_view text);

// Lower-case hex of every byte.
std::string hexEncode(std::string_view bytes);

// The whole record as one line, without a trailing newline.
std::string formatTraceLine(const TraceRecord& record);

}  // namespace phone::sip
