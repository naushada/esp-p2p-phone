#include "mdns/dns_message.h"

#include <algorithm>
#include <cctype>

#include "hal/net_types.h"

namespace phone::mdns {

namespace {

constexpr std::uint16_t kClassIn = 1;
constexpr std::uint16_t kCacheFlushBit = 0x8000;

struct Writer {
  std::vector<std::uint8_t> out;
  bool ok{true};

  void u8(std::uint8_t v) { out.push_back(v); }
  void u16(std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v >> 8));
    out.push_back(static_cast<std::uint8_t>(v & 0xff));
  }
  void u32(std::uint32_t v) {
    u16(static_cast<std::uint16_t>(v >> 16));
    u16(static_cast<std::uint16_t>(v & 0xffff));
  }
  void name(const std::string& n) {
    if (n.size() > 253) {
      ok = false;
      return;
    }
    std::size_t pos = 0;
    while (pos < n.size()) {
      auto dot = n.find('.', pos);
      if (dot == std::string::npos) dot = n.size();
      const auto len = dot - pos;
      if (len == 0 || len > 63) {
        ok = false;
        return;
      }
      u8(static_cast<std::uint8_t>(len));
      out.insert(out.end(), n.begin() + static_cast<std::ptrdiff_t>(pos), n.begin() + static_cast<std::ptrdiff_t>(dot));
      pos = dot + 1;
    }
    u8(0);
  }
};

void writeRecord(Writer& w, const DnsRecord& r) {
  w.name(r.name);
  w.u16(static_cast<std::uint16_t>(r.type));
  w.u16(static_cast<std::uint16_t>(kClassIn | (r.cacheFlush ? kCacheFlushBit : 0)));
  w.u32(r.ttl);
  const auto lenAt = w.out.size();
  w.u16(0);
  const auto start = w.out.size();
  switch (r.type) {
    case DnsType::A: {
      auto addr = hal::Ipv4Address::parse(r.ip);
      if (!addr) {
        w.ok = false;
        return;
      }
      w.u32(addr->value);
      break;
    }
    case DnsType::PTR: w.name(r.target); break;
    case DnsType::SRV:
      w.u16(r.priority);
      w.u16(r.weight);
      w.u16(r.port);
      w.name(r.target);
      break;
    case DnsType::TXT:
      if (r.txt.empty()) w.u8(0);  // RFC 6763: an empty TXT is one zero-length string
      for (const auto& s : r.txt) {
        if (s.size() > 255) {
          w.ok = false;
          return;
        }
        w.u8(static_cast<std::uint8_t>(s.size()));
        w.out.insert(w.out.end(), s.begin(), s.end());
      }
      break;
    default: w.ok = false; return;
  }
  const auto len = w.out.size() - start;
  w.out[lenAt] = static_cast<std::uint8_t>(len >> 8);
  w.out[lenAt + 1] = static_cast<std::uint8_t>(len & 0xff);
}

struct Reader {
  std::span<const std::uint8_t> d;
  std::size_t pos{0};
  bool ok{true};

  bool need(std::size_t n) {
    if (!ok || pos + n > d.size()) ok = false;
    return ok;
  }
  std::uint8_t u8() { return need(1) ? d[pos++] : 0; }
  std::uint16_t u16() {
    if (!need(2)) return 0;
    const auto v = static_cast<std::uint16_t>((d[pos] << 8) | d[pos + 1]);
    pos += 2;
    return v;
  }
  std::uint32_t u32() {
    const auto hi = u16();
    const auto lo = u16();
    return (static_cast<std::uint32_t>(hi) << 16) | lo;
  }

  // Reads a possibly compressed name starting at `at`; advances `pos` only for the in-place part.
  std::string nameAt(std::size_t at, std::size_t* after) {
    std::string out;
    std::size_t p = at;
    bool jumped = false;
    int hops = 0;
    for (;;) {
      if (p >= d.size()) {
        ok = false;
        return {};
      }
      const std::uint8_t len = d[p];
      if ((len & 0xc0) == 0xc0) {
        if (p + 1 >= d.size() || ++hops > 16) {
          ok = false;
          return {};
        }
        const std::size_t target = static_cast<std::size_t>((len & 0x3f) << 8) | d[p + 1];
        if (!jumped && after) *after = p + 2;
        jumped = true;
        if (target >= p) {  // pointers must go backwards: rules out loops
          ok = false;
          return {};
        }
        p = target;
        continue;
      }
      if ((len & 0xc0) != 0) {
        ok = false;
        return {};
      }
      ++p;
      if (len == 0) break;
      if (p + len > d.size()) {
        ok = false;
        return {};
      }
      if (!out.empty()) out.push_back('.');
      out.append(reinterpret_cast<const char*>(d.data() + p), len);
      if (out.size() > 253) {
        ok = false;
        return {};
      }
      p += len;
    }
    if (!jumped && after) *after = p;
    return lowerCase(out);
  }
  std::string name() {
    std::size_t after = pos;
    auto n = nameAt(pos, &after);
    pos = after;
    return n;
  }
};

// Returns false on malformed input; `keep` is false for record types we do not model.
bool readRecord(Reader& r, DnsRecord& rec, bool& keep) {
  rec.name = r.name();
  const auto type = r.u16();
  const auto cls = r.u16();
  rec.ttl = r.u32();
  const auto rdlen = r.u16();
  if (!r.need(rdlen)) return false;
  const auto end = r.pos + rdlen;
  rec.cacheFlush = (cls & kCacheFlushBit) != 0;
  keep = (cls & 0x7fff) == kClassIn;
  switch (type) {
    case 1:
      if (rdlen != 4) return false;
      rec.type = DnsType::A;
      rec.ip = hal::Ipv4Address{r.u32()}.toString();
      break;
    case 12:
      rec.type = DnsType::PTR;
      rec.target = r.name();
      break;
    case 33:
      rec.type = DnsType::SRV;
      rec.priority = r.u16();
      rec.weight = r.u16();
      rec.port = r.u16();
      rec.target = r.name();
      break;
    case 16: {
      rec.type = DnsType::TXT;
      while (r.ok && r.pos < end) {
        const auto len = r.u8();
        if (!r.need(len) || r.pos + len > end) return false;
        if (len > 0) rec.txt.emplace_back(reinterpret_cast<const char*>(r.d.data() + r.pos), len);
        r.pos += len;
      }
      break;
    }
    default: keep = false; break;
  }
  if (!r.ok) return false;
  if (keep && r.pos != end) return false;  // rdata length must match what we parsed
  r.pos = end;
  return true;
}

}  // namespace

std::string lowerCase(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::optional<std::vector<std::uint8_t>> encodeDns(const DnsMessage& m) {
  Writer w;
  w.u16(m.id);
  w.u16(m.response ? 0x8400 : 0x0000);  // QR + AA for responses
  w.u16(static_cast<std::uint16_t>(m.questions.size()));
  w.u16(static_cast<std::uint16_t>(m.answers.size()));
  w.u16(0);
  w.u16(static_cast<std::uint16_t>(m.additional.size()));
  for (const auto& q : m.questions) {
    w.name(q.name);
    w.u16(static_cast<std::uint16_t>(q.type));
    w.u16(kClassIn);
  }
  for (const auto& r : m.answers) writeRecord(w, r);
  for (const auto& r : m.additional) writeRecord(w, r);
  if (!w.ok || w.out.size() > kMaxDnsPacket) return std::nullopt;
  return std::move(w.out);
}

std::optional<DnsMessage> decodeDns(std::span<const std::uint8_t> data) {
  if (data.size() < 12 || data.size() > kMaxDnsPacket) return std::nullopt;
  Reader r{data};
  DnsMessage m;
  m.id = r.u16();
  const auto flags = r.u16();
  const auto qd = r.u16();
  const auto an = r.u16();
  const auto ns = r.u16();
  const auto ar = r.u16();
  if ((flags & 0x7800) != 0) return std::nullopt;  // only standard queries (opcode 0)
  m.response = (flags & 0x8000) != 0;
  if (qd > 32 || an > 64 || ns > 64 || ar > 64) return std::nullopt;
  for (int i = 0; i < qd; ++i) {
    DnsQuestion q;
    q.name = r.name();
    const auto type = r.u16();
    r.u16();  // class (the unicast-response bit is ignored: answers always go to the group)
    if (!r.ok) return std::nullopt;
    q.type = static_cast<DnsType>(type);
    m.questions.push_back(std::move(q));
  }
  auto section = [&](int count, std::vector<DnsRecord>* into) {
    for (int i = 0; i < count; ++i) {
      DnsRecord rec;
      bool keep = false;
      if (!readRecord(r, rec, keep)) return false;
      if (keep && into) into->push_back(std::move(rec));
    }
    return true;
  };
  if (!section(an, &m.answers) || !section(ns, nullptr) || !section(ar, &m.additional)) return std::nullopt;
  return m;
}

}  // namespace phone::mdns
