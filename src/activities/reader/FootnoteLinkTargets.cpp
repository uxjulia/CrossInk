#include "FootnoteLinkTargets.h"

#include <Epub/Page.h>
#include <GfxRenderer.h>

#include <algorithm>

FootnoteLinkTargets buildFootnoteLinkTargets(const Page& page, const std::vector<FootnoteEntry>& footnotes,
                                             const GfxRenderer& renderer, const int fontId, const int marginTop,
                                             const int marginLeft) {
  FootnoteLinkTargets targets{};
  if (footnotes.empty()) return targets;

  const auto include = [&](uint8_t linkId, int x, int y, int width, int height) {
    if (!linkId || width <= 0 || height <= 0) return;
    const auto footnoteIt = std::find_if(footnotes.begin(), footnotes.end(),
                                         [linkId](const FootnoteEntry& entry) { return entry.linkId == linkId; });
    if (footnoteIt == footnotes.end()) return;
    const size_t footnoteIndex = static_cast<size_t>(footnoteIt - footnotes.begin());
    if (footnoteIndex >= targets.size()) return;

    auto& target = targets[footnoteIndex];
    if (target.width <= 0 || target.height <= 0) {
      target = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width),
                static_cast<int16_t>(height)};
      return;
    }

    const int left = std::min<int>(target.x, x);
    const int top = std::min<int>(target.y, y);
    const int right = std::max<int>(target.x + target.width, x + width);
    const int bottom = std::max<int>(target.y + target.height, y + height);
    target = {static_cast<int16_t>(left), static_cast<int16_t>(top), static_cast<int16_t>(right - left),
              static_cast<int16_t>(bottom - top)};
  };

  for (const auto& element : page.elements) {
    if (!element) continue;
    if (element->getTag() == TAG_PageImage) {
      const auto& image = static_cast<const PageImage&>(*element);
      include(image.getLinkId(), marginLeft + image.xPos, marginTop + image.yPos, image.getImageBlock().getWidth(),
              image.getImageBlock().getHeight());
      continue;
    }
    if (element->getTag() != TAG_PageLine) continue;
    const auto& line = static_cast<const PageLine&>(*element);
    if (!line.getBlock()) continue;

    const auto& block = *line.getBlock();
    const int lineFontId = block.resolvedFontId(renderer, fontId);
    const int lineHeight =
        block.getBlockStyle().lineHeight ? block.getBlockStyle().lineHeight : block.maxLineHeight(renderer, lineFontId);
    for (uint16_t wordIndex = 0; wordIndex < block.wordCount(); ++wordIndex) {
      const uint8_t linkId = block.wordLinkId(wordIndex);
      if (linkId == 0) continue;

      const auto style = static_cast<EpdFontFamily::Style>(block.wordStyle(wordIndex) & ~EpdFontFamily::UNDERLINE);
      const int wordX = marginLeft + line.xPos + block.wordXpos(wordIndex);
      const int wordY = marginTop + line.yPos + block.wordYOffset(renderer, lineFontId, wordIndex);
      const int wordFontId = block.wordFontId(renderer, lineFontId, wordIndex);
      int wordWidth = renderer.getTextAdvanceX(wordFontId, block.visibleWordText(wordIndex), style, 0,
                                               block.getCharacterSpacing(), block.displayForm(wordIndex));
      if (wordIndex + 1 < block.wordCount() && block.wordXpos(wordIndex + 1) > block.wordXpos(wordIndex)) {
        wordWidth = std::min(wordWidth, static_cast<int>(block.wordXpos(wordIndex + 1) - block.wordXpos(wordIndex)));
      }
      if (wordWidth <= 0) continue;

      include(linkId, wordX, wordY, wordWidth, lineHeight);
    }
  }
  return targets;
}
