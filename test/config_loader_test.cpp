#include <gtest/gtest.h>

#include <algorithm>

#include "config/config_loader.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_storage.h"

using namespace phone::config;
using namespace phone::hal;
using namespace std::chrono_literals;

namespace {
struct Rig {
  FakeClock clock;
  FakeStorage fs{clock};
  Rig() { fs.mountReadOnly("/etc/phone"); }
  void etc(const std::string& name, const std::string& src) { fs.seed("/etc/phone/" + name, src); }
  void runtime(const std::string& name, const std::string& src) { fs.write("/runtime/config/" + name, src); }
  LoadResult load() { return ConfigLoader(fs).load(); }
};
bool errorFor(const LoadResult& r, const std::string& file, const std::string& part) {
  return std::any_of(r.errors.begin(), r.errors.end(), [&](const ConfigError& e) {
    return e.file == file && (e.path + " " + e.message).find(part) != std::string::npos;
  });
}
}  // namespace

TEST(ConfigLoader, NoFilesGivesDefaults) {
  Rig r;
  const auto res = r.load();
  EXPECT_EQ(res.config, Config{});
  EXPECT_TRUE(res.accepted.empty());
  EXPECT_TRUE(res.errors.empty());
}

TEST(ConfigLoader, RuntimeOverridesDefaultsKeyByKey) {
  Rig r;
  r.etc("network.lua", R"(return { network = { ssid = "factory", scan_ms = 4000 } })");
  r.runtime("10-site.lua", R"(return { network = { ssid = "site" } })");
  const auto res = r.load();
  EXPECT_TRUE(res.errors.empty());
  EXPECT_EQ(res.config.network.ssid, "site");
  EXPECT_EQ(res.config.network.scanTime, 4000ms);  // untouched key survives the overlay
  EXPECT_EQ(res.accepted, (std::vector<std::string>{"/etc/phone/network.lua", "/runtime/config/10-site.lua"}));
}

TEST(ConfigLoader, FilesApplyInNameOrderLaterWins) {
  Rig r;
  r.runtime("20-b.lua", "return { ui = { backlight_s = 20 } }");
  r.runtime("10-a.lua", "return { ui = { backlight_s = 10, press_ignore_ms = 300 } }");
  const auto res = r.load();
  EXPECT_EQ(res.config.ui.backlight, 20s);
  EXPECT_EQ(res.config.ui.pressIgnore, 300ms);
}

TEST(ConfigLoader, ListsAreReplacedNotMerged) {
  Rig r;
  r.etc("sip.lua", R"(return { sip = { codecs = { "PCMU", "PCMA" } } })");
  r.runtime("a.lua", R"(return { sip = { codecs = { "PCMA" } } })");
  EXPECT_EQ(r.load().config.sip.codecs, std::vector<Codec>{Codec::Pcma});
}

TEST(ConfigLoader, InvalidFileIsRejectedWholeOthersKept) {
  Rig r;
  r.runtime("10-good.lua", "return { ui = { backlight_s = 30 } }");
  r.runtime("20-bad.lua", "return { ui = { backlight_s = 99 }, network = { scan_ms = 1 } }");
  r.runtime("30-good.lua", "return { power = { warn_pct = 40 } }");
  const auto res = r.load();
  EXPECT_EQ(res.config.ui.backlight, 30s);  // the bad file's valid key is not applied
  EXPECT_EQ(res.config.power.warnPct, 40);
  EXPECT_EQ(res.accepted.size(), 2U);
  EXPECT_TRUE(errorFor(res, "/runtime/config/20-bad.lua", "network.scan_ms"));
}

TEST(ConfigLoader, PowerSourceDefaultsToAaAndAcceptsLiion) {
  Rig r;
  EXPECT_EQ(r.load().config.power.source, PowerSource::Aa);
  r.runtime("a.lua", R"(return { power = { source = "liion" } })");
  EXPECT_EQ(r.load().config.power.source, PowerSource::Liion);
  r.runtime("b.lua", R"(return { power = { source = "nuclear" } })");
  const auto res = r.load();
  EXPECT_EQ(res.config.power.source, PowerSource::Liion);  // the bad file is rejected whole
  EXPECT_TRUE(errorFor(res, "/runtime/config/b.lua", "power.source"));
}

TEST(ConfigLoader, ScriptErrorsAreReportedPerFile) {
  Rig r;
  r.runtime("a.lua", "return {");
  r.runtime("b.lua", "error('boom')");
  r.runtime("c.lua", "return 7");
  r.runtime("d.lua", "while true do end");
  const auto res = r.load();
  EXPECT_TRUE(res.accepted.empty());
  EXPECT_TRUE(errorFor(res, "/runtime/config/a.lua", ""));
  EXPECT_TRUE(errorFor(res, "/runtime/config/b.lua", "boom"));
  EXPECT_TRUE(errorFor(res, "/runtime/config/c.lua", "must return a table"));
  EXPECT_TRUE(errorFor(res, "/runtime/config/d.lua", "instruction limit"));
  EXPECT_EQ(res.config, Config{});
}

TEST(ConfigLoader, CrossFieldConflictAcrossLayersRejectsTheLaterFile) {
  Rig r;
  r.etc("audio.lua", "return { audio = { jitter_min_ms = 300, jitter_max_ms = 400 } }");
  r.runtime("a.lua", "return { audio = { jitter_max_ms = 100 } }");  // fine alone, bad combined
  const auto res = r.load();
  EXPECT_EQ(res.config.audio.jitterMax, 400ms);
  EXPECT_TRUE(errorFor(res, "/runtime/config/a.lua", "audio.jitter_max_ms"));
}

TEST(ConfigLoader, OnlyLuaFilesAreReadAndHiddenOnesIgnored) {
  Rig r;
  r.runtime("a.lua.tmp", "return { ui = { backlight_s = 1 } }");
  r.runtime(".hidden.lua", "return { ui = { backlight_s = 2 } }");
  r.runtime("notes.txt", "return { ui = { backlight_s = 3 } }");
  r.runtime("sub/inner.lua", "return { ui = { backlight_s = 4 } }");
  const auto res = r.load();
  EXPECT_TRUE(res.accepted.empty());
  EXPECT_TRUE(res.errors.empty());
  EXPECT_EQ(res.config.ui.backlight, 10s);
}

TEST(ConfigLoader, ReloadPicksUpEditsAndDeletes) {
  Rig r;
  r.runtime("a.lua", "return { ui = { backlight_s = 5 } }");
  EXPECT_EQ(r.load().config.ui.backlight, 5s);
  r.runtime("a.lua", "return { ui = { backlight_s = 6 } }");
  EXPECT_EQ(r.load().config.ui.backlight, 6s);
  r.fs.remove("/runtime/config/a.lua");
  EXPECT_EQ(r.load().config.ui.backlight, 10s);
}

TEST(ConfigLoader, CustomDirectories) {
  Rig r;
  r.fs.seed("/cfg/d/x.lua", "return { ui = { backlight_s = 7 } }");
  ConfigPaths p;
  p.defaultsDir = "/cfg/d";
  p.runtimeDir = "/cfg/none";
  EXPECT_EQ(ConfigLoader(r.fs, p).load().config.ui.backlight, 7s);
}

TEST(ConfigLoader, OversizedFileIsRejected) {
  Rig r;
  r.runtime("big.lua", "return { call = { peer = '" + std::string(70 * 1024, 'a') + "' } }");
  const auto res = r.load();
  EXPECT_TRUE(errorFor(res, "/runtime/config/big.lua", "too large"));
}
