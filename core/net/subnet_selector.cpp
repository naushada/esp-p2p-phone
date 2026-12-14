#include "net/subnet_selector.h"

#include <algorithm>
#include <cstdint>

namespace phone::net {
namespace {

constexpr int kGenA = 200;
constexpr int kGenB = 256;

std::uint32_t fnv1a(const std::string& text) {
  std::uint32_t hash = 2166136261u;
  for (const char ch : text) {
    hash ^= static_cast<std::uint32_t>(static_cast<unsigned char>(ch));
    hash *= 16777619u;
  }
  return hash;
}

bool blocked(const hal::Ipv4Subnet& s, const std::vector<hal::Ipv4Subnet>& list) {
  return std::any_of(list.begin(), list.end(),
                     [&](const hal::Ipv4Subnet& other) { return s.overlaps(other); });
}

// Fills `out` and returns true when the subnet can hold a leader and a pool.
bool tryBuild(const hal::Ipv4Subnet& s, int maxFollowers, SubnetChoice& out) {
  if (s.prefix < 8 || s.prefix > 30) return false;
  const std::uint32_t network = s.network.value & s.mask();
  const std::uint32_t broadcast = network | ~s.mask();
  std::uint32_t first = 0;
  std::uint32_t last = 0;
  if (network + 60 < broadcast) {
    first = network + 10;
    last = network + 60;
  } else {
    first = network + 2;
    last = broadcast - 1;
  }
  if (first > last) return false;
  const std::uint32_t need = static_cast<std::uint32_t>(std::max(1, maxFollowers));
  if (last - first + 1 < need) return false;
  out.subnet = hal::Ipv4Subnet{hal::Ipv4Address{network}, s.prefix};
  out.leaderAddress = hal::Ipv4Interface{hal::Ipv4Address{network + 1}, s.prefix};
  out.pool = hal::DhcpPool{hal::Ipv4Address{first}, hal::Ipv4Address{last}};
  return true;
}

}  // namespace

std::optional<SubnetChoice> chooseSubnet(const SubnetRequest& request) {
  SubnetChoice choice;
  const auto usable = [&](const hal::Ipv4Subnet& s) {
    return !blocked(s, request.avoid) && !blocked(s, request.visible) &&
           tryBuild(s, request.maxFollowers, choice);
  };

  for (const auto& candidate : request.candidates) {
    if (usable(candidate)) return choice;
  }

  const std::uint32_t hash = fnv1a(request.ssid);
  std::uint32_t a = 16u + (hash % 200u);
  std::uint32_t b = (hash >> 8) % 256u;
  for (int i = 0; i < kGenA * kGenB; ++i) {
    const hal::Ipv4Subnet s{hal::Ipv4Address{(10u << 24) | (a << 16) | (b << 8)}, 24};
    if (usable(s)) return choice;
    if (++b == 256u) {
      b = 0;
      if (++a > 215u) a = 16;
    }
  }
  return std::nullopt;
}

}  // namespace phone::net
