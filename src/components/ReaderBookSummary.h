#pragma once

#include <span>
#include <string>

#include "util/ReaderBookProgress.h"

class GfxRenderer;
struct Rect;

// The block below a reader book header: an optional chapter title line and the
// compact progress sub-header, closed by a rule. Shared by the button reader
// menu and the frontlight drawer.
namespace ReaderBookSummary {
// Pass nullptr or "" to omit the chapter line.
int height(const GfxRenderer& renderer, const char* chapter, const char* progress, const ReaderTimeLeftLabels& timeLeft,
           int width);
// Draws at rect's top-left; rect.height is ignored in favor of height().
void draw(const GfxRenderer& renderer, const Rect& rect, const char* chapter, const char* progress,
          const ReaderTimeLeftLabels& timeLeft);
// Draw from pre-wrapped chapter lines, with matching height and progress rule.
int heightForChapterLines(const GfxRenderer& renderer, int count, const char* progress,
                          const ReaderTimeLeftLabels& timeLeft, int width);
void drawChapterLines(const GfxRenderer& renderer, const Rect& rect, std::span<const std::string> chapterLines,
                      const char* progress, const ReaderTimeLeftLabels& timeLeft);
}  // namespace ReaderBookSummary
