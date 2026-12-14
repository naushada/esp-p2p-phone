#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "config/polling_file_watcher.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_storage.h"

using namespace phone;
using namespace std::chrono_literals;

namespace {
struct Rig {
  hal::FakeClock clock;
  hal::FakeStorage storage{clock};
  config::PollingFileWatcher watcher{storage, clock, 1000ms};
  std::vector<std::string> events;

  Rig() {
    storage.seed("/runtime/10-old.lua", "return {}");
    watcher.watch("/runtime", [this](const hal::FileEvent& e) {
      const char* t = e.type == hal::FileEventType::Created ? "C " : e.type == hal::FileEventType::Modified ? "M " : "D ";
      events.push_back(std::string(t) + e.path);
    });
  }
  void run(std::chrono::milliseconds d) {
    for (std::chrono::milliseconds t{0}; t < d; t += 100ms) {
      clock.advance(100ms);
      watcher.tick();
    }
  }
};
}  // namespace

TEST(PollingFileWatcher, ExistingFilesAreABaselineNotEvents) {
  Rig r;
  r.run(3s);
  EXPECT_TRUE(r.events.empty());
}

TEST(PollingFileWatcher, ReportsCreatedModifiedAndDeleted) {
  Rig r;
  r.storage.write("/runtime/20-new.lua", "return {}");
  r.run(1100ms);
  ASSERT_EQ(r.events.size(), 1U);
  EXPECT_EQ(r.events[0], "C /runtime/20-new.lua");
  r.clock.advance(5ms);
  r.storage.write("/runtime/20-new.lua", "return { a = 1 }");
  r.run(1100ms);
  ASSERT_EQ(r.events.size(), 2U);
  EXPECT_EQ(r.events[1], "M /runtime/20-new.lua");
  r.storage.remove("/runtime/10-old.lua");
  r.run(1100ms);
  ASSERT_EQ(r.events.size(), 3U);
  EXPECT_EQ(r.events[2], "D /runtime/10-old.lua");
}

TEST(PollingFileWatcher, AChangeIsReportedOnceAndOnlyAtTheInterval) {
  Rig r;
  r.storage.write("/runtime/x.lua", "1");
  r.run(500ms);
  EXPECT_TRUE(r.events.empty());  // not due yet
  r.run(600ms);
  EXPECT_EQ(r.events.size(), 1U);
  r.run(5s);
  EXPECT_EQ(r.events.size(), 1U);
}

TEST(PollingFileWatcher, OtherDirectoriesAreIgnoredAndStopSilencesIt) {
  Rig r;
  r.storage.seed("/elsewhere/a.lua", "1");
  r.run(1100ms);
  EXPECT_TRUE(r.events.empty());
  r.watcher.stop();
  r.storage.write("/runtime/z.lua", "1");
  r.run(3s);
  EXPECT_TRUE(r.events.empty());
  EXPECT_FALSE(r.watcher.nextWake());
}

TEST(PollingFileWatcher, NextWakeIsTheNextScan) {
  Rig r;
  const auto w = r.watcher.nextWake();
  ASSERT_TRUE(w);
  EXPECT_EQ(*w - r.clock.now(), 1000ms);
}
