#include <gtest/gtest.h>

#include "config/config_bus.h"

using namespace phone::config;

TEST(ConfigBus, SubscribersGetOnlyTheirOwnSectionsPaths) {
  ConfigBus bus;
  std::vector<std::string> net, ui;
  int sipCalls = 0;
  bus.subscribe(Section::Network, [&](const Config&, const ChangeSet& c) { net = c.paths; });
  bus.subscribe(Section::Ui, [&](const Config&, const ChangeSet& c) { ui = c.paths; });
  bus.subscribe(Section::Sip, [&](const Config&, const ChangeSet&) { ++sipCalls; });

  bus.publish(Config{}, {"network.scan_ms", "ui.backlight_s", "network.lost_ms"}, false);

  EXPECT_EQ(net, (std::vector<std::string>{"network.scan_ms", "network.lost_ms"}));
  EXPECT_EQ(ui, std::vector<std::string>{"ui.backlight_s"});
  EXPECT_EQ(sipCalls, 0);
}

TEST(ConfigBus, InitialPublishReachesEverySubscriberOnce) {
  ConfigBus bus;
  int a = 0, b = 0;
  bool sawInitial = false;
  bus.subscribe(Section::Network, [&](const Config&, const ChangeSet& c) { ++a; sawInitial = c.initial && c.paths.empty(); });
  bus.subscribe(Section::Audio, [&](const Config&, const ChangeSet&) { ++b; });
  bus.publish(Config{}, {}, true);
  EXPECT_EQ(a, 1);
  EXPECT_EQ(b, 1);
  EXPECT_TRUE(sawInitial);
}

TEST(ConfigBus, SeveralSubscribersToOneSectionAllCalled) {
  ConfigBus bus;
  int n = 0;
  bus.subscribe(Section::Call, [&](const Config&, const ChangeSet&) { ++n; });
  bus.subscribe(Section::Call, [&](const Config&, const ChangeSet&) { ++n; });
  bus.publish(Config{}, {"call.peer"}, false);
  EXPECT_EQ(n, 2);
}

TEST(ConfigBus, DeliversTheNewConfig) {
  ConfigBus bus;
  Config seen;
  bus.subscribe(Section::Ui, [&](const Config& c, const ChangeSet&) { seen = c; });
  Config next;
  next.ui.holdTime = std::chrono::milliseconds(900);
  bus.publish(next, {"ui.hold_ms"}, false);
  EXPECT_EQ(seen.ui.holdTime, std::chrono::milliseconds(900));
}

TEST(ConfigBus, UnsubscribeStopsDelivery) {
  ConfigBus bus;
  int n = 0;
  const auto token = bus.subscribe(Section::Ui, [&](const Config&, const ChangeSet&) { ++n; });
  bus.publish(Config{}, {"ui.hold_ms"}, false);
  bus.unsubscribe(token);
  bus.publish(Config{}, {"ui.hold_ms"}, false);
  EXPECT_EQ(n, 1);
}

TEST(ConfigBus, HandlerMayUnsubscribeAnotherHandlerDuringPublish) {
  ConfigBus bus;
  int second = 0;
  ConfigBus::Token secondToken = 0;
  bus.subscribe(Section::Ui, [&](const Config&, const ChangeSet&) { bus.unsubscribe(secondToken); });
  secondToken = bus.subscribe(Section::Ui, [&](const Config&, const ChangeSet&) { ++second; });
  bus.publish(Config{}, {"ui.hold_ms"}, false);
  EXPECT_EQ(second, 0);
}

TEST(ConfigBus, ErrorSubscribersGetTheList) {
  ConfigBus bus;
  std::vector<ConfigError> got;
  bus.subscribeErrors([&](const std::vector<ConfigError>& e) { got = e; });
  bus.publishErrors({ConfigError{"f.lua", "a.b", "bad"}});
  ASSERT_EQ(got.size(), 1U);
  EXPECT_EQ(got[0].file, "f.lua");
}
