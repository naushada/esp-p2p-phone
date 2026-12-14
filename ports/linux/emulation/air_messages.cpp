#include "air_messages.h"

#include <charconv>
#include <cstdint>
#include <vector>

namespace phone::emulation {

namespace {

constexpr char kHex[] = "0123456789abcdef";

void addWord(std::string& line, std::string_view word) {
  if (!line.empty()) line.push_back(' ');
  line.append(word);
}

std::string hexOf(std::string_view bytes) {
  if (bytes.empty()) return "-";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (unsigned char c : bytes) {
    out.push_back(kHex[c >> 4]);
    out.push_back(kHex[c & 0x0F]);
  }
  return out;
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;  // upper case is not produced by encode(), so it is refused
}

std::optional<std::string> fromHex(std::string_view text) {
  if (text == "-") return std::string();
  if (text.empty() || text.size() % 2 != 0 || text.size() > 64) return std::nullopt;  // SSID is at most 32 bytes
  std::string out;
  for (std::size_t i = 0; i < text.size(); i += 2) {
    const int hi = hexDigit(text[i]);
    const int lo = hexDigit(text[i + 1]);
    if (hi < 0 || lo < 0) return std::nullopt;
    out.push_back(static_cast<char>((hi << 4) | lo));
  }
  return out;
}

std::optional<int> parseInt(std::string_view text, int min, int max) {
  int value = 0;
  const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (ec != std::errc() || end != text.data() + text.size() || value < min || value > max) return std::nullopt;
  return value;
}

bool validReason(std::string_view s) {
  if (s.empty() || s.size() > 16) return false;
  for (char c : s) {
    if (!((c >= 'a' && c <= 'z') || c == '_')) return false;
  }
  return true;
}

bool validDigest(std::string_view s) {
  if (s.size() != 16) return false;
  for (char c : s) {
    if (hexDigit(c) < 0) return false;
  }
  return true;
}

std::vector<std::string_view> words(std::string_view line) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  while (true) {
    const auto space = line.find(' ', start);
    out.push_back(line.substr(start, space == std::string_view::npos ? std::string_view::npos : space - start));
    if (space == std::string_view::npos) break;
    start = space + 1;
  }
  return out;
}

const char* resultName(AuthResult r) {
  switch (r) {
    case AuthResult::Ok: return "ok";
    case AuthResult::BadKey: return "bad_key";
    case AuthResult::Full: return "full";
  }
  return "ok";
}

struct Encoder {
  std::string operator()(const Probe& m) const {
    std::string s;
    addWord(s, "PROBE");
    addWord(s, hexOf(m.ssid));
    addWord(s, m.src.toString());
    return s;
  }
  std::string operator()(const ProbeResp& m) const {
    std::string s;
    addWord(s, "PROBE_RESP");
    addWord(s, m.dst.toString());
    addWord(s, hexOf(m.ssid));
    addWord(s, m.ap.toString());
    addWord(s, std::to_string(m.channel));
    addWord(s, std::to_string(m.rssi));
    return s;
  }
  std::string operator()(const Auth& m) const {
    std::string s;
    addWord(s, "AUTH");
    addWord(s, hexOf(m.ssid));
    addWord(s, m.sta.toString());
    addWord(s, m.pskDigest);
    return s;
  }
  std::string operator()(const AuthResp& m) const {
    std::string s;
    addWord(s, "AUTH_RESP");
    addWord(s, m.sta.toString());
    addWord(s, m.ap.toString());
    addWord(s, resultName(m.result));
    return s;
  }
  std::string operator()(const Keepalive& m) const {
    std::string s;
    addWord(s, "KEEPALIVE");
    addWord(s, m.sta.toString());
    addWord(s, m.ap.toString());
    return s;
  }
  std::string operator()(const Beacon& m) const {
    std::string s;
    addWord(s, "BEACON");
    addWord(s, m.ap.toString());
    addWord(s, std::to_string(m.channel));
    return s;
  }
  std::string operator()(const Disassoc& m) const {
    std::string s;
    addWord(s, "DISASSOC");
    addWord(s, m.from.toString());
    addWord(s, m.to.toString());
    addWord(s, m.reason);
    return s;
  }
  std::string operator()(const DhcpRequest& m) const {
    std::string s;
    addWord(s, "DHCP_REQ");
    addWord(s, m.sta.toString());
    addWord(s, m.ap.toString());
    return s;
  }
  std::string operator()(const DhcpAck& m) const {
    std::string s;
    addWord(s, "DHCP_ACK");
    addWord(s, m.sta.toString());
    addWord(s, m.ap.toString());
    addWord(s, m.ip.toString());
    addWord(s, std::to_string(m.prefix));
    addWord(s, m.gateway.toString());
    return s;
  }
};

}  // namespace

std::string encode(const Message& message) { return std::visit(Encoder{}, message); }

std::optional<Message> decode(std::string_view datagram) {
  if (datagram.empty() || datagram.size() > kMaxDatagram) return std::nullopt;
  const auto w = words(datagram);
  const std::string_view name = w[0];

  auto mac = [](std::string_view t) { return hal::MacAddress::parse(t); };

  if (name == "PROBE" && w.size() == 3) {
    const auto ssid = fromHex(w[1]);
    const auto src = mac(w[2]);
    if (!ssid || !src) return std::nullopt;
    return Probe{*ssid, *src};
  }
  if (name == "PROBE_RESP" && w.size() == 6) {
    const auto dst = mac(w[1]);
    const auto ssid = fromHex(w[2]);
    const auto ap = mac(w[3]);
    const auto channel = parseInt(w[4], 1, 196);
    const auto rssi = parseInt(w[5], -127, 0);
    if (!dst || !ssid || !ap || !channel || !rssi) return std::nullopt;
    return ProbeResp{*dst, *ssid, *ap, *channel, *rssi};
  }
  if (name == "AUTH" && w.size() == 4) {
    const auto ssid = fromHex(w[1]);
    const auto sta = mac(w[2]);
    if (!ssid || ssid->empty() || !sta || !validDigest(w[3])) return std::nullopt;
    return Auth{*ssid, *sta, std::string(w[3])};
  }
  if (name == "AUTH_RESP" && w.size() == 4) {
    const auto sta = mac(w[1]);
    const auto ap = mac(w[2]);
    if (!sta || !ap) return std::nullopt;
    AuthResult r;
    if (w[3] == "ok") r = AuthResult::Ok;
    else if (w[3] == "bad_key") r = AuthResult::BadKey;
    else if (w[3] == "full") r = AuthResult::Full;
    else return std::nullopt;
    return AuthResp{*sta, *ap, r};
  }
  if (name == "KEEPALIVE" && w.size() == 3) {
    const auto sta = mac(w[1]);
    const auto ap = mac(w[2]);
    if (!sta || !ap) return std::nullopt;
    return Keepalive{*sta, *ap};
  }
  if (name == "BEACON" && w.size() == 3) {
    const auto ap = mac(w[1]);
    const auto channel = parseInt(w[2], 1, 196);
    if (!ap || !channel) return std::nullopt;
    return Beacon{*ap, *channel};
  }
  if (name == "DISASSOC" && w.size() == 4) {
    const auto from = mac(w[1]);
    const auto to = mac(w[2]);
    if (!from || !to || !validReason(w[3])) return std::nullopt;
    return Disassoc{*from, *to, std::string(w[3])};
  }
  if (name == "DHCP_REQ" && w.size() == 3) {
    const auto sta = mac(w[1]);
    const auto ap = mac(w[2]);
    if (!sta || !ap) return std::nullopt;
    return DhcpRequest{*sta, *ap};
  }
  if (name == "DHCP_ACK" && w.size() == 6) {
    const auto sta = mac(w[1]);
    const auto ap = mac(w[2]);
    const auto ip = hal::Ipv4Address::parse(w[3]);
    const auto prefix = parseInt(w[4], 8, 30);
    const auto gateway = hal::Ipv4Address::parse(w[5]);
    if (!sta || !ap || !ip || !prefix || !gateway) return std::nullopt;
    return DhcpAck{*sta, *ap, *ip, *prefix, *gateway};
  }
  return std::nullopt;
}

std::string pskDigest(std::string_view psk) {
  std::uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : psk) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  std::string out(16, '0');
  for (int i = 15; i >= 0; --i) {
    out[static_cast<std::size_t>(i)] = kHex[h & 0xF];
    h >>= 4;
  }
  return out;
}

}  // namespace phone::emulation
