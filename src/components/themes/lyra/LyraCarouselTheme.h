

#pragma once

#ifdef SIMULATOR
#include <EInkDisplay.h>
#endif

#include "components/DeviceUiPanelClass.h"
#include "components/themes/lyra/LyraTheme.h"

class GfxRenderer;

// Lyra Carousel theme metrics (zero runtime cost)
namespace LyraCarouselMetrics {
constexpr ThemeMetrics makeValues() {
  ThemeMetrics v = LyraMetrics::rawDef;
  v.listRowHeight = 35;
  v.menuRowHeight = 64;
  v.menuSpacing = 8;
  v.homeTopPadding = 28;
  v.homeCoverHeight = 600;
  v.homeCoverTileHeight = 660;
  v.homeRecentBooksCount = 3;
  v.keyboardKeyHeight = 56;
  v.keyboardCenteredText = true;
  return v;
}

#if defined(SIMULATOR)
constexpr bool roomyCoverStack = device_ui::isRoomyPanel(EInkDisplay::DISPLAY_WIDTH, EInkDisplay::DISPLAY_HEIGHT);
#elif __has_include(<BoardConfig.h>)
constexpr bool roomyCoverStack =
    device_ui::isRoomyPanel(BoardConfig::DEFAULT_DEVICE.displayWidth, BoardConfig::DEFAULT_DEVICE.displayHeight);
#else
constexpr bool roomyCoverStack = false;
#endif

constexpr ThemeMetrics rawDef = makeValues();
constexpr ThemeMetrics values = scaleDeviceUiMetrics(rawDef);
}  // namespace LyraCarouselMetrics

class LyraCarouselTheme : public LyraTheme {
 public:
  // Max cache geometry for the carousel artwork area.
  static constexpr int kCenterCoverW = 340;
  static constexpr int kCenterCoverH = LyraCarouselMetrics::values.homeCoverHeight - 60;  // 540
  static constexpr int kCenterCoverVisualInset = 10;
  static constexpr int kBaseDisplayCenterW = (kCenterCoverW * 86) / 100;
  static constexpr int kBaseDisplayCenterH = (kCenterCoverH * 86) / 100;
  static constexpr int kDisplayCenterW =
      ((kBaseDisplayCenterW + 24) < kCenterCoverW) ? (kBaseDisplayCenterW + 24) : kCenterCoverW;
  static constexpr int kDisplayCenterH =
      ((kBaseDisplayCenterH + 24) < kCenterCoverH) ? (kBaseDisplayCenterH + 24) : kCenterCoverH;
  // The roomy screen class has a larger preferred stack. The renderer still
  // fits it to the viewport and the space above the footer.
  static constexpr int kPreferredCenterW =
      LyraCarouselMetrics::roomyCoverStack ? kDisplayCenterW * 29 / 20 : kDisplayCenterW;
  static constexpr int kPreferredCenterH = kPreferredCenterW * kDisplayCenterH / kDisplayCenterW;
  // Store a thumbnail at the preferred display size; its dimensions also
  // invalidate older cached carousel frames when the artwork size changes.
  static constexpr int kCenterThumbW = kPreferredCenterW - kCenterCoverVisualInset * 2;
  static constexpr int kCenterThumbH = kPreferredCenterH - kCenterCoverVisualInset * 2;
  static constexpr int kSideCoverW = 200;
  static constexpr int kSideCoverH = LyraCarouselMetrics::values.homeCoverHeight - 210;  // 390

  static int artworkBottom(const GfxRenderer& renderer, Rect rect);
  static void setPreRenderIndex(int idx);
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           const std::function<bool()>& storeCoverBuffer, const BookReadingStats* stats = nullptr,
                           float progressPercent = -1.0f, const GlobalReadingStats* globalStats = nullptr,
                           const char* currentChapterTitle = nullptr) const override;
  // Live footer, shared by direct drawing and cached-artwork restoration.
  void drawReadingProgress(const GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const BookReadingStats* stats, float progressPercent) const;
  void drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                      const std::function<const char*(int index)>& buttonLabel,
                      const std::function<UIIcon(int index)>& rowIcon) const override;
  // Full touch strip used by the carousel menu, including the label below the icons.
  // Home uses this same geometry to consume swipes that start over the menu.
  static Rect buttonMenuTouchRect(const GfxRenderer& renderer, int buttonCount);
  void registerButtonMenuTouchTargets(const GfxRenderer& renderer, int buttonCount) const;
  void drawCarouselBorder(GfxRenderer& renderer, Rect coverRect, const std::vector<RecentBook>& recentBooks,
                          int centerIdx, bool inCarouselRow) const override;
  void drawList(const GfxRenderer& renderer, Rect rect, int itemCount, int selectedIndex,
                const std::function<std::string(int index)>& rowTitle,
                const std::function<std::string(int index)>& rowSubtitle = {},
                const std::function<UIIcon(int index)>& rowIcon = {},
                const std::function<std::string(int index)>& rowValue = {}, bool highlightValue = false,
                const std::function<bool(int index)>& rowDimmed = {},
                const std::function<bool(int index)>& isHeader = {}, int rowHeightScale = 1,
                bool showSelection = true) const override;
};
