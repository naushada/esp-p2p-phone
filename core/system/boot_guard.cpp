#include "system/boot_guard.h"

#include <algorithm>

namespace phone::sys {

BootDecision evaluateBoot(ResetReason reason, BootRecord& record, const BootPolicy& policy) {
  if (record.magic != kBootRecordMagic) record = BootRecord{kBootRecordMagic, 0, 0};  // first boot after a power cycle
  record.lastReason = static_cast<std::uint32_t>(reason);

  if (reason == ResetReason::PowerOn) {
    record.abnormalResets = 0;  // fresh supply: the previous history says nothing about it
  } else if (isAbnormal(reason)) {
    ++record.abnormalResets;
  } else {
    record.abnormalResets = 0;  // a deliberate restart (OTA, config change) is not a fault
  }

  BootDecision d;
  d.abnormalResets = record.abnormalResets;
  d.resetLoop = record.abnormalResets >= 2;
  if (record.abnormalResets > policy.freeRetries) {
    // first beyond the free ones waits firstHoldOff, then it doubles, capped
    const std::uint32_t steps = record.abnormalResets - policy.freeRetries - 1;
    auto hold = policy.firstHoldOff;
    for (std::uint32_t i = 0; i < steps && hold < policy.maxHoldOff; ++i) hold *= 2;
    d.holdOff = std::min(hold, policy.maxHoldOff);
  }
  return d;
}

void markHealthy(BootRecord& record) {
  record.magic = kBootRecordMagic;
  record.abnormalResets = 0;
}

const char* resetReasonName(ResetReason reason) {
  switch (reason) {
    case ResetReason::PowerOn: return "power-on";
    case ResetReason::Software: return "software";
    case ResetReason::Watchdog: return "watchdog";
    case ResetReason::Brownout: return "brown-out";
    case ResetReason::Panic: return "panic";
    case ResetReason::Other: return "other";
  }
  return "other";
}

}  // namespace phone::sys
