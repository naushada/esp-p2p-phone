#include "sip/sip_trace.h"

#include <cstdio>

namespace phone::sip {

std::string maskDigestResponse(std::string_view message) {
  std::string out;
  out.reserve(message.size());
  constexpr std::string_view kKey = "response=\"";
  std::size_t pos = 0;
  while (pos < message.size()) {
    const std::size_t at = message.find(kKey, pos);
    if (at == std::string_view::npos) {
      out.append(message.substr(pos));
      break;
    }
    const std::size_t valueStart = at + kKey.size();
    const std::size_t close = message.find('"', valueStart);
    if (close == std::string_view::npos) {  // unterminated: mask to the end of the line
      out.append(message.substr(pos, valueStart - pos));
      out.append("***");
      const std::size_t eol = message.find("\r\n", valueStart);
      if (eol == std::string_view::npos) break;
      pos = eol;
      continue;
    }
    out.append(message.substr(pos, valueStart - pos));
    out.append("***");
    pos = close;  // the closing quote is copied with the rest
  }
  return out;
}

std::string jsonEscape(std::string_view text) {
  std::string out;
  out.reserve(text.size() + 16);
  for (const unsigned char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\r': out += "\\r"; break;
      case '\n': out += "\\n"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20 || c > 0x7e) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out;
}

std::string hexEncode(std::string_view bytes) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (const unsigned char c : bytes) {
    out += kDigits[c >> 4];
    out += kDigits[c & 0x0f];
  }
  return out;
}

std::string formatTraceLine(const TraceRecord& r) {
  std::string line = "{\"uptime_ms\":" + std::to_string(r.uptimeMs);
  line += ",\"level\":\"debug\",\"module\":\"sip\",\"unit\":\"" + jsonEscape(r.unit) + "\"";
  line += ",\"peer\":\"" + jsonEscape(r.peer) + "\"";
  line += ",\"message\":\"";
  line += r.outgoing ? "SIP OUT" : "SIP IN";
  line += " text=" + jsonEscape(maskDigestResponse(r.bytes));
  if (r.withHex) line += " hex=" + hexEncode(r.bytes);
  line += "\"}";
  return line;
}

}  // namespace phone::sip
