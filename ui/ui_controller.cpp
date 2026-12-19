#include "ui/ui_controller.h"

#include <algorithm>

#include "control/line_protocol.h"

namespace phone::ui {

namespace {
constexpr std::chrono::milliseconds kEndedShown{3000};
constexpr std::chrono::milliseconds kVolumeShown{1000};
constexpr std::chrono::milliseconds kErrorShown{2000};
constexpr std::chrono::seconds kBatteryPoll{5};
constexpr std::chrono::seconds kPickerShown{10};
}  // namespace

UiController::UiController(hal::LineChannel& channel, hal::Input& input, hal::Display& display,
                           const hal::Power& power, const hal::Clock& clock, config::UiConfig ui,
                           config::PowerConfig powerCfg)
    : channel_(channel), display_(display), power_(power), clock_(clock), ui_(ui), powerCfg_(powerCfg) {
  channel_.setHandler([this](const std::string& l) { onLine(l); });
  channel_.setClosedHandler([this] { onClosed(); });
  input.setHandler([this](const hal::ButtonEvent& e) { onButton(e); });
  nextBattery_ = clock_.now();
  wake();
  refreshBattery();
  redraw();
}

void UiController::setConfig(const config::UiConfig& ui, const config::PowerConfig& powerCfg) {
  ui_ = ui;
  powerCfg_ = powerCfg;
  wake();
}

bool UiController::ready() const {
  return status_.coreUp && !status_.coreLost && !status_.updateNeeded && !status_.shuttingDown;
}

bool UiController::inIgnoreWindow() const {
  return lastCallChange_ && clock_.now() - *lastCallChange_ < ui_.pressIgnore;
}

void UiController::markCallChange() { lastCallChange_ = clock_.now(); }

void UiController::openPicker() {
  status_.picking = true;
  status_.pickIndex = 0;
  status_.pickLabels.clear();
  for (const auto& c : choices_) status_.pickLabels.push_back(c.label);
  pickUntil_ = clock_.now() + kPickerShown;
}

void UiController::closePicker() {
  status_.picking = false;
  status_.pickLabels.clear();
  pickUntil_.reset();
}

void UiController::movePicker(bool down) {
  const auto n = choices_.size();
  if (n == 0) return;
  status_.pickIndex = down ? (status_.pickIndex + 1) % n : (status_.pickIndex + n - 1) % n;
  pickUntil_ = clock_.now() + kPickerShown;
}

void UiController::wake() {
  backlightOn_ = true;
  display_.setBacklight(true);
  if (ui_.backlight.count() > 0) {
    backlightOffAt_ = clock_.now() + std::chrono::duration_cast<Ms>(ui_.backlight);
  } else {
    backlightOffAt_.reset();
  }
}

void UiController::onLine(const std::string& line) {
  const auto e = control::parseEvent(line);
  const auto now = clock_.now();
  switch (e.type) {
    case control::EventType::Hello:
      if (e.version > kSupportedProtocolVersion) {
        status_.updateNeeded = true;
      } else {
        status_.coreUp = true;
        status_.coreLost = false;
      }
      break;
    case control::EventType::Link:
      status_.link = e.link;
      status_.peers = e.peers;
      if (e.link != control::LinkState::Connected) closePicker();
      break;
    case control::EventType::Peers: {
      const std::string selected = status_.picking && status_.pickIndex < choices_.size()
                                       ? choices_[status_.pickIndex].uri
                                       : std::string();
      choices_ = e.choices;
      if (status_.picking) {
        if (choices_.empty()) {
          closePicker();
        } else {
          // keep the highlight on the same unit when the list changes under it
          status_.pickLabels.clear();
          std::size_t index = std::min(status_.pickIndex, choices_.size() - 1);
          for (std::size_t i = 0; i < choices_.size(); ++i) {
            status_.pickLabels.push_back(choices_[i].label);
            if (choices_[i].uri == selected) index = i;
          }
          status_.pickIndex = index;
        }
      }
      break;
    }
    case control::EventType::Ringing:
      closePicker();
      status_.phase = CallPhase::Calling;
      break;
    case control::EventType::Incoming:
      closePicker();
      status_.phase = CallPhase::Ringing;
      status_.peer = e.uri;
      status_.endedText.clear();
      endedUntil_.reset();
      wake();
      break;
    case control::EventType::Connected:
      closePicker();
      status_.phase = CallPhase::InCall;
      connectedAt_ = now;
      status_.callSeconds = 0;
      status_.endedText.clear();
      endedUntil_.reset();
      markCallChange();
      break;
    case control::EventType::Ended:
      status_.phase = CallPhase::Idle;
      status_.peer.clear();
      connectedAt_.reset();
      status_.endedText = e.text;
      endedUntil_ = now + kEndedShown;
      markCallChange();
      wake();
      break;
    case control::EventType::Volume:
      status_.volumeNotice = true;
      status_.volumeMode = e.mode;
      status_.volumePct = e.pct;
      volumeUntil_ = now + kVolumeShown;
      wake();
      break;
    case control::EventType::Error:
      status_.errorText = e.text;
      errorUntil_ = now + kErrorShown;
      break;
    case control::EventType::Unknown:
      break;  // newer core: ignore events this UI does not know
  }
  redraw();
}

void UiController::onClosed() {
  closePicker();
  status_.coreLost = true;
  status_.phase = CallPhase::Idle;
  redraw();
}

void UiController::onButton(const hal::ButtonEvent& e) {
  Key& k = key(e.button);
  wake();
  if (e.edge == hal::ButtonEdge::Pressed) {
    k.down = true;
    k.held = false;
    k.pressedAt = clock_.now();
    k.nextRepeat = k.pressedAt + ui_.holdTime;
    k.ignored = !ready() || inIgnoreWindow();
    return;
  }
  const bool wasShort = k.down && !k.held && !k.ignored;
  k.down = false;
  if (wasShort) shortPress(e.button);
  redraw();
}

void UiController::shortPress(hal::Button b) {
  if (status_.picking) {
    if (b == hal::Button::Call && status_.pickIndex < choices_.size()) {
      channel_.send(control::formatCall(choices_[status_.pickIndex].uri));
      markCallChange();
    }
    closePicker();  // END: back to the status screen
    return;
  }
  if (b == hal::Button::Call) {
    if (status_.phase == CallPhase::Ringing) {
      channel_.send("ANSWER");
      markCallChange();
    } else if (status_.phase == CallPhase::Idle && status_.link == control::LinkState::Connected) {
      if (choices_.size() > 1) {
        openPicker();  // several units: ask who
      } else {
        channel_.send("CALL -");
        markCallChange();
      }
    }
    return;
  }
  if (status_.phase == CallPhase::Ringing) {
    channel_.send("DECLINE");
  } else if (status_.phase == CallPhase::Calling || status_.phase == CallPhase::InCall) {
    channel_.send("HANGUP");
  }
}

void UiController::holdStep(hal::Button b) {
  if (status_.picking) {
    movePicker(b == hal::Button::End);  // hold CALL = up, hold END = down
    return;
  }
  channel_.send(b == hal::Button::Call ? "VOLUME UP" : "VOLUME DOWN");
}

void UiController::refreshBattery() {
  const auto reading = power_.read();
  status_.batterySensed = reading.charging || reading.percent || reading.millivolts >= kNoBatteryBelowMv;
  if (!status_.batterySensed) {
    // Nothing wired (bench on USB): do not report a dead battery, and never shut the phone down for it.
    status_.batteryPct = 100;
    status_.charging = false;
    status_.lowBattery = false;
    return;
  }
  status_.batteryPct = batteryPercent(reading, powerCfg_.source);
  status_.charging = reading.charging;
  status_.lowBattery = !reading.charging && status_.batteryPct <= powerCfg_.warnPct;
  if (!reading.charging && status_.batteryPct <= powerCfg_.shutdownPct && !status_.shuttingDown) {
    status_.shuttingDown = true;
    if (!status_.coreLost) {
      channel_.send("HANGUP");  // a no-call ERROR from the core is harmless here
      channel_.send("QUIT");
    }
    wake();
  }
}

void UiController::refreshTimers() {
  const auto now = clock_.now();
  if (connectedAt_) {
    status_.callSeconds = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(now - *connectedAt_).count());
  }
  if (endedUntil_ && now >= *endedUntil_) {
    status_.endedText.clear();
    endedUntil_.reset();
  }
  if (volumeUntil_ && now >= *volumeUntil_) {
    status_.volumeNotice = false;
    volumeUntil_.reset();
  }
  if (errorUntil_ && now >= *errorUntil_) {
    status_.errorText.clear();
    errorUntil_.reset();
  }
  if (pickUntil_ && now >= *pickUntil_) closePicker();
  if (backlightOffAt_ && now >= *backlightOffAt_ && backlightOn_) {
    backlightOn_ = false;
    display_.setBacklight(false);
    backlightOffAt_.reset();
  }
}

void UiController::tick() {
  const auto now = clock_.now();
  for (hal::Button b : {hal::Button::Call, hal::Button::End}) {
    Key& k = key(b);
    if (!k.down || k.ignored || !ready()) continue;
    while (k.nextRepeat <= now) {
      k.held = true;
      holdStep(b);
      k.nextRepeat += ui_.holdRepeat;
      wake();
    }
  }
  if (now >= nextBattery_) {
    refreshBattery();
    nextBattery_ = now + kBatteryPoll;
  }
  refreshTimers();
  redraw();
}

std::optional<hal::Clock::TimePoint> UiController::nextWake() const {
  std::optional<Time> best;
  auto consider = [&](const std::optional<Time>& t) {
    if (t && (!best || *t < *best)) best = t;
  };
  consider(nextBattery_);
  consider(endedUntil_);
  consider(volumeUntil_);
  consider(errorUntil_);
  consider(backlightOffAt_);
  consider(pickUntil_);
  if (connectedAt_) {
    const auto elapsed = clock_.now() - *connectedAt_;
    consider(*connectedAt_ + (std::chrono::duration_cast<std::chrono::seconds>(elapsed) + std::chrono::seconds(1)));
  }
  for (const Key* k : {&call_, &end_}) {
    if (k->down && !k->ignored) consider(k->nextRepeat);
  }
  return best;
}

void UiController::redraw() {
  const auto rows = renderStatus(status_);
  if (rows != shown_) {
    shown_ = rows;
    display_.show(rows);
  }
}

}  // namespace phone::ui
