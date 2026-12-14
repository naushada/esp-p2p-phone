#include <gtest/gtest.h>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "config/config_manager.h"
#include "fd_line_channel.h"
#include "inotify_file_watcher.h"
#include "path_map.h"
#include "posix_storage.h"
#include "system_clock.h"

using namespace phone;
using namespace phone::linux_port;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

class TempRoot {
 public:
  TempRoot() {
    char tmpl[] = "/tmp/phone-test-XXXXXX";
    path_ = ::mkdtemp(tmpl);
  }
  ~TempRoot() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

// Wait up to `timeout` for the watcher's fd to be readable, then dispatch.
bool pumpWatcher(InotifyFileWatcher& w, std::chrono::milliseconds timeout) {
  pollfd p{w.fd(), POLLIN, 0};
  if (::poll(&p, 1, static_cast<int>(timeout.count())) > 0) {
    w.dispatch();
    return true;
  }
  return false;
}

}  // namespace

TEST(PathMap, StaysUnderRoot) {
  EXPECT_EQ(resolveUnderRoot("/r", "/a/b.lua"), fs::path("/r/a/b.lua"));
  EXPECT_EQ(resolveUnderRoot("/r", "/"), fs::path("/r/"));
  EXPECT_FALSE(resolveUnderRoot("/r", "a/b"));
  EXPECT_FALSE(resolveUnderRoot("/r", ""));
  EXPECT_FALSE(resolveUnderRoot("/r", "/a/../../etc/passwd"));
  EXPECT_FALSE(resolveUnderRoot("/r", "/.."));
}

TEST(PosixStorage, WriteReadStatListRemove) {
  TempRoot root;
  SystemClock clock;
  PosixStorage s(root.path(), clock);

  EXPECT_TRUE(s.write("/runtime/config/b.lua", "return {}"));
  EXPECT_TRUE(s.write("/runtime/config/a.lua", std::string("a\0b", 3)));
  EXPECT_EQ(s.read("/runtime/config/b.lua"), "return {}");
  EXPECT_EQ(s.read("/runtime/config/a.lua"), std::string("a\0b", 3));
  EXPECT_FALSE(s.read("/runtime/config/none.lua"));

  const auto info = s.stat("/runtime/config/b.lua");
  ASSERT_TRUE(info);
  EXPECT_EQ(info->size, 9U);
  EXPECT_LE(info->mtime, clock.now() + 1s);
  EXPECT_GE(info->mtime, clock.now() - 10s);

  EXPECT_EQ(s.list("/runtime/config"), (std::vector<std::string>{"a.lua", "b.lua"}));  // no temp files left behind
  EXPECT_TRUE(s.list("/runtime/missing").empty());

  EXPECT_TRUE(s.remove("/runtime/config/a.lua"));
  EXPECT_FALSE(s.remove("/runtime/config/a.lua"));
  EXPECT_EQ(s.list("/runtime/config"), std::vector<std::string>{"b.lua"});
}

TEST(PosixStorage, OverwriteReplacesContent) {
  TempRoot root;
  SystemClock clock;
  PosixStorage s(root.path(), clock);
  s.write("/x/a.lua", "one");
  s.write("/x/a.lua", "second");
  EXPECT_EQ(s.read("/x/a.lua"), "second");
}

TEST(PosixStorage, RefusesPathsOutsideRoot) {
  TempRoot root;
  SystemClock clock;
  PosixStorage s(root.path(), clock);
  EXPECT_FALSE(s.write("/../escape.lua", "x"));
  EXPECT_FALSE(s.read("/../../etc/passwd"));
  EXPECT_FALSE(s.write("relative.lua", "x"));
}

TEST(PosixStorage, DirectoriesAreNotFiles) {
  TempRoot root;
  SystemClock clock;
  PosixStorage s(root.path(), clock);
  s.write("/d/sub/a.lua", "x");
  EXPECT_FALSE(s.read("/d/sub"));
  EXPECT_FALSE(s.stat("/d/sub"));
  EXPECT_EQ(s.list("/d"), std::vector<std::string>{});  // only regular files
}

TEST(InotifyFileWatcher, FailsForAMissingDirectory) {
  TempRoot root;
  InotifyFileWatcher w(root.path());
  EXPECT_FALSE(w.watch("/runtime/config", [](const hal::FileEvent&) {}));
}

TEST(InotifyFileWatcher, ReportsCreateModifyAndDeleteWithVirtualPaths) {
  TempRoot root;
  fs::create_directories(root.path() / "runtime/config");
  SystemClock clock;
  PosixStorage s(root.path(), clock);
  InotifyFileWatcher w(root.path());
  std::vector<hal::FileEvent> events;
  ASSERT_TRUE(w.watch("/runtime/config", [&](const hal::FileEvent& e) { events.push_back(e); }));

  auto sawFinal = [&](hal::FileEventType type) {
    for (const auto& e : events)
      if (e.path == "/runtime/config/a.lua" && e.type == type) return true;
    return false;
  };

  s.write("/runtime/config/a.lua", "return {}");  // temp file + rename
  for (int i = 0; i < 5 && !sawFinal(hal::FileEventType::Created); ++i) pumpWatcher(w, 500ms);
  EXPECT_TRUE(sawFinal(hal::FileEventType::Created));

  events.clear();
  s.write("/runtime/config/a.lua", "return { }");  // rename over the existing file
  for (int i = 0; i < 5 && events.empty(); ++i) pumpWatcher(w, 500ms);
  EXPECT_FALSE(events.empty());

  events.clear();
  s.remove("/runtime/config/a.lua");
  for (int i = 0; i < 5 && !sawFinal(hal::FileEventType::Deleted); ++i) pumpWatcher(w, 500ms);
  EXPECT_TRUE(sawFinal(hal::FileEventType::Deleted));
}

TEST(InotifyFileWatcher, StopEndsDelivery) {
  TempRoot root;
  fs::create_directories(root.path() / "d");
  InotifyFileWatcher w(root.path());
  int n = 0;
  ASSERT_TRUE(w.watch("/d", [&](const hal::FileEvent&) { ++n; }));
  w.stop();
  std::ofstream(root.path() / "d/a.lua") << "x";
  pumpWatcher(w, 200ms);
  EXPECT_EQ(n, 0);
}

TEST(InotifyFileWatcher, DispatchWithNothingPendingReturnsAtOnce) {
  TempRoot root;
  fs::create_directories(root.path() / "d");
  InotifyFileWatcher w(root.path());
  ASSERT_TRUE(w.watch("/d", [](const hal::FileEvent&) {}));
  w.dispatch();  // must not block
  SUCCEED();
}

// Everything together on a real filesystem: write, edit and delete a config file
// and see exactly one notification for each.
TEST(ConfigManagerOnLinux, FileDropEditDeleteGiveOneNotificationEach) {
  TempRoot root;
  fs::create_directories(root.path() / "etc/phone");
  fs::create_directories(root.path() / "runtime/config");
  SystemClock clock;
  PosixStorage storage(root.path(), clock);
  InotifyFileWatcher watcher(root.path());

  config::ConfigManagerOptions opt;
  opt.debounce = 50ms;
  opt.maxDelay = 500ms;
  config::ConfigManager mgr(storage, clock, watcher, opt);

  int uiCalls = 0;
  mgr.bus().subscribe(config::Section::Ui, [&](const config::Config&, const config::ChangeSet&) { ++uiCalls; });
  mgr.start();
  ASSERT_TRUE(mgr.watching());
  ASSERT_EQ(uiCalls, 1);  // initial

  // Run the loop: wait for inotify, dispatch, then tick until the manager is idle.
  auto runLoop = [&] {
    for (int i = 0; i < 20; ++i) {
      pumpWatcher(watcher, 100ms);
      if (const auto wake = mgr.nextWake()) {
        const auto now = clock.now();
        if (*wake > now) std::this_thread::sleep_for(*wake - now);
        mgr.tick();
      } else if (i > 3) {
        return;
      }
    }
  };

  storage.write("/runtime/config/10-ui.lua", "return { ui = { backlight_s = 30 } }");
  runLoop();
  EXPECT_EQ(uiCalls, 2);
  EXPECT_EQ(mgr.config().ui.backlight, 30s);

  storage.write("/runtime/config/10-ui.lua", "return { ui = { backlight_s = 45 } }");
  runLoop();
  EXPECT_EQ(uiCalls, 3);
  EXPECT_EQ(mgr.config().ui.backlight, 45s);

  storage.remove("/runtime/config/10-ui.lua");
  runLoop();
  EXPECT_EQ(uiCalls, 4);
  EXPECT_EQ(mgr.config().ui.backlight, 10s);
}


TEST(FdLineChannel, SplitsLinesAcrossReadsAndDropsBadOnes) {
  int p[2];
  ASSERT_EQ(::pipe(p), 0);
  int q[2];
  ASSERT_EQ(::pipe(q), 0);
  ASSERT_EQ(::fcntl(p[0], F_SETFL, O_NONBLOCK), 0);
  phone::linux_port::FdLineChannel ch(p[0], q[1], "UI ");
  std::vector<std::string> got;
  ch.setHandler([&](const std::string& l) { got.push_back(l); });
  auto feed = [&](const std::string& s) {
    ASSERT_EQ(::write(p[1], s.data(), s.size()), static_cast<ssize_t>(s.size()));
    ch.dispatch();
  };
  feed("CAL");
  EXPECT_TRUE(got.empty());
  feed("L -\nHANGUP\nbad\r\n");
  const std::string huge(phone::hal::kMaxLineBytes + 10, 'x');
  feed(huge);
  feed("tail\nOK\n");
  EXPECT_EQ(got, (std::vector<std::string>{"CALL -", "HANGUP", "OK"}));
  EXPECT_TRUE(ch.send("HELLO 1"));
  EXPECT_FALSE(ch.send("a\nb"));
  char out[64] = {};
  ASSERT_GT(::read(q[0], out, sizeof out), 0);
  EXPECT_STREQ(out, "UI HELLO 1\n");
  bool closed = false;
  ch.setClosedHandler([&] { closed = true; });
  ::close(p[1]);
  ch.dispatch();
  EXPECT_TRUE(closed);
  EXPECT_FALSE(ch.isOpen());
  ::close(p[0]);
  ::close(q[0]);
  ::close(q[1]);
}
