// ---------------------------------------------------------------------------
// File:        core/config/config.h
// Created:     2026-12-14
// Description: Typed configuration (network, sip, call, audio, ui, power) with defaults,
//              the schema validator parseConfig(), restart-required key list and a log-
//              safe describe() that never prints the PSK.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "config/value.h"
#include "hal/net_types.h"

namespace phone::config {

enum class Role { Auto, Leader, Follower };
enum class Codec { Pcmu, Pcma };

struct NetworkConfig {
  std::string ssid{"p2p-phone-net"};
  bool hidden{true};
  std::string psk{"change-me-in-factory"};
  std::string country;  // ISO 3166 alpha-2 ("IN", "US"); empty: the world-safe channel set 1..11
  int channel{0};       // AP channel, 1..13; 0: the default for the country (6). Same on both units.
  Role role{Role::Auto};
  std::chrono::milliseconds scanTime{3000};
  std::chrono::milliseconds backoff{2000};
  std::chrono::milliseconds lostTimeout{5000};
  int maxFollowers{4};
  std::vector<hal::Ipv4Subnet> subnetCandidates;  // empty: derive from the SSID
  std::vector<hal::Ipv4Subnet> avoid{
      *hal::Ipv4Subnet::parse("192.168.0.0/24"), *hal::Ipv4Subnet::parse("192.168.1.0/24")};
  bool operator==(const NetworkConfig&) const = default;
};

struct SipConfig {
  std::uint16_t port{5060};
  std::string user;  // SIP user and mDNS user=; empty: use the stored name or phone-<mac> (system/identity.h)
  std::vector<Codec> codecs{Codec::Pcmu, Codec::Pcma};
  bool operator==(const SipConfig&) const = default;
};

struct CallConfig {
  std::string peer;  // default peer for "CALL -"; empty: the other unit
  std::chrono::milliseconds ringTimeout{30000};
  bool operator==(const CallConfig&) const = default;
};

struct AudioConfig {
  std::chrono::milliseconds ptime{20};
  std::chrono::milliseconds jitterMin{40};
  std::chrono::milliseconds jitterMax{200};
  int ringVolumePct{70};   // speaker level for the ring tone
  int callVolumePct{70};   // speaker level during a call
  int volumeStepPct{10};   // one VOLUME UP/DOWN step
  std::chrono::milliseconds ringOn{1000};   // ring tone cadence
  std::chrono::milliseconds ringOff{2000};
  bool operator==(const AudioConfig&) const = default;
};

struct UiConfig {
  std::chrono::seconds backlight{10};  // 0: always on
  std::chrono::milliseconds pressIgnore{1000};
  std::chrono::milliseconds holdTime{600};     // hold CALL/END this long for volume
  std::chrono::milliseconds holdRepeat{300};   // then repeat at this interval
  bool operator==(const UiConfig&) const = default;
};

// Where the battery voltage comes from (HARDWARE.md, power options A and B). It only picks the voltage-to-percent curve.
enum class PowerSource { Aa, Liion };

struct PowerConfig {
  PowerSource source{PowerSource::Aa};  // "aa": 4xAA pack; "liion": one 1S Li-ion cell (proposed option, unbuilt)
  int warnPct{20};
  int shutdownPct{5};
  bool operator==(const PowerConfig&) const = default;
};

// Which LCD panel is fitted (DESIGN 9a.1). The panel is created once at boot, so the key is restart-only.
enum class DisplayDriver { St7789, Ili9341, None };

struct DisplayConfig {
  DisplayDriver driver{DisplayDriver::St7789};
  bool operator==(const DisplayConfig&) const = default;
};

// The stylus touch layer (DESIGN 9a.1). Off by default: it needs the T_* wires of the LCD module.
struct TouchConfig {
  bool enabled{false};
  bool operator==(const TouchConfig&) const = default;
};

struct LogConfig {
  bool sipTrace{false};  // one log line per SIP message sent or received (text, one line)
  bool sipHex{false};    // add the exact bytes as hex (unmasked), so a call can be replayed
  bool operator==(const LogConfig&) const = default;
};

struct Config {
  NetworkConfig network;
  SipConfig sip;
  CallConfig call;
  AudioConfig audio;
  UiConfig ui;
  PowerConfig power;
  DisplayConfig display;
  TouchConfig touch;
  LogConfig log;
  bool operator==(const Config&) const = default;
};

struct ConfigError {
  std::string file;     // empty until the loader fills it in
  std::string path;     // e.g. "network.scan_ms"; empty for the whole file
  std::string message;
  std::string toString() const;
};

struct ParseResult {
  Config config;  // defaults for every key that had an error
  std::vector<ConfigError> errors;
  bool ok() const noexcept { return errors.empty(); }
};

// Validate a (merged) Value tree against the schema and fill the typed config.
// Missing keys take their defaults. Unknown keys and out-of-range values are errors.
ParseResult parseConfig(const Value& root);

// Keys whose change is stored but only takes effect after a restart.
bool requiresRestart(std::string_view path);

// Human-readable dump for logs. The PSK is never included.
std::string describe(const Config& config);

// The shipped placeholder key. Every unit with it can join every other unit's network.
inline constexpr std::string_view kFactoryPsk = "change-me-in-factory";
inline bool usesFactoryPsk(const Config& config) { return config.network.psk == kFactoryPsk; }

}  // namespace phone::config
