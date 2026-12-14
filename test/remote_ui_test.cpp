#include <gtest/gtest.h>

#include "control/line_protocol.h"
#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_line_channel.h"
#include "hal/fakes/fake_ui.h"
#include "ui/remote_ui.h"
#include "ui/ui_controller.h"

using namespace phone;
using namespace phone::ui;

TEST(RemoteUiFormat, ScreenRowsAreJoinedAndPipesCannotBreakTheRows) {
  EXPECT_EQ(formatScreenLine({"a", "b", "c"}), "UI-SCREEN a|b|c");
  EXPECT_EQ(formatScreenLine({"x|y", "b\n", ""}), "UI-SCREEN x/y|b |");
  EXPECT_EQ(formatBacklightLine(true), "UI-BACKLIGHT on");
  EXPECT_EQ(formatEventLine("INCOMING sip:a@b"), "UI-EVT INCOMING sip:a@b");
}

TEST(RemoteUiParse, KeysAndCommands) {
  const auto k = parseRemoteLine("UI-KEY CALL down\r\n");
  ASSERT_TRUE(k);
  const auto key = std::get<RemoteKey>(*k);
  EXPECT_EQ(key.event.button, hal::Button::Call);
  EXPECT_EQ(key.event.edge, hal::ButtonEdge::Pressed);
  EXPECT_EQ(std::get<RemoteKey>(*parseRemoteLine("UI-KEY END up")).event.button, hal::Button::End);

  const auto c = parseRemoteLine("UI-CMD CALL sip:bob@10.0.0.2");
  ASSERT_TRUE(c);
  EXPECT_EQ(std::get<RemoteCommand>(*c).line, "CALL sip:bob@10.0.0.2");
  EXPECT_TRUE(parseRemoteLine("UI-CMD HANGUP"));
  EXPECT_TRUE(parseRemoteLine("UI-CMD VOLUME UP"));
}

TEST(RemoteUiParse, SyncAsksForTheCurrentScreen) {
  ASSERT_TRUE(parseRemoteLine("UI-SYNC"));
  EXPECT_TRUE(std::holds_alternative<RemoteSync>(*parseRemoteLine("UI-SYNC\r\n")));
  EXPECT_FALSE(parseRemoteLine("UI-SYNC now"));
}

TEST(RemoteUiWrappers, ResendRepeatsTheLastScreenAndBacklight) {
  std::vector<std::string> lines;
  MirrorDisplay mirror(nullptr, [&](const std::string& l) { lines.push_back(l); });
  mirror.resend();  // nothing shown yet: nothing to repeat
  EXPECT_TRUE(lines.empty());
  mirror.show({"a", "b"});
  mirror.setBacklight(true);
  lines.clear();
  mirror.resend();
  EXPECT_EQ(lines, (std::vector<std::string>{"UI-SCREEN a|b", "UI-BACKLIGHT on"}));
}

TEST(RemoteUiParse, RejectsEverythingElse) {
  for (const char* line : {"", "hello", "UI-KEY", "UI-KEY CALL", "UI-KEY CALL sideways", "UI-KEY MENU down",
                           "UI-CMD", "UI-CMD NONSENSE", "UI-CMD QUIT", "UI-CMD CALL", "P2P-PSK-STATUS"}) {
    EXPECT_FALSE(parseRemoteLine(line)) << line;
  }
}

TEST(RemoteUiWrappers, MirrorDisplayShowsOnTheLcdAndReports) {
  hal::FakeDisplay lcd;
  std::vector<std::string> lines;
  MirrorDisplay mirror(&lcd, [&](const std::string& l) { lines.push_back(l); });
  mirror.show({"r1", "r2", "r3"});
  mirror.setBacklight(false);
  EXPECT_EQ(lcd.rows().size(), 3U);
  EXPECT_FALSE(lcd.backlight());
  ASSERT_EQ(lines.size(), 2U);
  EXPECT_EQ(lines[0], "UI-SCREEN r1|r2|r3");
  EXPECT_EQ(lines[1], "UI-BACKLIGHT off");
}

TEST(RemoteUiWrappers, MirrorDisplayWorksWithoutAnLcd) {
  std::vector<std::string> lines;
  MirrorDisplay mirror(nullptr, [&](const std::string& l) { lines.push_back(l); });
  mirror.show({"only"});
  EXPECT_EQ(lines.size(), 1U);
}

TEST(RemoteUiWrappers, InjectedKeysRunOnPollAndRealKeysStillWork) {
  hal::FakeInput real;
  RemoteInput input(&real);
  std::vector<hal::ButtonEvent> seen;
  input.setHandler([&](const hal::ButtonEvent& e) { seen.push_back(e); });
  input.inject({hal::Button::Call, hal::ButtonEdge::Pressed});
  EXPECT_TRUE(seen.empty());  // not on the injecting thread
  input.poll();
  ASSERT_EQ(seen.size(), 1U);
  real.tap(hal::Button::End);
  EXPECT_EQ(seen.size(), 3U);
}

TEST(RemoteUiWrappers, TeeReportsEventsAndPassesThem) {
  hal::FakeLinePair pair;
  std::vector<std::string> reported, got;
  TeeLineChannel tee(pair.ui(), [&](const std::string& l) { reported.push_back(l); });
  tee.setHandler([&](const std::string& l) { got.push_back(l); });
  pair.core().send("INCOMING sip:a@b");
  pair.pump();
  EXPECT_EQ(got, std::vector<std::string>{"INCOMING sip:a@b"});
  EXPECT_EQ(reported, std::vector<std::string>{"UI-EVT INCOMING sip:a@b"});
  std::string toCore;
  pair.core().setHandler([&](const std::string& l) { toCore = l; });
  EXPECT_TRUE(tee.send("HANGUP"));
  pair.pump();
  EXPECT_EQ(toCore, "HANGUP");
}

// The whole point: a host can drive the real UiController with no LCD and no buttons.
TEST(RemoteUiEndToEnd, ARemoteGreenPressAnswersAndTheScreenIsMirrored) {
  hal::FakeClock clock;
  hal::FakeLinePair pair;
  std::vector<std::string> out;
  LineSink sink = [&](const std::string& l) { out.push_back(l); };
  TeeLineChannel tee(pair.ui(), sink);
  RemoteInput input(nullptr);
  MirrorDisplay display(nullptr, sink);
  hal::FakePower power;
  UiController ui(tee, input, display, power, clock, config::UiConfig{}, config::PowerConfig{});

  std::vector<std::string> toCore;
  pair.core().setHandler([&](const std::string& l) { toCore.push_back(l); });
  pair.core().send(control::formatHello());
  pair.core().send("INCOMING sip:alice@10.0.0.9");
  pair.pump();
  clock.advance(std::chrono::seconds(2));  // past the ignore window
  ui.tick();

  ASSERT_TRUE(std::any_of(out.begin(), out.end(), [](const std::string& l) { return l.rfind("UI-SCREEN", 0) == 0; }));
  const auto key = std::get<RemoteKey>(*parseRemoteLine("UI-KEY CALL down"));
  input.inject(key.event);
  input.inject(std::get<RemoteKey>(*parseRemoteLine("UI-KEY CALL up")).event);
  input.poll();
  ui.tick();
  pair.pump();
  EXPECT_NE(std::find(toCore.begin(), toCore.end(), "ANSWER"), toCore.end());
}
