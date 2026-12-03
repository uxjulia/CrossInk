#pragma once

#include <cstddef>
#include <cstdint>

namespace pluginevents {

// One budget spans both sleep drains. No extra requests start at zero slots,
// but hitting that count never cancels the request already using the last slot.
class SleepDrainBudget {
 public:
  SleepDrainBudget(size_t attempts, uint32_t started, uint32_t durationMs)
      : remaining_(attempts), started_(started), durationMs_(durationMs) {}

  uint32_t remainingTime(uint32_t now) const {
    const uint32_t elapsed = now - started_;  // millis() may wrap.
    return elapsed < durationMs_ ? durationMs_ - elapsed : 0;
  }
  bool available(uint32_t now) const { return remaining_ != 0 && remainingTime(now) != 0; }
  bool beginAttempt(uint32_t now) {
    if (!available(now)) return false;
    --remaining_;
    return true;
  }

 private:
  size_t remaining_;
  const uint32_t started_;
  const uint32_t durationMs_;
};

}  // namespace pluginevents
