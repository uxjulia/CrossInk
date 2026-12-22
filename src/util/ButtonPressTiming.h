#pragma once

#include <cstdint>

namespace ButtonPressTiming {
// Zero means the original, per-input default. Custom values are milliseconds.
struct Range {
  uint16_t min;
  uint16_t max;
  uint16_t step;
  uint16_t primaryDefault;

  constexpr bool valid(const int value) const {
    return value == 0 || (value >= min && value <= max && (value - min) % step == 0);
  }
  constexpr uint16_t normalize(const int value) const { return valid(value) ? static_cast<uint16_t>(value) : 0; }
  constexpr uint16_t effective(const int value, const uint16_t original) const {
    const auto normalized = normalize(value);
    return normalized ? normalized : original;
  }

  // Insert a distinct Default notch next to the primary default value so
  // selecting that exact duration explicitly remains possible.
  constexpr int defaultIndex() const { return (primaryDefault - min) / step; }
  constexpr int maxIndex() const { return (max - min) / step + 1; }
  constexpr int index(const int value) const {
    const auto normalized = normalize(value);
    if (!normalized) return defaultIndex();
    const int i = (normalized - min) / step;
    return i + (i >= defaultIndex() ? 1 : 0);
  }
  constexpr uint16_t value(const int i) const {
    if (i < 0 || i > maxIndex() || i == defaultIndex()) return 0;
    return static_cast<uint16_t>(min + (i - (i > defaultIndex() ? 1 : 0)) * step);
  }
};

inline constexpr uint16_t READER_LONG_MS = 600;
inline constexpr uint16_t BACK_LONG_MS = 1000;
inline constexpr uint16_t POWER_LONG_MS = 400;
inline constexpr uint16_t DOUBLE_MS = 220;
inline constexpr uint16_t HOME_DOUBLE_MS = 300;
inline constexpr Range LONG{250, 1200, 50, READER_LONG_MS};
inline constexpr Range DOUBLE{100, 500, 20, DOUBLE_MS};
}  // namespace ButtonPressTiming
