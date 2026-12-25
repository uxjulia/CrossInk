

#pragma once

#include "components/themes/lyra/LyraTheme.h"

class GfxRenderer;

namespace Lyra3CoversMetrics {
constexpr ThemeMetrics rawDef = [] {
  ThemeMetrics v = LyraMetrics::rawDef;
  v.menuRowHeight = 46;
  v.homeCoverTileHeight = 300;
  v.homeRecentBooksCount = 3;
  v.keyboardKeyHeight = 56;
  v.keyboardCenteredText = true;
  return v;
}();
constexpr ThemeMetrics values = scaleDeviceUiMetrics(rawDef);
}  // namespace Lyra3CoversMetrics

class Lyra3CoversTheme : public LyraTheme {
 public:
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           const std::function<bool()>& storeCoverBuffer, const BookReadingStats* stats = nullptr,
                           float progressPercent = -1.0f, const GlobalReadingStats* globalStats = nullptr,
                           const char* currentChapterTitle = nullptr) const override;
};
