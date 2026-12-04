#pragma once

#include <cstdint>

namespace DarkModeSchedule {
constexpr uint8_t kSlotCount = 48;
constexpr uint8_t kDefaultOn = 44;   // 22:00
constexpr uint8_t kDefaultOff = 14;  // 07:00

struct Boundary {
  uint64_t key = 0;
  bool on = false;

  bool isNew(uint64_t applied) const { return key != 0 && key != applied; }
};

// Uses the same fixed, quarter-hour UTC offset as CrossInk's displayed clock.
Boundary latestBoundary(int64_t utcSeconds, uint8_t utcOffsetQ, uint8_t onSlot, uint8_t offSlot);
}  // namespace DarkModeSchedule
