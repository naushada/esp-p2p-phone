// ---------------------------------------------------------------------------
// File:        core/sip/sip_message.h
// Created:     2026-12-14
// Description: SIP message model, parser and serialiser for sip-lite: requests
//              and responses, case-insensitive headers with compact forms,
//              SIP URIs, Via and CSeq helpers. Strict limits; malformed input
//              yields nullopt, never a crash. No I/O.
// ---------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace phone::sip {

constexpr std::size_t kMaxMessageBytes = 4096;  // one UDP datagram; larger is refused
constexpr std::size_t kMaxHeaders = 64;

struct SipUri {
  std::string user;  // may be empty
  std::string host;  // IPv4 literal or name such as unit-a.local
  std::uint16_t port{0};  // 0: not given (default 5060)
  bool operator==(const SipUri&) const = default;
  std::string toString() const;  // sip:user@host[:port]
  static std::optional<SipUri> parse(std::string_view text);  // sip: only; parameters and headers are dropped
};

// "Display Name" <sip:uri>;tag=x   or   sip:uri;tag=x
struct NameAddr {
  std::string display;
  SipUri uri;
  std::string tag;  // the tag parameter of the header, empty when absent
  static std::optional<NameAddr> parse(std::string_view text);
};

struct Via {
  std::string host;
  std::uint16_t port{0};
  std::string branch;
  static std::optional<Via> parse(std::string_view text);  // SIP/2.0/UDP host[:port];branch=z9hG4bK...
};

struct CSeq {
  std::uint32_t number{0};
  std::string method;
  static std::optional<CSeq> parse(std::string_view text);
};

class SipMessage {
 public:
  bool isRequest{true};
  std::string method;      // request
  std::string requestUri;  // request, kept as text
  int status{0};           // response
  std::string reason;      // response
  std::vector<std::pair<std::string, std::string>> headers;  // order kept; names as written
  std::string body;

  // Case-insensitive; the compact forms (v f t i m c l) match their long names.
  std::optional<std::string> header(std::string_view name) const;
  std::vector<std::string> headerAll(std::string_view name) const;
  void addHeader(std::string name, std::string value) { headers.emplace_back(std::move(name), std::move(value)); }
  void setHeader(std::string_view name, std::string value);  // replaces the first, or appends

  std::string serialize() const;  // CRLF line ends, Content-Length computed from the body
  static std::optional<SipMessage> parse(std::string_view datagram);
};

SipMessage makeRequest(std::string method, std::string requestUri);
SipMessage makeResponse(int status, std::string reason);
const char* defaultReason(int status);

}  // namespace phone::sip
