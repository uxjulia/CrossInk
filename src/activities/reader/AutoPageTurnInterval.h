#pragma once

#include <algorithm>
#include <cstdint>

namespace autoPageTurnInterval {
constexpr uint16_t MIN_SECONDS = 5;
constexpr uint16_t MAX_SECONDS = 120;
constexpr int LAST_SLOT = MAX_SECONDS - MIN_SECONDS + 1;

// Slot zero is OFF. The other slots retain every valid saved interval.
constexpr int slotFor(const uint16_t seconds) {
  return seconds == 0 ? 0 : std::clamp(seconds, MIN_SECONDS, MAX_SECONDS) - MIN_SECONDS + 1;
}

constexpr uint16_t secondsFor(const int slot) {
  return slot <= 0 ? 0 : static_cast<uint16_t>(std::min(slot, LAST_SLOT) + MIN_SECONDS - 1);
}
}  // namespace autoPageTurnInterval
