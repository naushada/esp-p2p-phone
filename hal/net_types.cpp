#include "hal/net_types.h"

#include <cstddef>

namespace phone::hal {

namespace {

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::uint32_t maskFor(int prefix) noexcept {
  return prefix <= 0 ? 0U : (prefix >= 32 ? 0xFFFFFFFFU : (0xFFFFFFFFU << (32 - prefix)));
}

}  // namespace

std::string MacAddress::toString() const {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(17);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (i != 0) out.push_back(':');
    out.push_back(kHex[bytes[i] >> 4]);
    out.push_back(kHex[bytes[i] & 0x0F]);
  }
  return out;
}

std::optional<MacAddress> MacAddress::parse(std::string_view text) {
  if (text.size() != 17) return std::nullopt;
  MacAddress mac;
  for (std::size_t i = 0; i < 6; ++i) {
    const std::size_t pos = i * 3;
    const int hi = hexValue(text[pos]);
    const int lo = hexValue(text[pos + 1]);
    if (hi < 0 || lo < 0) return std::nullopt;
    if (i != 5 && text[pos + 2] != ':') return std::nullopt;
    mac.bytes[i] = static_cast<std::uint8_t>((hi << 4) | lo);
  }
  return mac;
}

std::string Ipv4Address::toString() const {
  return std::to_string((value >> 24) & 0xFF) + "." + std::to_string((value >> 16) & 0xFF) + "." +
         std::to_string((value >> 8) & 0xFF) + "." + std::to_string(value & 0xFF);
}

std::optional<Ipv4Address> Ipv4Address::parse(std::string_view text) {
  std::uint32_t v = 0;
  std::size_t i = 0;
  for (int part = 0; part < 4; ++part) {
    if (i >= text.size() || text[i] < '0' || text[i] > '9') return std::nullopt;
    unsigned octet = 0;
    int digits = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      octet = octet * 10 + static_cast<unsigned>(text[i] - '0');
      if (++digits > 3 || octet > 255) return std::nullopt;
      ++i;
    }
    v = (v << 8) | octet;
    if (part < 3) {
      if (i >= text.size() || text[i] != '.') return std::nullopt;
      ++i;
    }
  }
  if (i != text.size()) return std::nullopt;
  return Ipv4Address{v};
}

std::optional<Ipv4Subnet> Ipv4Subnet::parse(std::string_view text) {
  const auto slash = text.find('/');
  if (slash == std::string_view::npos) return std::nullopt;
  const auto addr = Ipv4Address::parse(text.substr(0, slash));
  if (!addr) return std::nullopt;
  const auto prefixText = text.substr(slash + 1);
  if (prefixText.empty() || prefixText.size() > 2) return std::nullopt;
  int prefix = 0;
  for (char c : prefixText) {
    if (c < '0' || c > '9') return std::nullopt;
    prefix = prefix * 10 + (c - '0');
  }
  if (prefix > 32) return std::nullopt;
  return Ipv4Subnet{Ipv4Address{addr->value & maskFor(prefix)}, prefix};
}

std::string Ipv4Subnet::toString() const { return network.toString() + "/" + std::to_string(prefix); }

std::uint32_t Ipv4Subnet::mask() const noexcept { return maskFor(prefix); }

bool Ipv4Subnet::contains(Ipv4Address address) const noexcept {
  return (address.value & mask()) == network.value;
}

bool Ipv4Subnet::overlaps(const Ipv4Subnet& other) const noexcept {
  const std::uint32_t m = maskFor(prefix < other.prefix ? prefix : other.prefix);
  return (network.value & m) == (other.network.value & m);
}

std::optional<Ipv4Address> Ipv4Subnet::host(std::uint32_t n) const noexcept {
  if (n > ~mask()) return std::nullopt;
  return Ipv4Address{network.value + n};
}

Ipv4Subnet Ipv4Interface::subnet() const noexcept {
  return Ipv4Subnet{Ipv4Address{address.value & maskFor(prefix)}, prefix};
}

}  // namespace phone::hal
