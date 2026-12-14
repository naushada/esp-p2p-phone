#include <gtest/gtest.h>

#include <vector>

#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_storage.h"

using namespace phone::hal;
using namespace std::chrono_literals;

namespace {
struct Rig {
  FakeClock clock;
  FakeStorage fs{clock};
  Rig() {
    fs.seed("/etc/phone/network.lua", "return {}");
    fs.mountReadOnly("/etc/phone");
  }
};
}  // namespace

TEST(FakeStorage, ReadWriteRoundTrip) {
  Rig r;
  EXPECT_TRUE(r.fs.write("/runtime/config/a.lua", "return 1"));
  EXPECT_EQ(r.fs.read("/runtime/config/a.lua"), "return 1");
  EXPECT_FALSE(r.fs.read("/runtime/config/missing.lua"));
}

TEST(FakeStorage, ReadOnlyMountRejectsWriteAndRemove) {
  Rig r;
  EXPECT_FALSE(r.fs.write("/etc/phone/network.lua", "x"));
  EXPECT_FALSE(r.fs.write("/etc/phone/new.lua", "x"));
  EXPECT_FALSE(r.fs.remove("/etc/phone/network.lua"));
  EXPECT_EQ(r.fs.read("/etc/phone/network.lua"), "return {}");
}

TEST(FakeStorage, ReadOnlyPrefixDoesNotCatchSiblings) {
  Rig r;
  EXPECT_TRUE(r.fs.write("/etc/phone-extra/a.lua", "x"));
}

TEST(FakeStorage, StatReportsSizeAndFakeClockMtime) {
  Rig r;
  r.clock.advance(5s);
  r.fs.write("/runtime/config/a.lua", "abcd");
  const auto info = r.fs.stat("/runtime/config/a.lua");
  ASSERT_TRUE(info);
  EXPECT_EQ(info->size, 4U);
  EXPECT_EQ(info->mtime, Clock::TimePoint{} + 5s);
  EXPECT_FALSE(r.fs.stat("/nope"));
}

TEST(FakeStorage, ListReturnsSortedDirectChildrenOnly) {
  Rig r;
  r.fs.write("/runtime/config/b.lua", "");
  r.fs.write("/runtime/config/a.lua", "");
  r.fs.write("/runtime/config/sub/c.lua", "");
  r.fs.write("/runtime/other.lua", "");
  const std::vector<std::string> expected{"a.lua", "b.lua"};
  EXPECT_EQ(r.fs.list("/runtime/config"), expected);
  EXPECT_EQ(r.fs.list("/runtime/config/"), expected);
  EXPECT_TRUE(r.fs.list("/empty").empty());
}

TEST(FakeStorage, RemoveDeletesFile) {
  Rig r;
  r.fs.write("/runtime/config/a.lua", "x");
  EXPECT_TRUE(r.fs.remove("/runtime/config/a.lua"));
  EXPECT_FALSE(r.fs.read("/runtime/config/a.lua"));
  EXPECT_FALSE(r.fs.remove("/runtime/config/a.lua"));
}

TEST(FakeFileWatcher, ReportsCreateModifyDeleteInWatchedDirectory) {
  Rig r;
  FakeFileWatcher w(r.fs);
  std::vector<FileEvent> events;
  ASSERT_TRUE(w.watch("/runtime/config", [&](const FileEvent& e) { events.push_back(e); }));

  r.fs.write("/runtime/config/a.lua", "1");
  r.fs.write("/runtime/config/a.lua", "2");
  r.fs.remove("/runtime/config/a.lua");

  ASSERT_EQ(events.size(), 3U);
  EXPECT_EQ(events[0].type, FileEventType::Created);
  EXPECT_EQ(events[1].type, FileEventType::Modified);
  EXPECT_EQ(events[2].type, FileEventType::Deleted);
  EXPECT_EQ(events[0].path, "/runtime/config/a.lua");
}

TEST(FakeFileWatcher, IgnoresOtherDirectoriesAndSubdirectories) {
  Rig r;
  FakeFileWatcher w(r.fs);
  int count = 0;
  w.watch("/runtime/config", [&](const FileEvent&) { ++count; });
  r.fs.write("/runtime/other/a.lua", "");
  r.fs.write("/runtime/config/sub/a.lua", "");
  r.fs.write("/runtime/a.lua", "");
  EXPECT_EQ(count, 0);
}

TEST(FakeFileWatcher, StopAndDestructorUnsubscribe) {
  Rig r;
  int count = 0;
  {
    FakeFileWatcher w(r.fs);
    w.watch("/runtime/config", [&](const FileEvent&) { ++count; });
    r.fs.write("/runtime/config/a.lua", "");
    w.stop();
    r.fs.write("/runtime/config/b.lua", "");
  }
  r.fs.write("/runtime/config/c.lua", "");
  EXPECT_EQ(count, 1);
}

TEST(FakeFileWatcher, RejectedWriteProducesNoEvent) {
  Rig r;
  FakeFileWatcher w(r.fs);
  int count = 0;
  w.watch("/etc/phone", [&](const FileEvent&) { ++count; });
  r.fs.write("/etc/phone/network.lua", "x");
  EXPECT_EQ(count, 0);
}
