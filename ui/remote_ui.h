// ---------------------------------------------------------------------------
// File:        ui/remote_ui.h
// Created:     2026-12-14
// Description: Lets a UI on another computer (scripts/phone_ui.py on the Mac) stand in for the LCD
//              and the two buttons over the board's USB serial line. The real UiController keeps
//              running on the board; these small wrappers mirror what it shows and let the host
//              inject button presses and protocol commands. Line formats:
//                board -> host   UI-SCREEN <row1>|<row2>|<row3>     what the LCD would show
//                                UI-BACKLIGHT on|off
//                                UI-EVT <core event line>          e.g. UI-EVT INCOMING sip:...
//                host -> board   UI-SYNC                           repeat the current screen and backlight
//                                UI-KEY CALL|END down|up           a button edge
//                                UI-CMD <command line>             e.g. UI-CMD CALL sip:bob@10.0.0.2
//              QUIT is not accepted from the host. Pure logic, no hardware.
// ---------------------------------------------------------------------------
#pragma once
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "hal/line_channel.h"
#include "hal/ui.h"

namespace phone::ui {

using LineSink = std::function<void(const std::string& line)>;

std::string formatScreenLine(const std::vector<std::string>& rows);
std::string formatBacklightLine(bool on);
std::string formatEventLine(const std::string& coreEvent);

struct RemoteKey {
  hal::ButtonEvent event;
};
struct RemoteCommand {
  std::string line;  // already checked to be a valid protocol command other than QUIT
};
struct RemoteSync {};
using RemoteAction = std::variant<RemoteKey, RemoteCommand, RemoteSync>;

// Parses a host -> board line; nullopt for anything else (including a bad command or QUIT).
std::optional<RemoteAction> parseRemoteLine(std::string_view line);

// Display wrapper: shows on `inner` (may be null: no LCD fitted) and reports to `sink`.
class MirrorDisplay final : public hal::Display {
 public:
  MirrorDisplay(hal::Display* inner, LineSink sink) : inner_(inner), sink_(std::move(sink)) {}
  void show(const std::vector<std::string>& rows) override;
  void setBacklight(bool on) override;
  void resend();  // reports the last screen and backlight again (a host that connected late)

 private:
  hal::Display* inner_;
  LineSink sink_;
  std::string lastScreen_;
  std::string lastBacklight_;
};

// Input wrapper: passes the real buttons through (inner may be null) and accepts injected edges.
// inject() may be called from any thread; the handler runs inside poll(), on the UI task.
class RemoteInput final : public hal::Input {
 public:
  explicit RemoteInput(hal::Input* inner) : inner_(inner) {}
  void setHandler(Handler handler) override;
  void inject(const hal::ButtonEvent& event);
  void poll();

 private:
  hal::Input* inner_;
  std::mutex mutex_;
  Handler handler_;
  std::deque<hal::ButtonEvent> queue_;
};

// LineChannel wrapper: everything the core sends to the UI is also reported to `sink`.
class TeeLineChannel final : public hal::LineChannel {
 public:
  TeeLineChannel(hal::LineChannel& inner, LineSink sink) : inner_(inner), sink_(std::move(sink)) {}
  bool send(const std::string& line) override { return inner_.send(line); }
  void setHandler(LineHandler handler) override;
  void setClosedHandler(ClosedHandler handler) override { inner_.setClosedHandler(std::move(handler)); }
  bool isOpen() const override { return inner_.isOpen(); }
  void close() override { inner_.close(); }

 private:
  hal::LineChannel& inner_;
  LineSink sink_;
};

}  // namespace phone::ui
