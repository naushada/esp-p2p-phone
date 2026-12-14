#include "sip/sdp.h"

#include <algorithm>
#include <charconv>

namespace phone::sip {

namespace {

std::vector<std::string_view> splitLines(std::string_view s) {
  std::vector<std::string_view> out;
  while (!s.empty()) {
    const auto nl = s.find('\n');
    std::string_view line = s.substr(0, nl);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (!line.empty()) out.push_back(line);
    s = nl == std::string_view::npos ? std::string_view{} : s.substr(nl + 1);
  }
  return out;
}

std::vector<std::string_view> words(std::string_view s) {
  std::vector<std::string_view> out;
  while (!s.empty()) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    if (s.empty()) break;
    const auto sp = s.find(' ');
    out.push_back(s.substr(0, sp));
    s = sp == std::string_view::npos ? std::string_view{} : s.substr(sp);
  }
  return out;
}

std::optional<int> toInt(std::string_view s, int min, int max) {
  int v = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (s.empty() || ec != std::errc() || end != s.data() + s.size() || v < min || v > max) return std::nullopt;
  return v;
}

}  // namespace

std::string SdpSession::serialize(const std::string& originUser) const {
  std::string s;
  s.append("v=0\r\n");
  s.append("o=").append(originUser).append(" ").append(std::to_string(sessionId)).append(" ")
      .append(std::to_string(sessionVersion)).append(" IN IP4 ").append(address).append("\r\n");
  s.append("s=-\r\n");
  s.append("c=IN IP4 ").append(address).append("\r\n");
  s.append("t=0 0\r\n");
  s.append("m=audio ").append(std::to_string(rtpPort)).append(" RTP/AVP");
  for (AudioCodec c : codecs) s.append(" ").append(std::to_string(payloadType(c)));
  s.append("\r\n");
  for (AudioCodec c : codecs) {
    s.append("a=rtpmap:").append(std::to_string(payloadType(c))).append(c == AudioCodec::Pcmu ? " PCMU/8000\r\n" : " PCMA/8000\r\n");
  }
  s.append("a=ptime:").append(std::to_string(ptimeMs)).append("\r\n");
  s.append("a=sendrecv\r\n");
  return s;
}

std::optional<SdpSession> SdpSession::parse(std::string_view body) {
  if (body.empty() || body.size() > 4096) return std::nullopt;
  SdpSession out;
  std::string sessionAddress, mediaAddress;
  bool inAudio = false, haveAudio = false;
  std::vector<int> offered;
  for (std::string_view line : splitLines(body)) {
    if (line.size() < 2 || line[1] != '=') return std::nullopt;
    const char type = line[0];
    const std::string_view value = line.substr(2);
    if (type == 'o') {
      const auto w = words(value);
      if (w.size() >= 3) {
        std::uint64_t id = 0, ver = 0;
        std::from_chars(w[1].data(), w[1].data() + w[1].size(), id);
        std::from_chars(w[2].data(), w[2].data() + w[2].size(), ver);
        out.sessionId = id;
        out.sessionVersion = ver;
      }
    } else if (type == 'c') {
      const auto w = words(value);
      if (w.size() < 3 || w[0] != "IN" || w[1] != "IP4") return std::nullopt;
      (inAudio ? mediaAddress : sessionAddress) = std::string(w[2]);
    } else if (type == 'm') {
      inAudio = false;
      const auto w = words(value);
      if (w.size() < 4) return std::nullopt;
      if (w[0] != "audio" || haveAudio) continue;  // only the first audio line counts
      if (w[2] != "RTP/AVP") continue;
      const auto port = toInt(w[1], 0, 65535);
      if (!port) return std::nullopt;
      haveAudio = inAudio = true;
      out.rtpPort = static_cast<std::uint16_t>(*port);
      for (std::size_t i = 3; i < w.size(); ++i) {
        if (const auto pt = toInt(w[i], 0, 127)) offered.push_back(*pt);
      }
    } else if (type == 'a' && inAudio) {
      if (value.rfind("ptime:", 0) == 0) {
        if (const auto p = toInt(value.substr(6), 10, 200)) out.ptimeMs = *p;
      }
    }
  }
  if (!haveAudio || out.rtpPort == 0) return std::nullopt;
  out.address = !mediaAddress.empty() ? mediaAddress : sessionAddress;
  if (out.address.empty()) return std::nullopt;
  for (int pt : offered) {
    if (pt == 0) out.codecs.push_back(AudioCodec::Pcmu);
    else if (pt == 8) out.codecs.push_back(AudioCodec::Pcma);
  }
  if (out.codecs.empty()) return std::nullopt;
  return out;
}

std::optional<AudioCodec> negotiate(const std::vector<AudioCodec>& ours, const std::vector<AudioCodec>& theirs) {
  for (AudioCodec c : ours) {
    if (std::find(theirs.begin(), theirs.end(), c) != theirs.end()) return c;
  }
  return std::nullopt;
}

}  // namespace phone::sip
