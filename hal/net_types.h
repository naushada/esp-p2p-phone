// ---------------------------------------------------------------------------
// File:        hal/net_types.h
// Created:     2026-12-14
// Description: Value types for MAC addresses, IPv4 addresses, subnets and interface
//              addresses, with parsing, formatting and subnet containment/overlap checks.
// ---------------------------------------------------------------------------
#pragma once
#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace phone::hal {

struct MacAddress {
  std::array<std::uint8_t, 6> bytes{};

  auto operator<=>(const MacAddress&) const = default;

  // "aa:bb:cc:dd:ee:ff", lower case.
  std::string toString() const;
  static std::optional<MacAddress> parse(std::string_view text);
};

struct Ipv4Address {
  std::uint32_t value{0};  // host byte order

  auto operator<=>(const Ipv4Address&) const = default;

  std::string toString() const;
  static std::optional<Ipv4Address> parse(std::string_view text);
};

// A network: base address (host bits cleared) and prefix length 0..32.
struct Ipv4Subnet {
  Ipv4Address network{};
  int prefix{0};

  auto operator<=>(const Ipv4Subnet&) const = default;

  // "10.77.12.0/24". Host bits are cleared. Fails on a bad address or prefix.
  static std::optional<Ipv4Subnet> parse(std::string_view text);
  std::string toString() const;

  std::uint32_t mask() const noexcept;
  bool contains(Ipv4Address address) const noexcept;
  bool overlaps(const Ipv4Subnet& other) const noexcept;
  // network + n, or nullopt when n does not fit in the subnet.
  std::optional<Ipv4Address> host(std::uint32_t n) const noexcept;
};

// An interface address with its prefix, e.g. 10.77.12.1/24.
struct Ipv4Interface {
  Ipv4Address address{};
  int prefix{24};

  auto operator<=>(const Ipv4Interface&) const = default;

  Ipv4Subnet subnet() const noexcept;
};

}  // namespace phone::hal
