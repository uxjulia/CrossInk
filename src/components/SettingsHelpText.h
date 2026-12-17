#pragma once

#include <FreeInkApp.h>

#include <algorithm>

// Reserve space for the wrapped note above the list without creating a focusable row.
template <typename Screen>
void drawSettingsHelpText(Screen& screen, const int16_t sidePadding, const char* text) {
  namespace fui = freeink::ui;
  const auto body = screen.body();
  auto style = screen.theme().smallText;
  style.bold = false;
  const int16_t lineHeight = screen.target().lineHeight(style.font);
  if (lineHeight <= 0 || body.width <= 2 * sidePadding || body.height < 2 * lineHeight) return;
  style.maxLines = static_cast<uint8_t>(std::clamp(body.height / (2 * lineHeight), 1, 4));
  const int16_t textWidth = static_cast<int16_t>(body.width - 2 * sidePadding);
  const int16_t textHeight = static_cast<int16_t>(style.maxLines * lineHeight);
  int16_t rows = 0;
  fui::layoutText(screen.target(), fui::Rect{0, 0, textWidth, textHeight}, text, style,
                  [&](const char*, fui::Rect) { ++rows; });
  if (!rows) return;
  auto rect = screen.takeTop(static_cast<int16_t>(rows * lineHeight), screen.theme().spaceSm);
  rect.x = static_cast<int16_t>(rect.x + sidePadding);
  rect.width = textWidth;
  screen.target().text(rect, text, style);
}
