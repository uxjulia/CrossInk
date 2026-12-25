#pragma once

#if !defined(SIMULATOR) && __has_include(<BoardConfig.h>)
#include <BoardConfig.h>
#endif

#include "fontIds.h"

// The board profile tells us the physical scale of the display. A viewport
// tells layouts how much room they can use; its width in pixels is not a DPI.
namespace device_ui {
constexpr int densityPercentForBoard(const float scale) {
  // Retain the original CrossInk geometry on the existing panel class,
  // including SDK profiles that recommend a modest touch-only bump.
  if (scale < 1.25f) return 100;
  return scale >= 1.5f ? 150 : static_cast<int>(scale * 100.f + 0.5f);
}

#if !defined(SIMULATOR) && __has_include(<BoardConfig.h>)
inline constexpr int densityPercent = densityPercentForBoard(BoardConfig::DEFAULT_DEVICE.uiScale);
#elif defined(SIMULATOR_DEVICE_METALIO_EINK4_PLUS)
inline constexpr int densityPercent = densityPercentForBoard(1.5f);
#else
inline constexpr int densityPercent = 100;
#endif

inline constexpr bool scaled = densityPercent != 100;

// Apply this to authored spacing and targets once. Do not apply it to
// measured text, display insets, or image rectangles measured at runtime.
constexpr int pixels(const int value) { return (value * densityPercent + (value >= 0 ? 50 : -50)) / 100; }

// The available bitmap families are authored at these two density tiers.
constexpr int fontPoints(const int value) { return scaled ? (value * 3 + (value >= 0 ? 1 : -1)) / 2 : value; }

// These slots are independent of Settings' larger font preference. Keep
// their IDs outside the generated reader-font IDs and the fallback aliases.
inline constexpr int kCompactUi10Id = 600102110;
inline constexpr int kCompactUi12Id = 600102112;

constexpr int compactChromeFontId(const int fontId) {
  if constexpr (scaled) {
    if (fontId == SMALL_FONT_ID) return kCompactUi10Id;
    if (fontId == UI_10_FONT_ID) return kCompactUi12Id;
    if (fontId == UI_12_FONT_ID) return UI_10_FONT_ID;  // the native 15 pt slot
  }
  return fontId;
}
}  // namespace device_ui
