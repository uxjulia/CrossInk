#include "LyraCarouselTheme.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Utf8.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "LyraCarouselVerticalLayout.h"
#include "RecentBooksStore.h"
#include "activities/reader/BookReadingStats.h"
#include "components/TouchRegistry.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/cover.h"
#include "components/icons/readingStatsIcons.h"
#include "fontIds.h"

namespace {
// Cover layout — keep Lyra Carousel's general geometry, but render the books
// with the same visual treatment as Lyra Flow.
constexpr int kCenterCoverMaxW = LyraCarouselTheme::kCenterCoverW;
constexpr int kCenterThumbW = LyraCarouselTheme::kCenterThumbW;
constexpr int kCenterThumbH = LyraCarouselTheme::kCenterThumbH;
constexpr int kSideCoverMaxW = LyraCarouselTheme::kSideCoverW;
constexpr int kSideCoverMaxH = LyraCarouselTheme::kSideCoverH;
constexpr int kCenterCoverVisualInset = LyraCarouselTheme::kCenterCoverVisualInset;
constexpr int kBaseDisplayCenterW = LyraCarouselTheme::kBaseDisplayCenterW;
constexpr int kBaseDisplayCenterH = LyraCarouselTheme::kBaseDisplayCenterH;
constexpr int kDisplayCenterW = LyraCarouselTheme::kDisplayCenterW;
constexpr int kDisplayCenterH = LyraCarouselTheme::kDisplayCenterH;
constexpr int kNearSideW = (kBaseDisplayCenterW * 26) / 100;
constexpr int kFarSideW = (kBaseDisplayCenterW * 21) / 100;
constexpr int kNearSideInnerH = (kBaseDisplayCenterH * 90) / 100;
constexpr int kNearSideOuterH = (kBaseDisplayCenterH * 82) / 100;
constexpr int kFarSideInnerH = (kBaseDisplayCenterH * 84) / 100;
constexpr int kFarSideOuterH = (kBaseDisplayCenterH * 74) / 100;
constexpr int kSideOutlineW = 2;
constexpr int kSideCornerRadius = 5;

constexpr int kTitleFontId = device_ui::compactChromeFontId(UI_12_FONT_ID);
constexpr int kMenuLabelFontId = SMALL_FONT_ID;
constexpr int kDotSize = device_ui::pixels(8);  // px square dot
constexpr int kCoverToDotsGap = device_ui::pixels(8);
constexpr int kDotGap = device_ui::pixels(6);  // px between dots
constexpr int kTitleDrawOffset = device_ui::pixels(5);
constexpr int kTitleBottomGap = device_ui::pixels(12);
constexpr bool kRoomyStack = LyraCarouselMetrics::roomyCoverStack;
constexpr int kMenuLabelTopGap = device_ui::pixels(3);
constexpr int kMenuLabelBottomGap = device_ui::pixels(4);
constexpr int kMenuRowDrop = device_ui::pixels(31);

constexpr int kFooterTopGap = device_ui::pixels(10);
constexpr int kFooterLabelToBarGap = device_ui::pixels(3);
constexpr int kFooterProgressBarHeight = device_ui::pixels(5);
constexpr int kFooterPercentTopGap = device_ui::pixels(2);

constexpr int kCornerRadius = device_ui::pixels(6);
constexpr int kThinOutlineW = 1;    // always-visible outline around centre cover
constexpr int kSelectionLineW = 3;  // thicker outline when centre cover is selected
constexpr int kCenterOutlineW = 4;  // white ring around centre cover

// Icon row uses 32×32 source bitmaps, scaled for dense UI profiles.
constexpr int kMenuIconAssetSize = 32;
constexpr int kMenuIconSize = device_ui::pixels(kMenuIconAssetSize);
constexpr int kMenuIconPad = device_ui::pixels(14);  // symmetric vertical padding → tile height = 60
constexpr int kHighlightPad = device_ui::pixels(7);  // highlight padding around the selected icon
constexpr size_t kMenuLabelBufferSize = 96;
// Row is anchored to the bottom of the screen, just above button hints

struct MenuLayoutMetrics {
  int tileH;
  int tileW;
  int x;
  int width;
  int labelLineHeight;
  int rowY;
  int labelY;
};

MenuLayoutMetrics computeMenuLayout(const GfxRenderer& renderer, int buttonCount) {
  const int tileH = kMenuIconPad + kMenuIconSize + kMenuIconPad;
  const int labelLineHeight = renderer.getLineHeight(kMenuLabelFontId);
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int rowY = safe.y + safe.height - tileH - kMenuLabelTopGap - labelLineHeight - kMenuLabelBottomGap +
                   std::min(kMenuRowDrop, kMenuLabelTopGap + labelLineHeight + kMenuLabelBottomGap);
  return {
      tileH,
      safe.width / buttonCount,
      safe.x,
      safe.width,
      labelLineHeight,
      rowY,
      rowY - kMenuLabelTopGap - labelLineHeight,
  };
}

std::atomic<int> lastCarouselSelectorIndex{-1};
Rect lastCenterCoverRect{0, 0, 0, 0};
Rect cachedCenterCoverRects[LyraCarouselMetrics::values.homeRecentBooksCount];

Rect shrinkCenterCoverRect(const Rect& rect) {
  const int insetWidth = rect.width - kCenterCoverVisualInset * 2;
  const int insetHeight = rect.height - kCenterCoverVisualInset * 2;
  const int width = std::max(0, insetWidth);
  const int height = std::max(0, insetHeight);
  return Rect{rect.x + (rect.width - width) / 2, rect.y + (rect.height - height) / 2, width, height};
}

void removeLastUtf8Codepoint(char* text) {
  if (!text) return;
  const size_t len = strlen(text);
  if (len == 0) return;

  size_t lead = len - 1;
  while (lead > 0 && (static_cast<unsigned char>(text[lead]) & 0xC0) == 0x80) {
    --lead;
  }
  text[lead] = '\0';
}

void fitMenuLabel(const GfxRenderer& renderer, const char* label, int maxWidth, char* out, size_t outSize) {
  if (!out || outSize == 0) return;
  out[0] = '\0';
  if (!label || maxWidth <= 0) return;

  snprintf(out, outSize, "%s", label);
  out[outSize - 1] = '\0';
  const int safeLen = utf8SafeTruncateBuffer(out, static_cast<int>(strlen(out)));
  out[safeLen] = '\0';

  if (renderer.getTextWidth(kMenuLabelFontId, out, EpdFontFamily::REGULAR) <= maxWidth) {
    return;
  }

  constexpr char ellipsis[] = "\xe2\x80\xa6";
  char candidate[kMenuLabelBufferSize];
  while (out[0] != '\0') {
    removeLastUtf8Codepoint(out);
    snprintf(candidate, sizeof(candidate), "%s%s", out, ellipsis);
    candidate[sizeof(candidate) - 1] = '\0';
    if (renderer.getTextWidth(kMenuLabelFontId, candidate, EpdFontFamily::REGULAR) <= maxWidth) {
      snprintf(out, outSize, "%s", candidate);
      out[outSize - 1] = '\0';
      return;
    }
  }

  snprintf(out, outSize, "%s", ellipsis);
  out[outSize - 1] = '\0';
  if (renderer.getTextWidth(kMenuLabelFontId, out, EpdFontFamily::REGULAR) > maxWidth) {
    out[0] = '\0';
  }
}

bool coverFits(const Rect& cover) { return cover.width >= 32 && cover.height >= 32; }

struct BookPlacement {
  Rect cover;
  int titleTop;
};

BookPlacement computeBookPlacement(const GfxRenderer& renderer, Rect rect) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const auto menu = computeMenuLayout(renderer, 1);
  const auto statusConfig = SETTINGS.displayStatusBar.asReaderConfig();
  const int statusBottom = statusConfig.hasTextItems(halClock.isAvailable())
                               ? UITheme::getTopStatusBarY(renderer) + ReaderStatusBarConfig::TOP_TEXT_INSET +
                                     UITheme::getDisplayStatusBarTextHeight(renderer)
                               : rect.y;
  const int beforeCover =
      kTitleDrawOffset + 2 * renderer.getLineHeight(renderer.filenameFontId(kTitleFontId)) + kTitleBottomGap;
  const int footerLineHeight = renderer.getLineHeight(device_ui::compactChromeFontId(UI_10_FONT_ID));
  // Reserve the complete footer (time, bar, percentage) on every frame so
  // the book group does not move when reading time first becomes available.
  const int afterCover = kCoverToDotsGap + kDotSize + kFooterTopGap + 2 * footerLineHeight + kFooterLabelToBarGap +
                         kFooterProgressBarHeight + kFooterPercentTopGap;
  const auto placement = lyra_carousel_layout::place(
      std::max(rect.y, statusBottom), menu.rowY + kMenuIconPad, menu.labelY - device_ui::pixels(4), beforeCover,
      afterCover, LyraCarouselTheme::kPreferredCenterW, LyraCarouselTheme::kPreferredCenterH,
      std::max(0, safe.width - device_ui::pixels(32)));
  return {Rect{safe.x + (safe.width - placement.coverW) / 2, placement.top + beforeCover, placement.coverW,
               placement.coverH},
          placement.top};
}

struct CoverStackLayout {
  Rect center;
  int titleTop;
  int sideY;
  int leftNearX;
  int rightNearX;
  int leftFarX;
  int rightFarX;
  int nearWidth;
  int farWidth;
  int nearInnerH;
  int nearOuterH;
  int farInnerH;
  int farOuterH;
};

CoverStackLayout coverStackLayout(const GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks) {
  const auto placement = computeBookPlacement(renderer, rect);
  const Rect center = placement.cover;
  const auto fit = [height = center.height](const int value) { return value * height / kDisplayCenterH; };
  const int farWidth = fit(kFarSideW);
  const int nearInnerH = fit(kNearSideInnerH);
  const int nearOuterH = fit(kNearSideOuterH);
  const int farInnerH = fit(kFarSideInnerH);
  const int farOuterH = fit(kFarSideOuterH);
  const int sideY = center.y + (center.height - std::max(nearInnerH, nearOuterH)) / 2;
  const int nearOverlap = fit(4);
  const int farOverlap = fit(2);
  const int nearCoverInset = fit(10);
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  int nearWidth = fit(kNearSideW);
  if (kRoomyStack && recentBooks.size() <= 3) {
    // With only one neighboring cover per side, fill more of the space around
    // the centered book, while keeping its perspective and a safe edge margin.
    const int sideRoom = std::min(center.x - safe.x, safe.x + safe.width - center.x - center.width);
    const int fitWidth = std::max(0, sideRoom - device_ui::pixels(12) + nearOverlap + nearCoverInset);
    nearWidth = std::min(center.width * 47 / 100, fitWidth);
  }
  const int baseLeftNearX = center.x - nearWidth + nearOverlap;
  const int baseRightNearX = center.x + center.width - nearOverlap;
  return {center,
          placement.titleTop,
          sideY,
          std::max(safe.x, baseLeftNearX + nearCoverInset),
          std::min(safe.x + safe.width - nearWidth, baseRightNearX - nearCoverInset),
          std::max(safe.x, baseLeftNearX - farWidth + farOverlap),
          std::min(safe.x + safe.width - farWidth, baseRightNearX + nearWidth - farOverlap),
          nearWidth,
          farWidth,
          nearInnerH,
          nearOuterH,
          farInnerH,
          farOuterH};
}

void registerCoverTarget(const GfxRenderer& renderer, int bookIdx, Rect rect, int bookCount, int* registeredIds,
                         int& registeredCount) {
  if (bookIdx < 0 || bookIdx >= bookCount || rect.width <= 0 || rect.height <= 0) return;
  for (int i = 0; i < registeredCount; ++i) {
    if (registeredIds[i] == bookIdx) return;
  }
  if (registeredCount < LyraCarouselMetrics::values.homeRecentBooksCount) {
    registeredIds[registeredCount++] = bookIdx;
  }
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int right = std::min(rect.x + rect.width, safe.x + safe.width);
  const int bottom = std::min(rect.y + rect.height, safe.y + safe.height);
  rect.x = std::max(rect.x, safe.x);
  rect.y = std::max(rect.y, safe.y);
  rect.width = right - rect.x;
  rect.height = bottom - rect.y;
  if (rect.width > 0 && rect.height > 0) TouchRegistry::getInstance().add(rect, bookIdx, TouchRegistry::Cover);
}

void registerCarouselCoverTouchTargets(const GfxRenderer& renderer, Rect rect,
                                       const std::vector<RecentBook>& recentBooks, int centerIdx) {
  const int bookCount = static_cast<int>(recentBooks.size());
  if (bookCount <= 0 || centerIdx < 0 || centerIdx >= bookCount) return;

  const auto stack = coverStackLayout(renderer, rect, recentBooks);
  if (!coverFits(stack.center)) return;
  int registeredIds[LyraCarouselMetrics::values.homeRecentBooksCount] = {-1, -1, -1};
  int registeredCount = 0;

  const int leftNearIdx = (centerIdx + bookCount - 1) % bookCount;
  const int leftFarIdx = (centerIdx + bookCount - 2) % bookCount;
  const int rightNearIdx = (centerIdx + 1) % bookCount;
  const int rightFarIdx = (centerIdx + 2) % bookCount;

  if (bookCount >= 5) {
    registerCoverTarget(renderer, leftFarIdx,
                        Rect{stack.leftFarX, stack.sideY, stack.farWidth, std::max(stack.farInnerH, stack.farOuterH)},
                        bookCount, registeredIds, registeredCount);
  }
  if (bookCount >= 4) {
    registerCoverTarget(renderer, rightFarIdx,
                        Rect{stack.rightFarX, stack.sideY, stack.farWidth, std::max(stack.farOuterH, stack.farInnerH)},
                        bookCount, registeredIds, registeredCount);
  }
  if (bookCount >= 2) {
    registerCoverTarget(
        renderer, leftNearIdx,
        Rect{stack.leftNearX, stack.sideY, stack.nearWidth, std::max(stack.nearInnerH, stack.nearOuterH)}, bookCount,
        registeredIds, registeredCount);
  }
  if (bookCount >= 3) {
    registerCoverTarget(
        renderer, rightNearIdx,
        Rect{stack.rightNearX, stack.sideY, stack.nearWidth, std::max(stack.nearOuterH, stack.nearInnerH)}, bookCount,
        registeredIds, registeredCount);
  }
  registerCoverTarget(renderer, centerIdx, shrinkCenterCoverRect(stack.center), bookCount, registeredIds,
                      registeredCount);
}

void drawPerspectiveOutline(const GfxRenderer& renderer, int x, int y, int width, int leftHeight, int rightHeight) {
  const int maxHeight = std::max(leftHeight, rightHeight);
  const int topLeft = (maxHeight - leftHeight) / 2;
  const int topRight = (maxHeight - rightHeight) / 2;
  const int bottomLeft = topLeft + leftHeight - 1;
  const int bottomRight = topRight + rightHeight - 1;
  const int rightX = x + width - 1;

  renderer.drawLine(x, y + topLeft, rightX, y + topRight, kSideOutlineW, true);
  renderer.drawLine(x, y + bottomLeft, rightX, y + bottomRight, kSideOutlineW, true);
  renderer.fillRect(x, y + topLeft, kSideOutlineW, leftHeight, true);
  renderer.fillRect(rightX - kSideOutlineW + 1, y + topRight, kSideOutlineW, rightHeight, true);
  renderer.fillRect(x, y + maxHeight + 1, width, 2, false);
}

void fillPerspectiveSilhouette(const GfxRenderer& renderer, int x, int y, int width, int leftHeight, int rightHeight) {
  const int maxHeight = std::max(leftHeight, rightHeight);
  renderer.fillRect(x, y, width, maxHeight, false);
  for (int dx = 0; dx < width; ++dx) {
    const int columnHeight = (width <= 1) ? leftHeight : (leftHeight + ((rightHeight - leftHeight) * dx) / (width - 1));
    const int top = y + (maxHeight - columnHeight) / 2;
    renderer.fillRect(x + dx, top, 1, columnHeight, true);
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------
int LyraCarouselTheme::artworkBottom(const GfxRenderer& renderer, Rect rect) {
  const auto cover = computeBookPlacement(renderer, rect).cover;
  return coverFits(cover) ? cover.y + cover.height + kCoverToDotsGap + kDotSize : rect.y;
}

void LyraCarouselTheme::setPreRenderIndex(int idx) {
  lastCarouselSelectorIndex.store(idx, std::memory_order_relaxed);
  if (idx >= 0 && idx < LyraCarouselMetrics::values.homeRecentBooksCount) {
    const Rect cachedRect = cachedCenterCoverRects[idx];
    if (cachedRect.width > 0 && cachedRect.height > 0) lastCenterCoverRect = cachedRect;
  }
}

void LyraCarouselTheme::drawCarouselBorder(GfxRenderer& renderer, Rect coverRect,
                                           const std::vector<RecentBook>& recentBooks, int centerIdx,
                                           bool inCarouselRow) const {
  registerCarouselCoverTouchTargets(renderer, coverRect, recentBooks, centerIdx);
  if (!inCarouselRow || recentBooks.empty()) return;
  const auto cover = computeBookPlacement(renderer, coverRect).cover;
  if (!coverFits(cover)) return;
  const auto borderRect = shrinkCenterCoverRect(cover);
  renderer.drawRoundedRect(borderRect.x, borderRect.y, borderRect.width, borderRect.height, kSelectionLineW,
                           kCornerRadius, true);
}

// ---------------------------------------------------------------------------
// Carousel cover strip
// ---------------------------------------------------------------------------
void LyraCarouselTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect,
                                            const std::vector<RecentBook>& recentBooks, int selectorIndex,
                                            bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                                            const std::function<bool()>& storeCoverBuffer,
                                            const BookReadingStats* stats, float progressPercent,
                                            const GlobalReadingStats* globalStats,
                                            const char* currentChapterTitle) const {
  (void)globalStats;
  (void)currentChapterTitle;
  // Reserved for future use: tells the carousel whether Home restored a cached frame buffer.
  (void)bufferRestored;
  if (recentBooks.empty()) {
    drawEmptyRecents(renderer, rect);
    return;
  }

  const int bookCount = static_cast<int>(recentBooks.size());
  // When navigating the icon row, keep showing the last carousel position —
  // falling back to 0 on first use (lastCarouselSelectorIndex == -1).
  const bool inCarouselRow = (selectorIndex < bookCount);
  const int lastSelectorIndex = lastCarouselSelectorIndex.load(std::memory_order_relaxed);
  int centerIdx = inCarouselRow ? selectorIndex : (lastSelectorIndex >= 0 ? lastSelectorIndex : 0);

  if (centerIdx >= bookCount) {
    centerIdx = bookCount - 1;
    coverRendered = false;
    coverBufferStored = false;
  }

  // cppcheck-suppress knownConditionTrueFalse
  // Reachable as false when navigating the icon row with a previously-set
  // lastCarouselSelectorIndex; cppcheck only models the inCarouselRow=true path.
  if (centerIdx != lastSelectorIndex) {
    coverRendered = false;
    coverBufferStored = false;
  }

  const int screenW = renderer.getScreenWidth();
  const int textMaxWidth = std::min(screenW - 40, (kRoomyStack ? kPreferredCenterW : kCenterCoverMaxW) + 40);
  const auto titleLines =
      renderer.wrappedText(renderer.filenameFontId(kTitleFontId), recentBooks[centerIdx].title.c_str(), textMaxWidth, 2,
                           EpdFontFamily::BOLD);
  const int titleLineHeight = renderer.getLineHeight(renderer.filenameFontId(kTitleFontId));
  const int titleBlockHeight = titleLineHeight * static_cast<int>(titleLines.size());
  const int reservedTitleBlockHeight = titleLineHeight * 2;
  const auto stack = coverStackLayout(renderer, rect, recentBooks);
  const Rect& centerCoverSlotRect = stack.center;
  if (!coverFits(centerCoverSlotRect)) return;

  auto drawCenterCover = [&](int bookIdx, Rect& outRect) -> bool {
    if (bookIdx < 0 || bookIdx >= bookCount) return false;
    const RecentBook& book = recentBooks[bookIdx];
    outRect = shrinkCenterCoverRect(centerCoverSlotRect);

    if (!book.coverBmpPath.empty()) {
      const std::string thumbPath = UITheme::getCoverThumbPath(book.coverBmpPath, kCenterThumbW, kCenterThumbH);
      FsFile file;
      if (Storage.openFileForRead("HOME", thumbPath, file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.getWidth() > 0 && bitmap.getHeight() > 0) {
          const float srcW = static_cast<float>(bitmap.getWidth());
          const float srcH = static_cast<float>(bitmap.getHeight());
          const float srcRatio = srcW / srcH;
          const float safeTargetHeight = outRect.height == 0 ? 1.0f : static_cast<float>(outRect.height);
          const float targetRatio = static_cast<float>(outRect.width) / safeTargetHeight;
          float cropX = 0.0f;
          float cropY = 0.0f;

          if (srcRatio > targetRatio) {
            cropX = std::max(0.0f, 1.0f - (targetRatio / srcRatio));
          } else if (srcRatio < targetRatio) {
            cropY = std::max(0.0f, 1.0f - (srcRatio / targetRatio));
          }

          renderer.fillRect(outRect.x - kCenterOutlineW, outRect.y - kCenterOutlineW,
                            outRect.width + 2 * kCenterOutlineW, outRect.height + 2 * kCenterOutlineW, false);
          renderer.drawBitmap(bitmap, outRect.x, outRect.y, outRect.width, outRect.height, cropX, cropY);
          renderer.maskRoundedRectOutsideCorners(outRect.x, outRect.y, outRect.width, outRect.height, kCornerRadius,
                                                 Color::White);
          file.close();
          return true;
        }
        file.close();
      }
    }

    renderer.fillRect(outRect.x - kCenterOutlineW, outRect.y - kCenterOutlineW, outRect.width + 2 * kCenterOutlineW,
                      outRect.height + 2 * kCenterOutlineW, false);
    renderer.drawRoundedRect(outRect.x, outRect.y, outRect.width, outRect.height, 1, kCornerRadius, true);
    renderer.fillRoundedRect(outRect.x, outRect.y + outRect.height / 3, outRect.width, 2 * outRect.height / 3,
                             kCornerRadius, /*roundTopLeft=*/false, /*roundTopRight=*/false,
                             /*roundBottomLeft=*/true, /*roundBottomRight=*/true, Color::Black);
    constexpr int kFallbackTitlePadX = 14;
    constexpr int kFallbackTitlePadBottom = 14;
    constexpr int kFallbackIconGap = 10;
    const int iconX = outRect.x + outRect.width / 2 - 16;
    const int iconY = outRect.y + outRect.height / 3 + 14;
    renderer.drawIcon(CoverIcon, iconX, iconY, 32, 32);

    const int fallbackTitleX = outRect.x + kFallbackTitlePadX;
    const int fallbackTitleY = iconY + 32 + kFallbackIconGap;
    const int fallbackTitleW = outRect.width - kFallbackTitlePadX * 2;
    const int fallbackTitleH = outRect.y + outRect.height - kFallbackTitlePadBottom - fallbackTitleY;
    const int fallbackLineHeight =
        renderer.getLineHeight(renderer.filenameFontId(device_ui::compactChromeFontId(UI_10_FONT_ID)));
    const int maxFallbackLines = std::clamp(fallbackTitleH / std::max(1, fallbackLineHeight), 1, 4);
    const auto fallbackTitleLines =
        renderer.wrappedText(renderer.filenameFontId(device_ui::compactChromeFontId(UI_10_FONT_ID)), book.title.c_str(),
                             fallbackTitleW, maxFallbackLines, EpdFontFamily::BOLD);
    const int fallbackBlockH = fallbackLineHeight * static_cast<int>(fallbackTitleLines.size());
    int fallbackLineY = fallbackTitleY + std::max(0, (fallbackTitleH - fallbackBlockH) / 2);
    for (const auto& line : fallbackTitleLines) {
      const int lineW = renderer.getTextWidth(renderer.filenameFontId(device_ui::compactChromeFontId(UI_10_FONT_ID)),
                                              line.c_str(), EpdFontFamily::BOLD);
      renderer.drawText(renderer.filenameFontId(device_ui::compactChromeFontId(UI_10_FONT_ID)),
                        fallbackTitleX + (fallbackTitleW - lineW) / 2, fallbackLineY, line.c_str(), false,
                        EpdFontFamily::BOLD);
      fallbackLineY += fallbackLineHeight;
    }
    return false;
  };

  auto drawSideCover = [&](int bookIdx, int x, int width, int leftHeight, int rightHeight) -> bool {
    if (bookIdx < 0 || bookIdx >= bookCount) return false;
    const RecentBook& book = recentBooks[bookIdx];

    if (!book.coverBmpPath.empty()) {
      const std::string thumbPath = UITheme::getCoverThumbPath(book.coverBmpPath, kSideCoverMaxW, kSideCoverMaxH);
      FsFile file;
      if (Storage.openFileForRead("HOME", thumbPath, file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok) {
          const int sideHeight = std::max(leftHeight, rightHeight);
          renderer.fillRect(x, stack.sideY, width, sideHeight, false);
          renderer.drawPerspectiveBitmap(bitmap, x, stack.sideY, width, leftHeight, rightHeight);
          renderer.maskRoundedRectOutsideCorners(x, stack.sideY, width, sideHeight, kSideCornerRadius, Color::White);
          file.close();
          drawPerspectiveOutline(renderer, x, stack.sideY, width, leftHeight, rightHeight);
          return true;
        }
        file.close();
      }
    }

    fillPerspectiveSilhouette(renderer, x, stack.sideY, width, leftHeight, rightHeight);
    renderer.maskRoundedRectOutsideCorners(x, stack.sideY, width, std::max(leftHeight, rightHeight), kSideCornerRadius,
                                           Color::White);
    return false;
  };

  if (!coverRendered) {
    lastCarouselSelectorIndex.store(centerIdx, std::memory_order_relaxed);

    // Clear the entire cover tile to white so stale pixels from old positions
    // don't persist (drawBitmap only sets black pixels, never clears).
    renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);

    // More literal Lyra Flow layout: two visible books per side when available.
    const int leftNearIdx = (centerIdx + bookCount - 1) % bookCount;
    const int leftFarIdx = (centerIdx + bookCount - 2) % bookCount;
    const int rightNearIdx = (centerIdx + 1) % bookCount;
    const int rightFarIdx = (centerIdx + 2) % bookCount;

    if (bookCount >= 5) drawSideCover(leftFarIdx, stack.leftFarX, stack.farWidth, stack.farInnerH, stack.farOuterH);
    if (bookCount >= 4) drawSideCover(rightFarIdx, stack.rightFarX, stack.farWidth, stack.farOuterH, stack.farInnerH);
    if (bookCount >= 2)
      drawSideCover(leftNearIdx, stack.leftNearX, stack.nearWidth, stack.nearInnerH, stack.nearOuterH);
    if (bookCount >= 3)
      drawSideCover(rightNearIdx, stack.rightNearX, stack.nearWidth, stack.nearOuterH, stack.nearInnerH);

    Rect centerCoverRect{};
    drawCenterCover(centerIdx, centerCoverRect);
    lastCenterCoverRect = centerCoverRect;
    if (centerIdx >= 0 && centerIdx < LyraCarouselMetrics::values.homeRecentBooksCount) {
      cachedCenterCoverRects[centerIdx] = centerCoverRect;
    }

    // Title sits above the center cover; wrap to 2 lines and ellipsize on line 2 if needed.
    const int textCenterX = centerCoverRect.x + centerCoverRect.width / 2;
    const int titleVerticalInset = (reservedTitleBlockHeight - titleBlockHeight) / 2;
    int currentTitleY = stack.titleTop + titleVerticalInset + kTitleDrawOffset;
    for (const auto& titleLine : titleLines) {
      const int titleW =
          renderer.getTextWidth(renderer.filenameFontId(kTitleFontId), titleLine.c_str(), EpdFontFamily::BOLD);
      renderer.drawText(renderer.filenameFontId(kTitleFontId), textCenterX - titleW / 2, currentTitleY,
                        titleLine.c_str(), true, EpdFontFamily::BOLD);
      currentTitleY += titleLineHeight;
    }

    // Dots — centred under the displayed centre cover, count = actual book count
    const int dotsY = centerCoverSlotRect.y + centerCoverSlotRect.height + kCoverToDotsGap;
    const int totalDotsW = bookCount * kDotSize + (bookCount - 1) * kDotGap;
    int dotX = centerCoverSlotRect.x + (centerCoverSlotRect.width - totalDotsW) / 2;
    for (int i = 0; i < bookCount; ++i) {
      if (i == centerIdx)
        renderer.fillRect(dotX, dotsY, kDotSize, kDotSize, true);
      else
        renderer.drawRect(dotX, dotsY, kDotSize, kDotSize, true);
      dotX += kDotSize + kDotGap;
    }

    coverBufferStored = storeCoverBuffer();
    coverRendered = coverBufferStored;
  } else if (lastCenterCoverRect.width <= 0 || lastCenterCoverRect.height <= 0) {
    lastCenterCoverRect = shrinkCenterCoverRect(centerCoverSlotRect);
  }

  drawReadingProgress(renderer, rect, recentBooks, stats, progressPercent);

  // Always outline the centre cover at its own edge (white ring sits outside the black line);
  // thicker when the carousel row is active
  registerCarouselCoverTouchTargets(renderer, rect, recentBooks, centerIdx);
  const int outlineW = inCarouselRow ? kSelectionLineW : kThinOutlineW;
  renderer.drawRoundedRect(lastCenterCoverRect.x, lastCenterCoverRect.y, lastCenterCoverRect.width,
                           lastCenterCoverRect.height, outlineW, kCornerRadius, true);
}

void LyraCarouselTheme::drawReadingProgress(const GfxRenderer& renderer, Rect rect,
                                            const std::vector<RecentBook>& recentBooks, const BookReadingStats* stats,
                                            float progressPercent) const {
  if (recentBooks.empty()) return;
  const int screenW = renderer.getScreenWidth();
  const Rect centerCoverSlotRect = computeBookPlacement(renderer, rect).cover;
  if (!coverFits(centerCoverSlotRect)) return;
  const Rect centerCoverRect = shrinkCenterCoverRect(centerCoverSlotRect);
  const int dotsY = centerCoverSlotRect.y + centerCoverSlotRect.height + kCoverToDotsGap;
  // Minimal-style reading progress footer below the cover.
  constexpr int footerLabelFontId = device_ui::compactChromeFontId(UI_10_FONT_ID);
  const int footerLabelLineHeight = renderer.getLineHeight(footerLabelFontId);
  const bool hasStats = (stats != nullptr && stats->sessionCount > 0);
  const bool hasProgress = progressPercent >= 0.0f;
  const int infoY = dotsY + kDotSize + kFooterTopGap;
  const int footerMaxWidth = std::max(0, screenW - 2 * LyraCarouselMetrics::values.contentSidePadding);
  const int footerWidth = std::min(footerMaxWidth, centerCoverRect.width);
  const int footerX = centerCoverRect.x + (centerCoverRect.width - footerWidth) / 2;

  char progressLabel[16] = {};
  int progressLabelW = 0;
  const int progressBarY = infoY + (hasStats ? footerLabelLineHeight + kFooterLabelToBarGap : 0);
  const int progressLabelY = progressBarY + kFooterProgressBarHeight + kFooterPercentTopGap;
  const float clampedProgress = std::clamp(progressPercent, 0.0f, 100.0f);
  if (hasProgress) {
    snprintf(progressLabel, sizeof(progressLabel), "%.0f%%", clampedProgress);
    progressLabelW = renderer.getTextWidth(footerLabelFontId, progressLabel, EpdFontFamily::REGULAR);
  }

  if (hasStats) {
    if (footerWidth > 0) {
      char buf[48];
      BookReadingStats::formatDuration(stats->totalReadingSeconds, buf, sizeof(buf));
      const auto timeLabel = renderer.truncatedText(footerLabelFontId, buf, footerWidth, EpdFontFamily::REGULAR);
      renderer.drawText(footerLabelFontId, footerX, infoY, timeLabel.c_str(), true, EpdFontFamily::REGULAR);
    }
  }

  if (hasProgress) {
    const int filledWidth = std::clamp(static_cast<int>((clampedProgress / 100.0f) * footerWidth), 0, footerWidth);
    renderer.fillRectDither(footerX, progressBarY, footerWidth, kFooterProgressBarHeight, Color::LightGray);
    if (filledWidth > 0) {
      renderer.fillRect(footerX, progressBarY, filledWidth, kFooterProgressBarHeight, true);
    }
    renderer.drawText(footerLabelFontId, footerX + footerWidth - progressLabelW, progressLabelY, progressLabel, true,
                      EpdFontFamily::REGULAR);
  }
}

// ---------------------------------------------------------------------------
// Horizontal icon-only menu row — anchored to bottom of screen
// ---------------------------------------------------------------------------
void LyraCarouselTheme::drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                                       const std::function<const char*(int index)>& buttonLabel,
                                       const std::function<UIIcon(int index)>& rowIcon) const {
  if (buttonCount <= 0) return;
  // Rect is retained by the BaseTheme interface; this carousel menu anchors to the screen bottom.

  const MenuLayoutMetrics metrics = computeMenuLayout(renderer, buttonCount);
  registerButtonMenuTouchTargets(renderer, buttonCount);

  for (int i = 0; i < buttonCount; ++i) {
    const int tileX = metrics.x + i * metrics.tileW;
    const int iconX = tileX + (metrics.tileW - kMenuIconSize) / 2;

    const bool selected = (selectedIndex == i);
    if (selected) {
      const int highlightSize = kMenuIconSize + 2 * kHighlightPad;
      const int highlightY = metrics.rowY + (metrics.tileH - highlightSize) / 2;
      renderer.fillRoundedRect(iconX - kHighlightPad, highlightY, highlightSize, highlightSize, kCornerRadius,
                               Color::Black);
    }

    if (rowIcon != nullptr) {
      const freeink::Icon* bmp = iconForName(rowIcon(i), kMenuIconAssetSize);
      if (bmp != nullptr) {
        const auto& bitmap = uiLucideIcon(*bmp);
        drawLucideUiIcon(renderer, bitmap, tileX + (metrics.tileW - bitmap.w) / 2,
                         metrics.rowY + (metrics.tileH - bitmap.h) / 2, !selected);
      }
    }
  }

  renderer.fillRect(metrics.x, metrics.labelY, metrics.width, metrics.labelLineHeight, false);
  if (selectedIndex >= 0 && selectedIndex < buttonCount && buttonLabel != nullptr) {
    char centeredLabel[kMenuLabelBufferSize];
    fitMenuLabel(renderer, buttonLabel(selectedIndex), metrics.width - device_ui::pixels(40), centeredLabel,
                 sizeof(centeredLabel));
    const int labelWidth = renderer.getTextWidth(kMenuLabelFontId, centeredLabel, EpdFontFamily::REGULAR);
    renderer.drawText(kMenuLabelFontId, metrics.x + (metrics.width - labelWidth) / 2, metrics.labelY + 2, centeredLabel,
                      true, EpdFontFamily::REGULAR);
  }
}

void LyraCarouselTheme::registerButtonMenuTouchTargets(const GfxRenderer& renderer, int buttonCount) const {
  if (buttonCount <= 0) return;
  const MenuLayoutMetrics metrics = computeMenuLayout(renderer, buttonCount);
  const Rect touchRect = buttonMenuTouchRect(renderer, buttonCount);
  for (int i = 0; i < buttonCount; ++i) {
    TouchRegistry::getInstance().add(Rect{metrics.x + i * metrics.tileW, touchRect.y, metrics.tileW, touchRect.height},
                                     i, TouchRegistry::Item);
  }
}

Rect LyraCarouselTheme::buttonMenuTouchRect(const GfxRenderer& renderer, const int buttonCount) {
  if (buttonCount <= 0) return Rect{0, 0, 0, 0};
  const MenuLayoutMetrics metrics = computeMenuLayout(renderer, buttonCount);
  return Rect{metrics.x, metrics.labelY, metrics.width, metrics.rowY + metrics.tileH - metrics.labelY};
}

// ---------------------------------------------------------------------------
// List — solid black highlight, inverted text and icons on selected row
// ---------------------------------------------------------------------------
void LyraCarouselTheme::drawList(const GfxRenderer& renderer, Rect rect, int itemCount, int selectedIndex,
                                 const std::function<std::string(int index)>& rowTitle,
                                 const std::function<std::string(int index)>& rowSubtitle,
                                 const std::function<UIIcon(int index)>& rowIcon,
                                 const std::function<std::string(int index)>& rowValue, bool highlightValue,
                                 const std::function<bool(int index)>& rowDimmed,
                                 const std::function<bool(int index)>& isHeader, const int rowHeightScale,
                                 const bool showSelection) const {
  drawListWithMetrics(renderer, rect, itemCount, selectedIndex, rowTitle, rowSubtitle, rowIcon, rowValue,
                      highlightValue, rowDimmed, isHeader, LyraCarouselMetrics::values, true, rowHeightScale,
                      showSelection);
}
