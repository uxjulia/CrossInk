#pragma once

#include <FreeInkApp.h>

#include <algorithm>

#include "DeviceUiScale.h"

namespace ReaderSliderSteps {
namespace fui = freeink::ui;

// Reserve the track before widening the ends, including with long inline labels.
inline int16_t width(const fui::ThemeTokens& theme, int bandWidth, int preferred) {
  const int available = (bandWidth - theme.minTouchSize) / 2 - theme.spaceSm;
  return std::max(0, std::min(available, std::max(preferred + device_ui::pixels(12), device_ui::pixels(56))));
}

template <size_t N>
void draw(fui::Screen<N>& screen, fui::Rect row, fui::Rect band, int16_t stepWidth, fui::ActionId decrement,
          fui::ActionId increment, bool enabled = true) {
  fui::ButtonProps step;
  step.text = screen.theme().bodyText;
  step.text.bold = true;
  step.styles = fui::plainStyles();
  step.inputMask = fui::InputTouch;
  step.enabled = enabled;
  // Include the endpoint labels and the gap up to the track. Do not let
  // automatic square expansion spill into the next row or the header.
  step.minTouchSize = 0;
  step.hitPadding.top = band.y - row.y;
  step.hitPadding.bottom = row.bottom() - band.bottom();
  const auto safe = screen.frame().safeRect();
  // An inline label occupies the start of the row up to the spaceMd gap.
  step.hitPadding.left = band.x > row.x ? screen.theme().spaceMd : row.x - safe.x;
  step.hitPadding.right = screen.theme().spaceSm;
  step.label = "-";
  step.action = decrement;
  step.value = -1;
  fui::button(screen.frame(), fui::Rect{band.x, band.y, stepWidth, band.height}, step);

  step.hitPadding.left = screen.theme().spaceSm;
  step.hitPadding.right = safe.right() - band.right();
  step.label = "+";
  step.action = increment;
  step.value = 1;
  fui::button(screen.frame(), fui::Rect{static_cast<int16_t>(band.right() - stepWidth), band.y, stepWidth, band.height},
              step);
}
}  // namespace ReaderSliderSteps
