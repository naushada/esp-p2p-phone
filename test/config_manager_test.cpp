#include <gtest/gtest.h>

#include "config/config_manager.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_storage.h"

using namespace phone::config;
using namespace phone::hal;
using namespace std::chrono_literals;

namespace {

// Fails to watch the first `failures` times, like a directory that is not there yet.
class FlakyWatcher final : public FileWatcher {
 public:
  explicit FlakyWatcher(FakeStorage& s, int failures) : inner_(s), failures_(failures) {}
  bool watch(const std::string& dir, Callback cb) override {
    ++attempts;
    if (failures_ > 0) {
      --failures_;
      return false;
    }
    return inner_.watch(dir, std::move(cb));
  }
  void stop() override { inner_.stop(); }
  int attempts{0};

 private:
  FakeFileWatcher inner_;
  int failures_;
};

struct Rig {
  FakeClock clock;
  FakeStorage fs{clock};
  FakeFileWatcher watcher{fs};
  ConfigManager mgr{fs, clock, watcher};

  struct Calls {
    int net = 0, ui = 0, audio = 0, errors = 0;
    std::vector<std::string> netPaths, uiPaths;
    bool netInitial = false;
  } calls;

  Rig() {
    fs.mountReadOnly("/etc/phone");
    mgr.bus().subscribe(Section::Network, [this](const Config&, const ChangeSet& c) { ++calls.net; calls.netPaths = c.paths; calls.netInitial = c.initial; });
    mgr.bus().subscribe(Section::Ui, [this](const Config&, const ChangeSet& c) { ++calls.ui; calls.uiPaths = c.paths; });
    mgr.bus().subscribe(Section::Audio, [this](const Config&, const ChangeSet&) { ++calls.audio; });
    mgr.bus().subscribeErrors([this](const std::vector<ConfigError>&) { ++calls.errors; });
  }
  void writeRuntime(const std::string& name, const std::string& src) { fs.write("/runtime/config/" + name, src); }
  // Let time pass until the manager's own wake-up time, then tick (what an event loop does).
  void settle() {
    for (int i = 0; i < 20; ++i) {
      const auto wake = mgr.nextWake();
      if (!wake) return;
      if (*wake > clock.now()) clock.advance(*wake - clock.now());
      mgr.tick();
    }
  }
};

}  // namespace

TEST(ConfigManager, StartDeliversInitialConfigOncePerSubscriber) {
  Rig r;
  r.fs.seed("/etc/phone/a.lua", "return { network = { scan_ms = 4000 } }");
  r.mgr.start();
  EXPECT_EQ(r.calls.net, 1);
  EXPECT_TRUE(r.calls.netInitial);
  EXPECT_EQ(r.calls.ui, 1);
  EXPECT_EQ(r.calls.audio, 1);
  EXPECT_EQ(r.mgr.config().network.scanTime, 4000ms);
  EXPECT_TRUE(r.mgr.watching());
  EXPECT_FALSE(r.mgr.nextWake());
}

TEST(ConfigManager, InitialLoadAppliesRestartKeysFully) {
  Rig r;
  r.writeRuntime("a.lua", R"(return { network = { ssid = "from-runtime" } })");
  r.mgr.start();
  EXPECT_EQ(r.mgr.config().network.ssid, "from-runtime");
  EXPECT_TRUE(r.mgr.pendingRestart().empty());
}

TEST(ConfigManager, DroppedFileNotifiesOnceAfterDebounceAndOnlyTheOwner) {
  Rig r;
  r.mgr.start();
  r.calls = {};

  r.writeRuntime("10-ui.lua", "return { ui = { backlight_s = 30 } }");
  ASSERT_TRUE(r.mgr.nextWake());
  r.mgr.tick();  // too early: nothing yet
  EXPECT_EQ(r.calls.ui, 0);
  EXPECT_EQ(r.mgr.config().ui.backlight, 10s);

  r.settle();
  EXPECT_EQ(r.calls.ui, 1);
  EXPECT_EQ(r.calls.uiPaths, std::vector<std::string>{"ui.backlight_s"});
  EXPECT_EQ(r.calls.net, 0);
  EXPECT_EQ(r.calls.audio, 0);
  EXPECT_EQ(r.mgr.config().ui.backlight, 30s);
  EXPECT_FALSE(r.mgr.nextWake());
}

TEST(ConfigManager, EditingAndDeletingAFileEachNotifyOnce) {
  Rig r;
  r.mgr.start();
  r.writeRuntime("a.lua", "return { ui = { backlight_s = 30 } }");
  r.settle();
  r.calls = {};

  r.writeRuntime("a.lua", "return { ui = { backlight_s = 45 } }");  // edit
  r.settle();
  EXPECT_EQ(r.calls.ui, 1);
  EXPECT_EQ(r.mgr.config().ui.backlight, 45s);

  r.fs.remove("/runtime/config/a.lua");  // delete: back to the default
  r.settle();
  EXPECT_EQ(r.calls.ui, 2);
  EXPECT_EQ(r.mgr.config().ui.backlight, 10s);
}

TEST(ConfigManager, BurstOfEventsIsOneReload) {
  Rig r;
  r.mgr.start();
  r.calls = {};
  for (int i = 0; i < 5; ++i) {
    r.writeRuntime("a.lua", "return { ui = { backlight_s = " + std::to_string(20 + i) + " } }");
    r.clock.advance(50ms);  // inside the 200 ms debounce
    r.mgr.tick();
  }
  EXPECT_EQ(r.calls.ui, 0);
  r.settle();
  EXPECT_EQ(r.calls.ui, 1);
  EXPECT_EQ(r.mgr.config().ui.backlight, 24s);  // the last write wins
}

TEST(ConfigManager, ContinuousEventsStillReloadWithinMaxDelay) {
  Rig r;
  r.mgr.start();
  r.calls = {};
  bool reloaded = false;
  for (int i = 0; i < 40 && !reloaded; ++i) {  // an event every 100 ms, forever
    r.writeRuntime("a.lua", "return { ui = { backlight_s = " + std::to_string(20 + i) + " } }");
    r.clock.advance(100ms);
    r.mgr.tick();
    reloaded = r.calls.ui > 0;
  }
  EXPECT_TRUE(reloaded);
  EXPECT_LE(r.clock.now() - Clock::TimePoint{}, 2300ms);
}

TEST(ConfigManager, RewritingTheSameContentDoesNotNotify) {
  Rig r;
  r.writeRuntime("a.lua", "return { ui = { backlight_s = 30 } }");
  r.mgr.start();
  r.calls = {};
  r.writeRuntime("a.lua", "return { ui = { backlight_s = 30 } }");
  r.settle();
  EXPECT_EQ(r.calls.ui, 0);
}

TEST(ConfigManager, NonConfigFilesAndHiddenFilesAreIgnored) {
  Rig r;
  r.mgr.start();
  r.writeRuntime("notes.txt", "x");
  r.writeRuntime(".a.lua.tmp", "x");
  r.writeRuntime("a.lua.tmp", "x");
  EXPECT_FALSE(r.mgr.nextWake());
}

TEST(ConfigManager, FilesOutsideTheRuntimeDirectoryAreNotWatched) {
  Rig r;
  r.mgr.start();
  r.fs.write("/runtime/other/a.lua", "return {}");
  r.fs.write("/elsewhere/a.lua", "return {}");
  EXPECT_FALSE(r.mgr.nextWake());
}

TEST(ConfigManager, InvalidFileKeepsConfigAndReportsErrorsOnceUntilItChanges) {
  Rig r;
  r.mgr.start();
  r.calls = {};

  r.writeRuntime("a.lua", "return { ui = { backlight_s = 99999 } }");
  r.settle();
  EXPECT_EQ(r.calls.ui, 0);
  EXPECT_EQ(r.mgr.config().ui.backlight, 10s);
  EXPECT_EQ(r.calls.errors, 1);
  ASSERT_EQ(r.mgr.errors().size(), 1U);
  EXPECT_EQ(r.mgr.errors()[0].path, "ui.backlight_s");

  r.writeRuntime("a.lua", "return { ui = { backlight_s = 99999 } }  -- touched, same error");
  r.settle();
  EXPECT_EQ(r.calls.errors, 1);  // same errors: no repeat

  r.writeRuntime("a.lua", "return { ui = { backlight_s = 20 } }");  // fixed
  r.settle();
  EXPECT_EQ(r.calls.errors, 2);  // the "cleared" notification
  EXPECT_TRUE(r.mgr.errors().empty());
  EXPECT_EQ(r.calls.ui, 1);
  EXPECT_EQ(r.mgr.config().ui.backlight, 20s);
}

TEST(ConfigManager, RestartRequiredKeyIsStoredButNotAppliedOrNotified) {
  Rig r;
  r.mgr.start();
  r.calls = {};

  r.writeRuntime("a.lua", R"(return { network = { ssid = "new-ssid" } })");
  r.settle();
  EXPECT_EQ(r.calls.net, 0);
  EXPECT_EQ(r.mgr.config().network.ssid, "p2p-phone-net");
  EXPECT_EQ(r.mgr.pendingRestart(), std::vector<std::string>{"network.ssid"});

  // A mixed change applies the hot key and reports the other as pending.
  r.writeRuntime("a.lua", R"(return { network = { ssid = "new-ssid", scan_ms = 1500 } })");
  r.settle();
  EXPECT_EQ(r.calls.net, 1);
  EXPECT_EQ(r.calls.netPaths, std::vector<std::string>{"network.scan_ms"});
  EXPECT_EQ(r.mgr.config().network.scanTime, 1500ms);
  EXPECT_EQ(r.mgr.config().network.ssid, "p2p-phone-net");
  EXPECT_EQ(r.mgr.pendingRestart(), std::vector<std::string>{"network.ssid"});

  // Going back to the running value clears the pending flag.
  r.fs.remove("/runtime/config/a.lua");
  r.settle();
  EXPECT_TRUE(r.mgr.pendingRestart().empty());
}

TEST(ConfigManager, RetriesWatchingUntilTheDirectoryCanBeWatched) {
  FakeClock clock;
  FakeStorage fs(clock);
  FlakyWatcher watcher(fs, 2);
  ConfigManager mgr(fs, clock, watcher);
  int ui = 0;
  mgr.bus().subscribe(Section::Ui, [&](const Config&, const ChangeSet&) { ++ui; });
  mgr.start();
  ASSERT_EQ(ui, 1);  // initial
  EXPECT_FALSE(mgr.watching());
  ASSERT_TRUE(mgr.nextWake());

  fs.write("/runtime/config/a.lua", "return { ui = { backlight_s = 33 } }");  // no event: not watched
  clock.advance(5s);
  mgr.tick();  // attempt 2 fails
  EXPECT_FALSE(mgr.watching());
  clock.advance(5s);
  mgr.tick();  // attempt 3 succeeds and picks up what was missed
  EXPECT_TRUE(mgr.watching());
  clock.advance(1s);
  mgr.tick();
  EXPECT_EQ(watcher.attempts, 3);
  EXPECT_EQ(mgr.config().ui.backlight, 33s);
  EXPECT_EQ(ui, 2);
}

TEST(ConfigManager, ReloadNowSkipsTheDebounce) {
  Rig r;
  r.mgr.start();
  r.calls = {};
  r.fs.write("/runtime/config/a.lua", "return { ui = { backlight_s = 12 } }");
  r.mgr.reloadNow();
  EXPECT_EQ(r.calls.ui, 1);
  EXPECT_FALSE(r.mgr.nextWake());
}

TEST(ConfigManager, TickBeforeStartDoesNothing) {
  Rig r;
  r.mgr.tick();
  r.mgr.reloadNow();
  EXPECT_EQ(r.calls.ui, 0);
}
