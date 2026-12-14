// ---------------------------------------------------------------------------
// File:        ui/ui_controller.h
// Created:     2026-12-14
// Description: UI module: turns the two buttons into protocol commands
//              (short press = call/answer/hangup/decline, hold = volume,
//              600 ms then repeat every 300 ms), tracks the core's events,
//              draws the status screen, manages the backlight, reads the
//              battery and applies the low-battery policy (warn, then
//              HANGUP + QUIT). With more than one unit on the network a
//              short CALL opens a picker (hold CALL = up, hold END = down,
//              short CALL dials the highlighted unit, short END or 10 s
//              closes it). Talks to the core only through LineChannel.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "config/config.h"
#include "control/line_protocol.h"
#include "hal/clock.h"
#include "hal/line_channel.h"
#include "hal/power.h"
#include "hal/ui.h"
#include "ui/status_model.h"

namespace phone::ui {

constexpr int kSupportedProtocolVersion = 1;

class UiController {
 public:
  UiController(hal::LineChannel& channel, hal::Input& input, hal::Display& display, const hal::Power& power,
               const hal::Clock& clock, config::UiConfig ui, config::PowerConfig powerCfg);

  void setConfig(const config::UiConfig& ui, const config::PowerConfig& powerCfg);
  void tick();
  std::optional<hal::Clock::TimePoint> nextWake() const;

  const StatusInput& status() const noexcept { return status_; }
  bool shutdownRequested() const noexcept { return status_.shuttingDown; }

 private:
  using Time = hal::Clock::TimePoint;
  using Ms = std::chrono::milliseconds;

  struct Key {
    bool down{false};
    bool held{false};     // the hold gesture fired: the release is not a short press
    bool ignored{false};  // pressed inside the ignore window or before the core was ready
    Time pressedAt{};
    Time nextRepeat{};
  };

  void onLine(const std::string& line);
  void onClosed();
  void onButton(const hal::ButtonEvent& e);
  void shortPress(hal::Button b);
  void holdStep(hal::Button b);
  bool ready() const;
  bool inIgnoreWindow() const;
  void markCallChange();
  void openPicker();
  void closePicker();
  void movePicker(bool down);
  void wake();
  void refreshBattery();
  void refreshTimers();
  void redraw();
  Key& key(hal::Button b) { return b == hal::Button::Call ? call_ : end_; }

  hal::LineChannel& channel_;
  hal::Display& display_;
  const hal::Power& power_;
  const hal::Clock& clock_;
  config::UiConfig ui_;
  config::PowerConfig powerCfg_;

  StatusInput status_;
  Key call_, end_;
  std::optional<Time> lastCallChange_;
  std::optional<Time> connectedAt_;
  std::optional<Time> endedUntil_;
  std::optional<Time> volumeUntil_;
  std::optional<Time> errorUntil_;
  std::optional<Time> backlightOffAt_;
  Time nextBattery_{};
  bool backlightOn_{false};
  std::vector<std::string> shown_;
  std::vector<control::PeerChoice> choices_;  // the core's PEERS list
  std::optional<Time> pickUntil_;             // engaged while the picker is open
};

}  // namespace phone::ui
