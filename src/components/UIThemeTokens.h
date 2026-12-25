#pragma once
#ifndef SIMULATOR
#include <BoardConfig.h>
#endif
#include <FreeInkUIGfxRenderer.h>
#include <HalGPIO.h>
#include <HalTiltSensor.h>

#include <algorithm>
#include <cctype>
#include <string>

#include "AppCapabilities.h"
#include "CrossPointSettings.h"
#include "UITheme.h"

enum class UiListRowType : uint8_t {
  SingleLine,
  WithSubtitle,
};

// Keep the SDK defaults in one non-inline constructor path. All screen-specific
// action masks, styles, row heights, and hit areas remain at their call sites.
freeink::ui::ListProps makeUiListProps();
int16_t uiListRowHeight(const freeink::ui::ThemeTokens& tokens, UiListRowType rowType);
uint16_t configureUiList(freeink::ui::ListProps& props, const freeink::ui::ThemeTokens& tokens, freeink::ui::Rect rect,
                         UiListRowType rowType = UiListRowType::SingleLine);
void configureUiListSectionHeaders(freeink::ui::ListProps& props, const freeink::ui::ThemeTokens& tokens);

inline const char* uiListSectionHeaderLabel(std::string& storage, const char* label) {
  if (SETTINGS.uiTheme != CrossPointSettings::UI_THEME::ROUNDEDRAFF) return label;

  storage = label != nullptr ? label : "";
  std::transform(storage.begin(), storage.end(), storage.begin(),
                 [](const unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return storage.c_str();
}

// Merges the active UITheme's shape with uiScale-derived sizes. Touch builds
// retain FreeInkUI's larger font-derived rows; button devices use the theme's
// compact one-line/two-line metrics, scaled with the selected UI font size.
inline freeink::ui::ThemeTokens uiThemeTokens(const freeink::ui::GfxRendererTarget& target) {
  namespace fui = freeink::ui;
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();

  fui::ThemeTokens tokens = fui::themeTokensForLineHeight(target.lineHeight(fui::GfxRendererTarget::FONT_BODY));
  if constexpr (device_ui::scaled) {
    tokens.spaceXs = device_ui::pixels(2);
    tokens.spaceSm = std::max<int16_t>(tokens.spaceSm, device_ui::pixels(4));
    tokens.spaceMd = device_ui::pixels(8);
    tokens.spaceLg = device_ui::pixels(16);
    // Heights from FreeInkUI already include the larger font; scale only
    // their fixed padding. Use floor sizes for actual touch targets.
    tokens.rowHeight += device_ui::pixels(8) - 8;
    tokens.headerHeight += device_ui::pixels(26) - 26;
    tokens.footerHeight += device_ui::pixels(22) - 22;
    tokens.minTouchSize = std::max<int16_t>(tokens.minTouchSize, device_ui::pixels(44));
    tokens.progressHeight = device_ui::pixels(tokens.progressHeight);
    tokens.listRowPaddingY = device_ui::pixels(tokens.listRowPaddingY);
    tokens.listTouchMinRowHeight = device_ui::pixels(tokens.listTouchMinRowHeight);
    tokens.listTouchRowPaddingY = device_ui::pixels(tokens.listTouchRowPaddingY);
    tokens.listTouchRowGap = device_ui::pixels(tokens.listTouchRowGap);
    tokens.controlRadius = device_ui::pixels(tokens.controlRadius);
  }
  tokens.listRowGap = static_cast<int16_t>(metrics.listRowGap);
  tokens.listRowRadius = static_cast<uint8_t>(metrics.listRowRadius);
  tokens.listInset = static_cast<int16_t>(metrics.listInset);
  tokens.listSidePadding = static_cast<int16_t>(metrics.listSidePadding);
  tokens.listSelectionStyle = static_cast<fui::SelectionStyle>(metrics.listSelectionStyle);
  tokens.listScrollWidth = static_cast<int16_t>(metrics.listScrollWidth);
  tokens.listScrollSide = static_cast<uint8_t>(metrics.listScrollSide);
  // The X4 Pro panel sits recessed behind the bezel, so an edge-hugging scroll
  // indicator disappears under it. Push it inward far enough to clear the bezel.
#ifndef SIMULATOR
  tokens.listScrollInset = (BoardConfig::isX4Pro() || CROSSINK_APP_DEVICE_X4CLASSIC) ? 7 : 0;
#endif
  tokens.headerSidePadding = static_cast<int16_t>(metrics.headerSidePadding);
  tokens.headerUnderline = static_cast<uint8_t>(metrics.headerUnderlineSize);
  tokens.headerTitleAlign = static_cast<fui::TextAlign>(metrics.headerTitleAlign);
  tokens.bodyText.bold = metrics.listTitleBold;
  return tokens;
}
