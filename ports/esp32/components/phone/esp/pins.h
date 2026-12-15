// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/pins.h
// Created:     2026-12-14
// Description: GPIO map for the ESP32-WROOM-32 build (docs/HARDWARE.md, "Proposed
//              pin map"). Avoids flash pins (6-11) and strapping pins; battery on
//              ADC1 because ADC2 is unusable while Wi-Fi is on. Change here only.
// ---------------------------------------------------------------------------
#pragma once

namespace phone::esp {

constexpr int kMicBclk = 26, kMicWs = 25, kMicDin = 33;       // I2S0 RX (INMP441)
constexpr int kAmpBclk = 27, kAmpLrc = 14, kAmpDout = 13;     // I2S1 TX (MAX98357A)
constexpr int kLcdSclk = 18, kLcdMosi = 23, kLcdCs = 5, kLcdDc = 21, kLcdRst = 19, kLcdBacklight = 22;
constexpr int kTouchCs = 17, kTouchDo = 35;                    // XPT2046 on the LCD module; clock and data shared with the LCD (T_IRQ is not used)
constexpr int kButtonCall = 4, kButtonEnd = 16;               // active low, internal pull-up
constexpr int kBatteryAdc = 34;                               // ADC1, 120k/100k divider
constexpr int kBatteryDividerNum = 220, kBatteryDividerDen = 100;  // pack mV = pin mV * 2.2

}  // namespace phone::esp
