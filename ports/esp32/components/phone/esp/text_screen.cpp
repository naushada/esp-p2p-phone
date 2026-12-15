#include "text_screen.h"

#include <algorithm>

#include "font5x7.h"

namespace phone::esp {

void TextScreen::clear() {
  const PanelInfo i = panel_.info();
  band_.assign(static_cast<std::size_t>(i.width) * 8, kBg);
  for (int y = 0; y < i.height; y += 8) panel_.drawBand(0, y, i.width, y + 8 <= i.height ? 8 : i.height - y, band_.data());
}

void TextScreen::show(const std::vector<std::string>& rows) {
  const PanelInfo i = panel_.info();
  band_.assign(static_cast<std::size_t>(i.width) * kBandHeight, kBg);
  for (std::size_t r = 0; r < rows.size() && r < static_cast<std::size_t>(kMaxRows); ++r) {
    std::fill(band_.begin(), band_.end(), kBg);
    const std::string& text = rows[r];
    const int chars = charsPerRow(i);
    for (int c = 0; c < chars && static_cast<std::size_t>(c) < text.size(); ++c) {
      const char ch = text[static_cast<std::size_t>(c)];
      if (ch < 0x20 || ch > 0x7E) continue;
      const auto* glyph = kFont5x7[ch - 0x20];
      for (int col = 0; col < 5; ++col) {
        for (int row = 0; row < 7; ++row) {
          if (!(glyph[col] & (1 << row))) continue;
          for (int dy = 0; dy < kScale; ++dy) {
            for (int dx = 0; dx < kScale; ++dx) {
              band_[static_cast<std::size_t>((row * kScale + dy) * i.width + c * kCell + col * kScale + dx)] = kFg;
            }
          }
        }
      }
    }
    const int y0 = top(i) + static_cast<int>(r) * rowPitch(i);
    if (y0 + kBandHeight <= i.height) panel_.drawBand(0, y0, i.width, kBandHeight, band_.data());
  }
}

}  // namespace phone::esp
