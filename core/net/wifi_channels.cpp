#include "net/wifi_channels.h"

#include <algorithm>
#include <array>

namespace phone::net {

namespace {
// Countries limited to channels 1..11 in the 2.4 GHz band.
constexpr std::array<std::string_view, 7> kEleven{"US", "CA", "MX", "PR", "VI", "GU", "AS"};
constexpr ChannelRange kWorldSafe{1, 11};
constexpr ChannelRange kThirteen{1, 13};
}  // namespace

bool isCountryCodeFormat(std::string_view country) {
  if (country.empty()) return true;
  return country.size() == 2 && std::all_of(country.begin(), country.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

ChannelRange allowedChannels24(std::string_view country) {
  if (country.empty()) return kWorldSafe;
  return std::find(kEleven.begin(), kEleven.end(), country) != kEleven.end() ? kWorldSafe : kThirteen;
}

bool channelAllowed24(std::string_view country, int channel) {
  const ChannelRange r = allowedChannels24(country);
  return channel >= r.first && channel <= r.last;
}

int defaultChannel24(std::string_view country) {
  const ChannelRange r = allowedChannels24(country);
  return std::clamp(6, r.first, r.last);
}

int resolveChannel24(std::string_view country, int configured) {
  return configured == 0 ? defaultChannel24(country) : configured;
}

}  // namespace phone::net
