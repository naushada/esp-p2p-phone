// ---------------------------------------------------------------------------
// File:        core/mdns/mdns_node.h
// Created:     2026-12-14
// Description: Minimal multicast DNS responder and browser for the phone
//              (DESIGN 10). Advertises "<instance>._sip._udp.local" (SRV, TXT
//              role=/user=) and "<host>.local" (A); answers queries for them;
//              browses the service and keeps a TTL cache so peers can be
//              listed and ".local" names resolved. Best effort: multicast
//              over Wi-Fi is lossy, so callers keep the fixed leader address
//              as a fallback. Pure logic over a DatagramSocket joined to
//              224.0.0.251:5353 by the port; time comes from hal::Clock.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "hal/clock.h"
#include "hal/datagram_socket.h"
#include "mdns/dns_message.h"

namespace phone::mdns {

constexpr const char* kMdnsGroup = "224.0.0.251";
constexpr std::uint16_t kMdnsPort = 5353;

struct MdnsOptions {
  std::string host;      // label before ".local", e.g. "phone-00000a"
  std::string instance;  // service instance label; usually equal to host
  std::string service{"_sip._udp"};
  std::string localIp;   // our address for the A record
  std::uint16_t port{5060};
  std::string user{"unit"};
  std::string role{"follower"};
  std::uint32_t ttl{120};  // seconds
};

struct MdnsPeer {
  std::string instance;
  std::string host;  // "name.local"
  std::string ip;
  std::uint16_t port{0};
  std::string role;
  std::string user;
  bool operator==(const MdnsPeer&) const = default;
};

class MdnsNode {
 public:
  using PeerHandler = std::function<void(const MdnsPeer& peer, bool present)>;

  MdnsNode(hal::DatagramSocket& socket, const hal::Clock& clock, MdnsOptions options);

  void setPeerHandler(PeerHandler handler) { onPeer_ = std::move(handler); }

  void start();                          // announce (twice) and begin browsing
  void stop();                           // goodbye (ttl 0) once
  void setRole(const std::string& role);  // re-announces
  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const;

  // Peers other than ourselves with a complete SRV + A in the cache, ordered by instance.
  std::vector<MdnsPeer> peers() const;
  // Cached address of "<name>.local" (our own name included). On a miss a query goes out (at most
  // one per 500 ms per name) and nullopt is returned; ask again shortly.
  std::optional<std::string> resolve(const std::string& hostName);

  std::string hostFqdn() const { return join({options_.host, "local"}); }
  std::string instanceFqdn() const { return join({options_.instance, options_.service, "local"}); }
  std::string serviceFqdn() const { return join({options_.service, "local"}); }

  void onDatagram(std::span<const std::uint8_t> data);

 private:
  using Time = hal::Clock::TimePoint;
  struct Cached {
    DnsRecord record;
    Time expires;
  };

  DnsRecord aRecord(std::uint32_t ttl) const;
  DnsRecord ptrRecord(std::uint32_t ttl) const;
  DnsRecord srvRecord(std::uint32_t ttl) const;
  DnsRecord txtRecord(std::uint32_t ttl) const;
  void announce(std::uint32_t ttl);
  void sendMessage(const DnsMessage& m);
  void sendQuery(const std::string& name, DnsType type);
  void answer(const DnsMessage& query);
  void learn(const DnsRecord& r);
  void expire();
  void notifyPeers();
  static std::string key(const DnsRecord& r);
  static std::string join(std::initializer_list<std::string_view> labels);

  hal::DatagramSocket& socket_;
  const hal::Clock& clock_;
  MdnsOptions options_;
  bool started_{false};
  PeerHandler onPeer_;
  std::map<std::string, Cached> cache_;
  std::map<std::string, MdnsPeer> known_;       // last peer set reported to the handler
  std::map<std::string, Time> lastResolveQuery_;
  int announcesLeft_{0};
  Time nextAnnounce_{};
  Time nextBrowse_{};
  std::chrono::seconds browseInterval_{1};
  Time nextRefresh_{};
};

}  // namespace phone::mdns
