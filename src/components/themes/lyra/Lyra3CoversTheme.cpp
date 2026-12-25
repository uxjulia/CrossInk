#include "Lyra3CoversTheme.h"

#include <GfxRenderer.h>
#include <HalStorage.h>

#include <cstdint>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "components/TouchRegistry.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"

// Internal constants
namespace {
constexpr int hPaddingInSelection = 8;
constexpr int cornerRadius = 6;
}  // namespace

void Lyra3CoversTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                           int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                           bool& bufferRestored, const std::function<bool()>& storeCoverBuffer,
                                           const BookReadingStats* /*stats*/, float /*progressPercent*/,
                                           const GlobalReadingStats* /*globalStats*/,
                                           const char* /*currentChapterTitle*/) const {
  const int tileWidth = (rect.width - 2 * Lyra3CoversMetrics::values.contentSidePadding) / 3;
  const int tileY = rect.y;
  const int coverPadding = device_ui::pixels(hPaddingInSelection);
  const int titleInsetY = device_ui::pixels(5);
  const int titleFont = renderer.filenameFontId(device_ui::compactChromeFontId(SMALL_FONT_ID));
  const bool hasContinueReading = !recentBooks.empty();

  // Draw book card regardless, fill with message based on `hasContinueReading`
  // Draw cover image as background if available (inside the box)
  // Only load from SD on first render, then use stored buffer
  if (hasContinueReading) {
    if (!coverRendered) {
      for (int i = 0;
           i < std::min(static_cast<int>(recentBooks.size()), Lyra3CoversMetrics::values.homeRecentBooksCount); i++) {
        std::string coverPath = recentBooks[i].coverBmpPath;
        bool hasCover = true;
        const int tileX =
            (device_ui::scaled ? rect.x : 0) + Lyra3CoversMetrics::values.contentSidePadding + tileWidth * i;
        if (coverPath.empty()) {
          hasCover = false;
        } else {
          const std::string coverBmpPath =
              UITheme::getCoverThumbPath(coverPath, Lyra3CoversMetrics::values.homeCoverHeight);

          // First time: load cover from SD and render
          HalFile file;
          if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
            Bitmap bitmap(file);
            if (bitmap.parseHeaders() == BmpReaderError::Ok) {
              float coverHeight = static_cast<float>(bitmap.getHeight());
              float coverWidth = static_cast<float>(bitmap.getWidth());
              float ratio = coverWidth / coverHeight;
              const float tileRatio = static_cast<float>(tileWidth - 2 * coverPadding) /
                                      static_cast<float>(Lyra3CoversMetrics::values.homeCoverHeight);
              float cropX = 1.0f - (tileRatio / ratio);

              renderer.drawBitmap(bitmap, tileX + coverPadding, tileY + coverPadding, tileWidth - 2 * coverPadding,
                                  Lyra3CoversMetrics::values.homeCoverHeight, cropX);
            } else {
              hasCover = false;
            }
            file.close();
          }
        }
        // Draw either way
        renderer.drawRect(tileX + coverPadding, tileY + coverPadding, tileWidth - 2 * coverPadding,
                          Lyra3CoversMetrics::values.homeCoverHeight, true);

        if (!hasCover) {
          // Render empty cover
          renderer.fillRect(tileX + coverPadding,
                            tileY + coverPadding + (Lyra3CoversMetrics::values.homeCoverHeight / 3),
                            tileWidth - 2 * coverPadding, 2 * Lyra3CoversMetrics::values.homeCoverHeight / 3, true);
          drawLucideIcon(renderer, icon_book_open_32, tileX + coverPadding + 24, tileY + coverPadding + 24);
        }
      }

      coverBufferStored = storeCoverBuffer();
      coverRendered = coverBufferStored;  // Only consider it rendered if we successfully stored the buffer
    }

    for (int i = 0; i < std::min(static_cast<int>(recentBooks.size()), Lyra3CoversMetrics::values.homeRecentBooksCount);
         i++) {
      bool bookSelected = (selectorIndex == i);

      const int tileX =
          (device_ui::scaled ? rect.x : 0) + Lyra3CoversMetrics::values.contentSidePadding + tileWidth * i;
      const int targetHeight = Lyra3CoversMetrics::values.homeCoverHeight + coverPadding +
                               renderer.getLineHeight(device_ui::scaled ? titleFont : SMALL_FONT_ID) * 3;
      TouchRegistry::getInstance().add(Rect{tileX, tileY, tileWidth, targetHeight}, i, TouchRegistry::Cover);

      const int maxLineWidth = tileWidth - 2 * coverPadding;

      auto titleLines = renderer.wrappedText(titleFont, recentBooks[i].title.c_str(), maxLineWidth, 3);

      const int titleLineHeight = renderer.getLineHeight(titleFont);
      const int dynamicBlockHeight = static_cast<int>(titleLines.size()) * titleLineHeight;
      // Add a little padding below the text inside the selection box just like the top padding (5 + hPaddingSelection)
      const int dynamicTitleBoxHeight = dynamicBlockHeight + coverPadding + titleInsetY;

      if (bookSelected) {
        // Draw selection box
        renderer.fillRoundedRect(tileX, tileY, tileWidth, coverPadding, cornerRadius, true, true, false, false,
                                 Color::LightGray);
        renderer.fillRectDither(tileX, tileY + coverPadding, coverPadding, Lyra3CoversMetrics::values.homeCoverHeight,
                                Color::LightGray);
        renderer.fillRectDither(tileX + tileWidth - coverPadding, tileY + coverPadding, coverPadding,
                                Lyra3CoversMetrics::values.homeCoverHeight, Color::LightGray);
        renderer.fillRoundedRect(tileX, tileY + Lyra3CoversMetrics::values.homeCoverHeight + coverPadding, tileWidth,
                                 dynamicTitleBoxHeight, cornerRadius, false, false, true, true, Color::LightGray);
      }

      int currentY = tileY + Lyra3CoversMetrics::values.homeCoverHeight + coverPadding + titleInsetY;
      for (const auto& line : titleLines) {
        renderer.drawText(titleFont, tileX + coverPadding, currentY, line.c_str(), true);
        currentY += titleLineHeight;
      }
    }
  } else {
    drawEmptyRecents(renderer, rect);
  }
}
