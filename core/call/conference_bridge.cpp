#include "call/conference_bridge.h"

#include <algorithm>

namespace phone::call {

bool MixingConferenceBridge::addLeg(LegId id) {
  if (legs_.count(id)) return true;
  if (legs_.size() >= maxLegs_) return false;
  legs_[id];
  return true;
}

void MixingConferenceBridge::pushFrame(LegId id, std::span<const std::int16_t> frame) {
  auto it = legs_.find(id);
  if (it != legs_.end()) it->second.assign(frame.begin(), frame.end());
}

bool MixingConferenceBridge::mixFor(LegId id, std::span<std::int16_t> out) const {
  if (!legs_.count(id)) return false;
  for (std::size_t i = 0; i < out.size(); ++i) {
    std::int32_t sum = 0;
    for (const auto& [other, frame] : legs_) {
      if (other != id && i < frame.size()) sum += frame[i];
    }
    out[i] = static_cast<std::int16_t>(std::clamp<std::int32_t>(sum, -32768, 32767));
  }
  return true;
}

}  // namespace phone::call
