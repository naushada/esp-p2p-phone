#include "emulated_net_if.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

#include <algorithm>
#include <bit>
#include <utility>

namespace phone::emulation {

namespace {
constexpr hal::MacAddress kAnyAp{};

bool isLoopback(const hal::Ipv4Subnet& s) { return s.prefix >= 8 && (s.network.value >> 24) == 127; }
}  // namespace

std::vector<hal::Ipv4Interface> listSystemInterfaces() {
  std::vector<hal::Ipv4Interface> out;
  ifaddrs* list = nullptr;
  if (::getifaddrs(&list) != 0) return out;
  for (const ifaddrs* p = list; p != nullptr; p = p->ifa_next) {
    if (p->ifa_addr == nullptr || p->ifa_netmask == nullptr) continue;
    if (p->ifa_addr->sa_family != AF_INET) continue;
    if ((p->ifa_flags & IFF_UP) == 0 || (p->ifa_flags & IFF_LOOPBACK) != 0) continue;
    const auto* a = reinterpret_cast<const sockaddr_in*>(p->ifa_addr);
    const auto* m = reinterpret_cast<const sockaddr_in*>(p->ifa_netmask);
    hal::Ipv4Interface itf;
    itf.address.value = ntohl(a->sin_addr.s_addr);
    itf.prefix = std::popcount(static_cast<std::uint32_t>(ntohl(m->sin_addr.s_addr)));
    out.push_back(itf);
  }
  ::freeifaddrs(list);
  return out;
}

EmulatedNetIf::EmulatedNetIf(AirMux& air, const hal::Clock& clock, hal::MacAddress selfMac, CommandRunner& runner,
                             EmulatedNetIfOptions options, InterfaceLister interfaceLister)
    : air_(air),
      clock_(clock),
      self_(selfMac),
      runner_(runner),
      options_(std::move(options)),
      lister_(interfaceLister ? std::move(interfaceLister) : InterfaceLister(listSystemInterfaces)) {
  air_.subscribe([this](const Message& m) { onMessage(m); });
}

std::vector<std::string> EmulatedNetIf::addrCommand(const char* verb, const hal::Ipv4Interface& address) const {
  std::string cidr = address.address.toString();
  cidr += '/';
  cidr += std::to_string(address.prefix);
  return {"ip", "addr", verb, cidr, "dev", options_.interfaceName};
}

bool EmulatedNetIf::applyAddress(const hal::Ipv4Interface& address) {
  if (!runner_.run(addrCommand("replace", address))) return false;
  const auto old = managed_;
  managed_ = address;
  if (old && old->address != address.address) removeAddress(*old);
  return true;
}

bool EmulatedNetIf::removeAddress(const hal::Ipv4Interface& address) { return runner_.run(addrCommand("del", address)); }

void EmulatedNetIf::setStaticAddress(const hal::Ipv4Interface& address) {
  if (applyAddress(address)) managedFromDhcp_ = false;
}

void EmulatedNetIf::startDhcpServer(const hal::DhcpPool& pool) { pool_ = pool; }

void EmulatedNetIf::stopDhcpServer() {
  pool_.reset();
  leases_.clear();
}

void EmulatedNetIf::startDhcpClient() {
  clientActive_ = true;
  sendDhcpRequest();
}

void EmulatedNetIf::stopDhcpClient() {
  clientActive_ = false;
  if (managed_ && managedFromDhcp_) {
    removeAddress(*managed_);
    managed_.reset();
    managedFromDhcp_ = false;
  }
}

std::vector<hal::Ipv4Subnet> EmulatedNetIf::visibleSubnets() const {
  std::vector<hal::Ipv4Subnet> out;
  if (!lister_) return out;
  for (const auto& itf : lister_()) {
    if (managed_ && itf == *managed_) continue;
    const auto subnet = itf.subnet();
    if (isLoopback(subnet)) continue;
    out.push_back(subnet);
  }
  return out;
}

void EmulatedNetIf::sendDhcpRequest() {
  air_.send(Message{DhcpRequest{self_, kAnyAp}});
  nextRequest_ = clock_.now() + options_.dhcpRetry;
}

void EmulatedNetIf::tick() {
  if (clientActive_ && clock_.now() >= nextRequest_) sendDhcpRequest();
}

std::optional<hal::Clock::TimePoint> EmulatedNetIf::nextWake() const {
  if (!clientActive_) return std::nullopt;
  return nextRequest_;
}

void EmulatedNetIf::onMessage(const Message& message) {
  if (const auto* req = std::get_if<DhcpRequest>(&message)) {
    onRequest(*req);
  } else if (const auto* ack = std::get_if<DhcpAck>(&message)) {
    onAck(*ack);
  }
}

void EmulatedNetIf::onRequest(const DhcpRequest& request) {
  if (!pool_ || !managed_) return;
  if (request.sta == self_) return;
  if (request.ap != self_ && request.ap != kAnyAp) return;

  hal::Ipv4Address ip;
  const auto existing = leases_.find(request.sta);
  if (existing != leases_.end()) {
    ip = existing->second;
  } else {
    bool found = false;
    for (std::uint64_t v = pool_->first.value; v <= pool_->last.value; ++v) {
      const hal::Ipv4Address candidate{static_cast<std::uint32_t>(v)};
      if (candidate == managed_->address) continue;
      const bool taken =
          std::any_of(leases_.begin(), leases_.end(), [&](const auto& l) { return l.second == candidate; });
      if (taken) continue;
      ip = candidate;
      found = true;
      break;
    }
    if (!found) return;
    leases_[request.sta] = ip;
  }
  air_.send(Message{DhcpAck{request.sta, self_, ip, managed_->prefix, managed_->address}});
}

void EmulatedNetIf::onAck(const DhcpAck& ack) {
  if (!clientActive_ || ack.sta != self_) return;
  if (!applyAddress(hal::Ipv4Interface{ack.ip, ack.prefix})) return;  // keep retrying
  managedFromDhcp_ = true;
  clientActive_ = false;
}

}  // namespace phone::emulation
