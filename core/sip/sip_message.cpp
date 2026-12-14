#include "sip/sip_message.h"

#include <algorithm>
#include <charconv>

namespace phone::sip {

namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool equalsNoCase(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

std::string_view canonicalName(std::string_view name) {
  if (name.size() == 1) {
    switch (lower(name[0])) {
      case 'v': return "via";
      case 'f': return "from";
      case 't': return "to";
      case 'i': return "call-id";
      case 'm': return "contact";
      case 'c': return "content-type";
      case 'l': return "content-length";
      default: break;
    }
  }
  return name;
}

bool sameHeader(std::string_view a, std::string_view b) {
  return equalsNoCase(canonicalName(a), canonicalName(b));
}

std::optional<std::uint32_t> toUint(std::string_view s, std::uint32_t max) {
  std::uint32_t v = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (s.empty() || ec != std::errc() || end != s.data() + s.size() || v > max) return std::nullopt;
  return v;
}

bool validToken(std::string_view s) {
  if (s.empty()) return false;
  for (char c : s) {
    if (c <= ' ' || c == ':' || c == '"' || c == '<' || c == '>' || c == '(' || c == ')' || c == ',' || c == ';' || c == '@' ||
        c == '\\' || c == '/' || c == '[' || c == ']' || c == '?' || c == '=' || c == '{' || c == '}' || c >= 0x7F)
      return false;
  }
  return true;
}

// Value of a ;name=value parameter in text such as ";tag=x;branch=y". Empty when absent.
std::string param(std::string_view text, std::string_view name) {
  std::size_t pos = 0;
  while ((pos = text.find(';', pos)) != std::string_view::npos) {
    ++pos;
    const auto end = text.find(';', pos);
    const std::string_view item = trim(text.substr(pos, end == std::string_view::npos ? end : end - pos));
    const auto eq = item.find('=');
    if (eq != std::string_view::npos && equalsNoCase(trim(item.substr(0, eq)), name)) return std::string(trim(item.substr(eq + 1)));
  }
  return {};
}

}  // namespace

// ---- URI --------------------------------------------------------------------

std::optional<SipUri> SipUri::parse(std::string_view text) {
  text = trim(text);
  if (text.size() < 5 || !equalsNoCase(text.substr(0, 4), "sip:")) return std::nullopt;
  text.remove_prefix(4);
  if (const auto cut = text.find_first_of(";?"); cut != std::string_view::npos) text = text.substr(0, cut);
  SipUri uri;
  if (const auto at = text.find('@'); at != std::string_view::npos) {
    uri.user = std::string(text.substr(0, at));
    if (uri.user.empty()) return std::nullopt;
    text.remove_prefix(at + 1);
  }
  if (const auto colon = text.rfind(':'); colon != std::string_view::npos) {
    const auto port = toUint(text.substr(colon + 1), 65535);
    if (!port || *port == 0) return std::nullopt;
    uri.port = static_cast<std::uint16_t>(*port);
    text = text.substr(0, colon);
  }
  if (text.empty() || text.size() > 253) return std::nullopt;
  for (char c : text) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
    if (!ok) return std::nullopt;
  }
  uri.host = std::string(text);
  return uri;
}

std::string SipUri::toString() const {
  std::string s = "sip:";
  if (!user.empty()) {
    s += user;
    s += '@';
  }
  s += host;
  if (port != 0) {
    s += ':';
    s += std::to_string(port);
  }
  return s;
}

std::optional<NameAddr> NameAddr::parse(std::string_view text) {
  text = trim(text);
  NameAddr out;
  std::string_view paramsPart;
  const auto lt = text.find('<');
  if (lt != std::string_view::npos) {
    const auto gt = text.find('>', lt);
    if (gt == std::string_view::npos) return std::nullopt;
    std::string_view display = trim(text.substr(0, lt));
    if (display.size() >= 2 && display.front() == '"' && display.back() == '"') display = display.substr(1, display.size() - 2);
    out.display = std::string(display);
    const auto uri = SipUri::parse(text.substr(lt + 1, gt - lt - 1));
    if (!uri) return std::nullopt;
    out.uri = *uri;
    paramsPart = text.substr(gt + 1);
  } else {
    const auto semi = text.find(';');
    const auto uri = SipUri::parse(text.substr(0, semi));
    if (!uri) return std::nullopt;
    out.uri = *uri;
    if (semi != std::string_view::npos) paramsPart = text.substr(semi);
  }
  out.tag = param(paramsPart, "tag");
  return out;
}

std::optional<Via> Via::parse(std::string_view text) {
  text = trim(text);
  const auto space = text.find_first_of(" \t");
  if (space == std::string_view::npos) return std::nullopt;
  const std::string_view proto = text.substr(0, space);
  if (!equalsNoCase(proto, "SIP/2.0/UDP")) return std::nullopt;
  std::string_view rest = trim(text.substr(space));
  const auto semi = rest.find(';');
  std::string_view hostPart = trim(rest.substr(0, semi));
  Via via;
  if (semi != std::string_view::npos) via.branch = param(rest.substr(semi), "branch");
  if (const auto colon = hostPart.rfind(':'); colon != std::string_view::npos) {
    const auto port = toUint(hostPart.substr(colon + 1), 65535);
    if (!port) return std::nullopt;
    via.port = static_cast<std::uint16_t>(*port);
    hostPart = hostPart.substr(0, colon);
  }
  if (hostPart.empty()) return std::nullopt;
  via.host = std::string(hostPart);
  return via;
}

std::optional<CSeq> CSeq::parse(std::string_view text) {
  text = trim(text);
  const auto space = text.find_first_of(" \t");
  if (space == std::string_view::npos) return std::nullopt;
  const auto number = toUint(text.substr(0, space), 0xFFFFFFFFu);
  const std::string_view method = trim(text.substr(space));
  if (!number || !validToken(method)) return std::nullopt;
  return CSeq{*number, std::string(method)};
}

// ---- message ------------------------------------------------------------------

std::optional<std::string> SipMessage::header(std::string_view name) const {
  for (const auto& h : headers)
    if (sameHeader(h.first, name)) return h.second;
  return std::nullopt;
}

std::vector<std::string> SipMessage::headerAll(std::string_view name) const {
  std::vector<std::string> out;
  for (const auto& h : headers)
    if (sameHeader(h.first, name)) out.push_back(h.second);
  return out;
}

void SipMessage::setHeader(std::string_view name, std::string value) {
  for (auto& h : headers) {
    if (sameHeader(h.first, name)) {
      h.second = std::move(value);
      return;
    }
  }
  headers.emplace_back(std::string(name), std::move(value));
}

std::string SipMessage::serialize() const {
  std::string out;
  if (isRequest) {
    out.append(method).append(" ").append(requestUri).append(" SIP/2.0\r\n");
  } else {
    out.append("SIP/2.0 ").append(std::to_string(status)).append(" ").append(reason).append("\r\n");
  }
  for (const auto& h : headers) {
    if (sameHeader(h.first, "content-length")) continue;  // always computed
    out.append(h.first).append(": ").append(h.second).append("\r\n");
  }
  out.append("Content-Length: ").append(std::to_string(body.size())).append("\r\n\r\n");
  out.append(body);
  return out;
}

std::optional<SipMessage> SipMessage::parse(std::string_view data) {
  if (data.empty() || data.size() > kMaxMessageBytes) return std::nullopt;

  // Split head and body at the first empty line (CRLF or bare LF).
  std::size_t headEnd = std::string_view::npos, bodyStart = 0;
  for (std::size_t i = 0; i < data.size(); ++i) {
    if (data[i] != '\n') continue;
    const std::size_t next = i + 1;
    if (next < data.size() && data[next] == '\n') { headEnd = i; bodyStart = next + 1; break; }
    if (next + 1 < data.size() && data[next] == '\r' && data[next + 1] == '\n') { headEnd = i; bodyStart = next + 2; break; }
    if (next + 1 == data.size() && data[next] == '\r') { headEnd = i; bodyStart = data.size(); break; }
  }
  if (headEnd == std::string_view::npos) return std::nullopt;
  std::string_view head = data.substr(0, headEnd + 1);

  std::vector<std::string_view> lines;
  while (!head.empty()) {
    const auto nl = head.find('\n');
    std::string_view line = head.substr(0, nl);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    lines.push_back(line);
    head = nl == std::string_view::npos ? std::string_view{} : head.substr(nl + 1);
  }
  if (lines.empty() || lines[0].empty()) return std::nullopt;

  SipMessage msg;
  const std::string_view first = lines[0];
  if (first.substr(0, 8) == "SIP/2.0 ") {
    msg.isRequest = false;
    const std::string_view rest = first.substr(8);
    const auto sp = rest.find(' ');
    const auto code = toUint(rest.substr(0, sp), 699);
    if (!code || *code < 100) return std::nullopt;
    msg.status = static_cast<int>(*code);
    msg.reason = sp == std::string_view::npos ? std::string() : std::string(rest.substr(sp + 1));
  } else {
    const auto s1 = first.find(' ');
    const auto s2 = s1 == std::string_view::npos ? s1 : first.find(' ', s1 + 1);
    if (s2 == std::string_view::npos) return std::nullopt;
    const std::string_view method = first.substr(0, s1);
    const std::string_view uri = first.substr(s1 + 1, s2 - s1 - 1);
    if (!validToken(method) || uri.empty() || first.substr(s2 + 1) != "SIP/2.0") return std::nullopt;
    msg.method = std::string(method);
    msg.requestUri = std::string(uri);
  }

  for (std::size_t i = 1; i < lines.size(); ++i) {
    std::string_view line = lines[i];
    if (line.empty()) return std::nullopt;
    if (line.front() == ' ' || line.front() == '\t') {  // folded continuation of the previous header
      if (msg.headers.empty()) return std::nullopt;
      msg.headers.back().second.append(" ").append(trim(line));
      continue;
    }
    const auto colon = line.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    const std::string_view name = trim(line.substr(0, colon));
    if (!validToken(name)) return std::nullopt;
    if (msg.headers.size() >= kMaxHeaders) return std::nullopt;
    msg.headers.emplace_back(std::string(name), std::string(trim(line.substr(colon + 1))));
  }

  std::string_view body = bodyStart <= data.size() ? data.substr(bodyStart) : std::string_view{};
  if (const auto cl = msg.header("content-length")) {
    const auto len = toUint(trim(*cl), kMaxMessageBytes);
    if (!len || *len > body.size()) return std::nullopt;  // truncated or nonsense
    body = body.substr(0, *len);
  }
  msg.body = std::string(body);
  return msg;
}

SipMessage makeRequest(std::string method, std::string requestUri) {
  SipMessage m;
  m.isRequest = true;
  m.method = std::move(method);
  m.requestUri = std::move(requestUri);
  return m;
}

SipMessage makeResponse(int status, std::string reason) {
  SipMessage m;
  m.isRequest = false;
  m.status = status;
  m.reason = std::move(reason);
  return m;
}

const char* defaultReason(int status) {
  switch (status) {
    case 100: return "Trying";
    case 180: return "Ringing";
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 408: return "Request Timeout";
    case 480: return "Temporarily Unavailable";
    case 481: return "Call/Transaction Does Not Exist";
    case 486: return "Busy Here";
    case 487: return "Request Terminated";
    case 488: return "Not Acceptable Here";
    case 500: return "Server Internal Error";
    case 501: return "Not Implemented";
    case 603: return "Decline";
    default: return "Unknown";
  }
}

}  // namespace phone::sip
