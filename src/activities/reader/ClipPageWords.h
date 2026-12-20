#pragma once

#include <algorithm>
#include <string_view>

#include "PageWordGeometry.h"
#include "WordRef.h"

namespace ClipPageWords {

// Visit in selection order, retaining the layout ordinals used by saved highlights.
// The text is borrowed from the deserialized page only for the duration of the visitor.
template <typename Visitor>
bool visit(const Page& page, const GfxRenderer& renderer, int font, int pageIdx, int marginLeft, int marginTop,
           Visitor&& visitor) {
  size_t order = 0;
  size_t ordinal = 0;
  const int defaultHeight = renderer.getLineHeight(font);
  int previousX = 0, previousY = 0;
  bool hasPreviousLine = false, previousHyphen = false;
  auto lineVisitor = [&](const PageTextLine& line) {
    const auto& block = *line.block;
    const int count = block.wordCount();
    const auto geometry = [&](int index) {
      std::string_view text(block.wordText(index));
      if (text.starts_with("\xe2\x80\x83")) text.remove_prefix(3);
      if (text.find_first_not_of(" \t\r\n") == std::string_view::npos) return PageWordGeometry{};
      return pageWordGeometry(renderer, font, line, block, index);
    };
    int first = 0;
    while (first < count && geometry(first).width <= 0) ++first;
    if (first == count) return true;

    const bool rtl = block.getBlockStyle().isRtl;
    const int firstX = marginLeft + line.xPos + geometry(first).xOffset;
    const int y = marginTop + line.yPos;
    const bool indent = hasPreviousLine && y != previousY && firstX > previousX + defaultHeight / 2 && !previousHyphen;
    if (!hasPreviousLine || y != previousY) {
      previousX = firstX;
      previousY = y;
      hasPreviousLine = true;
    }
    if (rtl) {
      for (int i = first; i < count; ++i)
        if (geometry(i).width > 0) ++ordinal;
    }
    size_t rtlOrdinal = ordinal;
    bool lastSeen = false;
    for (int i = rtl ? count - 1 : first; i >= first && i < count; i += rtl ? -1 : 1) {
      const auto bounds = geometry(i);
      if (bounds.width <= 0) continue;
      const auto text = std::string_view(block.wordText(i));
      if (!rtl || !lastSeen) previousHyphen = !text.empty() && text.back() == '-';
      lastSeen = true;
      const size_t layoutOrdinal = rtl ? --rtlOrdinal : ordinal++;
      if (layoutOrdinal > UINT16_MAX) return false;
      WordRef word;
      word.x = marginLeft + line.xPos + bounds.xOffset;
      word.y = y;
      word.w = bounds.width;
      word.h = line.lineHeight > 0 ? line.lineHeight : defaultHeight;
      word.pageIdx = pageIdx;
      word.pageWordIndex = static_cast<uint16_t>(layoutOrdinal);
      word.tableSelection = line.tableSelection;
      word.style = static_cast<EpdFontFamily::Style>(block.wordStyle(i) & ~EpdFontFamily::UNDERLINE);
      word.lineIsRtl = rtl;
      word.endsWithInsertedHyphen = block.wordEndsWithInsertedHyphen(i);
      word.paragraphStart = i == first && (indent || text.starts_with("\xe2\x80\x83"));
      word.followsWordInBlock = i > first;
      word.hasSpaceBefore = block.wordHasSpaceBefore(i);
      for (int j = i - 1; j >= 0 && geometry(j).width <= 0; --j) {
        const std::string_view skipped(block.wordText(j));
        word.hasSpaceBefore |= block.wordHasSpaceBefore(j) ||
                               (!skipped.empty() && skipped.find_first_not_of(" \t\r\n") == std::string_view::npos);
      }
      word.trackingJoinSlack = (std::clamp<int>(block.getCharacterSpacing(), 0, 5) + 1) / 2;
      const auto source = block.wordSourceRange(i);
      word.sourceStart = source.start;
      word.sourceEnd = source.end;
      if (!visitor(order++, word, text)) return false;
    }
    return true;
  };
  return page.forEachTextLine(
      [](const PageTextLine& line, void* context) { return (*static_cast<decltype(lineVisitor)*>(context))(line); },
      &lineVisitor);
}

}  // namespace ClipPageWords
