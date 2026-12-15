#include "emulated_wifi.h"

#include <algorithm>

namespace phone::emulation {

EmulatedWifi::EmulatedWifi(AirMux& air, const hal::Clock& clock, hal::MacAddress mac, EmulatedWifiOptions options)
    : air_(air), clock_(clock), mac_(mac), options_(options) {
  air_.subscribe([this](const Message& m) { onMessage(m); });
}

// ---- commands: they only queue events and send messages --------------------

void EmulatedWifi::startScan(const std::string& directedSsid, int channel) {
  scan_ = Scan{};
  scanChannel_ = channel;
  scan_.active = true;
  scan_.endsAt = clock_.now() + options_.scanWindow;
  scanSsid_ = directedSsid;
  air_.send(Probe{directedSsid, mac_});
}

void EmulatedWifi::stopScan() {
  if (scan_.active) scan_.endsAt = clock_.now();  // ends at the next tick, with what it heard so far
}

void EmulatedWifi::startAp(const hal::ApConfig& config) {
  if (ap_) stopAp();
  ap_ = config;
  clients_.clear();
  nextBeacon_ = clock_.now() + options_.beaconInterval;
  air_.send(Beacon{mac_, config.channel});
  post(hal::wifi_event::ApStarted{});
}

void EmulatedWifi::stopAp() {
  if (!ap_) return;
  for (const auto& c : clients_) air_.send(Disassoc{mac_, c.mac, "ap_stopped"});
  clients_.clear();
  ap_.reset();
  post(hal::wifi_event::ApStopped{});
}

void EmulatedWifi::connect(const hal::StaConfig& config) {
  if (sta_.state == StaState::Connected) disconnect();
  sta_ = Sta{};
  sta_.state = StaState::Authenticating;
  sta_.config = config;
  sta_.authDeadline = clock_.now() + options_.authTimeout;
  air_.send(Auth{config.ssid, mac_, pskDigest(config.psk)});
}

void EmulatedWifi::disconnect() {
  if (sta_.state == StaState::Connected) {
    air_.send(Disassoc{mac_, sta_.ap, "leave"});
    sta_ = Sta{};
    post(hal::wifi_event::StaDisconnected{hal::DisconnectReason::Requested});
  } else if (sta_.state == StaState::Authenticating) {
    sta_ = Sta{};
  }
}

// ---- messages ---------------------------------------------------------------

void EmulatedWifi::onMessage(const Message& message) {
  std::visit(
      [this](const auto& m) {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Probe>) onProbe(m);
        else if constexpr (std::is_same_v<T, ProbeResp>) onProbeResp(m);
        else if constexpr (std::is_same_v<T, Auth>) onAuth(m);
        else if constexpr (std::is_same_v<T, AuthResp>) onAuthResp(m);
        else if constexpr (std::is_same_v<T, Keepalive>) onKeepalive(m);
        else if constexpr (std::is_same_v<T, Beacon>) onBeacon(m);
        else if constexpr (std::is_same_v<T, Disassoc>) onDisassoc(m);
        // DhcpRequest / DhcpAck belong to the emulated NetIf
      },
      message);
  flush();
}

void EmulatedWifi::onProbe(const Probe& m) {
  if (!ap_ || m.src == mac_) return;
  // A hidden network answers only a probe that names it; a visible one answers both kinds.
  const bool answers = m.ssid.empty() ? !ap_->hidden : m.ssid == ap_->ssid;
  if (answers) air_.send(ProbeResp{m.src, ap_->ssid, mac_, ap_->channel, -40});
}

void EmulatedWifi::onProbeResp(const ProbeResp& m) {
  if (m.dst != mac_ || !scan_.active) return;
  if (scanChannel_ != 0 && m.channel != scanChannel_) return;  // not on the channel being probed
  const bool known = std::any_of(scan_.results.begin(), scan_.results.end(),
                                 [&](const hal::ScanResult& r) { return r.bssid == m.ap; });
  if (!known) scan_.results.push_back(hal::ScanResult{m.ssid, m.ap, m.channel, m.rssi});
}

void EmulatedWifi::onAuth(const Auth& m) {
  if (!ap_ || m.sta == mac_ || m.ssid != ap_->ssid) return;
  if (m.pskDigest != pskDigest(ap_->psk)) {
    air_.send(AuthResp{m.sta, mac_, AuthResult::BadKey});
    return;
  }
  const auto known = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.mac == m.sta; });
  if (known != clients_.end()) {  // it rebooted or retried: accept again, no second join event
    known->lastSeen = clock_.now();
    air_.send(AuthResp{m.sta, mac_, AuthResult::Ok});
    return;
  }
  if (static_cast<int>(clients_.size()) >= ap_->maxClients) {
    air_.send(AuthResp{m.sta, mac_, AuthResult::Full});
    return;
  }
  clients_.push_back(Client{m.sta, clock_.now()});
  air_.send(AuthResp{m.sta, mac_, AuthResult::Ok});
  post(hal::wifi_event::ApClientJoined{m.sta});
}

void EmulatedWifi::onAuthResp(const AuthResp& m) {
  if (m.sta != mac_ || sta_.state != StaState::Authenticating) return;  // the first answer decides
  const Time now = clock_.now();
  switch (m.result) {
    case AuthResult::Ok:
      sta_.state = StaState::Connected;
      sta_.ap = m.ap;
      sta_.lastHeard = now;
      sta_.nextKeepalive = now + options_.keepaliveInterval;
      post(hal::wifi_event::StaConnected{m.ap});
      break;
    case AuthResult::BadKey:
      sta_ = Sta{};
      post(hal::wifi_event::StaDisconnected{hal::DisconnectReason::AuthFailed});
      break;
    case AuthResult::Full:
      sta_ = Sta{};
      post(hal::wifi_event::StaDisconnected{hal::DisconnectReason::ApFull});
      break;
  }
}

void EmulatedWifi::onKeepalive(const Keepalive& m) {
  if (!ap_ || m.ap != mac_) return;
  const auto it = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.mac == m.sta; });
  if (it != clients_.end()) {
    it->lastSeen = clock_.now();
  } else {
    // The station thinks it is joined but we dropped it: tell it, so it can start over.
    air_.send(Disassoc{mac_, m.sta, "not_joined"});
  }
}

void EmulatedWifi::onBeacon(const Beacon& m) {
  if (sta_.state == StaState::Connected && m.ap == sta_.ap) sta_.lastHeard = clock_.now();
}

void EmulatedWifi::onDisassoc(const Disassoc& m) {
  if (m.to != mac_) return;
  if (sta_.state == StaState::Connected && m.from == sta_.ap) {
    sta_ = Sta{};
    post(hal::wifi_event::StaDisconnected{hal::DisconnectReason::ApLost});
  }
  if (ap_) {
    const auto it = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.mac == m.from; });
    if (it != clients_.end()) dropClient(static_cast<std::size_t>(it - clients_.begin()));
  }
}

void EmulatedWifi::dropClient(std::size_t index) {
  const hal::MacAddress gone = clients_[index].mac;
  clients_.erase(clients_.begin() + static_cast<std::ptrdiff_t>(index));
  post(hal::wifi_event::ApClientLeft{gone});
}

// ---- time -------------------------------------------------------------------

void EmulatedWifi::tick() {
  const Time now = clock_.now();

  if (scan_.active && now >= scan_.endsAt) {
    scan_.active = false;
    std::stable_sort(scan_.results.begin(), scan_.results.end(),
                     [](const hal::ScanResult& a, const hal::ScanResult& b) { return a.rssi > b.rssi; });
    post(hal::wifi_event::ScanDone{std::move(scan_.results)});
    scan_.results.clear();
  }

  if (sta_.state == StaState::Authenticating && now >= sta_.authDeadline) {
    sta_ = Sta{};
    post(hal::wifi_event::StaDisconnected{hal::DisconnectReason::NotFound});
  }

  if (ap_) {
    if (now >= nextBeacon_) {
      air_.send(Beacon{mac_, ap_->channel});
      nextBeacon_ = now + options_.beaconInterval;
    }
    for (std::size_t i = clients_.size(); i > 0; --i) {
      if (now - clients_[i - 1].lastSeen > options_.peerTimeout) dropClient(i - 1);
    }
  }

  if (sta_.state == StaState::Connected) {
    if (now - sta_.lastHeard > options_.peerTimeout) {
      sta_ = Sta{};
      post(hal::wifi_event::StaDisconnected{hal::DisconnectReason::ApLost});
    } else if (now >= sta_.nextKeepalive) {
      air_.send(Keepalive{mac_, sta_.ap});
      sta_.nextKeepalive = now + options_.keepaliveInterval;
    }
  }

  flush();
}

std::optional<hal::Clock::TimePoint> EmulatedWifi::nextWake() const {
  std::optional<Time> wake;
  auto consider = [&](Time t) {
    if (!wake || t < *wake) wake = t;
  };
  if (!events_.empty()) consider(clock_.now());
  if (scan_.active) consider(scan_.endsAt);
  if (sta_.state == StaState::Authenticating) consider(sta_.authDeadline);
  if (ap_) {
    consider(nextBeacon_);
    for (const auto& c : clients_) consider(c.lastSeen + options_.peerTimeout + std::chrono::milliseconds{1});
  }
  if (sta_.state == StaState::Connected) {
    consider(sta_.nextKeepalive);
    consider(sta_.lastHeard + options_.peerTimeout + std::chrono::milliseconds{1});
  }
  return wake;
}

void EmulatedWifi::flush() {
  if (flushing_) return;  // a handler issued a command: the loop below picks up its events
  flushing_ = true;
  while (!events_.empty()) {
    hal::WifiEvent event = std::move(events_.front());
    events_.pop_front();
    if (handler_) handler_(event);
  }
  flushing_ = false;
}

}  // namespace phone::emulation
