// ---------------------------------------------------------------------------
// File:        hal/wifi_hal.h
// Created:     2026-12-14
// Description: HAL interface for both radios of a unit (AP and station): scan, start/stop
//              AP, connect/disconnect, and the events they report (scan done, connected,
//              disconnected, client joined/left).
// ---------------------------------------------------------------------------
#pragma once
#include <functional>
#include <string>
#include <variant>
#include <vector>

#include "hal/net_types.h"

namespace phone::hal {

struct ScanResult {
  std::string ssid;
  MacAddress bssid;
  int channel{1};
  int rssi{-50};
};

struct ApConfig {
  std::string ssid;
  std::string psk;
  bool hidden{true};
  int channel{1};
  int maxClients{4};
};

struct StaConfig {
  std::string ssid;
  std::string psk;
};

enum class DisconnectReason { NotFound, AuthFailed, ApFull, ApLost, Requested };

namespace wifi_event {
struct ScanDone {
  std::vector<ScanResult> results;
};
struct StaConnected {
  MacAddress bssid;
};
struct StaDisconnected {
  DisconnectReason reason;
};
struct ApStarted {};
struct ApStopped {};
struct ApClientJoined {
  MacAddress mac;
};
struct ApClientLeft {
  MacAddress mac;
};
}  // namespace wifi_event

using WifiEvent = std::variant<wifi_event::ScanDone, wifi_event::StaConnected, wifi_event::StaDisconnected,
                               wifi_event::ApStarted, wifi_event::ApStopped, wifi_event::ApClientJoined,
                               wifi_event::ApClientLeft>;

// Both radios of one unit. Commands return at once; results arrive as events
// on the handler, never re-entrantly from inside a command.
class WifiHal {
 public:
  using EventHandler = std::function<void(const WifiEvent&)>;

  virtual ~WifiHal() = default;
  virtual void setEventHandler(EventHandler handler) = 0;

  // Empty ssid: broadcast scan (hidden networks are not listed).
  // Non-empty ssid: directed scan (a hidden AP with that SSID answers).
  // channel 0: every channel (slow: up to about 13 x 300 ms). A channel 1..13 probes only that one,
  // which is what the units use: the leader's AP always runs on a known channel.
  // One scan at a time. The caller must not start another before it has seen the ScanDone of the
  // last one, or has called stopScan() and then seen its ScanDone (or waited out a grace time).
  virtual void startScan(const std::string& directedSsid, int channel = 0) = 0;

  // Ask a running scan to end early. It then reports ScanDone (with what it found so far) like a
  // finished scan; if no scan is running this does nothing.
  virtual void stopScan() = 0;

  virtual void startAp(const ApConfig& config) = 0;
  virtual void stopAp() = 0;

  virtual void connect(const StaConfig& config) = 0;
  virtual void disconnect() = 0;
};

}  // namespace phone::hal
