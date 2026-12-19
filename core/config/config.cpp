#include "config/config.h"

#include <cmath>
#include <initializer_list>
#include <optional>
#include <set>

#include "net/wifi_channels.h"

namespace phone::config {

std::string ConfigError::toString() const {
  std::string out = file.empty() ? "<config>" : file;
  if (!path.empty()) out += ": " + path;
  return out + ": " + message;
}

namespace {

using Errors = std::vector<ConfigError>;

void addError(Errors& errors, std::string path, std::string message) {
  errors.push_back(ConfigError{"", std::move(path), std::move(message)});
}

bool hasControlOrSpace(std::string_view s) {
  for (unsigned char c : s) {
    if (c <= 0x20 || c == 0x7F) return true;
  }
  return false;
}

// Reads typed keys from one section and remembers which keys it saw so that
// unknown (usually mistyped) keys can be reported.
class Reader {
 public:
  Reader(const Value* section, std::string name, Errors& errors) : name_(std::move(name)), errors_(errors) {
    if (section == nullptr) return;
    if (section->kind() == Value::Kind::Object) {
      obj_ = section;
    } else {
      addError(errors_, name_, "must be a table");
    }
  }

  std::string path(std::string_view key) const { return name_ + "." + std::string(key); }

  std::int64_t integer(std::string_view key, std::int64_t def, std::int64_t min, std::int64_t max) {
    const Value* v = take(key);
    if (v == nullptr) return def;
    std::int64_t n = 0;
    if (v->kind() == Value::Kind::Int) {
      n = v->asInt();
    } else if (v->kind() == Value::Kind::Double && v->asDouble() == std::floor(v->asDouble()) &&
               std::fabs(v->asDouble()) < 9e15) {
      n = static_cast<std::int64_t>(v->asDouble());
    } else {
      addError(errors_, path(key), "must be an integer");
      return def;
    }
    if (n < min || n > max) {
      addError(errors_, path(key),
               "must be between " + std::to_string(min) + " and " + std::to_string(max) + " (got " + std::to_string(n) + ")");
      return def;
    }
    return n;
  }

  bool boolean(std::string_view key, bool def) {
    const Value* v = take(key);
    if (v == nullptr) return def;
    if (v->kind() != Value::Kind::Bool) {
      addError(errors_, path(key), "must be true or false");
      return def;
    }
    return v->asBool();
  }

  std::string string(std::string_view key, const std::string& def, std::size_t minLen, std::size_t maxLen,
                     bool noSpaceOrControl = false) {
    const Value* v = take(key);
    if (v == nullptr) return def;
    if (v->kind() != Value::Kind::String) {
      addError(errors_, path(key), "must be a string");
      return def;
    }
    const std::string& s = v->asString();
    if (s.size() < minLen || s.size() > maxLen) {
      addError(errors_, path(key),
               "length must be between " + std::to_string(minLen) + " and " + std::to_string(maxLen) + " characters");
      return def;
    }
    if (noSpaceOrControl && hasControlOrSpace(s)) {
      addError(errors_, path(key), "must not contain spaces or control characters");
      return def;
    }
    return s;
  }

  // Index into `allowed` of the chosen word, or `defIndex`.
  std::size_t choice(std::string_view key, std::initializer_list<const char*> allowed, std::size_t defIndex) {
    const Value* v = take(key);
    if (v == nullptr) return defIndex;
    if (v->kind() == Value::Kind::String) {
      std::size_t i = 0;
      for (const char* a : allowed) {
        if (v->asString() == a) return i;
        ++i;
      }
    }
    std::string list;
    for (const char* a : allowed) {
      if (!list.empty()) list += ", ";
      list += a;
    }
    addError(errors_, path(key), "must be one of: " + list);
    return defIndex;
  }

  // A list of strings; an empty table counts as an empty list. nullopt on error.
  std::optional<std::vector<std::string>> stringList(std::string_view key) {
    const Value* v = take(key);
    if (v == nullptr) return std::nullopt;
    const bool emptyTable = v->kind() == Value::Kind::Object && v->items().empty();
    if (v->kind() != Value::Kind::List && !emptyTable) {
      addError(errors_, path(key), "must be a list");
      return std::nullopt;
    }
    std::vector<std::string> out;
    for (std::size_t i = 0; i < v->items().size(); ++i) {
      const Value& item = v->items()[i];
      if (item.kind() != Value::Kind::String) {
        addError(errors_, path(key) + "[" + std::to_string(i + 1) + "]", "must be a string");
        return std::nullopt;
      }
      out.push_back(item.asString());
    }
    return out;
  }

  void error(std::string_view key, std::string message) { addError(errors_, path(key), std::move(message)); }

  void rejectUnknown() {
    if (obj_ == nullptr) return;
    for (const auto& key : obj_->keys()) {
      if (used_.count(key) == 0) addError(errors_, path(key), "unknown key");
    }
  }

 private:
  const Value* take(std::string_view key) {
    if (obj_ == nullptr) return nullptr;
    used_.insert(std::string(key));
    return obj_->find(key);
  }

  const Value* obj_{nullptr};
  std::string name_;
  Errors& errors_;
  std::set<std::string> used_;
};

using ms = std::chrono::milliseconds;

std::vector<hal::Ipv4Subnet> subnets(Reader& r, std::string_view key, int minPrefix, int maxPrefix,
                                     std::vector<hal::Ipv4Subnet> def) {
  const auto list = r.stringList(key);
  if (!list) return def;
  std::vector<hal::Ipv4Subnet> out;
  for (std::size_t i = 0; i < list->size(); ++i) {
    const auto subnet = hal::Ipv4Subnet::parse((*list)[i]);
    const std::string where = std::string(key) + "[" + std::to_string(i + 1) + "]";
    if (!subnet) {
      r.error(where, "not a subnet like 10.77.12.0/24");
      return def;
    }
    if (subnet->prefix < minPrefix || subnet->prefix > maxPrefix) {
      r.error(where, "prefix must be between " + std::to_string(minPrefix) + " and " + std::to_string(maxPrefix));
      return def;
    }
    out.push_back(*subnet);
  }
  return out;
}

bool validUser(std::string_view s) {
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                    c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

}  // namespace

ParseResult parseConfig(const Value& root) {
  ParseResult result;
  Config& c = result.config;
  Errors& errors = result.errors;

  if (root.kind() != Value::Kind::Object) {
    addError(errors, "", "must be a table");
    return result;
  }
  static const std::set<std::string> kSections{"network", "sip", "call", "audio", "ui", "power", "log", "display", "touch"};
  for (const auto& key : root.keys()) {
    if (kSections.count(key) == 0) addError(errors, key, "unknown section");
  }

  {
    Reader r(root.find("network"), "network", errors);
    NetworkConfig& n = c.network;
    n.ssid = r.string("ssid", n.ssid, 1, 32);
    n.hidden = r.boolean("hidden", n.hidden);
    n.psk = r.string("psk", n.psk, 8, 63);
    n.country = r.string("country", n.country, 0, 2);
    if (!net::isCountryCodeFormat(n.country)) {
      r.error("country", "must be a two-letter upper-case country code such as IN or US (or empty)");
      n.country = NetworkConfig{}.country;
    }
    n.channel = static_cast<int>(r.integer("channel", n.channel, 0, 13));
    if (n.channel != 0 && !net::channelAllowed24(n.country, n.channel)) {
      const net::ChannelRange range = net::allowedChannels24(n.country);
      r.error("channel", "channel " + std::to_string(n.channel) + " is not allowed " +
                             (n.country.empty() ? std::string("without a country (world-safe set)") : "in " + n.country) +
                             ": use 0 or " + std::to_string(range.first) + ".." + std::to_string(range.last));
      n.channel = NetworkConfig{}.channel;
    }
    const std::size_t role = r.choice("role", {"auto", "leader", "follower"}, 0);
    n.role = role == 1 ? Role::Leader : (role == 2 ? Role::Follower : Role::Auto);
    n.scanTime = ms(r.integer("scan_ms", n.scanTime.count(), 500, 30000));
    n.backoff = ms(r.integer("backoff_ms", n.backoff.count(), 0, 10000));
    n.lostTimeout = ms(r.integer("lost_ms", n.lostTimeout.count(), 1000, 60000));
    n.maxFollowers = static_cast<int>(r.integer("max_followers", n.maxFollowers, 1, 10));
    n.subnetCandidates = subnets(r, "subnet_candidates", 16, 30, n.subnetCandidates);
    n.avoid = subnets(r, "avoid", 0, 32, n.avoid);
    r.rejectUnknown();
  }
  {
    Reader r(root.find("sip"), "sip", errors);
    SipConfig& s = c.sip;
    s.port = static_cast<std::uint16_t>(r.integer("port", s.port, 1, 65535));
    s.user = r.string("user", s.user, 0, 32);
    if (!validUser(s.user)) {
      r.error("user", "may contain only letters, digits, '.', '_' and '-'");
      s.user = SipConfig{}.user;
    }
    if (const auto codecs = r.stringList("codecs")) {
      std::vector<Codec> parsed;
      for (const auto& name : *codecs) {
        if (name == "PCMU") parsed.push_back(Codec::Pcmu);
        else if (name == "PCMA") parsed.push_back(Codec::Pcma);
        else r.error("codecs", "unknown codec '" + name + "' (use PCMU or PCMA)");
      }
      if (codecs->empty()) r.error("codecs", "needs at least one codec");
      if (!parsed.empty() && parsed.size() == codecs->size()) s.codecs = parsed;
    }
    r.rejectUnknown();
  }
  {
    Reader r(root.find("call"), "call", errors);
    c.call.peer = r.string("peer", c.call.peer, 0, 128, /*noSpaceOrControl=*/true);
    c.call.ringTimeout = ms(r.integer("ring_timeout_ms", c.call.ringTimeout.count(), 5000, 120000));
    r.rejectUnknown();
  }
  {
    Reader r(root.find("audio"), "audio", errors);
    AudioConfig& a = c.audio;
    const auto ptime = r.integer("ptime_ms", a.ptime.count(), 10, 40);
    if (ptime % 10 != 0) {
      r.error("ptime_ms", "must be 10, 20, 30 or 40");
    } else {
      a.ptime = ms(ptime);
    }
    a.jitterMin = ms(r.integer("jitter_min_ms", a.jitterMin.count(), 0, 500));
    a.jitterMax = ms(r.integer("jitter_max_ms", a.jitterMax.count(), 0, 1000));
    a.ringVolumePct = static_cast<int>(r.integer("ring_volume_pct", a.ringVolumePct, 0, 100));
    a.callVolumePct = static_cast<int>(r.integer("call_volume_pct", a.callVolumePct, 0, 100));
    a.volumeStepPct = static_cast<int>(r.integer("volume_step_pct", a.volumeStepPct, 1, 50));
    a.ringOn = ms(r.integer("ring_on_ms", a.ringOn.count(), 100, 5000));
    a.ringOff = ms(r.integer("ring_off_ms", a.ringOff.count(), 0, 10000));
    r.rejectUnknown();
    if (a.jitterMin > a.jitterMax) {
      addError(errors, "audio.jitter_max_ms", "must not be less than audio.jitter_min_ms");
    }
  }
  {
    Reader r(root.find("ui"), "ui", errors);
    c.ui.backlight = std::chrono::seconds(r.integer("backlight_s", c.ui.backlight.count(), 0, 3600));
    c.ui.pressIgnore = ms(r.integer("press_ignore_ms", c.ui.pressIgnore.count(), 0, 5000));
    c.ui.holdTime = ms(r.integer("hold_ms", c.ui.holdTime.count(), 200, 3000));
    c.ui.holdRepeat = ms(r.integer("hold_repeat_ms", c.ui.holdRepeat.count(), 100, 2000));
    r.rejectUnknown();
  }
  {
    Reader r(root.find("display"), "display", errors);
    const std::size_t drv = r.choice("driver", {"st7789", "ili9341", "none"}, 0);
    c.display.driver = drv == 1 ? DisplayDriver::Ili9341 : (drv == 2 ? DisplayDriver::None : DisplayDriver::St7789);
    r.rejectUnknown();
  }
  {
    Reader r(root.find("touch"), "touch", errors);
    c.touch.enabled = r.boolean("enabled", c.touch.enabled);
    r.rejectUnknown();
  }
  {
    Reader r(root.find("log"), "log", errors);
    c.log.sipTrace = r.boolean("sip_trace", c.log.sipTrace);
    c.log.sipHex = r.boolean("sip_hex", c.log.sipHex);
    r.rejectUnknown();
  }
  {
    Reader r(root.find("power"), "power", errors);
    c.power.source = r.choice("source", {"aa", "liion"}, c.power.source == PowerSource::Liion ? 1 : 0) == 1 ? PowerSource::Liion : PowerSource::Aa;
    c.power.warnPct = static_cast<int>(r.integer("warn_pct", c.power.warnPct, 0, 100));
    c.power.shutdownPct = static_cast<int>(r.integer("shutdown_pct", c.power.shutdownPct, 0, 100));
    r.rejectUnknown();
    if (c.power.shutdownPct >= c.power.warnPct) {
      addError(errors, "power.shutdown_pct", "must be less than power.warn_pct");
    }
  }
  return result;
}

bool requiresRestart(std::string_view path) {
  static constexpr std::string_view kKeys[] = {"network.ssid",  "network.psk",           "network.hidden",
                                               "network.role",  "network.max_followers", "network.country",
                                               "network.channel", "sip.port", "log.sip_trace", "log.sip_hex", "display.driver", "touch.enabled"};
  for (auto k : kKeys) {
    if (path == k) return true;
  }
  return false;
}

std::string describe(const Config& c) {
  auto role = [](Role r) { return r == Role::Leader ? "leader" : (r == Role::Follower ? "follower" : "auto"); };
  std::string out;
  out += "network.ssid=" + c.network.ssid + " hidden=" + (c.network.hidden ? "true" : "false") +
         " psk=*** country=" + (c.network.country.empty() ? "-" : c.network.country) +
         " channel=" + std::to_string(c.network.channel) + " role=" + role(c.network.role) + " scan_ms=" + std::to_string(c.network.scanTime.count()) +
         " backoff_ms=" + std::to_string(c.network.backoff.count()) +
         " lost_ms=" + std::to_string(c.network.lostTimeout.count()) +
         " max_followers=" + std::to_string(c.network.maxFollowers) + "\n";
  out += "sip.port=" + std::to_string(c.sip.port) + " user=" + c.sip.user + " codecs=";
  for (std::size_t i = 0; i < c.sip.codecs.size(); ++i) {
    if (i != 0) out += ",";
    out += c.sip.codecs[i] == Codec::Pcmu ? "PCMU" : "PCMA";
  }
  out += "\n";
  out += "call.peer=" + c.call.peer + " ring_timeout_ms=" + std::to_string(c.call.ringTimeout.count()) + "\n";
  out += "audio.ptime_ms=" + std::to_string(c.audio.ptime.count()) +
         " jitter_min_ms=" + std::to_string(c.audio.jitterMin.count()) +
         " jitter_max_ms=" + std::to_string(c.audio.jitterMax.count()) +
         " ring_volume_pct=" + std::to_string(c.audio.ringVolumePct) +
         " call_volume_pct=" + std::to_string(c.audio.callVolumePct) +
         " volume_step_pct=" + std::to_string(c.audio.volumeStepPct) +
         " ring_on_ms=" + std::to_string(c.audio.ringOn.count()) + " ring_off_ms=" + std::to_string(c.audio.ringOff.count()) + "\n";
  out += "ui.backlight_s=" + std::to_string(c.ui.backlight.count()) +
         " press_ignore_ms=" + std::to_string(c.ui.pressIgnore.count()) +
         " hold_ms=" + std::to_string(c.ui.holdTime.count()) +
         " hold_repeat_ms=" + std::to_string(c.ui.holdRepeat.count()) + "\n";
  out += std::string("display.driver=") + (c.display.driver == DisplayDriver::Ili9341 ? "ili9341" : (c.display.driver == DisplayDriver::None ? "none" : "st7789")) + "\n";
  out += std::string("touch.enabled=") + (c.touch.enabled ? "true" : "false") + "\n";
  out += std::string("log.sip_trace=") + (c.log.sipTrace ? "true" : "false") + " sip_hex=" + (c.log.sipHex ? "true" : "false") + "\n";
  out += std::string("power.source=") + (c.power.source == PowerSource::Liion ? "liion" : "aa") + "\n";
  out += "power.warn_pct=" + std::to_string(c.power.warnPct) + " shutdown_pct=" + std::to_string(c.power.shutdownPct) + "\n";
  return out;
}

}  // namespace phone::config
