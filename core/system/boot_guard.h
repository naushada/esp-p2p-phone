// ---------------------------------------------------------------------------
// File:        core/system/boot_guard.h
// Created:     2026-12-14
// Description: Restart-loop protection (Phase 11). A weak battery makes the
//              radio's current peaks pull the supply below the brown-out
//              threshold; the chip resets, boots, starts the radio, and does it
//              again, draining the cells. BootGuard counts consecutive abnormal
//              resets (watchdog, brown-out, panic) in a small record that
//              survives a reset (RTC memory on the ESP32) and answers how long
//              to wait before starting the radio. Pure logic; the port maps its
//              reset reason onto ResetReason and keeps the record.
// ---------------------------------------------------------------------------
#pragma once
#include <chrono>
#include <cstdint>

namespace phone::sys {

enum class ResetReason { PowerOn, Software, Watchdog, Brownout, Panic, Other };

constexpr bool isAbnormal(ResetReason r) noexcept {
  return r == ResetReason::Watchdog || r == ResetReason::Brownout || r == ResetReason::Panic;
}

constexpr std::uint32_t kBootRecordMagic = 0xB007C0DE;

// Lives in memory that survives a reset but not a power cycle. A wrong magic means "never set".
struct BootRecord {
  std::uint32_t magic{0};
  std::uint32_t abnormalResets{0};  // consecutive, since the last healthy run or a power-on
  std::uint32_t lastReason{0};      // ResetReason of the previous boot, for the log
};

struct BootPolicy {
  std::uint32_t freeRetries{1};                       // abnormal resets tolerated with no delay
  std::chrono::seconds firstHoldOff{5};               // delay after the first one beyond that, then doubling
  std::chrono::seconds maxHoldOff{300};
  std::chrono::seconds healthyAfter{60};              // uptime that proves the last start worked
};

struct BootDecision {
  std::chrono::seconds holdOff{0};  // wait this long (feeding the watchdog) before starting Wi-Fi
  std::uint32_t abnormalResets{0};
  bool resetLoop{false};            // two or more in a row: worth telling the user
};

// Call once per boot, as early as possible. Updates `record`.
BootDecision evaluateBoot(ResetReason reason, BootRecord& record, const BootPolicy& policy = {});

// Call after the unit has run for policy.healthyAfter: the next abnormal reset starts a fresh count.
void markHealthy(BootRecord& record);

const char* resetReasonName(ResetReason reason);

}  // namespace phone::sys
