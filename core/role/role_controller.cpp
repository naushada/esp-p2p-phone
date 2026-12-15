#include "role/role_controller.h"

#include "net/wifi_channels.h"

#include <algorithm>

namespace phone::role {

std::string_view stateName(State state) {
  switch (state) {
    case State::Idle: return "idle";
    case State::Scanning: return "scanning";
    case State::Backoff: return "backoff";
    case State::Connecting: return "connecting";
    case State::Follower: return "follower";
    case State::Lost: return "lost";
    case State::Leader: return "leader";
    case State::Yielding: return "yielding";
    case State::Retry: return "retry";
  }
  return "";
}

RoleParams RoleParams::fromConfig(const config::NetworkConfig& n, const hal::MacAddress& mac) {
  RoleParams p;
  p.ssid = n.ssid;
  p.psk = n.psk;
  p.hidden = n.hidden;
  p.channel = net::resolveChannel24(n.country, n.channel);
  p.maxFollowers = n.maxFollowers;
  p.pinned = n.role;
  p.scanTimeout = n.scanTime;
  p.backoff = n.backoff;
  p.lostTimeout = n.lostTimeout;
  p.apMac = mac;
  return p;
}

namespace {
std::uint64_t seedFrom(const RoleParams& p) {
  std::uint64_t s = p.seed;
  for (auto b : p.apMac.bytes) s = (s << 8) ^ (s >> 56) ^ b;
  return s;
}

std::uint64_t splitmix64(std::uint64_t& state) {
  state += 0x9E3779B97F4A7C15ULL;
  std::uint64_t z = state;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}
}  // namespace

RoleController::RoleController(RoleParams params, hal::WifiHal& wifi, hal::NetIf& net, const hal::Clock& clock,
                               SubnetPlanner planner)
    : params_(std::move(params)),
      wifi_(wifi),
      net_(net),
      clock_(clock),
      planner_(std::move(planner)),
      rng_(seedFrom(params_)) {}

std::chrono::milliseconds RoleController::randomUpTo(std::chrono::milliseconds max) {
  if (max.count() <= 0) return std::chrono::milliseconds{0};
  return std::chrono::milliseconds{static_cast<std::int64_t>(splitmix64(rng_) % static_cast<std::uint64_t>(max.count() + 1))};
}

void RoleController::start() {
  if (state_ != State::Idle) return;
  wifi_.setEventHandler([this](const hal::WifiEvent& e) { onWifiEvent(e); });
  if (params_.pinned == config::Role::Leader) {
    becomeLeader();
  } else {
    beginScan(1);
  }
  publish();
}

void RoleController::setState(State s) { state_ = s; }

void RoleController::beginScan(int phase) {
  scanPhase_ = phase;
  setState(State::Scanning);
  scanStopping_ = false;
  wifi_.startScan(params_.ssid, params_.channel);
  setDeadline(params_.scanTimeout);
}

void RoleController::enterRetry() {
  setState(State::Retry);
  setDeadline(params_.retryDelay);
}

// The scan did not finish within its time. Ask the radio to stop it and wait for its last word, so a
// late ScanDone can never be taken for the answer of the next scan.
void RoleController::stopRunningScan() {
  scanStopping_ = true;
  wifi_.stopScan();
  setDeadline(params_.scanStopGrace);
}

void RoleController::onScanResults(const std::vector<hal::ScanResult>& results) {
  scanStopping_ = false;
  if (!results.empty()) {
    // connect() is by SSID; the HAL chooses the AP.
    wifi_.connect(hal::StaConfig{params_.ssid, params_.psk});
    setState(State::Connecting);
    setDeadline(params_.scanTimeout);
    return;
  }
  if (params_.pinned == config::Role::Follower) {
    enterRetry();  // a pinned follower never starts a network
  } else if (scanPhase_ == 1) {
    setState(State::Backoff);
    setDeadline(randomUpTo(params_.backoff));
  } else {
    becomeLeader();
  }
}

void RoleController::becomeLeader() {
  const auto plan = planner_ ? planner_() : std::nullopt;
  if (!plan) {  // no free subnet: cannot lead; try the whole thing again later
    enterRetry();
    return;
  }
  net_.setStaticAddress(plan->leaderAddress);
  net_.startDhcpServer(plan->pool);
  hal::ApConfig ap;
  ap.ssid = params_.ssid;
  ap.psk = params_.psk;
  ap.hidden = params_.hidden;
  ap.channel = params_.channel;
  ap.maxClients = params_.maxFollowers;
  wifi_.startAp(ap);
  peers_ = 0;
  leaderScanning_ = false;
  scanStopping_ = false;
  setState(State::Leader);
  status_.subnet = plan->subnet;
  if (params_.pinned == config::Role::Auto) {
    setDeadline(params_.leaderCheck);
  } else {
    deadline_.reset();
  }
}

void RoleController::yieldLeadership() {
  wifi_.stopAp();
  net_.stopDhcpServer();
  peers_ = 0;
  leaderScanning_ = false;
  scanStopping_ = false;
  status_.subnet.reset();
  setState(State::Yielding);
  setDeadline(randomUpTo(params_.backoff));
}

void RoleController::onLeaderScan(const std::vector<hal::ScanResult>& results) {
  leaderScanning_ = false;
  scanStopping_ = false;
  setDeadline(params_.leaderCheck);
  if (results.empty()) return;
  // Another AP with our SSID: the lowest BSSID stays leader.
  hal::MacAddress lowest = results.front().bssid;
  for (const auto& r : results) lowest = std::min(lowest, r.bssid);
  if (lowest < params_.apMac) yieldLeadership();
}

void RoleController::onWifiEvent(const hal::WifiEvent& event) {
  if (const auto* scan = std::get_if<hal::wifi_event::ScanDone>(&event)) {
    if (state_ == State::Scanning) onScanResults(scan->results);
    else if (state_ == State::Leader && leaderScanning_) onLeaderScan(scan->results);
  } else if (std::holds_alternative<hal::wifi_event::StaConnected>(event)) {
    if (state_ == State::Connecting || state_ == State::Lost) {
      setState(State::Follower);
      deadline_.reset();
      net_.startDhcpClient();
    }
  } else if (const auto* gone = std::get_if<hal::wifi_event::StaDisconnected>(&event)) {
    if (state_ == State::Connecting) {
      // Found the network but could not join (full, wrong key, vanished): never
      // start a second network because of this; look again shortly.
      enterRetry();
    } else if (state_ == State::Follower && gone->reason != hal::DisconnectReason::Requested) {
      net_.stopDhcpClient();
      setState(State::Lost);
      setDeadline(params_.lostTimeout);
      wifi_.connect(hal::StaConfig{params_.ssid, params_.psk});  // a quick reconnect may work
    }
  } else if (std::holds_alternative<hal::wifi_event::ApClientJoined>(event)) {
    if (state_ == State::Leader) ++peers_;
  } else if (std::holds_alternative<hal::wifi_event::ApClientLeft>(event)) {
    if (state_ == State::Leader && peers_ > 0) --peers_;
  }
  publish();
}

void RoleController::onDeadline() {
  switch (state_) {
    case State::Scanning:
      if (scanStopping_) {
        onScanResults({});  // no answer even after the stop: same as an empty result
      } else {
        stopRunningScan();
      }
      break;
    case State::Backoff:
    case State::Retry:
      beginScan(2);
      break;
    case State::Connecting:
      wifi_.disconnect();
      enterRetry();
      break;
    case State::Lost:
    case State::Yielding:
      beginScan(1);  // a full new election, including the random backoff
      break;
    case State::Leader:
      if (leaderScanning_) {  // the check scan has not answered in time
        if (scanStopping_) {
          leaderScanning_ = false;
          scanStopping_ = false;
          setDeadline(params_.leaderCheck);
        } else {
          stopRunningScan();
        }
      } else if (callActive_) {
        setDeadline(params_.leaderCheck);
      } else {
        leaderScanning_ = true;
        wifi_.startScan(params_.ssid, params_.channel);
        setDeadline(params_.scanTimeout);
      }
      break;
    case State::Follower:
    case State::Idle:
      deadline_.reset();
      break;
  }
}

void RoleController::tick() {
  if (deadline_ && clock_.now() >= *deadline_) {
    deadline_.reset();
    onDeadline();
    publish();
  }
}

void RoleController::publish() {
  status_.state = state_;
  status_.role = state_ == State::Leader ? Role::Leader : (state_ == State::Follower ? Role::Follower : Role::None);
  status_.peers = state_ == State::Leader ? peers_ : (state_ == State::Follower ? 1 : 0);
  if (state_ != State::Leader) status_.subnet.reset();
  if (!(status_ == published_)) {
    published_ = status_;
    if (listener_) listener_(status_);
  }
}

}  // namespace phone::role
