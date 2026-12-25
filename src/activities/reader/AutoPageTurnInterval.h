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

// Keep the automatic clock separate from the manual turn debounce: touching
// the screen can postpone the timer without delaying the swipe's own turn.
class AutoPageTurnDwell {
 public:
  void noteTouch(unsigned long now) { lastTouch = now; }

  bool isDue(unsigned long now, unsigned long interval, unsigned long lastTurn, unsigned long lastRender) const {
    return now - lastTurn >= interval && now - lastRender >= interval && now - lastTouch >= interval;
  }

 private:
  unsigned long lastTouch = 0;
};
