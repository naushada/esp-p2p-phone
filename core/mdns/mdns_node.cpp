#include "mdns/mdns_node.h"

#include <algorithm>
#include <span>

namespace phone::mdns {

using std::chrono::milliseconds;
using std::chrono::seconds;

MdnsNode::MdnsNode(hal::DatagramSocket& socket, const hal::Clock& clock, MdnsOptions options)
    : socket_(socket), clock_(clock), options_(std::move(options)) {
  options_.host = lowerCase(options_.host);
  options_.instance = lowerCase(options_.instance);
  socket_.setHandler([this](const std::string&, std::uint16_t, std::span<const std::uint8_t> data) {
    onDatagram(data);
  });
}

DnsRecord MdnsNode::aRecord(std::uint32_t ttl) const {
  DnsRecord r;
  r.name = hostFqdn();
  r.type = DnsType::A;
  r.ttl = ttl;
  r.cacheFlush = true;
  r.ip = options_.localIp;
  return r;
}

DnsRecord MdnsNode::ptrRecord(std::uint32_t ttl) const {
  DnsRecord r;
  r.name = serviceFqdn();
  r.type = DnsType::PTR;
  r.ttl = ttl;
  r.target = instanceFqdn();
  return r;
}

DnsRecord MdnsNode::srvRecord(std::uint32_t ttl) const {
  DnsRecord r;
  r.name = instanceFqdn();
  r.type = DnsType::SRV;
  r.ttl = ttl;
  r.cacheFlush = true;
  r.port = options_.port;
  r.target = hostFqdn();
  return r;
}

DnsRecord MdnsNode::txtRecord(std::uint32_t ttl) const {
  DnsRecord r;
  r.name = instanceFqdn();
  r.type = DnsType::TXT;
  r.ttl = ttl;
  r.cacheFlush = true;
  std::string role = "role=";
  role.append(options_.role);
  std::string user = "user=";
  user.append(options_.user);
  r.txt.push_back(std::move(role));
  r.txt.push_back(std::move(user));
  return r;
}

void MdnsNode::sendMessage(const DnsMessage& m) {
  if (auto bytes = encodeDns(m)) socket_.sendTo(kMdnsGroup, kMdnsPort, *bytes);
}

void MdnsNode::announce(std::uint32_t ttl) {
  DnsMessage m;
  m.response = true;
  m.answers = {ptrRecord(ttl), srvRecord(ttl), txtRecord(ttl), aRecord(ttl)};
  sendMessage(m);
}

void MdnsNode::sendQuery(const std::string& name, DnsType type) {
  DnsMessage m;
  m.questions.push_back({name, type});
  sendMessage(m);
}

void MdnsNode::start() {
  if (started_) return;
  started_ = true;
  const auto now = clock_.now();
  announce(options_.ttl);
  announcesLeft_ = 1;
  nextAnnounce_ = now + seconds(1);
  sendQuery(serviceFqdn(), DnsType::PTR);
  browseInterval_ = seconds(1);
  nextBrowse_ = now + browseInterval_;
  nextRefresh_ = now + seconds(options_.ttl / 2);
}

void MdnsNode::stop() {
  if (!started_) return;
  started_ = false;
  announce(0);
}

void MdnsNode::setRole(const std::string& role) {
  if (role == options_.role) return;
  options_.role = role;
  if (!started_) return;
  announce(options_.ttl);
  announcesLeft_ = 1;
  nextAnnounce_ = clock_.now() + seconds(1);
}

std::string MdnsNode::join(std::initializer_list<std::string_view> labels) {
  std::string out;
  for (auto l : labels) {
    if (!out.empty()) out.push_back('.');
    out.append(l);
  }
  return out;
}

std::string MdnsNode::key(const DnsRecord& r) {
  std::string k = r.name;
  k.push_back('|');
  k.append(std::to_string(static_cast<int>(r.type)));
  if (r.type == DnsType::PTR) {  // many instances can share the service name
    k.push_back('|');
    k.append(r.target);
  }
  return k;
}

void MdnsNode::learn(const DnsRecord& r) {
  if (r.name == hostFqdn() || r.name == instanceFqdn()) return;  // our own echo
  if (r.type == DnsType::PTR && r.target == instanceFqdn()) return;
  if (r.ttl == 0) {
    cache_.erase(key(r));
    return;
  }
  cache_[key(r)] = Cached{r, clock_.now() + seconds(r.ttl)};
}

void MdnsNode::onDatagram(std::span<const std::uint8_t> data) {
  auto m = decodeDns(data);
  if (!m) return;
  if (m->response) {
    for (const auto& r : m->answers) learn(r);
    for (const auto& r : m->additional) learn(r);
    notifyPeers();
  } else {
    answer(*m);
  }
}

void MdnsNode::answer(const DnsMessage& query) {
  if (!started_) return;
  DnsMessage reply;
  reply.response = true;
  auto addOnce = [](std::vector<DnsRecord>& v, const DnsRecord& r) {
    if (std::find(v.begin(), v.end(), r) == v.end()) v.push_back(r);
  };
  const auto ttl = options_.ttl;
  for (const auto& q : query.questions) {
    const bool any = q.type == DnsType::Any;
    if (q.name == hostFqdn() && (any || q.type == DnsType::A)) {
      addOnce(reply.answers, aRecord(ttl));
    } else if (q.name == serviceFqdn() && (any || q.type == DnsType::PTR)) {
      addOnce(reply.answers, ptrRecord(ttl));
      addOnce(reply.additional, srvRecord(ttl));
      addOnce(reply.additional, txtRecord(ttl));
      addOnce(reply.additional, aRecord(ttl));
    } else if (q.name == instanceFqdn() && (any || q.type == DnsType::SRV || q.type == DnsType::TXT)) {
      if (any || q.type == DnsType::SRV) addOnce(reply.answers, srvRecord(ttl));
      if (any || q.type == DnsType::TXT) addOnce(reply.answers, txtRecord(ttl));
      addOnce(reply.additional, aRecord(ttl));
    }
  }
  if (!reply.answers.empty()) sendMessage(reply);
}

void MdnsNode::expire() {
  const auto now = clock_.now();
  for (auto it = cache_.begin(); it != cache_.end();) {
    it = it->second.expires <= now ? cache_.erase(it) : std::next(it);
  }
}

std::vector<MdnsPeer> MdnsNode::peers() const {
  std::vector<MdnsPeer> out;
  const auto now = clock_.now();
  auto find = [&](const std::string& name, DnsType t) -> const DnsRecord* {
    DnsRecord probe;
    probe.name = name;
    probe.type = t;
    auto it = cache_.find(key(probe));
    return it != cache_.end() && it->second.expires > now ? &it->second.record : nullptr;
  };
  std::string suffix = ".";
  suffix.append(serviceFqdn());
  for (const auto& [k, c] : cache_) {
    const auto& r = c.record;
    if (r.type != DnsType::PTR || r.name != serviceFqdn() || c.expires <= now) continue;
    const auto* srv = find(r.target, DnsType::SRV);
    if (!srv) continue;
    const auto* a = find(srv->target, DnsType::A);
    if (!a) continue;
    MdnsPeer p;
    p.instance = r.target.size() > suffix.size() ? r.target.substr(0, r.target.size() - suffix.size()) : r.target;
    p.host = srv->target;
    p.ip = a->ip;
    p.port = srv->port;
    if (const auto* txt = find(r.target, DnsType::TXT)) {
      for (const auto& kv : txt->txt) {
        if (kv.rfind("role=", 0) == 0) p.role = kv.substr(5);
        if (kv.rfind("user=", 0) == 0) p.user = kv.substr(5);
      }
    }
    out.push_back(std::move(p));
  }
  std::sort(out.begin(), out.end(), [](const MdnsPeer& x, const MdnsPeer& y) { return x.instance < y.instance; });
  return out;
}

void MdnsNode::notifyPeers() {
  std::map<std::string, MdnsPeer> now;
  for (auto& p : peers()) now[p.instance] = p;
  if (onPeer_) {
    for (const auto& [name, p] : now) {
      auto it = known_.find(name);
      if (it == known_.end() || !(it->second == p)) onPeer_(p, true);
    }
    for (const auto& [name, p] : known_) {
      if (!now.count(name)) onPeer_(p, false);
    }
  }
  known_ = std::move(now);
}

std::optional<std::string> MdnsNode::resolve(const std::string& hostName) {
  const auto name = lowerCase(hostName);
  if (name == hostFqdn()) return options_.localIp;
  DnsRecord probe;
  probe.name = name;
  probe.type = DnsType::A;
  auto it = cache_.find(key(probe));
  if (it != cache_.end() && it->second.expires > clock_.now()) return it->second.record.ip;
  const auto now = clock_.now();
  auto last = lastResolveQuery_.find(name);
  if (last == lastResolveQuery_.end() || now - last->second >= milliseconds(500)) {
    lastResolveQuery_[name] = now;
    sendQuery(name, DnsType::A);
  }
  return std::nullopt;
}

void MdnsNode::tick() {
  if (!started_) return;
  const auto now = clock_.now();
  if (announcesLeft_ > 0 && now >= nextAnnounce_) {
    --announcesLeft_;
    announce(options_.ttl);
  }
  if (now >= nextBrowse_) {
    sendQuery(serviceFqdn(), DnsType::PTR);
    browseInterval_ = std::min(browseInterval_ * 2, seconds(60));
    nextBrowse_ = now + browseInterval_;
  }
  if (now >= nextRefresh_) {
    announce(options_.ttl);
    nextRefresh_ = now + seconds(options_.ttl / 2);
  }
  expire();
  notifyPeers();
}

std::optional<hal::Clock::TimePoint> MdnsNode::nextWake() const {
  if (!started_) return std::nullopt;
  auto best = std::min(nextBrowse_, nextRefresh_);
  if (announcesLeft_ > 0) best = std::min(best, nextAnnounce_);
  for (const auto& [k, c] : cache_) best = std::min(best, c.expires);
  return best;
}

}  // namespace phone::mdns
