#pragma once
#include <cstdint>
struct TestSettings {
  bool trackReadingStats = true;
  bool shouldTrackReadingStats() const { return trackReadingStats; }
  uint8_t clockUtcOffsetQ = 48;
};
inline TestSettings SETTINGS;
