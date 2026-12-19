#include "ui/status_model.h"

#include <algorithm>

namespace phone::ui {

namespace {

std::string fit(std::string s) {
  if (s.size() > kScreenCols) s.resize(kScreenCols);
  return s;
}

// left text, right text, padded to the screen width
std::string twoColumns(const std::string& left, const std::string& right) {
  if (right.size() + 1 > kScreenCols) return fit(right);
  std::string row = left;
  if (row.size() + right.size() + 1 > kScreenCols) row.resize(kScreenCols - right.size() - 1);  // keep the right column
  row.append(kScreenCols - row.size() - right.size(), ' ');
  row.append(right);
  return row;
}

std::string clock(int seconds) {
  const int m = seconds / 60;
  const int s = seconds % 60;
  std::string out = std::to_string(m);
  out.push_back(':');
  if (s < 10) out.push_back('0');
  out.append(std::to_string(s));
  return out;
}

// What to show for a SIP address: the user (the unit's name) when there is one, else the host, without
// "sip:", parameters or the default port: "sip:kitchen@10.0.0.2:5060" -> "kitchen".
std::string bare(const std::string& uri) {
  std::string s = uri.rfind("sip:", 0) == 0 ? uri.substr(4) : uri;
  if (const auto semi = s.find(';'); semi != std::string::npos) s.erase(semi);
  if (const auto at = s.find('@'); at != std::string::npos) {
    if (at > 0) return s.substr(0, at);
    s.erase(0, 1);
  }
  if (s.size() > 5 && s.compare(s.size() - 5, 5, ":5060") == 0) s.erase(s.size() - 5);
  return s;
}

std::string battery(const StatusInput& in) {
  if (!in.batterySensed) return "--%";
  std::string b = in.charging ? "+" : "";
  b.append(std::to_string(in.batteryPct));
  b.push_back('%');
  if (in.lowBattery) b.push_back('!');
  return b;
}

}  // namespace

int batteryPercent(const hal::BatteryStatus& status, config::PowerSource source) {
  if (status.percent) return std::clamp(*status.percent, 0, 100);
  const bool liion = source == config::PowerSource::Liion;
  const int kFullMv = liion ? 4200 : 6000;
  const int kEmptyMv = liion ? 3300 : 4000;
  return std::clamp((status.millivolts - kEmptyMv) * 100 / (kFullMv - kEmptyMv), 0, 100);
}

std::vector<std::string> renderStatus(const StatusInput& in) {
  std::string link;
  if (in.updateNeeded) {
    return {fit("Update firmware"), fit("UI is older than"), fit("the core")};
  }
  if (in.coreLost) return {fit("Core lost"), "", ""};
  if (!in.coreUp) return {fit("Starting..."), "", ""};
  if (in.shuttingDown) return {twoColumns("Battery empty", battery(in)), fit("Shutting down"), ""};

  if (in.picking && !in.pickLabels.empty()) {
    const auto n = in.pickLabels.size();
    const auto i = std::min(in.pickIndex, n - 1);
    std::vector<std::string> rows(3);
    rows[0] = twoColumns("Call who?", std::to_string(i + 1) + "/" + std::to_string(n));
    rows[1] = fit("> " + in.pickLabels[i].substr(0, kScreenCols - 2));
    rows[2] = i + 1 < n ? fit("  " + in.pickLabels[i + 1].substr(0, kScreenCols - 2)) : fit("CALL go    END back");
    return rows;
  }

  switch (in.link) {
    case control::LinkState::Searching: link = "Searching"; break;
    case control::LinkState::Leader: link = in.peers == 0 ? "Leader (waiting)" : "Leader"; break;
    case control::LinkState::Connected: link = "Connected"; break;
  }
  std::vector<std::string> rows(3);
  rows[0] = twoColumns(link, battery(in));

  switch (in.phase) {
    case CallPhase::Idle:
      if (!in.endedText.empty()) {
        rows[1] = fit("Ended");
        rows[2] = fit(in.endedText);
      } else if (in.link == control::LinkState::Connected) {
        rows[1] = fit("Ready");
        rows[2] = fit("Press CALL");
      } else {
        rows[1] = fit("No link");
      }
      break;
    case CallPhase::Calling:
      rows[1] = "Calling";
      rows[2] = fit(bare(in.peer));
      break;
    case CallPhase::Ringing:
      rows[1] = "Ringing";
      rows[2] = fit(bare(in.peer));
      break;
    case CallPhase::InCall:
      rows[1] = "In call";
      rows[2] = fit(bare(in.peer).empty() ? clock(in.callSeconds) : twoColumns(bare(in.peer), clock(in.callSeconds)));
      break;
  }
  if (in.volumeNotice) {
    std::string v = in.volumeMode == media::VolumeMode::Ring ? "Ring vol " : "Call vol ";
    v.append(std::to_string(in.volumePct));
    v.push_back('%');
    rows[2] = fit(v);
  } else if (!in.errorText.empty()) {
    rows[2] = fit(in.errorText);
  }
  return rows;
}

}  // namespace phone::ui
