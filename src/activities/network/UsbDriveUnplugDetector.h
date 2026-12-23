#pragma once

#include <cstdint>

// Sample the physical input rail, not charge state or USB bus activity.
// An unsupported sensor or a failed read must never hand the card back.
class UsbDriveUnplugDetector {
 public:
  bool sampleDue(const uint32_t now) const { return !sampled || now - lastSample >= SAMPLE_INTERVAL_MS; }

  bool observe(const uint32_t now, const bool known, const bool present) {
    sampled = true;
    lastSample = now;

    if (known && present) sawPower = true;
    if (!known || present || !sawPower) {
      absencePending = false;
      return false;
    }
    if (!absencePending) {
      absencePending = true;
      absenceStarted = now;
      return false;
    }
    return now - absenceStarted >= ABSENCE_DEBOUNCE_MS;
  }

 private:
  static constexpr uint32_t SAMPLE_INTERVAL_MS = 250;
  static constexpr uint32_t ABSENCE_DEBOUNCE_MS = 500;
  uint32_t lastSample = 0;
  uint32_t absenceStarted = 0;
  bool sampled = false;
  bool sawPower = false;
  bool absencePending = false;
};
