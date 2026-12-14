// ---------------------------------------------------------------------------
// File:        core/config/lua_loader.h
// Created:     2026-12-14
// Description: Runs one Lua config file in a sandboxed Lua 5.4 state (memory and
//              instruction limits, no io/os/load) and converts the returned table into a
//              plain Value tree.
// ---------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "config/value.h"

namespace phone::config {

struct LuaLimits {
  std::size_t maxSourceBytes{64 * 1024};
  std::size_t maxMemoryBytes{256 * 1024};
  long maxInstructions{1'000'000};  // deterministic stand-in for a time limit
  int maxDepth{8};
  std::size_t maxEntries{4096};
};

struct LuaResult {
  std::optional<Value> value;
  std::string error;  // set when value is empty
};

// Runs one config file in a fresh, sandboxed Lua 5.4 state and converts the
// table it returns into a Value. Never throws and never aborts on bad input.
//
// Sandbox: text chunks only (no bytecode); libraries base, string, table, math,
// utf8 only; dofile, loadfile, load, print, collectgarbage and the pattern
// functions (string.find/match/gmatch/gsub, which a hook cannot interrupt) are
// removed; memory and instruction limits apply.
LuaResult evaluateConfigChunk(std::string_view source, std::string_view chunkName, const LuaLimits& limits = {});

}  // namespace phone::config
