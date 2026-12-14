#include "ui/remote_ui.h"

#include <algorithm>

#include "control/line_protocol.h"

namespace phone::ui {

namespace {
std::string sanitize(std::string s) {
  std::replace(s.begin(), s.end(), '|', '/');  // '|' separates the rows
  std::replace(s.begin(), s.end(), '\r', ' ');
  std::replace(s.begin(), s.end(), '\n', ' ');
  return s;
}
}  // namespace

std::string formatScreenLine(const std::vector<std::string>& rows) {
  std::string out = "UI-SCREEN ";
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (i) out += '|';
    out += sanitize(rows[i]);
  }
  return out;
}

std::string formatBacklightLine(bool on) { return on ? "UI-BACKLIGHT on" : "UI-BACKLIGHT off"; }

std::string formatEventLine(const std::string& coreEvent) { return "UI-EVT " + sanitize(coreEvent); }

std::optional<RemoteAction> parseRemoteLine(std::string_view line) {
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);

  if (line == "UI-SYNC") return RemoteSync{};
  constexpr std::string_view kKey = "UI-KEY ";
  constexpr std::string_view kCmd = "UI-CMD ";
  if (line.substr(0, kKey.size()) == kKey) {
    const std::string_view rest = line.substr(kKey.size());
    const auto space = rest.find(' ');
    if (space == std::string_view::npos) return std::nullopt;
    const std::string_view name = rest.substr(0, space), edge = rest.substr(space + 1);
    hal::ButtonEvent e;
    if (name == "CALL") e.button = hal::Button::Call;
    else if (name == "END") e.button = hal::Button::End;
    else return std::nullopt;
    if (edge == "down") e.edge = hal::ButtonEdge::Pressed;
    else if (edge == "up") e.edge = hal::ButtonEdge::Released;
    else return std::nullopt;
    return RemoteKey{e};
  }
  if (line.substr(0, kCmd.size()) == kCmd) {
    const std::string_view cmd = line.substr(kCmd.size());
    const auto parsed = control::parseCommand(cmd);
    if (!parsed.command || parsed.command->type == control::CommandType::Quit) return std::nullopt;
    return RemoteCommand{std::string(cmd)};
  }
  return std::nullopt;
}

void MirrorDisplay::show(const std::vector<std::string>& rows) {
  if (inner_) inner_->show(rows);
  lastScreen_ = formatScreenLine(rows);
  if (sink_) sink_(lastScreen_);
}

void MirrorDisplay::setBacklight(bool on) {
  if (inner_) inner_->setBacklight(on);
  lastBacklight_ = formatBacklightLine(on);
  if (sink_) sink_(lastBacklight_);
}

void MirrorDisplay::resend() {
  if (!sink_) return;
  if (!lastScreen_.empty()) sink_(lastScreen_);
  if (!lastBacklight_.empty()) sink_(lastBacklight_);
}

void RemoteInput::setHandler(Handler handler) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    handler_ = handler;
  }
  if (inner_) inner_->setHandler(std::move(handler));
}

void RemoteInput::inject(const hal::ButtonEvent& event) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (queue_.size() < 32) queue_.push_back(event);
}

void RemoteInput::poll() {
  for (;;) {
    hal::ButtonEvent e;
    Handler handler;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (queue_.empty()) return;
      e = queue_.front();
      queue_.pop_front();
      handler = handler_;
    }
    if (handler) handler(e);
  }
}

void TeeLineChannel::setHandler(LineHandler handler) {
  inner_.setHandler([this, handler = std::move(handler)](const std::string& line) {
    if (sink_) sink_(formatEventLine(line));
    if (handler) handler(line);
  });
}

}  // namespace phone::ui
