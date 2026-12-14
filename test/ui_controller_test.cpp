#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "hal/fakes/fake_clock.h"
#include "hal/fakes/fake_line_channel.h"
#include "hal/fakes/fake_ui.h"
#include "ui/ui_controller.h"

using namespace phone;
using namespace std::chrono_literals;
using hal::Button;

namespace {

struct Rig {
  hal::FakeClock clock;
  hal::FakeLinePair lines;
  hal::FakeInput input;
  hal::FakeDisplay display;
  hal::FakePower power;
  std::vector<std::string> sent;  // what the core end received from the UI
  ui::UiController ui;

  Rig() : ui(lines.ui(), input, display, power, clock, config::UiConfig{}, config::PowerConfig{}) {
    lines.core().setHandler([this](const std::string& l) { sent.push_back(l); });
  }
  void core(const std::string& line) {
    lines.core().send(line);
    lines.pump();
  }
  void run(std::chrono::milliseconds d) {
    for (std::chrono::milliseconds t{0}; t < d; t += 10ms) {
      clock.advance(10ms);
      ui.tick();
      lines.pump();
    }
  }
  void tap(Button b) {
    input.press(b);
    run(80ms);
    input.release(b);
    lines.pump();
  }
  void hold(Button b, std::chrono::milliseconds d) {
    input.press(b);
    run(d);
    input.release(b);
    lines.pump();
  }
  void connect() {
    core("HELLO 1");
    core("LINK connected 1");
    run(1100ms);  // clear any ignore window
  }
  bool saw(const std::string& l) const {
    for (const auto& s : sent) {
      if (s == l) return true;
    }
    return false;
  }
  int count(const std::string& l) const {
    int n = 0;
    for (const auto& s : sent) n += s == l;
    return n;
  }
};

}  // namespace

TEST(UiController, IgnoresButtonsUntilHello) {
  Rig r;
  r.tap(Button::Call);
  r.tap(Button::End);
  EXPECT_TRUE(r.sent.empty());
  EXPECT_EQ(r.display.rows()[0], "Starting...");
}

TEST(UiController, NewerProtocolShowsUpdateFirmwareAndSendsNothing) {
  Rig r;
  r.core("HELLO 2");
  r.run(1100ms);
  r.core("LINK connected 1");
  r.tap(Button::Call);
  EXPECT_TRUE(r.sent.empty());
  EXPECT_EQ(r.display.rows()[0], "Update firmware");
}

TEST(UiController, UnknownEventsFromANewerCoreAreIgnored) {
  Rig r;
  r.core("HELLO 1");
  r.core("BATTERY 80 plugged");
  r.core("LINK connected 1 extra");
  r.run(1100ms);
  r.tap(Button::Call);
  EXPECT_TRUE(r.saw("CALL -"));
}

TEST(UiController, CallIsIgnoredWithoutALink) {
  Rig r;
  r.core("HELLO 1");
  r.core("LINK leader 0");
  r.run(1100ms);
  r.tap(Button::Call);
  EXPECT_TRUE(r.sent.empty());
  EXPECT_EQ(r.display.rows()[1], "No link");
}

TEST(UiController, GreenDialsTheDefaultPeerWhenConnected) {
  Rig r;
  r.connect();
  r.tap(Button::Call);
  EXPECT_EQ(r.sent, (std::vector<std::string>{"CALL -"}));
}

TEST(UiController, GreenAnswersARingingCallAndRedDeclinesIt) {
  Rig r;
  r.connect();
  r.core("INCOMING sip:unit@10.0.0.2:5060");
  EXPECT_EQ(r.display.rows()[1], "Ringing");
  r.tap(Button::Call);
  EXPECT_EQ(r.sent.back(), "ANSWER");

  Rig d;
  d.connect();
  d.core("INCOMING sip:unit@10.0.0.2:5060");
  d.tap(Button::End);
  EXPECT_EQ(d.sent.back(), "DECLINE");
}

TEST(UiController, RedHangsUpWhileCallingAndInCall) {
  Rig r;
  r.connect();
  r.core("RINGING");
  EXPECT_EQ(r.display.rows()[1], "Calling");
  r.tap(Button::End);
  EXPECT_EQ(r.sent.back(), "HANGUP");
  r.core("ENDED finished");
  r.run(1100ms);
  r.core("INCOMING sip:x@1.2.3.4");
  r.tap(Button::Call);
  r.core("CONNECTED");
  r.run(1100ms);
  r.tap(Button::End);
  EXPECT_EQ(r.count("HANGUP"), 2);
}

TEST(UiController, RedIsIgnoredWhenIdleAndGreenWhileInCall) {
  Rig r;
  r.connect();
  r.tap(Button::End);
  EXPECT_TRUE(r.sent.empty());
  r.core("CONNECTED");
  r.run(1100ms);
  r.tap(Button::Call);
  EXPECT_TRUE(r.sent.empty());
}

TEST(UiController, PressesWithinOneSecondOfACallChangeAreIgnored) {
  Rig r;
  r.connect();
  r.core("CONNECTED");
  r.tap(Button::End);  // 80 ms after connect
  EXPECT_TRUE(r.sent.empty());
  r.run(1100ms);
  r.tap(Button::End);
  EXPECT_EQ(r.sent, (std::vector<std::string>{"HANGUP"}));
  r.core("ENDED peer hung up");
  r.tap(Button::Call);  // right after the end
  EXPECT_EQ(r.count("CALL -"), 0);
}

TEST(UiController, HoldingGreenRepeatsVolumeUpAndNeverAlsoDials) {
  Rig r;
  r.connect();
  r.hold(Button::Call, 1300ms);  // 600 ms, then every 300 ms: at 600, 900, 1200
  EXPECT_EQ(r.count("VOLUME UP"), 3);
  EXPECT_FALSE(r.saw("CALL -"));
}

TEST(UiController, HoldingRedSendsVolumeDownAndNeverHangsUp) {
  Rig r;
  r.connect();
  r.core("CONNECTED");
  r.run(1100ms);
  r.hold(Button::End, 650ms);
  EXPECT_EQ(r.count("VOLUME DOWN"), 1);
  EXPECT_FALSE(r.saw("HANGUP"));
}

TEST(UiController, ShortPressJustUnderTheHoldTimeIsAShortPress) {
  Rig r;
  r.connect();
  r.hold(Button::Call, 500ms);
  EXPECT_FALSE(r.saw("VOLUME UP"));
  EXPECT_TRUE(r.saw("CALL -"));
}

TEST(UiController, HoldsAreIgnoredInsideTheIgnoreWindow) {
  Rig r;
  r.connect();
  r.core("CONNECTED");
  r.hold(Button::Call, 900ms);
  EXPECT_TRUE(r.sent.empty());
}

TEST(UiController, VolumeEventShowsForOneSecond) {
  Rig r;
  r.connect();
  r.core("VOLUME ring 80");
  EXPECT_EQ(r.display.rows()[2], "Ring vol 80%");
  r.run(1100ms);
  EXPECT_NE(r.display.rows()[2], "Ring vol 80%");
}

TEST(UiController, CallTimerCountsFromConnected) {
  Rig r;
  r.connect();
  r.core("CONNECTED");
  r.run(65s);
  EXPECT_NE(r.display.rows()[2].find("1:05"), std::string::npos);
  EXPECT_EQ(r.display.rows()[1], "In call");
}

TEST(UiController, EndedReasonIsShownThenReturnsToReady) {
  Rig r;
  r.connect();
  r.core("CONNECTED");
  r.core("ENDED peer hung up");
  EXPECT_EQ(r.display.rows()[2], "peer hung up");
  r.run(3100ms);
  EXPECT_EQ(r.display.rows()[1], "Ready");
}

TEST(UiController, ErrorFromTheCoreIsShownBriefly) {
  Rig r;
  r.connect();
  r.core("ERROR busy");
  EXPECT_EQ(r.display.rows()[2], "busy");
  r.run(2100ms);
  EXPECT_NE(r.display.rows()[2], "busy");
}

TEST(UiController, BacklightTurnsOffAfterTheConfiguredTimeAndWakesOnPressOrIncoming) {
  Rig r;
  r.connect();
  EXPECT_TRUE(r.display.backlight());  // wake at HELLO/LINK? at least the initial wake
  r.run(11s);
  EXPECT_FALSE(r.display.backlight());
  r.input.press(Button::End);
  EXPECT_TRUE(r.display.backlight());
  r.input.release(Button::End);
  r.run(11s);
  EXPECT_FALSE(r.display.backlight());
  r.core("INCOMING sip:x@1.2.3.4");
  EXPECT_TRUE(r.display.backlight());
}

TEST(UiController, BacklightStaysOnWhenConfiguredToZero) {
  Rig r;
  config::UiConfig u;
  u.backlight = 0s;
  r.ui.setConfig(u, config::PowerConfig{});
  r.run(60s);
  EXPECT_TRUE(r.display.backlight());
}

TEST(UiController, LowBatteryWarnsThenShutsDownCleanly) {
  Rig r;
  r.connect();
  r.power.set(hal::BatteryStatus{4800, false, std::nullopt});  // 40 %
  r.run(6s);
  EXPECT_FALSE(r.ui.status().lowBattery);
  r.power.set(hal::BatteryStatus{4380, false, std::nullopt});  // 19 %
  r.run(6s);
  EXPECT_TRUE(r.ui.status().lowBattery);
  EXPECT_FALSE(r.ui.shutdownRequested());
  EXPECT_FALSE(r.saw("QUIT"));
  r.power.set(hal::BatteryStatus{4100, false, std::nullopt});  // 5 %
  r.run(6s);
  EXPECT_TRUE(r.ui.shutdownRequested());
  ASSERT_GE(r.sent.size(), 2U);
  EXPECT_EQ(r.sent[r.sent.size() - 2], "HANGUP");
  EXPECT_EQ(r.sent.back(), "QUIT");
  EXPECT_EQ(r.count("QUIT"), 1);
  r.tap(Button::Call);
  EXPECT_EQ(r.count("CALL -"), 0);
}

TEST(UiController, ChargingSuppressesTheLowBatteryPolicy) {
  Rig r;
  r.connect();
  r.power.set(hal::BatteryStatus{4000, true, std::nullopt});
  r.run(6s);
  EXPECT_FALSE(r.ui.status().lowBattery);
  EXPECT_FALSE(r.ui.shutdownRequested());
}

TEST(UiController, ClosedChannelShowsCoreLost) {
  Rig r;
  r.connect();
  r.lines.core().close();
  r.lines.pump();
  EXPECT_EQ(r.display.rows()[0], "Core lost");
  r.tap(Button::Call);
  EXPECT_EQ(r.count("CALL -"), 0);
}

TEST(UiController, NextWakeCoversTheHoldRepeat) {
  Rig r;
  r.connect();
  r.input.press(Button::Call);
  const auto w = r.ui.nextWake();
  ASSERT_TRUE(w);
  EXPECT_LE(*w - r.clock.now(), 600ms);
}

TEST(UiController, NoBatteryWiredIsNotTreatedAsAnEmptyBattery) {
  Rig r;
  r.power.set(hal::BatteryStatus{0, false, std::nullopt});  // floating ADC pin on a bare board
  r.connect();
  r.run(6s);
  EXPECT_FALSE(r.ui.status().batterySensed);
  EXPECT_FALSE(r.ui.status().lowBattery);
  EXPECT_FALSE(r.ui.shutdownRequested());
  EXPECT_NE(r.display.rows()[0].find("--%"), std::string::npos);
  EXPECT_FALSE(r.saw("QUIT"));
  EXPECT_FALSE(r.saw("HANGUP"));
  r.tap(Button::Call);  // and the buttons still work
  EXPECT_EQ(r.count("CALL -"), 1);
}

TEST(UiController, ARealLowReadingStillWarnsAndShutsDown) {
  Rig r;
  r.connect();
  r.power.set(hal::BatteryStatus{2600, false, std::nullopt});  // sensed (>= 2.5 V), and empty
  r.run(6s);
  EXPECT_TRUE(r.ui.status().batterySensed);
  EXPECT_TRUE(r.ui.shutdownRequested());
  EXPECT_TRUE(r.saw("QUIT"));
}

TEST(UiController, ReadingAppearingLaterTurnsTheBatteryOn) {
  Rig r;
  r.power.set(hal::BatteryStatus{0, false, std::nullopt});
  r.connect();
  r.run(6s);
  EXPECT_FALSE(r.ui.status().batterySensed);
  r.power.set(hal::BatteryStatus{5600, false, std::nullopt});  // a battery gets wired
  r.run(6s);
  EXPECT_TRUE(r.ui.status().batterySensed);
  EXPECT_NE(r.display.rows()[0].find("80%"), std::string::npos);
}

namespace {
void threeUnits(Rig& r) {
  r.core("PEERS kitchen=sip:kitchen@10.0.0.2:5060 garage=sip:garage@10.0.0.3:5060 office=sip:office@10.0.0.4:5060");
}
}  // namespace

TEST(UiController, OneUnitStillDialsDirectly) {
  Rig r;
  r.connect();
  r.core("PEERS kitchen=sip:kitchen@10.0.0.2:5060");
  r.tap(Button::Call);
  EXPECT_TRUE(r.saw("CALL -"));
  EXPECT_NE(r.display.rows()[0].rfind("Call who?", 0), 0u);
}

TEST(UiController, SeveralUnitsOpenThePickerInsteadOfDialing) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  EXPECT_FALSE(r.saw("CALL -"));
  EXPECT_EQ(r.count("CALL sip:kitchen@10.0.0.2:5060"), 0);
  EXPECT_EQ(r.display.rows()[0], "Call who?         1/3");
  EXPECT_EQ(r.display.rows()[1], "> kitchen");
}

TEST(UiController, HoldEndScrollsDownHoldCallScrollsUpAndWraps) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.hold(Button::End, 700ms);  // one step down (600 ms, repeat every 300 ms)
  EXPECT_EQ(r.display.rows()[1], "> garage");
  r.hold(Button::Call, 700ms);  // one step up
  EXPECT_EQ(r.display.rows()[1], "> kitchen");
  r.hold(Button::Call, 700ms);  // wraps to the last
  EXPECT_EQ(r.display.rows()[1], "> office");
  EXPECT_FALSE(r.saw("VOLUME UP"));  // the hold moved the highlight, not the volume
  EXPECT_FALSE(r.saw("VOLUME DOWN"));
}

TEST(UiController, ShortCallDialsTheHighlightedUnit) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.hold(Button::End, 700ms);
  r.tap(Button::Call);
  EXPECT_TRUE(r.saw("CALL sip:garage@10.0.0.3:5060"));
  EXPECT_NE(r.display.rows()[0].rfind("Call who?", 0), 0u);  // the picker closed
}

TEST(UiController, ShortEndClosesThePickerWithoutDialing) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.tap(Button::End);
  EXPECT_TRUE(r.sent.empty());
  EXPECT_EQ(r.display.rows()[1], "Ready");
}

TEST(UiController, PickerClosesByItselfAfterTenSeconds) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.run(9s);
  EXPECT_EQ(r.display.rows()[0], "Call who?         1/3");
  r.run(2s);
  EXPECT_EQ(r.display.rows()[1], "Ready");
  EXPECT_TRUE(r.sent.empty());
}

TEST(UiController, ScrollingKeepsThePickerOpen) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.run(8s);
  r.hold(Button::End, 700ms);
  r.run(8s);  // 16 s after opening, but only 8 s after the last scroll
  EXPECT_EQ(r.display.rows()[1], "> garage");
}

TEST(UiController, IncomingCallClosesThePicker) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.core("INCOMING sip:office@10.0.0.4:5060");
  EXPECT_EQ(r.display.rows()[1], "Ringing");
  r.tap(Button::Call);
  EXPECT_TRUE(r.saw("ANSWER"));
  EXPECT_EQ(r.count("CALL sip:kitchen@10.0.0.2:5060"), 0);
}

TEST(UiController, ListChangingUnderThePickerKeepsTheHighlightOnTheSameUnit) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.hold(Button::End, 700ms);  // garage
  r.core("PEERS garage=sip:garage@10.0.0.3:5060 office=sip:office@10.0.0.4:5060");  // kitchen left
  EXPECT_EQ(r.display.rows()[1], "> garage");
  EXPECT_EQ(r.display.rows()[0], "Call who?         1/2");
  r.core("PEERS");  // everybody left
  EXPECT_EQ(r.display.rows()[1], "Ready");
}

TEST(UiController, LosingTheLinkClosesThePicker) {
  Rig r;
  r.connect();
  threeUnits(r);
  r.tap(Button::Call);
  r.core("LINK searching 0");
  EXPECT_EQ(r.display.rows()[1], "No link");
}
