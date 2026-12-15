// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/text_screen.h
// Created:     2026-12-15
// Description: Panel-independent text renderer: draws up to three status rows with the 5x7
//              font at 2x, white on black, into one-row RGB565 bands pushed through a Panel.
//              Row positions and the characters per row come from PanelInfo, so the same code
//              serves 240x240 and 240x320. Longer text is cut, never wrapped.
// ---------------------------------------------------------------------------
#pragma once
#include <array>
#include <string>
#include <vector>

#include "panel.h"

namespace phone::esp {

class TextScreen {
 public:
  static constexpr int kScale = 2;
  static constexpr int kCell = 11;                // 5 columns * 2 + 1 gap
  static constexpr int kBandHeight = 8 * kScale;  // 7 font rows + 1 gap
  static constexpr int kMaxRows = 3;
  static constexpr std::uint16_t kFg = 0xFFFF;
  static constexpr std::uint16_t kBg = 0x0000;

  explicit TextScreen(Panel& panel) : panel_(panel) {}
  void clear();
  void show(const std::vector<std::string>& rows);

  // Layout, derived from the panel height (240 gives the original 40 / 70).
  static int top(const PanelInfo& i) { return i.height / 6; }
  static int rowPitch(const PanelInfo& i) { return i.height * 7 / 24; }
  static int charsPerRow(const PanelInfo& i) { return i.width / kCell; }

 private:
  Panel& panel_;
  std::vector<std::uint16_t> band_;
};

}  // namespace phone::esp
