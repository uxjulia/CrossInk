#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <string_view>

#include "AppCapabilities.h"
#include "components/UIThemeTokens.h"
#include "fontIds.h"

// Reserve space for the wrapped note above the list without creating a focusable row.
// The same UTF-8-aware layout runs both the measurement and the actual paint.
template <typename Screen>
bool drawSettingsHelpText(Screen& screen, const GfxRenderer& renderer, const int16_t sidePadding, const char* text,
                          const int16_t reservedHeight = 0, const bool reserveRow = true) {
  namespace fui = freeink::ui;
  const auto body = screen.body();
  auto style = screen.theme().smallText;
  style.bold = false;
  const int16_t textWidth = static_cast<int16_t>(body.width - 2 * sidePadding);
  const int16_t gap = screen.theme().spaceSm;
  // Long translations may need more room than four lines. Keep at least one
  // complete settings row available; the list can scroll normally below it.
  const int16_t available = body.height -
                            (reserveRow ? uiListRowHeight(screen.theme(), UiListRowType::SingleLine) : 0) - gap -
                            reservedHeight;
  if (textWidth <= 0 || available <= 0) return false;

  const auto tryDraw = [&](fui::DrawTarget& target, bool allowTruncation) {
    const int16_t lineHeight = target.lineHeight(style.font);
    if (lineHeight <= 0 || available < lineHeight) return false;
    const auto maxLines = static_cast<uint8_t>(std::min<int>(available / lineHeight, 16));
    style.maxLines = maxLines;
    int16_t rows = 0;
    bool complete = true;
    fui::layoutText(target, fui::Rect{0, 0, textWidth, 1}, text, style, [&](const char* line, fui::Rect) {
      ++rows;
      // This note has no literal ellipsis; layoutText appends one only when the
      // allotted lines run out, so try a smaller font before losing any text.
      if (std::string_view(line).ends_with("\xE2\x80\xA6")) complete = false;
    });
    if (!rows || (!complete && !allowTruncation)) return false;
    auto rect = screen.takeTop(static_cast<int16_t>(rows * lineHeight), gap);
    rect.x = static_cast<int16_t>(rect.x + sidePadding);
    rect.width = textWidth;
    auto lineStyle = style;
    lineStyle.maxLines = 1;
    // Draw the individual measured runs rather than wrapping again in the
    // renderer, whose legacy wrapper truncates unbroken CJK/long words.
    fui::layoutText(target, rect, text, style, [&](const char* line, fui::Rect lineRect) {
      target.text(fui::Rect{rect.x, lineRect.y, rect.width, lineRect.height}, line, lineStyle);
    });
    return complete;
  };

  if (tryDraw(screen.target(), false)) return true;
  // In a particularly short viewport, keep the user's normal font for the
  // actual menu rows and use a compact font only for the explanatory note.
  fui::GfxRendererTarget compact(renderer);
  compact.setFont(style.font, UI_10_FONT_ID);
  if (tryDraw(compact, false)) return true;
  compact.setFont(style.font, SMALL_FONT_ID);
  return tryDraw(compact, true);
}

#if CROSSINK_APP_METALIO_GESTURE_GUIDE
// The Metalio controller may report only one contact when fingertips are across
// the short edge. These are the same physical contact positions in both reader
// orientations; the diagrams do not prescribe the direction of a swipe.
template <typename Screen>
bool drawMetalioGestureGuide(Screen& screen, const GfxRenderer& renderer, const int16_t sidePadding,
                             const int16_t longEdge) {
  const int16_t gap = screen.theme().spaceSm;
  const bool complete =
      drawSettingsHelpText(screen, renderer, sidePadding, tr(STR_METALIO_GESTURE_HELP), longEdge + gap, false);
  const auto rect = screen.takeTop(longEdge, gap);
  const int shortEdge = longEdge * 9 / 16;
  const int radius = std::max(3, longEdge / 17);
  const int spacing = longEdge / 6;
  const int outline = std::max(1, longEdge / 60);
  const int centerY = rect.y + rect.height / 2;
  const int centerX = rect.x + rect.width / 2;
  const int groupWidth = shortEdge + longEdge + spacing;
  const int portraitX = centerX - groupWidth / 2 + shortEdge / 2;
  const int landscapeX = centerX + groupWidth / 2 - longEdge / 2;
  const auto dot = [&](int x, int y) {
    renderer.fillRoundedRect(x - radius, y - radius, radius * 2, radius * 2, radius, Color::Black);
  };
  renderer.drawRect(portraitX - shortEdge / 2, centerY - longEdge / 2, shortEdge, longEdge, outline, true);
  dot(portraitX, centerY - spacing);
  dot(portraitX, centerY + spacing);
  renderer.drawRect(landscapeX - longEdge / 2, centerY - shortEdge / 2, longEdge, shortEdge, outline, true);
  dot(landscapeX - spacing, centerY);
  dot(landscapeX + spacing, centerY);
  return complete;
}

// Render the guide after the last row, if everything fits. Otherwise a further
// swipe/Next from the last settings page shows the guide on its own final page.
// Rows retain absolute actionValue IDs even when rendering a sliced tail.
template <typename Screen>
bool drawMetalioGestureFooter(Screen& screen, const GfxRenderer& renderer, const int16_t sidePadding,
                              const freeink::ui::ListProps& props, const bool footerPage) {
  namespace fui = freeink::ui;
  const auto body = screen.body();
  const int16_t gap = screen.theme().spaceSm;
  const int16_t longEdge = static_cast<int16_t>(std::min({160, (body.width - 2 * sidePadding) / 4, body.height / 4}));
  if (longEdge < 36) return false;
  auto style = screen.theme().smallText;
  style.bold = false;
  style.maxLines = 16;
  const int16_t width = body.width - 2 * sidePadding;
  int lines = 0;
  bool complete = true;
  fui::layoutText(screen.target(), fui::Rect{0, 0, width, 1}, tr(STR_METALIO_GESTURE_HELP), style,
                  [&](const char* line, fui::Rect) {
                    ++lines;
                    if (std::string_view(line).ends_with("\xE2\x80\xA6")) complete = false;
                  });
  const int guideHeight = lines * screen.target().lineHeight(style.font) + longEdge + 4 * gap + 1;
  if (!complete || !lines) {
    return footerPage && drawMetalioGestureGuide(screen, renderer, sidePadding, longEdge);
  }
  auto drawTail = [&](uint16_t first, bool render) {
    auto tail = props;
    tail.items += first;
    tail.count -= first;
    tail.selectedIndex = !footerPage && props.selectedIndex >= first ? props.selectedIndex - first : -1;
    tail.topIndex = 0;
    const auto themed = screen.resolveListProps(tail);
    const int height = fui::listContentHeight(screen.target(), nullptr, body, themed);
    if (height + guideHeight > body.height) return false;
    if (render && tail.count) {
      screen.list(tail, static_cast<int16_t>(height));
      screen.spacer(gap);
      auto rule = screen.takeTop(1, gap);
      rule.x += sidePadding;
      rule.width -= 2 * sidePadding;
      if (rule.width > 0) screen.target().fill(rule, fui::Paint::solid(fui::Color::Black));
    }
    return true;
  };
  uint16_t first = props.topIndex;
  if (footerPage) {
    // Keep as many trailing real settings as fit above the guide. The last page
    // remains scrollable in either direction, even if no row fits here.
    first = props.count;
    while (first > 0 && drawTail(first - 1, false)) --first;
    if (first == props.count) return drawMetalioGestureGuide(screen, renderer, sidePadding, longEdge);
  }
  if (!drawTail(first, true)) return false;
  return drawMetalioGestureGuide(screen, renderer, sidePadding, longEdge);
}
#endif
