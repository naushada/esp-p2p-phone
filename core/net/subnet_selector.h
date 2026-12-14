// ---------------------------------------------------------------------------
// File:        core/net/subnet_selector.h
// Created:     2026-12-14
// Description: Chooses the subnet for the leader's AP: config candidates first, then a
//              hash-derived 10.x.y.0/24, skipping subnets that collide with the avoid
//              list or with subnets already in use. Also picks the leader address and
//              DHCP pool.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "hal/net_if.h"
#include "hal/net_types.h"

namespace phone::net {

struct SubnetChoice {
  hal::Ipv4Subnet subnet;
  hal::Ipv4Interface leaderAddress;  // network + 1, same prefix as `subnet`
  hal::DhcpPool pool;                // inside `subnet`; never the network, broadcast or leader address
};

struct SubnetRequest {
  std::string ssid;                          // seeds the generated candidates
  std::vector<hal::Ipv4Subnet> candidates;   // from config, tried first, in order
  std::vector<hal::Ipv4Subnet> avoid;        // deny-list: the choice must not overlap any of these
  std::vector<hal::Ipv4Subnet> visible;      // subnets in use on other interfaces/routes: same rule
  int maxFollowers{4};                       // the pool must hold at least this many addresses
};

// Picks the subnet the leader's AP will use (DESIGN section 5). Pure and
// deterministic: the same request always gives the same answer.
//
// Order: the config candidates first, then generated 10.x.y.0/24 subnets whose
// starting point is derived from a hash of the SSID and which step forward until
// one is free. Returns nullopt only if nothing is free.
std::optional<SubnetChoice> chooseSubnet(const SubnetRequest& request);

}  // namespace phone::net
