// ---------------------------------------------------------------------------
// File:        hal/fakes/fake_wifi.h
// Created:     2026-12-14
// Description: Fake radio medium (FakeAir) and per-unit Wi-Fi (FakeWifi): hidden-SSID
//              directed scans, join failures (not found, wrong key, AP full), AP loss and
//              power-off. Events are queued and delivered by pump().
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <optional>
#include <utility>
#include <vector>

#include "hal/wifi_hal.h"

namespace phone::hal {

class FakeWifi;

// The shared radio medium. Every node is in range of every other node.
// Events are queued and delivered by pump(), so a test controls ordering and
// no handler runs inside a command.
class FakeAir {
 public:
  // Deliver queued events, including ones queued by handlers, until none remain.
  void pump();
  std::size_t pending() const { return queue_.size(); }

 private:
  friend class FakeWifi;
  void attach(FakeWifi* node);
  void detach(FakeWifi* node);
  void post(FakeWifi* to, WifiEvent event);

  std::vector<FakeWifi*> nodes_;
  std::deque<std::pair<FakeWifi*, WifiEvent>> queue_;
};

class FakeWifi final : public WifiHal {
 public:
  FakeWifi(FakeAir& air, MacAddress mac);
  ~FakeWifi() override;
  FakeWifi(const FakeWifi&) = delete;
  FakeWifi& operator=(const FakeWifi&) = delete;

  void setEventHandler(EventHandler handler) override { handler_ = std::move(handler); }
  void startScan(const std::string& directedSsid, int channel = 0) override;
  void stopScan() override {}  // a fake scan finishes at once, there is nothing to stop
  void startAp(const ApConfig& config) override;
  void stopAp() override;
  void connect(const StaConfig& config) override;
  void disconnect() override;

  // Simulate losing power: the AP vanishes (clients see ApLost), the station
  // leaves, and this node receives no further events. powerOn() makes it live again.
  void powerOff();
  void powerOn() { powered_ = true; }

  MacAddress mac() const { return mac_; }
  bool isApActive() const { return ap_.has_value(); }
  bool isStaConnected() const { return upstream_ != nullptr; }
  std::size_t clientCount() const { return clients_.size(); }

 private:
  friend class FakeAir;
  void leaveAp(DisconnectReason reason, bool notifySelf);

  FakeAir& air_;
  MacAddress mac_;
  EventHandler handler_;
  bool powered_{true};
  std::optional<ApConfig> ap_;
  std::vector<FakeWifi*> clients_;  // stations joined to our AP
  FakeWifi* upstream_{nullptr};     // the AP we are joined to
};

}  // namespace phone::hal
