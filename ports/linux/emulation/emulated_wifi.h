// ---------------------------------------------------------------------------
// File:        ports/linux/emulation/emulated_wifi.h
// Created:     2026-12-14
// Description: WifiHal for the container rig: both radios of one unit emulated
//              over the shared air. Directed/broadcast scans with a scan window,
//              AP with beacons, auth with key and capacity checks, keepalives,
//              and loss detection by silence. Driven by tick() and AirMux; events
//              reach the handler from tick() or message delivery, never from
//              inside a command.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <deque>
#include <optional>
#include <vector>

#include "air_mux.h"
#include "hal/clock.h"
#include "hal/wifi_hal.h"

namespace phone::emulation {

struct EmulatedWifiOptions {
  std::chrono::milliseconds scanWindow{500};          // how long a scan collects probe responses
  std::chrono::milliseconds authTimeout{1000};        // no AUTH_RESP within this: network not found
  std::chrono::milliseconds beaconInterval{1000};     // AP beacon period
  std::chrono::milliseconds keepaliveInterval{1000};  // station keepalive period
  std::chrono::milliseconds peerTimeout{3500};        // silence longer than this means the peer is gone
};

class EmulatedWifi final : public hal::WifiHal {
 public:
  EmulatedWifi(AirMux& air, const hal::Clock& clock, hal::MacAddress mac, EmulatedWifiOptions options = {});
  EmulatedWifi(const EmulatedWifi&) = delete;
  EmulatedWifi& operator=(const EmulatedWifi&) = delete;

  // hal::WifiHal
  void setEventHandler(EventHandler handler) override { handler_ = std::move(handler); }
  void startScan(const std::string& directedSsid, int channel = 0) override;
  void stopScan() override;
  void startAp(const hal::ApConfig& config) override;
  void stopAp() override;
  void connect(const hal::StaConfig& config) override;
  void disconnect() override;

  // Event-loop contract: call tick() when nextWake() is reached.
  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const;

  hal::MacAddress mac() const { return mac_; }
  bool isApActive() const { return ap_.has_value(); }
  bool isStaConnected() const { return sta_.state == StaState::Connected; }
  std::size_t clientCount() const { return clients_.size(); }

 private:
  using Time = hal::Clock::TimePoint;
  enum class StaState { Idle, Authenticating, Connected };

  struct Client {
    hal::MacAddress mac;
    Time lastSeen;
  };
  struct Scan {
    bool active{false};
    Time endsAt{};
    std::vector<hal::ScanResult> results;
  };
  struct Sta {
    StaState state{StaState::Idle};
    hal::StaConfig config;
    Time authDeadline{};
    hal::MacAddress ap;
    Time lastHeard{};
    Time nextKeepalive{};
  };

  void onMessage(const Message& message);
  void onProbe(const Probe& m);
  void onProbeResp(const ProbeResp& m);
  void onAuth(const Auth& m);
  void onAuthResp(const AuthResp& m);
  void onKeepalive(const Keepalive& m);
  void onBeacon(const Beacon& m);
  void onDisassoc(const Disassoc& m);

  void post(hal::WifiEvent event) { events_.push_back(std::move(event)); }
  void flush();
  void dropClient(std::size_t index);

  AirMux& air_;
  const hal::Clock& clock_;
  hal::MacAddress mac_;
  EmulatedWifiOptions options_;
  EventHandler handler_;

  std::deque<hal::WifiEvent> events_;
  bool flushing_{false};

  Scan scan_;
  std::string scanSsid_;
  int scanChannel_{0};  // 0: every channel
  std::optional<hal::ApConfig> ap_;
  std::vector<Client> clients_;
  Time nextBeacon_{};
  Sta sta_;
};

}  // namespace phone::emulation
