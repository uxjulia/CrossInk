#pragma once

#include <GfxRenderer.h>

#include <algorithm>

#include "components/DeviceUiScale.h"
#include "components/UITheme.h"

// Shared geometry for the Minimal and Dashboard home/sleep artwork. Use the
// fitted bounds when generating thumbnails that must render without rescaling.
namespace CalibratedThemeLayout {
inline Rect content(const GfxRenderer& renderer, const Rect& requested, const bool buttonHints) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, buttonHints, false);
  const int x = std::max(safe.x, requested.x);
  const int y = std::max(safe.y, requested.y);
  return Rect{x, y, std::max(0, std::min(safe.x + safe.width, requested.x + requested.width) - x),
              std::max(0, std::min(safe.y + safe.height, requested.y + requested.height) - y)};
}

// Home uses this same bounds for cover drawing, thumbnail generation and the
// partial framebuffer snapshot. Insets supplied by the renderer are physical.
inline Rect homeTile(const GfxRenderer& renderer) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int top = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
  const int height = device_ui::pixels(metrics.homeCoverTileHeight);
  return Rect{safe.x, top, safe.width,
              device_ui::scaled ? std::clamp(height, 0, std::max(0, safe.y + safe.height - top)) : height};
}

inline Rect homeMenu(const GfxRenderer& renderer) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int top = homeTile(renderer).y;
  return Rect{safe.x, top, safe.width, std::max(0, safe.y + safe.height - top)};
}

inline Rect sleep(const GfxRenderer& renderer, const int topPadding) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer);
  const int top = renderer.getViewableInsets().topOrigin(static_cast<unsigned>(renderer.getOrientation()), topPadding);
  return content(renderer, Rect{safe.x, top, safe.width, std::max(0, safe.y + safe.height - top)}, false);
}

inline Rect fitCover(const Rect& area, const int width, const int height, const bool centered) {
  if (width <= 0 || height <= 0 || area.width <= 0 || area.height <= 0) return Rect{area.x, area.y, 0, 0};
  int fittedW = std::min(width, area.width);
  int fittedH = fittedW * height / width;
  if (fittedH > area.height) {
    fittedH = area.height;
    fittedW = fittedH * width / height;
  }
  return Rect{area.x + (centered ? (area.width - fittedW) / 2 : 0), area.y, fittedW, fittedH};
}
}  // namespace CalibratedThemeLayout
