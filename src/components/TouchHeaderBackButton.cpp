#include "TouchHeaderBackButton.h"

#include <FreeInkUIIcon.h>

#include <algorithm>

#include "UIScale.h"
#include "UIThemeTokens.h"
#include "components/CompactHeader.h"
#include "components/DeviceUiScale.h"
#include "components/HeaderDate.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/touchHeaderIcons.h"
#include "fontIds.h"

namespace fui = freeink::ui;

namespace TouchHeaderBackButton {

namespace {
constexpr int actionSize = device_ui::pixels(52);
constexpr int touchSize = device_ui::pixels(80);
constexpr int titleGap = device_ui::pixels(8);
constexpr int defaultRightReserve = device_ui::pixels(52);

// uiThemeTokens builds ~1.5 KiB of tokens just to return this small style.
// Release that scratch before drawing the header/status row on network tasks.
[[gnu::noinline]] fui::TextStyle titleTextStyle(const fui::GfxRendererTarget& target) {
  return uiThemeTokens(target).titleText;
}

int extraTopPadding(const GfxRenderer& renderer) {
  // Budget extra separation by UI density, but taper it as usable screen
  // space approaches the legacy compact viewport. Use the short edge so
  // turning the display does not change its spacing tier.
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, false, false);
  const int spareShortEdge = std::max(0, std::min(safe.width, safe.height) - 480);
  // Round to an even pixel count so centering does not lose half a pixel.
  return std::min(device_ui::pixels(32) - 32, spareShortEdge / 8) / 2 * 2;
}

int effectiveVerticalOffset(const Layout& layout, const Rect& header, const int requestedOffset) {
  const auto& icon = uiLucideIcon(icon_back_32, std::min(layout.iconRect.width, layout.iconRect.height));
  const int iconBottom = layout.iconRect.y + (layout.iconRect.height + icon.h) / 2;
  const int availableOffset = std::max(0, header.y + header.height - iconBottom);
  return std::clamp(requestedOffset, 0, availableOffset);
}
}  // namespace

Layout layout(const Rect& header) {
  const int actionWidth = std::min(actionSize, header.width);
  const int actionHeight = std::min(actionSize, header.height);
  // Center the action lane vertically so taller theme headers split their
  // spare space above and below the back button/title instead of placing all
  // of it above the title.
  const int actionX = header.x;
  const int actionY = header.y + (header.height - actionHeight + UITheme::getDisplayStatusBarHeightIncrease()) / 2;
  const int touchWidth = std::min(touchSize, header.width);
  // Keep the whole navigation target inside its header, above the shared divider.
  const int touchHeight = std::max(0, header.height - 1);
  const int touchX = header.x;
  const int touchY = header.y;
  return {Rect{actionX, actionY, actionWidth, actionHeight}, Rect{touchX, touchY, touchWidth, touchHeight},
          actionX + actionWidth + titleGap};
}

Layout navigationLayout(const GfxRenderer& renderer, const Rect& header) {
  auto result = layout(header);
  // Centering in the expanded header adds half the gap. Put the other
  // half above the navigation row, leaving the status row where it was.
  result.iconRect.y += extraTopPadding(renderer) / 2;
  return result;
}

Rect standardHeaderRect(const GfxRenderer& renderer) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return UITheme::getHeaderRect(renderer, metrics.headerHeight);
}

Rect headerRect(const GfxRenderer& renderer, const MappedInputManager& input) {
  return input.hasTouchHardware() ? compactHeaderRect(renderer) : standardHeaderRect(renderer);
}

Rect headerRect(const GfxRenderer& renderer, const MappedInputManager& input, const Rect& area) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int height =
      input.hasTouchHardware() ? CompactHeader::height(metrics) + extraTopPadding(renderer) : metrics.headerHeight;
  return UITheme::getHeaderRect(renderer, height, area);
}

Rect compactHeaderRect(const GfxRenderer& renderer) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return UITheme::getHeaderRect(renderer, CompactHeader::height(metrics) + extraTopPadding(renderer));
}

int compactContentTop(const GfxRenderer& renderer, const MappedInputManager& input) {
  return CompactHeader::contentTop(renderer) + (input.hasTouchHardware() ? extraTopPadding(renderer) : 0);
}

int contentTop(const GfxRenderer& renderer, const MappedInputManager& input, const int areaTop) {
  const auto header = headerRect(renderer, input);
  return std::max(areaTop, header.y) + header.height;
}

bool wasTapped(const MappedInputManager& input, const Rect& header) {
  if (!input.hasTouchHardware()) return false;
  const Rect touchRect = layout(header).touchRect;
  return input.wasTapInRect(touchRect.x, touchRect.y, touchRect.width, touchRect.height);
}

bool wasTapped(const MappedInputManager& input, const GfxRenderer& renderer) {
  return wasTapped(input, headerRect(renderer, input));
}

Rect titleTouchRect(const GfxRenderer& renderer, const Rect& header, const char* title) {
  const Layout back = layout(header);
  constexpr int titleEndPadding = 12;
  const int titleWidth = renderer.getTextWidth(uiScaleSpec().titleFontId, title, EpdFontFamily::BOLD);
  const int touchWidth =
      std::min(header.width, std::max(back.touchRect.width, back.titleX - header.x + titleWidth + titleEndPadding));
  return Rect{back.touchRect.x, back.touchRect.y, touchWidth, back.touchRect.height};
}

bool wasTapped(const MappedInputManager& input, const GfxRenderer& renderer, const char* title) {
  int x = 0;
  int y = 0;
  if (!input.hasTouchHardware() || !input.wasScreenTapped(x, y)) return false;
  const Rect target = titleTouchRect(renderer, headerRect(renderer, input), title);
  return x >= target.x && x < target.x + target.width && y >= target.y && y < target.y + target.height;
}

void draw(GfxRenderer& renderer, const Rect& header, const char* title, const bool readerContext,
          const int rightReserve, const char* subtitle, const int verticalOffset, const bool showStatus) {
  auto target = makeUiTarget(renderer);
  draw(renderer, target, header, title, readerContext, rightReserve, subtitle, verticalOffset, showStatus);
}

void draw(const GfxRenderer& renderer, fui::GfxRendererTarget& target, const Rect& header, const char* title,
          const bool readerContext, const int rightReserve, const char* subtitle, const int verticalOffset,
          const bool showStatus) {
  Layout back = navigationLayout(renderer, header);
  const int offset = effectiveVerticalOffset(back, header, verticalOffset);
  back.iconRect.y += offset;
  // Keep the status row on the same baseline as Home. The optional offset only
  // adds breathing room below it for the navigation icon and title.
  GUI.drawHeader(renderer, header, "", subtitle, readerContext, showStatus);

  fui::TextStyle titleStyle = titleTextStyle(target);
  titleStyle.align = fui::TextAlign::Left;
  titleStyle.maxLines = 1;
  const int reservedRight = rightReserve > 0 ? rightReserve : defaultRightReserve;
  const int titleWidth = std::max(0, header.x + header.width - reservedRight - back.titleX);
  target.text(fui::Rect{static_cast<int16_t>(back.titleX), static_cast<int16_t>(back.iconRect.y),
                        static_cast<int16_t>(titleWidth), static_cast<int16_t>(back.iconRect.height)},
              title, titleStyle);

  const auto& icon = uiLucideIcon(icon_back_32, std::min(back.iconRect.width, back.iconRect.height));
  const int iconX = back.iconRect.x + (back.iconRect.width - icon.w) / 2;
  const int iconY = back.iconRect.y + (back.iconRect.height - icon.h) / 2;
  target.bitmap(fui::Rect{static_cast<int16_t>(iconX), static_cast<int16_t>(iconY), static_cast<int16_t>(icon.w),
                          static_cast<int16_t>(icon.h)},
                fui::bitmapFromIcon(icon), fui::BitmapMode::Center);
}

void drawCompact(GfxRenderer& renderer, const char* title, const bool readerContext, const bool showDate,
                 const int verticalOffset, const int minRightReserve) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect header = compactHeaderRect(renderer);
  const int rightReserve = std::max(minRightReserve, metrics.batteryWidth + 2 * metrics.headerSidePadding +
                                                         (showDate ? headerDateReservedWidth(renderer) : 0));
  draw(renderer, header, title, readerContext, rightReserve, nullptr, verticalOffset);
  if (showDate) {
    const Layout back = navigationLayout(renderer, header);
    const int offset = effectiveVerticalOffset(back, header, verticalOffset);
    const int titleBaselineY = back.iconRect.y + offset +
                               std::max(0, (back.iconRect.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2) +
                               renderer.getFontAscenderSize(UI_12_FONT_ID);
    drawHeaderDateAtBaseline(renderer, header.x + header.width, titleBaselineY);
  }
}

const int TRAILING_ACTION_RESERVE = actionSize + titleGap;

void drawTrailingIcon(GfxRenderer& renderer, const Rect& header, const freeink::Icon& standard,
                      const int verticalOffset) {
  Layout back = navigationLayout(renderer, header);
  back.iconRect.y += effectiveVerticalOffset(back, header, verticalOffset);
  const auto& icon = uiLucideIcon(standard, std::min(back.iconRect.width, back.iconRect.height));
  const int x = header.x + header.width - back.iconRect.width + (back.iconRect.width - icon.w) / 2;
  const int y = back.iconRect.y + (back.iconRect.height - icon.h) / 2;
  auto target = makeUiTarget(renderer);
  target.bitmap(fui::Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(icon.w),
                          static_cast<int16_t>(icon.h)},
                fui::bitmapFromIcon(icon), fui::BitmapMode::Center);
}

Rect trailingTouchRect(const Rect& header) {
  const Rect touch = layout(header).touchRect;
  return Rect{header.x + header.width - (touch.x - header.x) - touch.width, touch.y, touch.width, touch.height};
}

}  // namespace TouchHeaderBackButton
