#pragma once

#include <algorithm>

namespace lyra_carousel_layout {
struct Placement {
  int top;
  int coverW;
  int coverH;
};

constexpr Placement place(const int contentTop, const int menuIconTop, const int footerLimit, const int beforeCover,
                          const int afterCover, const int preferredCoverW, const int preferredCoverH,
                          const int maxCoverW) {
  const int bottomLimit = std::min(menuIconTop, footerLimit);
  const int maxCoverH = bottomLimit - contentTop - beforeCover - afterCover;
  if (preferredCoverW <= 0 || preferredCoverH <= 0 || maxCoverW <= 0 || maxCoverH <= 0) return {contentTop, 0, 0};

  // Keep the cover ratio while shortening it on narrow or landscape viewports.
  const int width = std::min({preferredCoverW, maxCoverW, maxCoverH * preferredCoverW / preferredCoverH});
  const int height = width * preferredCoverH / preferredCoverW;
  const int groupHeight = beforeCover + height + afterCover;
  const int centeredTop = contentTop + (menuIconTop - contentTop - groupHeight) / 2;
  // A menu label sits above its icons; it takes priority over exact centering.
  return {std::min(centeredTop, bottomLimit - groupHeight), width, height};
}
}  // namespace lyra_carousel_layout
