#include <gtest/gtest.h>

#include <algorithm>

#include "config/config.h"
#include "config/config_diff.h"
#include "config/lua_loader.h"

using namespace phone::config;
using namespace std::chrono_literals;

namespace {
ParseResult parse(const std::string& lua) {
  const auto r = evaluateConfigChunk(lua, "t.lua");
  EXPECT_TRUE(r.value) << r.error;
  return r.value ? parseConfig(*r.value) : ParseResult{};
}
bool hasError(const ParseResult& r, const std::string& path, const std::string& part = "") {
  return std::any_of(r.errors.begin(), r.errors.end(), [&](const ConfigError& e) {
    return e.path == path && e.message.find(part) != std::string::npos;
  });
}
}  // namespace

TEST(ConfigParse, EmptyTableGivesDefaults) {
  const auto r = parse("return {}");
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(r.config, Config{});
  EXPECT_EQ(r.config.network.ssid, "p2p-phone-net");
  EXPECT_TRUE(r.config.network.hidden);
  EXPECT_EQ(r.config.sip.port, 5060);
  EXPECT_EQ(r.config.audio.ptime, 20ms);
}

TEST(ConfigParse, FullOverride) {
  const auto r = parse(R"(return {
    network = { ssid = "lab", hidden = false, psk = "12345678", role = "leader",
      scan_ms = 1000, backoff_ms = 0, lost_ms = 2000, max_followers = 2,
      subnet_candidates = { "10.99.1.0/24", "10.99.2.77/24" }, avoid = {} },
    sip = { port = 5070, user = "alice.01", codecs = { "PCMA" } },
    call = { peer = "sip:bob@10.99.1.20", ring_timeout_ms = 15000 },
    audio = { ptime_ms = 30, jitter_min_ms = 20, jitter_max_ms = 100,
      ring_volume_pct = 90, call_volume_pct = 40, volume_step_pct = 5, ring_on_ms = 800, ring_off_ms = 1500 },
    ui = { backlight_s = 0, press_ignore_ms = 500, hold_ms = 700, hold_repeat_ms = 250 },
    power = { warn_pct = 30, shutdown_pct = 10 },
  })");
  ASSERT_TRUE(r.ok()) << r.errors[0].toString();
  const Config& c = r.config;
  EXPECT_EQ(c.network.ssid, "lab");
  EXPECT_FALSE(c.network.hidden);
  EXPECT_EQ(c.network.role, Role::Leader);
  EXPECT_EQ(c.network.scanTime, 1000ms);
  EXPECT_EQ(c.network.maxFollowers, 2);
  ASSERT_EQ(c.network.subnetCandidates.size(), 2U);
  EXPECT_EQ(c.network.subnetCandidates[1].toString(), "10.99.2.0/24");
  EXPECT_TRUE(c.network.avoid.empty());
  EXPECT_EQ(c.sip.port, 5070);
  EXPECT_EQ(c.sip.codecs, std::vector<Codec>{Codec::Pcma});
  EXPECT_EQ(c.call.peer, "sip:bob@10.99.1.20");
  EXPECT_EQ(c.call.ringTimeout, 15000ms);
  EXPECT_EQ(c.audio.ptime, 30ms);
  EXPECT_EQ(c.ui.backlight, 0s);
  EXPECT_EQ(c.ui.holdTime, 700ms);
  EXPECT_EQ(c.ui.holdRepeat, 250ms);
  EXPECT_EQ(c.audio.ringVolumePct, 90);
  EXPECT_EQ(c.audio.callVolumePct, 40);
  EXPECT_EQ(c.audio.volumeStepPct, 5);
  EXPECT_EQ(c.audio.ringOn, 800ms);
  EXPECT_EQ(c.audio.ringOff, 1500ms);
  EXPECT_EQ(c.power.warnPct, 30);
}

TEST(ConfigParse, ChannelAndCountryDefaults) {
  const auto r = parse("return {}");
  EXPECT_EQ(r.config.network.country, "");
  EXPECT_EQ(r.config.network.channel, 0);  // 0: the default for the country
}

TEST(ConfigParse, ChannelAndCountryAreRead) {
  const auto r = parse(R"(return { network = { country = "IN", channel = 13 } })");
  ASSERT_TRUE(r.ok()) << r.errors[0].toString();
  EXPECT_EQ(r.config.network.country, "IN");
  EXPECT_EQ(r.config.network.channel, 13);
}

TEST(ConfigParse, ChannelMustSuitTheCountry) {
  EXPECT_TRUE(parse(R"(return { network = { country = "US", channel = 11 } })").ok());
  EXPECT_TRUE(hasError(parse(R"(return { network = { country = "US", channel = 12 } })"), "network.channel", "not allowed in US"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { channel = 12 } })"), "network.channel", "world-safe"));
  EXPECT_TRUE(parse(R"(return { network = { country = "IN", channel = 12 } })").ok());
  EXPECT_TRUE(parse(R"(return { network = { channel = 0 } })").ok());
}

TEST(ConfigParse, ChannelRangeAndCountryFormatAreChecked) {
  EXPECT_TRUE(hasError(parse(R"(return { network = { channel = 14 } })"), "network.channel", "between 0 and 13"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { channel = -1 } })"), "network.channel", "between 0 and 13"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { country = "in" } })"), "network.country", "two-letter"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { country = "IND" } })"), "network.country", "length"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { channel = "6" } })"), "network.channel", "integer"));
}

TEST(ConfigParse, DisplayDriverDefaultsToSt7789AndAcceptsTheThreeNames) {
  EXPECT_EQ(parse("return {}").config.display.driver, DisplayDriver::St7789);
  EXPECT_EQ(parse("return { display = { driver = \"st7789\" } }").config.display.driver, DisplayDriver::St7789);
  EXPECT_EQ(parse("return { display = { driver = \"ili9341\" } }").config.display.driver, DisplayDriver::Ili9341);
  EXPECT_EQ(parse("return { display = { driver = \"none\" } }").config.display.driver, DisplayDriver::None);
}

TEST(ConfigParse, UnknownDisplayDriverRejectsTheWholeFile) {
  const auto r = parse("return { display = { driver = \"ili9342\" }, ui = { backlight_s = 5 } }");
  EXPECT_FALSE(r.ok());
  EXPECT_TRUE(hasError(r, "display.driver", "must be one of"));
  EXPECT_FALSE(hasError(parse("return { display = { driver = \"none\" } }"), "display", ""));
  EXPECT_TRUE(hasError(parse("return { display = { width = 240 } }"), "display.width", "unknown key"));
}

TEST(ConfigParse, DisplayDriverNeedsARestartAndIsKept) {
  EXPECT_TRUE(requiresRestart("display.driver"));
  Config running, wanted;
  wanted.display.driver = DisplayDriver::Ili9341;
  EXPECT_EQ(changedPaths(running, wanted), std::vector<std::string>{"display.driver"});
  EXPECT_EQ(applyKeepingRestartKeys(running, wanted).display.driver, DisplayDriver::St7789);
}

TEST(ConfigParse, TouchIsOffByDefaultNeedsARestartAndRejectsUnknownKeys) {
  EXPECT_FALSE(parse("return {}").config.touch.enabled);
  EXPECT_TRUE(parse("return { touch = { enabled = true } }").config.touch.enabled);
  EXPECT_TRUE(hasError(parse("return { touch = { enabled = 1 } }"), "touch.enabled", "true or false"));
  EXPECT_TRUE(hasError(parse("return { touch = { swap = true } }"), "touch.swap", "unknown key"));
  EXPECT_TRUE(requiresRestart("touch.enabled"));
  Config running, wanted;
  wanted.touch.enabled = true;
  EXPECT_EQ(changedPaths(running, wanted), std::vector<std::string>{"touch.enabled"});
  EXPECT_FALSE(applyKeepingRestartKeys(running, wanted).touch.enabled);
}

TEST(ConfigParse, LogSectionDefaultsOffAndIsRead) {
  EXPECT_FALSE(parse("return {}").config.log.sipTrace);
  EXPECT_FALSE(parse("return {}").config.log.sipHex);
  const auto r = parse("return { log = { sip_trace = true, sip_hex = true } }");
  ASSERT_TRUE(r.ok()) << r.errors[0].toString();
  EXPECT_TRUE(r.config.log.sipTrace);
  EXPECT_TRUE(r.config.log.sipHex);
  EXPECT_TRUE(hasError(parse("return { log = { sip_trace = 1 } }"), "log.sip_trace", "true or false"));
  EXPECT_TRUE(hasError(parse("return { log = { sip = true } }"), "log.sip", "unknown key"));
  EXPECT_TRUE(requiresRestart("log.sip_trace"));
  EXPECT_TRUE(requiresRestart("log.sip_hex"));
}

TEST(ConfigParse, RoleVariants) {
  EXPECT_EQ(parse(R"(return { network = { role = "follower" } })").config.network.role, Role::Follower);
  EXPECT_EQ(parse(R"(return { network = { role = "auto" } })").config.network.role, Role::Auto);
  EXPECT_TRUE(hasError(parse(R"(return { network = { role = "boss" } })"), "network.role", "one of"));
}

TEST(ConfigParse, UnknownKeysAndSectionsAreErrors) {
  EXPECT_TRUE(hasError(parse("return { netwrok = {} }"), "netwrok", "unknown section"));
  EXPECT_TRUE(hasError(parse("return { network = { scan = 1 } }"), "network.scan", "unknown key"));
  EXPECT_TRUE(hasError(parse("return { sip = { prot = 1 } }"), "sip.prot", "unknown key"));
}

TEST(ConfigParse, WrongTypes) {
  EXPECT_TRUE(hasError(parse(R"(return { network = { scan_ms = "fast" } })"), "network.scan_ms", "integer"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { scan_ms = 1500.5 } })"), "network.scan_ms", "integer"));
  EXPECT_TRUE(hasError(parse("return { network = { hidden = 1 } }"), "network.hidden", "true or false"));
  EXPECT_TRUE(hasError(parse("return { network = { ssid = 5 } }"), "network.ssid", "string"));
  EXPECT_TRUE(hasError(parse("return { network = 5 }"), "network", "table"));
  EXPECT_TRUE(hasError(parse(R"(return { sip = { codecs = "PCMU" } })"), "sip.codecs", "list"));
  EXPECT_TRUE(hasError(parse("return { sip = { codecs = { 1 } } }"), "sip.codecs[1]", "string"));
}

TEST(ConfigParse, IntegralFloatIsAccepted) {
  const auto r = parse("return { network = { scan_ms = 1500.0 } }");
  ASSERT_TRUE(r.ok());
  EXPECT_EQ(r.config.network.scanTime, 1500ms);
}

TEST(ConfigParse, RangeChecksNameTheLimits) {
  EXPECT_TRUE(hasError(parse("return { network = { scan_ms = 100 } }"), "network.scan_ms", "between 500 and 30000"));
  EXPECT_TRUE(hasError(parse("return { network = { max_followers = 0 } }"), "network.max_followers"));
  EXPECT_TRUE(hasError(parse("return { network = { max_followers = 11 } }"), "network.max_followers"));
  EXPECT_TRUE(hasError(parse("return { sip = { port = 0 } }"), "sip.port"));
  EXPECT_TRUE(hasError(parse("return { sip = { port = 70000 } }"), "sip.port"));
  EXPECT_TRUE(hasError(parse("return { power = { warn_pct = 101 } }"), "power.warn_pct"));
  EXPECT_TRUE(hasError(parse("return { call = { ring_timeout_ms = 1 } }"), "call.ring_timeout_ms"));
}

TEST(ConfigParse, StringRules) {
  EXPECT_TRUE(hasError(parse(R"(return { network = { ssid = "" } })"), "network.ssid"));
  EXPECT_TRUE(hasError(parse("return { network = { ssid = string.rep('a', 33) } }"), "network.ssid"));
  EXPECT_TRUE(parse("return { network = { ssid = string.rep('a', 32) } }").ok());
  EXPECT_TRUE(hasError(parse(R"(return { network = { psk = "short" } })"), "network.psk"));
  EXPECT_TRUE(hasError(parse("return { network = { psk = string.rep('a', 64) } }"), "network.psk"));
  EXPECT_TRUE(hasError(parse(R"(return { sip = { user = "bad user" } })"), "sip.user"));
  EXPECT_TRUE(hasError(parse(R"(return { sip = { user = "a@b" } })"), "sip.user"));
  EXPECT_TRUE(hasError(parse(R"(return { call = { peer = "sip:a b" } })"), "call.peer", "spaces"));
  EXPECT_TRUE(hasError(parse(R"(return { call = { peer = "a\nQUIT" } })"), "call.peer", "control"));
}

TEST(ConfigParse, SubnetLists) {
  EXPECT_TRUE(hasError(parse(R"(return { network = { subnet_candidates = { "nope" } } })"), "network.subnet_candidates[1]"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { subnet_candidates = { "10.0.0.0/8" } } })"),
                       "network.subnet_candidates[1]", "prefix"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { subnet_candidates = { "10.0.0.0/31" } } })"),
                       "network.subnet_candidates[1]"));
  EXPECT_TRUE(hasError(parse(R"(return { network = { avoid = { "1.2.3.4/33" } } })"), "network.avoid[1]"));
  EXPECT_TRUE(parse(R"(return { network = { avoid = { "10.0.0.0/8" } } })").ok());
}

TEST(ConfigParse, CodecRules) {
  EXPECT_TRUE(hasError(parse("return { sip = { codecs = {} } }"), "sip.codecs", "at least one"));
  EXPECT_TRUE(hasError(parse(R"(return { sip = { codecs = { "OPUS" } } })"), "sip.codecs", "OPUS"));
  EXPECT_EQ(parse(R"(return { sip = { codecs = { "PCMA", "PCMU" } } })").config.sip.codecs,
            (std::vector<Codec>{Codec::Pcma, Codec::Pcmu}));
}

TEST(ConfigParse, AudioAndPowerCrossChecks) {
  EXPECT_TRUE(hasError(parse("return { audio = { ptime_ms = 25 } }"), "audio.ptime_ms", "10, 20, 30 or 40"));
  EXPECT_TRUE(hasError(parse("return { audio = { jitter_min_ms = 300, jitter_max_ms = 100 } }"), "audio.jitter_max_ms"));
  EXPECT_TRUE(parse("return { audio = { jitter_min_ms = 100, jitter_max_ms = 100 } }").ok());
  EXPECT_TRUE(hasError(parse("return { power = { warn_pct = 10, shutdown_pct = 10 } }"), "power.shutdown_pct"));
}

TEST(ConfigParse, VolumeAndHoldDefaultsAndRanges) {
  const auto d = parse("return {}").config;
  EXPECT_EQ(d.audio.ringVolumePct, 70);
  EXPECT_EQ(d.audio.volumeStepPct, 10);
  EXPECT_EQ(d.ui.holdTime, 600ms);
  EXPECT_EQ(d.ui.holdRepeat, 300ms);
  EXPECT_TRUE(parse("return { audio = { ring_volume_pct = 0 } }").ok());  // 0 mutes the ringer
  EXPECT_TRUE(hasError(parse("return { audio = { ring_volume_pct = 101 } }"), "audio.ring_volume_pct"));
  EXPECT_TRUE(hasError(parse("return { audio = { call_volume_pct = -1 } }"), "audio.call_volume_pct"));
  EXPECT_TRUE(hasError(parse("return { audio = { volume_step_pct = 0 } }"), "audio.volume_step_pct"));
  EXPECT_TRUE(hasError(parse("return { audio = { ring_on_ms = 10 } }"), "audio.ring_on_ms"));
  EXPECT_TRUE(hasError(parse("return { ui = { hold_ms = 50 } }"), "ui.hold_ms"));
  EXPECT_TRUE(hasError(parse("return { ui = { hold_repeat_ms = 5000 } }"), "ui.hold_repeat_ms"));
}

TEST(ConfigParse, ReportsAllErrorsNotJustTheFirst) {
  const auto r = parse(R"(return { network = { scan_ms = 1, ssid = "" }, sip = { port = 0 }, bogus = {} })");
  EXPECT_GE(r.errors.size(), 4U);
}

TEST(ConfigParse, RootMustBeATable) {
  EXPECT_FALSE(parseConfig(Value::makeInt(1)).ok());
}

TEST(ConfigParse, ErrorToStringIncludesFileAndPath) {
  ConfigError e{"/runtime/config/a.lua", "network.psk", "too short"};
  EXPECT_EQ(e.toString(), "/runtime/config/a.lua: network.psk: too short");
  EXPECT_EQ((ConfigError{"", "", "bad"}).toString(), "<config>: bad");
}

TEST(ConfigParse, DescribeNeverShowsThePsk) {
  const auto r = parse(R"(return { network = { psk = "super-secret-psk" } })");
  const std::string text = describe(r.config);
  EXPECT_EQ(text.find("super-secret-psk"), std::string::npos);
  EXPECT_NE(text.find("psk=***"), std::string::npos);
  EXPECT_NE(text.find("network.ssid=p2p-phone-net"), std::string::npos);
}

TEST(ConfigParse, RestartRequiredKeys) {
  EXPECT_TRUE(requiresRestart("network.ssid"));
  EXPECT_TRUE(requiresRestart("sip.port"));
  EXPECT_TRUE(requiresRestart("network.channel"));
  EXPECT_TRUE(requiresRestart("network.country"));
  EXPECT_FALSE(requiresRestart("audio.jitter_max_ms"));
  EXPECT_FALSE(requiresRestart("ui.backlight_s"));
}
