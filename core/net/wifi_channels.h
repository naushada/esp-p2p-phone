// ---------------------------------------------------------------------------
// File:        core/net/wifi_channels.h
// Created:     2026-12-15
// Description: 2.4 GHz channel policy for the AP: which channels a country allows for the
//              11g/n radio, the default channel, and how the config's channel (0 = default)
//              becomes the channel in use. Pure functions, no radio access. The table is
//              approximate: the radio driver's own regulatory table has the last word.
// ---------------------------------------------------------------------------
#pragma once
#include <string_view>

namespace phone::net {

struct ChannelRange {
  int first;
  int last;
};

// Empty, or exactly two upper-case ASCII letters (ISO 3166-1 alpha-2, for example "IN", "US").
bool isCountryCodeFormat(std::string_view country);

// Channels allowed for OFDM (11g/n) in the 2.4 GHz band. Empty country: the world-safe set 1..11.
// US, CA, MX and a few territories: 1..11. Every other country code: 1..13. Channel 14 is never
// offered (11b only).
ChannelRange allowedChannels24(std::string_view country);

bool channelAllowed24(std::string_view country, int channel);

// The channel used when none is configured: 6 (the middle one of the non-overlapping 1/6/11), moved
// into the allowed range if a country ever excludes it.
int defaultChannel24(std::string_view country);

// The configured value (0 = default for the country) as the channel to use.
int resolveChannel24(std::string_view country, int configured);

}  // namespace phone::net
