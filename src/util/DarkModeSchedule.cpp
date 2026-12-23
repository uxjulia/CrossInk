#include "DarkModeSchedule.h"

namespace DarkModeSchedule {
Boundary latestBoundary(const int64_t utcSeconds, const uint8_t utcOffsetQ, const uint8_t onSlot,
                        const uint8_t offSlot) {
  if (utcSeconds < 1735689600LL || utcSeconds >= 4102444800LL || utcOffsetQ > 104 || onSlot >= kSlotCount ||
      offSlot >= kSlotCount || onSlot == offSlot) {
    return {};
  }

  constexpr int minutesPerDay = 1440;
  const int offsetMinutes = (static_cast<int>(utcOffsetQ) - 48) * 15;
  const int64_t utcMinutes = utcSeconds / 60;
  const int minutesToday = static_cast<int>((utcMinutes + offsetMinutes) % minutesPerDay);
  const int sinceOn = (minutesToday - onSlot * 30 + minutesPerDay) % minutesPerDay;
  const int sinceOff = (minutesToday - offSlot * 30 + minutesPerDay) % minutesPerDay;
  const bool on = sinceOn < sinceOff;
  const auto boundaryMinute = static_cast<uint64_t>(utcMinutes - (on ? sinceOn : sinceOff));

  // Reevaluate an edited schedule even if the boundary instant stayed the same.
  const uint32_t config = (static_cast<uint32_t>(utcOffsetQ) * kSlotCount + onSlot) * kSlotCount + offSlot;
  return {boundaryMinute * (105U * kSlotCount * kSlotCount) + config, on};
}
}  // namespace DarkModeSchedule
