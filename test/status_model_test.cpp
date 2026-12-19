#include <gtest/gtest.h>

#include "ui/status_model.h"

using namespace phone;
using namespace phone::ui;

namespace {
StatusInput up() {
  StatusInput s;
  s.coreUp = true;
  return s;
}
}  // namespace

TEST(StatusModel, RowsAreAlwaysThreeAndFitTheScreen) {
  StatusInput s = up();
  s.link = control::LinkState::Connected;
  s.phase = CallPhase::InCall;
  s.peer = "sip:a-very-long-user-name@a-very-long-host-name.local:5060";
  s.callSeconds = 125;
  s.batteryPct = 100;
  s.charging = true;
  s.lowBattery = true;
  const auto rows = renderStatus(s);
  ASSERT_EQ(rows.size(), 3U);
  for (const auto& r : rows) EXPECT_LE(r.size(), kScreenCols);
}

TEST(StatusModel, StartupLostAndUpdateScreens) {
  EXPECT_EQ(renderStatus(StatusInput{})[0], "Starting...");
  StatusInput lost = up();
  lost.coreLost = true;
  EXPECT_EQ(renderStatus(lost)[0], "Core lost");
  StatusInput old = up();
  old.updateNeeded = true;
  EXPECT_EQ(renderStatus(old)[0], "Update firmware");
}

TEST(StatusModel, IdleReflectsTheLink) {
  StatusInput s = up();
  auto rows = renderStatus(s);
  EXPECT_EQ(rows[0].substr(0, 9), "Searching");
  EXPECT_EQ(rows[1], "No link");
  s.link = control::LinkState::Leader;
  rows = renderStatus(s);
  EXPECT_EQ(rows[0].substr(0, 16), "Leader (waiting)");
  EXPECT_EQ(rows[1], "No link");
  s.link = control::LinkState::Connected;
  s.peers = 1;
  rows = renderStatus(s);
  EXPECT_EQ(rows[0].substr(0, 9), "Connected");
  EXPECT_EQ(rows[1], "Ready");
  EXPECT_EQ(rows[2], "Press CALL");
}

TEST(StatusModel, CallPhases) {
  StatusInput s = up();
  s.link = control::LinkState::Connected;
  s.peer = "sip:unit@10.0.0.2:5060";
  s.phase = CallPhase::Calling;
  auto rows = renderStatus(s);
  EXPECT_EQ(rows[1], "Calling");
  EXPECT_EQ(rows[2], "unit");  // the name, not the whole address
  s.phase = CallPhase::Ringing;
  EXPECT_EQ(renderStatus(s)[1], "Ringing");
  s.phase = CallPhase::InCall;
  s.callSeconds = 65;
  rows = renderStatus(s);
  EXPECT_EQ(rows[1], "In call");
  EXPECT_NE(rows[2].find("1:05"), std::string::npos);
}

TEST(StatusModel, EndedNoticeVolumeAndErrorOverrideTheBottomRow) {
  StatusInput s = up();
  s.link = control::LinkState::Connected;
  s.endedText = "peer hung up";
  auto rows = renderStatus(s);
  EXPECT_EQ(rows[1], "Ended");
  EXPECT_EQ(rows[2], "peer hung up");
  s.volumeNotice = true;
  s.volumeMode = media::VolumeMode::Call;
  s.volumePct = 40;
  EXPECT_EQ(renderStatus(s)[2], "Call vol 40%");
  s.volumeNotice = false;
  s.errorText = "busy";
  EXPECT_EQ(renderStatus(s)[2], "busy");
}

TEST(StatusModel, BatteryShownWithChargingAndLowMarks) {
  StatusInput s = up();
  s.batteryPct = 15;
  s.lowBattery = true;
  EXPECT_EQ(renderStatus(s)[0].substr(renderStatus(s)[0].size() - 4), "15%!");
  s.lowBattery = false;
  s.charging = true;
  EXPECT_NE(renderStatus(s)[0].find("+15%"), std::string::npos);
  s.shuttingDown = true;
  EXPECT_EQ(renderStatus(s)[1], "Shutting down");
}

TEST(StatusModel, BatteryPercentFromVoltageIsCoarseAndClamped) {
  hal::BatteryStatus b;
  b.millivolts = 6200;
  EXPECT_EQ(batteryPercent(b), 100);
  b.millivolts = 5000;
  EXPECT_EQ(batteryPercent(b), 50);
  b.millivolts = 3000;
  EXPECT_EQ(batteryPercent(b), 0);
  b.percent = 140;
  EXPECT_EQ(batteryPercent(b), 100);
  b.percent = 33;
  EXPECT_EQ(batteryPercent(b), 33);
}

TEST(StatusModel, LiionCurveRunsFrom3300To4200mV) {
  hal::BatteryStatus b;
  constexpr auto kLiion = config::PowerSource::Liion;
  b.millivolts = 4300;
  EXPECT_EQ(batteryPercent(b, kLiion), 100);
  b.millivolts = 3750;
  EXPECT_EQ(batteryPercent(b, kLiion), 50);
  b.millivolts = 3300;
  EXPECT_EQ(batteryPercent(b, kLiion), 0);
  b.millivolts = 3000;
  EXPECT_EQ(batteryPercent(b, kLiion), 0);
  // The same voltage reads very differently per source: a Li-ion cell at 3.9 V is mostly full, an AA pack is empty.
  b.millivolts = 3900;
  EXPECT_EQ(batteryPercent(b, kLiion), 66);
  EXPECT_EQ(batteryPercent(b), 0);
}

TEST(StatusModel, PeerIsShownByNameWithoutSchemeParametersOrDefaultPort) {
  StatusInput s = up();
  s.link = control::LinkState::Connected;
  s.phase = CallPhase::Ringing;
  auto show = [&](const char* uri) {
    s.peer = uri;
    return renderStatus(s)[2];
  };
  EXPECT_EQ(show("sip:kitchen@10.0.0.2:5060"), "kitchen");
  EXPECT_EQ(show("sip:phone-a1b2c3@10.0.0.2"), "phone-a1b2c3");
  EXPECT_EQ(show("sip:kitchen@10.0.0.2;transport=udp"), "kitchen");
  EXPECT_EQ(show("sip:10.0.0.2:5060"), "10.0.0.2");           // no user: the host, default port dropped
  EXPECT_EQ(show("sip:10.0.0.2:5070"), "10.0.0.2:5070");      // a non-default port is kept
  EXPECT_EQ(show("sip:@10.0.0.2"), "10.0.0.2");               // empty user
  EXPECT_EQ(show(""), "");
}

TEST(StatusModel, PickerShowsTheHighlightedUnitAndTheNextOne) {
  StatusInput s = up();
  s.link = control::LinkState::Connected;
  s.picking = true;
  s.pickLabels = {"kitchen", "garage", "office"};
  s.pickIndex = 0;
  auto rows = renderStatus(s);
  ASSERT_EQ(rows.size(), 3u);
  EXPECT_EQ(rows[0], "Call who?         1/3");
  EXPECT_EQ(rows[1], "> kitchen");
  EXPECT_EQ(rows[2], "  garage");
  s.pickIndex = 2;
  rows = renderStatus(s);
  EXPECT_EQ(rows[1], "> office");
  EXPECT_EQ(rows[2], "CALL go    END back");
}

TEST(StatusModel, PickerLabelsAreCutToTheScreen) {
  StatusInput s = up();
  s.picking = true;
  s.pickLabels = {"a-very-long-unit-name-indeed", "x"};
  const auto rows = renderStatus(s);
  for (const auto& r : rows) EXPECT_LE(r.size(), kScreenCols);
  EXPECT_EQ(rows[1].size(), kScreenCols);
}
