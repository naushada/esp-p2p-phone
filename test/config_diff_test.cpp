#include <gtest/gtest.h>

#include <functional>

#include "config/config_diff.h"

using namespace phone::config;
using namespace std::chrono_literals;

namespace {
struct Key {
  const char* path;
  std::function<void(Config&)> mutate;
};

const std::vector<Key>& allKeys() {
  static const std::vector<Key> keys{
      {"network.ssid", [](Config& c) { c.network.ssid = "other"; }},
      {"network.hidden", [](Config& c) { c.network.hidden = !c.network.hidden; }},
      {"network.psk", [](Config& c) { c.network.psk = "another-psk"; }},
      {"network.role", [](Config& c) { c.network.role = Role::Leader; }},
      {"network.scan_ms", [](Config& c) { c.network.scanTime = 1234ms; }},
      {"network.backoff_ms", [](Config& c) { c.network.backoff = 1234ms; }},
      {"network.lost_ms", [](Config& c) { c.network.lostTimeout = 1234ms; }},
      {"network.max_followers", [](Config& c) { c.network.maxFollowers = 7; }},
      {"network.subnet_candidates", [](Config& c) { c.network.subnetCandidates = {*phone::hal::Ipv4Subnet::parse("10.9.9.0/24")}; }},
      {"network.avoid", [](Config& c) { c.network.avoid.clear(); }},
      {"sip.port", [](Config& c) { c.sip.port = 5099; }},
      {"sip.user", [](Config& c) { c.sip.user = "someone"; }},
      {"sip.codecs", [](Config& c) { c.sip.codecs = {Codec::Pcma}; }},
      {"call.peer", [](Config& c) { c.call.peer = "sip:x@10.0.0.2"; }},
      {"call.ring_timeout_ms", [](Config& c) { c.call.ringTimeout = 9000ms; }},
      {"audio.ptime_ms", [](Config& c) { c.audio.ptime = 30ms; }},
      {"audio.jitter_min_ms", [](Config& c) { c.audio.jitterMin = 11ms; }},
      {"audio.jitter_max_ms", [](Config& c) { c.audio.jitterMax = 333ms; }},
      {"audio.ring_volume_pct", [](Config& c) { c.audio.ringVolumePct = 11; }},
      {"audio.call_volume_pct", [](Config& c) { c.audio.callVolumePct = 11; }},
      {"audio.volume_step_pct", [](Config& c) { c.audio.volumeStepPct = 3; }},
      {"audio.ring_on_ms", [](Config& c) { c.audio.ringOn = 777ms; }},
      {"audio.ring_off_ms", [](Config& c) { c.audio.ringOff = 777ms; }},
      {"ui.backlight_s", [](Config& c) { c.ui.backlight = 99s; }},
      {"ui.press_ignore_ms", [](Config& c) { c.ui.pressIgnore = 321ms; }},
      {"ui.hold_ms", [](Config& c) { c.ui.holdTime = 999ms; }},
      {"ui.hold_repeat_ms", [](Config& c) { c.ui.holdRepeat = 999ms; }},
      {"power.warn_pct", [](Config& c) { c.power.warnPct = 55; }},
      {"power.shutdown_pct", [](Config& c) { c.power.shutdownPct = 2; }},
  };
  return keys;
}
}  // namespace

TEST(ConfigDiff, IdenticalConfigsHaveNoChanges) { EXPECT_TRUE(changedPaths(Config{}, Config{}).empty()); }

TEST(ConfigDiff, EveryKeyIsDetectedAloneAndNamedCorrectly) {
  for (const auto& key : allKeys()) {
    Config changed;
    key.mutate(changed);
    EXPECT_EQ(changedPaths(Config{}, changed), std::vector<std::string>{key.path}) << key.path;
    // Every reported path maps back to a section.
    EXPECT_TRUE(sectionOf(key.path).has_value()) << key.path;
  }
}

TEST(ConfigDiff, KeyTableCoversEveryConfigField) {
  // Mutating all keys at once must make the configs differ in exactly those keys.
  Config all;
  for (const auto& key : allKeys()) key.mutate(all);
  EXPECT_EQ(changedPaths(Config{}, all).size(), allKeys().size());
}

TEST(ConfigDiff, RestartKeysAreKeptFromRunningConfigAndOthersApplied) {
  for (const auto& key : allKeys()) {
    Config loaded;
    key.mutate(loaded);
    const Config effective = applyKeepingRestartKeys(Config{}, loaded);
    if (requiresRestart(key.path)) {
      EXPECT_EQ(effective, Config{}) << key.path << " must wait for a restart";
    } else {
      EXPECT_EQ(effective, loaded) << key.path << " must apply at once";
    }
  }
}

TEST(ConfigDiff, SectionMapping) {
  EXPECT_EQ(sectionOf("network.scan_ms"), Section::Network);
  EXPECT_EQ(sectionOf("sip.port"), Section::Sip);
  EXPECT_EQ(sectionOf("power.warn_pct"), Section::Power);
  EXPECT_EQ(sectionOf("ui"), Section::Ui);
  EXPECT_FALSE(sectionOf("bogus.key"));
  EXPECT_EQ(sectionName(Section::Audio), "audio");
}
