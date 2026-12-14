// ---------------------------------------------------------------------------
// File:        core/config/config_diff.h
// Created:     2026-12-14
// Description: Compares two configs and lists the changed dotted keys; maps keys to
//              sections; builds the effective config in which restart-required keys keep
//              their running values.
// ---------------------------------------------------------------------------
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/config.h"

namespace phone::config {

enum class Section { Network, Sip, Call, Audio, Ui, Power };

std::string_view sectionName(Section section);
// "network.scan_ms" -> Network; nullopt for an unknown prefix.
std::optional<Section> sectionOf(std::string_view path);

// Dotted paths (same names as the Lua keys) whose value differs.
std::vector<std::string> changedPaths(const Config& before, const Config& after);

// `loaded` with every restart-required key (requiresRestart) taken from `running`.
// This is the config that is actually in effect after a hot reload.
Config applyKeepingRestartKeys(const Config& running, const Config& loaded);

}  // namespace phone::config
