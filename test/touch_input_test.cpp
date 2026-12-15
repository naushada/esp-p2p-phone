#include <gtest/gtest.h>

#include <vector>

#include "ui/touch_input.h"

using namespace phone;
using namespace phone::ui;

namespace {
constexpr int kH = 240;
struct Rig {
  TouchInput touch{nullptr};
  std::vector<hal::ButtonEvent> ev;
  Rig() { touch.setHandler([this](const hal::ButtonEvent& e) { ev.push_back(e); }); }
  void down(int y, int n = TouchInput::kPressSamples) {
    for (int i = 0; i < n; ++i) touch.feed(ScreenPoint{100, y}, kH);
  }
  void up(int n = TouchInput::kReleaseSamples) {
    for (int i = 0; i < n; ++i) touch.feed(std::nullopt, kH);
  }
};
}  // namespace

TEST(TouchInput, TapInTheTopHalfIsTheCallButton) {
  Rig r;
  r.down(40);
  r.up();
  ASSERT_EQ(r.ev.size(), 2U);
  EXPECT_EQ(r.ev[0].button, hal::Button::Call);
  EXPECT_EQ(r.ev[0].edge, hal::ButtonEdge::Pressed);
  EXPECT_EQ(r.ev[1].button, hal::Button::Call);
  EXPECT_EQ(r.ev[1].edge, hal::ButtonEdge::Released);
}

TEST(TouchInput, TapInTheBottomHalfIsTheEndButtonAndTheMiddleSplitsAtHalf) {
  Rig r;
  r.down(200);
  r.up();
  EXPECT_EQ(r.ev[0].button, hal::Button::End);
  r.ev.clear();
  r.down(119);
  r.up();
  EXPECT_EQ(r.ev[0].button, hal::Button::Call);
  r.ev.clear();
  r.down(120);
  r.up();
  EXPECT_EQ(r.ev[0].button, hal::Button::End);
}

TEST(TouchInput, OneStraySampleIsNotATouchAndOneMissingSampleDoesNotRelease) {
  Rig r;
  r.down(40, 1);
  r.up(1);
  r.down(40, 1);
  EXPECT_TRUE(r.ev.empty()) << "flicker never reaches the press threshold";
  r.down(40);
  ASSERT_EQ(r.ev.size(), 1U);
  r.up(TouchInput::kReleaseSamples - 1);
  r.down(40, 1);  // the layer flickered
  r.up(TouchInput::kReleaseSamples - 1);
  EXPECT_EQ(r.ev.size(), 1U) << "still held";
  r.up(1);
  EXPECT_EQ(r.ev.size(), 2U);
}

TEST(TouchInput, HoldingThenDraggingIntoTheOtherHalfKeepsTheSameButton) {
  Rig r;
  r.down(40);
  r.down(200, 10);
  r.up();
  ASSERT_EQ(r.ev.size(), 2U);
  EXPECT_EQ(r.ev[1].button, hal::Button::Call);
  EXPECT_EQ(r.ev[1].edge, hal::ButtonEdge::Released);
}

TEST(TouchInput, NoTouchAndNoHandlerAreHarmless) {
  Rig r;
  r.up(10);
  EXPECT_TRUE(r.ev.empty());
  TouchInput bare(nullptr);
  bare.feed(ScreenPoint{1, 1}, kH);
  bare.feed(ScreenPoint{1, 1}, kH);
  bare.feed(std::nullopt, kH);
}

TEST(TouchInput, PhysicalButtonsPassThroughToTheSameHandler) {
  struct Buttons final : hal::Input {
    Handler h;
    void setHandler(Handler x) override { h = std::move(x); }
  } buttons;
  TouchInput t(&buttons);
  std::vector<hal::ButtonEvent> ev;
  t.setHandler([&](const hal::ButtonEvent& e) { ev.push_back(e); });
  ASSERT_TRUE(buttons.h);
  buttons.h({hal::Button::End, hal::ButtonEdge::Pressed});
  ASSERT_EQ(ev.size(), 1U);
  EXPECT_EQ(ev[0].button, hal::Button::End);
}

TEST(TouchMap, DefaultCalibrationSpansTheScreenAndClamps) {
  TouchCalibration c;
  EXPECT_EQ(mapTouch(200, 200, c, 320, 240).x, 0);
  EXPECT_EQ(mapTouch(3900, 3900, c, 320, 240).x, 319);
  EXPECT_EQ(mapTouch(3900, 3900, c, 320, 240).y, 239);
  EXPECT_EQ(mapTouch(0, 5000, c, 320, 240).x, 0) << "out of range is clamped";
  EXPECT_EQ(mapTouch(0, 5000, c, 320, 240).y, 239);
  const auto mid = mapTouch(2050, 2050, c, 320, 240);
  EXPECT_NEAR(mid.x, 160, 2);
  EXPECT_NEAR(mid.y, 120, 2);
}

TEST(TouchMap, SwapAndInvertFollowTheCalibration) {
  TouchCalibration c;
  c.swapXy = true;
  EXPECT_EQ(mapTouch(3900, 200, c, 320, 240).x, 0) << "raw Y now drives x";
  EXPECT_EQ(mapTouch(3900, 200, c, 320, 240).y, 239) << "raw X now drives y";
  c = TouchCalibration{};
  c.invertX = true;
  c.invertY = true;
  EXPECT_EQ(mapTouch(200, 200, c, 320, 240).x, 319);
  EXPECT_EQ(mapTouch(200, 200, c, 320, 240).y, 239);
}

TEST(TouchPressure, UntouchedReadsAboutZeroAndAPressIsAboveTheThreshold) {
  EXPECT_FALSE(isTouched(0, 4095)) << "nothing on the layer";
  EXPECT_FALSE(isTouched(30, 4060));
  EXPECT_TRUE(isTouched(600, 3000)) << "firm press: 600 + 1095";
  EXPECT_TRUE(isTouched(300, 3900)) << "light press: 300 + 195 = 495";
  EXPECT_EQ(touchPressure(0, 4095), 0);
  EXPECT_EQ(touchPressure(100, 4000), 195);
}

TEST(TouchPressure, ADeadDataLineIsNeverATouch) {
  EXPECT_FALSE(isTouched(0, 0)) << "all zeros: nothing came back";
  EXPECT_FALSE(isTouched(4095, 0));
  EXPECT_FALSE(plausiblePosition(0, 0));
  EXPECT_FALSE(plausiblePosition(4095, 4095));
  EXPECT_FALSE(plausiblePosition(0, 2000));
  EXPECT_TRUE(plausiblePosition(1500, 2500));
}

TEST(TouchMap, DegenerateCalibrationDoesNotCrash) {
  TouchCalibration c;
  c.rawXMax = c.rawXMin;
  EXPECT_EQ(mapTouch(1000, 1000, c, 320, 240).x, 0);
}
