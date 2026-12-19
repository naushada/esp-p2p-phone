// ---------------------------------------------------------------------------
// File:        ui/status_model.h
// Created:     2026-12-14
// Description: Pure function from the UI's view of the world (link, call
//              phase, battery, transient notices) to three fixed-width screen
//              rows, so the screen is tested without a display. Also converts
//              a battery reading to a coarse percent.
// ---------------------------------------------------------------------------
#pragma once
#include <string>
#include <vector>

#include "config/config.h"
#include "control/line_protocol.h"
#include "hal/power.h"
#include "media/volume.h"

namespace phone::ui {

enum class CallPhase { Idle, Calling, Ringing, InCall };

constexpr std::size_t kScreenCols = 21;  // 128 px wide, 6 px font

// A pack reading below this means no battery is wired (a floating or unwired ADC pin reads near 0 mV, and
// a 4xAA pack is flat long before 2.5 V): the unit is on USB or the sensor is missing, not dying.
constexpr int kNoBatteryBelowMv = 2500;

struct StatusInput {
  bool coreUp{false};          // HELLO received
  bool coreLost{false};        // channel closed
  bool updateNeeded{false};    // core speaks a newer protocol than this UI
  control::LinkState link{control::LinkState::Searching};
  int peers{0};
  CallPhase phase{CallPhase::Idle};
  std::string peer;            // Ringing/Calling/InCall: who
  int callSeconds{0};
  std::string endedText;       // non-empty: show "Ended: <text>"
  bool volumeNotice{false};
  media::VolumeMode volumeMode{media::VolumeMode::Ring};
  int volumePct{0};
  bool batterySensed{true};    // false: no battery wired (on USB), so no percent and no low-battery policy
  int batteryPct{100};
  bool charging{false};
  bool lowBattery{false};
  bool shuttingDown{false};
  std::string errorText;       // transient ERROR from the core
  bool picking{false};         // the "who to call" list is open (more than one unit on the network)
  std::vector<std::string> pickLabels;
  std::size_t pickIndex{0};
};

std::vector<std::string> renderStatus(const StatusInput& in);

// 4xAA behind a buck regulator: coarse estimate, 6.0 V full to 4.0 V empty (to be measured in Phase 10).
// Maps a pack voltage to a percent. A 4xAA pack runs 4.0 V (0 %) to 6.0 V (100 %); a 1S Li-ion cell 3.3 V to 4.2 V. The
// Li-ion curve is a first guess, to be replaced by a measured discharge curve (HARDWARE.md, power option B).
int batteryPercent(const hal::BatteryStatus& status, config::PowerSource source = config::PowerSource::Aa);

}  // namespace phone::ui
