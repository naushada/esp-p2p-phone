#include "hal/fakes/fake_wifi.h"

#include <algorithm>

namespace phone::hal {

void FakeAir::attach(FakeWifi* node) { nodes_.push_back(node); }

void FakeAir::detach(FakeWifi* node) {
  nodes_.erase(std::remove(nodes_.begin(), nodes_.end(), node), nodes_.end());
  std::erase_if(queue_, [node](const auto& item) { return item.first == node; });
}

void FakeAir::post(FakeWifi* to, WifiEvent event) { queue_.emplace_back(to, std::move(event)); }

void FakeAir::pump() {
  while (!queue_.empty()) {
    auto [to, event] = std::move(queue_.front());
    queue_.pop_front();
    if (to->powered_ && to->handler_) to->handler_(event);
  }
}

FakeWifi::FakeWifi(FakeAir& air, MacAddress mac) : air_(air), mac_(mac) { air_.attach(this); }

FakeWifi::~FakeWifi() {
  powerOff();
  air_.detach(this);
}

void FakeWifi::startScan(const std::string& directedSsid, int channel) {
  if (!powered_) return;
  wifi_event::ScanDone done;
  for (FakeWifi* other : air_.nodes_) {
    if (other == this || !other->powered_ || !other->ap_) continue;
    const ApConfig& ap = *other->ap_;
    const bool visible = directedSsid.empty() ? !ap.hidden : (ap.ssid == directedSsid);
    if (!visible) continue;
    if (channel != 0 && ap.channel != channel) continue;  // a one-channel scan does not hear other channels
    done.results.push_back(ScanResult{ap.ssid, other->mac_, ap.channel, -40});
  }
  air_.post(this, std::move(done));
}

void FakeWifi::startAp(const ApConfig& config) {
  if (!powered_) return;
  if (ap_) stopAp();
  ap_ = config;
  air_.post(this, wifi_event::ApStarted{});
}

void FakeWifi::stopAp() {
  if (!powered_ || !ap_) return;
  leaveAp(DisconnectReason::ApLost, /*notifySelf=*/true);
}

void FakeWifi::leaveAp(DisconnectReason reason, bool notifySelf) {
  for (FakeWifi* client : clients_) {
    client->upstream_ = nullptr;
    air_.post(client, wifi_event::StaDisconnected{reason});
  }
  clients_.clear();
  ap_.reset();
  if (notifySelf) air_.post(this, wifi_event::ApStopped{});
}

void FakeWifi::connect(const StaConfig& config) {
  if (!powered_) return;
  if (upstream_) disconnect();
  FakeWifi* target = nullptr;
  for (FakeWifi* other : air_.nodes_) {
    if (other != this && other->powered_ && other->ap_ && other->ap_->ssid == config.ssid) {
      target = other;
      break;
    }
  }
  if (!target) {
    air_.post(this, wifi_event::StaDisconnected{DisconnectReason::NotFound});
    return;
  }
  if (target->ap_->psk != config.psk) {
    air_.post(this, wifi_event::StaDisconnected{DisconnectReason::AuthFailed});
    return;
  }
  if (static_cast<int>(target->clients_.size()) >= target->ap_->maxClients) {
    air_.post(this, wifi_event::StaDisconnected{DisconnectReason::ApFull});
    return;
  }
  target->clients_.push_back(this);
  upstream_ = target;
  air_.post(this, wifi_event::StaConnected{target->mac_});
  air_.post(target, wifi_event::ApClientJoined{mac_});
}

void FakeWifi::disconnect() {
  if (!powered_ || !upstream_) return;
  FakeWifi* ap = upstream_;
  upstream_ = nullptr;
  ap->clients_.erase(std::remove(ap->clients_.begin(), ap->clients_.end(), this), ap->clients_.end());
  air_.post(ap, wifi_event::ApClientLeft{mac_});
  air_.post(this, wifi_event::StaDisconnected{DisconnectReason::Requested});
}

void FakeWifi::powerOff() {
  if (!powered_) return;
  if (ap_) leaveAp(DisconnectReason::ApLost, /*notifySelf=*/false);
  if (upstream_) {
    FakeWifi* ap = upstream_;
    upstream_ = nullptr;
    ap->clients_.erase(std::remove(ap->clients_.begin(), ap->clients_.end(), this), ap->clients_.end());
    air_.post(ap, wifi_event::ApClientLeft{mac_});
  }
  powered_ = false;
  std::erase_if(air_.queue_, [this](const auto& item) { return item.first == this; });
}

}  // namespace phone::hal
