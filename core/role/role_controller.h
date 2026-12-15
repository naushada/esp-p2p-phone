// ---------------------------------------------------------------------------
// File:        core/role/role_controller.h
// Created:     2026-12-14
// Description: Leader/follower election state machine: scan for the hidden SSID, random
//              backoff, become leader or join; lowest BSSID wins a split brain; recovery
//              when the leader is lost. Driven by Wi-Fi events and timers, acts through
//              WifiHal and NetIf.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "config/config.h"
#include "hal/clock.h"
#include "hal/net_if.h"
#include "hal/wifi_hal.h"
#include "net/subnet_selector.h"

namespace phone::role {

enum class State {
  Idle,        // not started
  Scanning,    // directed scan for the network
  Backoff,     // nothing found; random wait before the second scan
  Connecting,  // joining the network we found
  Follower,    // joined
  Lost,        // follower lost its AP; waiting before a new election
  Leader,      // our AP is up
  Yielding,    // lost the tiebreak; AP stopped, waiting before rejoining
  Retry,       // joining failed (or pinned follower found nothing); try again soon
};

enum class Role { None, Leader, Follower };

std::string_view stateName(State state);

struct RoleParams {
  std::string ssid{"p2p-phone-net"};
  std::string psk{"change-me-in-factory"};
  bool hidden{true};
  int channel{6};
  int maxFollowers{4};
  config::Role pinned{config::Role::Auto};
  std::chrono::milliseconds scanTimeout{3000};   // config network.scan_ms
  std::chrono::milliseconds backoff{2000};       // config network.backoff_ms (random wait up to this)
  std::chrono::milliseconds lostTimeout{5000};   // config network.lost_ms
  std::chrono::milliseconds retryDelay{1000};
  std::chrono::milliseconds leaderCheck{5000};   // how often an idle leader looks for a rival AP
  std::chrono::milliseconds scanStopGrace{500};  // after stopScan(): how long to wait for the scan's last word
  hal::MacAddress apMac;                         // BSSID of our AP; the tiebreak compares these (lower wins)
  std::uint64_t seed{0};                         // mixed into the MAC-derived random seed

  static RoleParams fromConfig(const config::NetworkConfig& network, const hal::MacAddress& apMac);
};

struct RoleStatus {
  State state{State::Idle};
  Role role{Role::None};
  int peers{0};  // leader: followers joined; follower: 1 (the leader)
  std::optional<hal::Ipv4Subnet> subnet;  // leader only
  bool operator==(const RoleStatus&) const = default;
};

// Decides whether this unit is the leader (runs the AP) or a follower (joins it),
// and keeps that true as units come, go and collide (DESIGN section 4).
//
// It is driven only by Wi-Fi events, timers and the Clock, and acts only through
// WifiHal and NetIf, so it is tested with the fakes. Event-loop contract: call
// tick() when nextWake() is reached. Wi-Fi events arrive through the handler this
// class installs on the WifiHal in start().
class RoleController {
 public:
  using SubnetPlanner = std::function<std::optional<net::SubnetChoice>()>;
  using StatusListener = std::function<void(const RoleStatus&)>;

  RoleController(RoleParams params, hal::WifiHal& wifi, hal::NetIf& net, const hal::Clock& clock,
                 SubnetPlanner planner);

  void setStatusListener(StatusListener listener) { listener_ = std::move(listener); }
  void start();
  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const { return deadline_; }

  // While a call is up the leader does not scan (a scan briefly leaves its channel).
  void setCallActive(bool active) { callActive_ = active; }

  const RoleStatus& status() const noexcept { return status_; }

  // Normally reached through the WifiHal handler; public for tests.
  void onWifiEvent(const hal::WifiEvent& event);

 private:
  void beginScan(int phase);
  void onScanResults(const std::vector<hal::ScanResult>& results);
  void becomeLeader();
  void yieldLeadership();
  void enterRetry();
  void onDeadline();
  void stopRunningScan();
  void onLeaderScan(const std::vector<hal::ScanResult>& results);
  void setState(State s);
  void setDeadline(std::chrono::milliseconds after) { deadline_ = clock_.now() + after; }
  std::chrono::milliseconds randomUpTo(std::chrono::milliseconds max);
  void publish();

  RoleParams params_;
  hal::WifiHal& wifi_;
  hal::NetIf& net_;
  const hal::Clock& clock_;
  SubnetPlanner planner_;
  StatusListener listener_;

  RoleStatus status_;
  RoleStatus published_;
  State state_{State::Idle};
  int scanPhase_{1};
  bool leaderScanning_{false};
  bool scanStopping_{false};  // stopScan() sent; no new scan until its ScanDone (or the grace time) is in
  bool callActive_{false};
  int peers_{0};
  std::optional<hal::Clock::TimePoint> deadline_;
  std::uint64_t rng_;
};

}  // namespace phone::role
