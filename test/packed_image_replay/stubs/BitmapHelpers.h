#pragma once
#include <cstdint>

// Isolate the replay test from embedded storage/FreeRTOS headers.
struct GrayPlanePixel {
  bool write;
  bool black;
};
constexpr GrayPlanePixel grayPlanePixel(uint8_t level, bool msb, bool absolute) {
  if (absolute) return {true, !(level == 3 || level == (msb ? 2 : 1))};
  return {msb ? (level == 1 || level == 2) : level == 1, false};
}
