#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>

#include <algorithm>
#include <string_view>

#include "components/UIThemeTokens.h"
#include "fontIds.h"

// Reserve space for the wrapped note above the list without creating a focusable row.
// The same UTF-8-aware layout runs both the measurement and the actual paint.
template <typename Screen>
bool drawSettingsHelpText(Screen& screen, const GfxRenderer& renderer, const int16_t sidePadding, const char* text) {
  namespace fui = freeink::ui;
  const auto body = screen.body();
  auto style = screen.theme().smallText;
  style.bold = false;
  const int16_t textWidth = static_cast<int16_t>(body.width - 2 * sidePadding);
  const int16_t gap = screen.theme().spaceSm;
  // Long translations may need more room than four lines. Keep at least one
  // complete settings row available; the list can scroll normally below it.
  const int16_t available = body.height - uiListRowHeight(screen.theme(), UiListRowType::SingleLine) - gap;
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
