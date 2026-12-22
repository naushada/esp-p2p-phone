// ---------------------------------------------------------------------------
// File:        ports/esp32/components/phone/esp/pins.h
// Created:     2026-12-14
// Description: GPIO maps for the ESP32-WROOM-32 build. Two wirings, chosen with
//              CONFIG_P2P_BOARD_*: the breadboard (docs/HARDWARE.md, "Proposed
//              pin map") and the dual carrier rev C with a classic 30-pin DevKit
//              (hardware/carrier-dual/design.py, C1_NETS and C2_NETS). Both avoid
//              the flash pins (6-11); battery on ADC1 because ADC2 is unusable
//              while Wi-Fi is on. Change here only.
// ---------------------------------------------------------------------------
#pragma once
#include "sdkconfig.h"

namespace phone::esp {

#if defined(CONFIG_P2P_BOARD_CARRIER_C)
// The microphone and the amplifier share one bit clock and one word select: one
// full-duplex I2S port. GPIO36 (VP) and GPIO35 are input-only.
constexpr bool kAudioSharedClock = true;
constexpr int kMicBclk = 25, kMicWs = 26, kMicDin = 36;
constexpr int kAmpBclk = 25, kAmpLrc = 26, kAmpDout = 27;
constexpr int kLcdSclk = 18, kLcdMosi = 23, kLcdCs = 5, kLcdDc = 22, kLcdRst = 21, kLcdBacklight = 14;
constexpr int kTouchCs = 13, kTouchDo = 35;
constexpr int kButtonCall = 32, kButtonEnd = 33;              // active low, internal pull-up
#else
constexpr bool kAudioSharedClock = false;
constexpr int kMicBclk = 26, kMicWs = 25, kMicDin = 33;       // I2S0 RX (INMP441)
constexpr int kAmpBclk = 27, kAmpLrc = 14, kAmpDout = 13;     // I2S1 TX (MAX98357A)
constexpr int kLcdSclk = 18, kLcdMosi = 23, kLcdCs = 5, kLcdDc = 21, kLcdRst = 19, kLcdBacklight = 22;
constexpr int kTouchCs = 17, kTouchDo = 35;                    // XPT2046 on the LCD module; clock and data shared with the LCD (T_IRQ is not used)
constexpr int kButtonCall = 4, kButtonEnd = 16;               // active low, internal pull-up
#endif
constexpr int kBatteryAdc = 34;                               // ADC1, 120k/100k divider
constexpr int kBatteryDividerNum = 220, kBatteryDividerDen = 100;  // pack mV = pin mV * 2.2

}  // namespace phone::esp
