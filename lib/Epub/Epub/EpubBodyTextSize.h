#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "EpubRenderMode.h"

// The size layout gives most of the prose, where 256 is the reader's own size.
// Dividing by it makes the main text match that size.
// Balanced mode ignores some CSS rules, so each lookup has its own answer.
struct EpubBodyTextSize {
  static constexpr size_t LOOKUPS = 2;
  // Added when html is smaller than the reader's size, usually to make rem units
  // convenient. Such books need sizes resolved before the smallest size is applied.
  static constexpr uint16_t SMALL_ROOT = 0x8000;
  static constexpr uint16_t size(const uint16_t scale) { return scale & ~SMALL_ROOT; }
  static constexpr size_t lookup(const EpubRenderMode mode) { return mode == EpubRenderMode::CrossInkDefault ? 0 : 1; }

  std::array<uint16_t, LOOKUPS> scales{256, 256};
  std::array<uint32_t, LOOKUPS> bytes{};
};

// Each mode sees different CSS and may have different visible chapters.
struct BodyTextSamples {
  static constexpr uint32_t minProseBytes = 1000;
  struct Votes {
    uint16_t first = 0;
    uint16_t second = 0;
    uint16_t agreed = 0;
    void add(uint16_t scale) {
      if (!first)
        first = scale;
      else if (scale == first || scale == second)
        agreed = scale;
      else
        second = scale;
    }
    uint16_t result() const {
      if (agreed) return agreed;
      return first && !second ? first : 256;
    }
  };
  Votes prose, brief;
  void add(uint16_t scale, uint32_t bytes) {
    if (bytes >= minProseBytes)
      prose.add(scale);
    else if (bytes)
      brief.add(scale);
  }
  bool settled() const { return prose.first == 256 || prose.agreed; }
  uint16_t result() const {
    if (prose.first == 256) return 256;
    return prose.first ? prose.result() : brief.result();
  }
};
