#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "ports/esp32/components/phone/esp/text_screen.h"

using namespace phone::esp;

namespace {
struct FakePanel final : Panel {
  struct Call { int x, y, w, h; std::vector<std::uint16_t> px; };
  PanelInfo pi;
  std::vector<Call> calls;
  explicit FakePanel(PanelInfo i) : pi(i) {}
  bool init() override { return true; }
  PanelInfo info() const override { return pi; }
  bool drawBand(int x, int y, int w, int h, const std::uint16_t* p) override {
    calls.push_back({x, y, w, h, std::vector<std::uint16_t>(p, p + static_cast<std::size_t>(w) * h)});
    return true;
  }
  static int lit(const Call& c) {
    int n = 0;
    for (auto v : c.px) n += v == TextScreen::kFg ? 1 : 0;
    return n;
  }
  static bool litAt(const Call& c, int x, int y) { return c.px[static_cast<std::size_t>(y * c.w + x)] == TextScreen::kFg; }
};

const PanelInfo k240x240{240, 240, true, false, false, false};
const PanelInfo k240x320{240, 320, false, false, false, false};
const PanelInfo k320x240{320, 240, false, false, false, false};
}  // namespace

TEST(TextScreen, TheSt7789LayoutIsTheOriginalOne) {
  EXPECT_EQ(TextScreen::top(k240x240), 40);
  EXPECT_EQ(TextScreen::rowPitch(k240x240), 70);
  EXPECT_EQ(TextScreen::charsPerRow(k240x240), 21);
  FakePanel p(k240x240);
  TextScreen s(p);
  s.show({"a", "b", "c"});
  ASSERT_EQ(p.calls.size(), 3U);
  EXPECT_EQ(p.calls[0].y, 40);
  EXPECT_EQ(p.calls[1].y, 110);
  EXPECT_EQ(p.calls[2].y, 180);
  for (const auto& c : p.calls) {
    EXPECT_EQ(c.x, 0);
    EXPECT_EQ(c.w, 240);
    EXPECT_EQ(c.h, 16);
  }
}

TEST(TextScreen, TheIli9341LayoutFitsTheTallerPanel) {
  EXPECT_EQ(TextScreen::charsPerRow(k240x320), 21);
  FakePanel p(k240x320);
  TextScreen s(p);
  s.show({"one", "two", "three"});
  ASSERT_EQ(p.calls.size(), 3U);
  EXPECT_EQ(p.calls[0].y, 53);
  EXPECT_EQ(p.calls[1].y, 146);
  EXPECT_EQ(p.calls[2].y, 239);
  for (const auto& c : p.calls) EXPECT_LE(c.y + c.h, 320);
}

TEST(TextScreen, TheLandscapeIli9341FillsItsWholeWidthAndStaysInsideItsHeight) {
  EXPECT_EQ(TextScreen::top(k320x240), 40);
  EXPECT_EQ(TextScreen::rowPitch(k320x240), 70);
  EXPECT_EQ(TextScreen::charsPerRow(k320x240), 29);
  FakePanel p(k320x240);
  TextScreen s(p);
  s.clear();
  int cleared = 0;
  for (const auto& c : p.calls) {
    EXPECT_EQ(c.w, 320) << "every band spans the full width, no stale strip is left";
    cleared += c.h;
  }
  EXPECT_EQ(cleared, 240);
  p.calls.clear();
  s.show({"Leader (waiting)  --%", "No link"});
  ASSERT_EQ(p.calls.size(), 2U);
  EXPECT_EQ(p.calls[0].y, 40);
  EXPECT_EQ(p.calls[1].y, 110);
}

TEST(TextScreen, NothingIsDrawnPastTheEdgesOnEitherPanel) {
  for (const PanelInfo& info : {k240x240, k240x320, k320x240}) {
    FakePanel p(info);
    TextScreen s(p);
    s.clear();
    s.show({std::string(60, 'W'), std::string(60, 'W'), std::string(60, 'W'), "fourth row is ignored"});
    EXPECT_GE(p.calls.size(), 3U);
    for (const auto& c : p.calls) {
      EXPECT_GE(c.x, 0);
      EXPECT_GE(c.y, 0);
      EXPECT_LE(c.x + c.w, info.width);
      EXPECT_LE(c.y + c.h, info.height);
    }
  }
}

TEST(TextScreen, LongTextIsCutAtTheLastWholeCharacterNotWrapped) {
  FakePanel p(k240x240);
  TextScreen s(p);
  s.show({std::string(40, 'W')});
  ASSERT_EQ(p.calls.size(), 1U);  // no second line
  const auto& band = p.calls[0];
  bool lastCell = false;
  for (int y = 0; y < 16; ++y)
    for (int x = 21 * TextScreen::kCell - 1; x < 240; ++x) lastCell = lastCell || FakePanel::litAt(band, x, y);
  EXPECT_FALSE(lastCell) << "pixels beyond the 21st character";
  bool inside = false;
  for (int y = 0; y < 16; ++y)
    for (int x = 20 * TextScreen::kCell; x < 21 * TextScreen::kCell; ++x) inside = inside || FakePanel::litAt(band, x, y);
  EXPECT_TRUE(inside) << "the 21st character is drawn";
}

TEST(TextScreen, TheSameTextGivesTheSameBandOnBothPanels) {
  FakePanel a(k240x240), b(k240x320);
  TextScreen sa(a), sb(b);
  sa.show({"Calling phone-58732c"});
  sb.show({"Calling phone-58732c"});
  ASSERT_EQ(a.calls.size(), 1U);
  ASSERT_EQ(b.calls.size(), 1U);
  EXPECT_EQ(a.calls[0].px, b.calls[0].px);
  EXPECT_GT(FakePanel::lit(a.calls[0]), 50);
}

TEST(TextScreen, AGlyphIsDrawnWithTheFiveBySevenFontAtTwiceTheSize) {
  FakePanel p(k240x240);
  TextScreen s(p);
  s.show({"I"});
  const auto& c = p.calls[0];
  // 'I' = 00 41 7F 41 00: the middle column is lit on all 7 rows, doubled to 14 px
  for (int y = 0; y < 14; ++y) {
    EXPECT_TRUE(FakePanel::litAt(c, 2 * 2, y));
    EXPECT_TRUE(FakePanel::litAt(c, 2 * 2 + 1, y));
  }
  EXPECT_FALSE(FakePanel::litAt(c, 0, 0));
  EXPECT_FALSE(FakePanel::litAt(c, 2 * 2, 14)) << "the gap row stays dark";
}

TEST(TextScreen, UnprintableBytesAreSkippedAndEmptyRowsClearTheirBand) {
  FakePanel p(k240x240);
  TextScreen s(p);
  s.show({std::string("\x01\x7f\xc3", 3), ""});
  ASSERT_EQ(p.calls.size(), 2U);
  EXPECT_EQ(FakePanel::lit(p.calls[0]), 0);
  EXPECT_EQ(FakePanel::lit(p.calls[1]), 0);
}

TEST(TextScreen, ClearPaintsTheWholePanelBlack) {
  for (const PanelInfo& info : {k240x240, k240x320, k320x240}) {
    FakePanel p(info);
    TextScreen s(p);
    s.clear();
    int rows = 0;
    for (const auto& c : p.calls) {
      EXPECT_EQ(FakePanel::lit(c), 0);
      rows += c.h;
    }
    EXPECT_EQ(rows, info.height);
  }
}
