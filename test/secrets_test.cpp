#include <gtest/gtest.h>

#include "config/config.h"
#include "config/config_loader.h"
#include "config/lua_loader.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_storage.h"

using namespace phone;

namespace {
config::Config load(hal::FakeStorage& st) {
  config::ConfigLoader loader(st, config::ConfigPaths{"/etc/phone", "/runtime"});
  return loader.load().config;
}
}  // namespace

TEST(Secrets, TheShippedDefaultsUseTheFactoryKeyAndSayWhy) {
  config::Config c;
  EXPECT_TRUE(config::usesFactoryPsk(c));
}

TEST(Secrets, ARuntimeFileReplacesTheKeyForThatUnitOnly) {
  hal::FakeClock clock;
  hal::FakeStorage st(clock);
  st.seed("/etc/phone/network.lua", R"(return { network = { psk = "change-me-in-factory", ssid = "p2p-phone-net" } })");
  EXPECT_TRUE(config::usesFactoryPsk(load(st)));
  st.write("/runtime/10-pair.lua", R"(return { network = { psk = "Zq81-pair-specific-key" } })");
  const auto c = load(st);
  EXPECT_FALSE(config::usesFactoryPsk(c));
  EXPECT_EQ(c.network.psk, "Zq81-pair-specific-key");
  EXPECT_EQ(c.network.ssid, "p2p-phone-net");  // the rest of the defaults is untouched
}

TEST(Secrets, TheKeyNeverAppearsInDescribeOrInConfigErrors) {
  config::Config c;
  c.network.psk = "very-secret-key-123";
  EXPECT_EQ(config::describe(c).find("very-secret-key-123"), std::string::npos);

  const auto bad = config::parseConfig(*config::evaluateConfigChunk(R"(return { network = { psk = "tiny" } })", "t.lua").value);
  ASSERT_FALSE(bad.errors.empty());
  for (const auto& e : bad.errors) EXPECT_EQ(e.toString().find("tiny"), std::string::npos) << e.toString();
}

TEST(Secrets, ARestartIsRequiredToChangeTheKey) {
  EXPECT_TRUE(config::requiresRestart("network.psk"));
}
