#include "config/config_diff.h"

namespace phone::config {

std::string_view sectionName(Section section) {
  switch (section) {
    case Section::Network: return "network";
    case Section::Sip: return "sip";
    case Section::Call: return "call";
    case Section::Audio: return "audio";
    case Section::Ui: return "ui";
    case Section::Power: return "power";
  }
  return "";
}

std::optional<Section> sectionOf(std::string_view path) {
  const std::string_view prefix = path.substr(0, path.find('.'));
  for (Section s : {Section::Network, Section::Sip, Section::Call, Section::Audio, Section::Ui, Section::Power}) {
    if (prefix == sectionName(s)) return s;
  }
  return std::nullopt;
}

namespace {
template <typename T>
void compare(std::vector<std::string>& out, const char* path, const T& a, const T& b) {
  if (!(a == b)) out.emplace_back(path);
}
}  // namespace

std::vector<std::string> changedPaths(const Config& a, const Config& b) {
  std::vector<std::string> out;
  compare(out, "network.ssid", a.network.ssid, b.network.ssid);
  compare(out, "network.hidden", a.network.hidden, b.network.hidden);
  compare(out, "network.psk", a.network.psk, b.network.psk);
  compare(out, "network.country", a.network.country, b.network.country);
  compare(out, "network.channel", a.network.channel, b.network.channel);
  compare(out, "network.role", a.network.role, b.network.role);
  compare(out, "network.scan_ms", a.network.scanTime, b.network.scanTime);
  compare(out, "network.backoff_ms", a.network.backoff, b.network.backoff);
  compare(out, "network.lost_ms", a.network.lostTimeout, b.network.lostTimeout);
  compare(out, "network.max_followers", a.network.maxFollowers, b.network.maxFollowers);
  compare(out, "network.subnet_candidates", a.network.subnetCandidates, b.network.subnetCandidates);
  compare(out, "network.avoid", a.network.avoid, b.network.avoid);

  compare(out, "sip.port", a.sip.port, b.sip.port);
  compare(out, "sip.user", a.sip.user, b.sip.user);
  compare(out, "sip.codecs", a.sip.codecs, b.sip.codecs);

  compare(out, "call.peer", a.call.peer, b.call.peer);
  compare(out, "call.ring_timeout_ms", a.call.ringTimeout, b.call.ringTimeout);

  compare(out, "audio.ptime_ms", a.audio.ptime, b.audio.ptime);
  compare(out, "audio.jitter_min_ms", a.audio.jitterMin, b.audio.jitterMin);
  compare(out, "audio.jitter_max_ms", a.audio.jitterMax, b.audio.jitterMax);
  compare(out, "audio.ring_volume_pct", a.audio.ringVolumePct, b.audio.ringVolumePct);
  compare(out, "audio.call_volume_pct", a.audio.callVolumePct, b.audio.callVolumePct);
  compare(out, "audio.volume_step_pct", a.audio.volumeStepPct, b.audio.volumeStepPct);
  compare(out, "audio.ring_on_ms", a.audio.ringOn, b.audio.ringOn);
  compare(out, "audio.ring_off_ms", a.audio.ringOff, b.audio.ringOff);

  compare(out, "ui.backlight_s", a.ui.backlight, b.ui.backlight);
  compare(out, "ui.press_ignore_ms", a.ui.pressIgnore, b.ui.pressIgnore);
  compare(out, "ui.hold_ms", a.ui.holdTime, b.ui.holdTime);
  compare(out, "ui.hold_repeat_ms", a.ui.holdRepeat, b.ui.holdRepeat);

  compare(out, "display.driver", static_cast<int>(a.display.driver), static_cast<int>(b.display.driver));
  compare(out, "touch.enabled", a.touch.enabled, b.touch.enabled);
  compare(out, "log.sip_trace", a.log.sipTrace, b.log.sipTrace);
  compare(out, "log.sip_hex", a.log.sipHex, b.log.sipHex);

  compare(out, "power.source", static_cast<int>(a.power.source), static_cast<int>(b.power.source));
  compare(out, "power.warn_pct", a.power.warnPct, b.power.warnPct);
  compare(out, "power.shutdown_pct", a.power.shutdownPct, b.power.shutdownPct);
  return out;
}

Config applyKeepingRestartKeys(const Config& running, const Config& loaded) {
  Config out = loaded;
  out.network.ssid = running.network.ssid;
  out.network.psk = running.network.psk;
  out.network.hidden = running.network.hidden;
  out.network.country = running.network.country;
  out.network.channel = running.network.channel;
  out.network.role = running.network.role;
  out.network.maxFollowers = running.network.maxFollowers;
  out.sip.port = running.sip.port;
  out.display.driver = running.display.driver;
  out.touch.enabled = running.touch.enabled;
  out.log.sipTrace = running.log.sipTrace;
  out.log.sipHex = running.log.sipHex;
  return out;
}

}  // namespace phone::config
