#pragma once

#include <cstdint>

namespace jpegSampling {
struct InteriorRange {
  int start;
  int end;
};

// Match the inverse scale used by the sampler, not its independently rounded
// forward scale. Pixels outside this range require both source taps clamped.
inline InteriorRange interiorRange(int start, int end, int blockX, int validW, int32_t inverseScale) {
  const auto sourceX = [inverseScale](int x) { return (int64_t{x} * inverseScale) >> 16; };
  while (start < end && sourceX(start) < blockX) ++start;
  while (end > start && sourceX(end - 1) >= blockX + validW - 1) --end;
  return {start, end};
}
}  // namespace jpegSampling
