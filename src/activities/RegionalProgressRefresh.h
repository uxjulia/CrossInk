#pragma once

#include <GfxRenderer.h>

#include <algorithm>
#include <atomic>

// Present a repeated update to a stable monochrome progress screen. Callers
// still redraw normally, including touch targets. Bounds must enclose every
// changing pixel; a different layout or a new screen establishes a full base.
class RegionalProgressRefresh {
 public:
  void reset() { invalidated_.store(true, std::memory_order_relaxed); }

  void present(const GfxRenderer& renderer, HalDisplay::RefreshMode fullMode, int top = 0, int bottom = 0) {
    top = std::max(0, top);
    bottom = std::min<int>(renderer.getScreenHeight(), bottom);
    const int width = renderer.getScreenWidth();
    const auto orientation = renderer.getOrientation();
    const bool invalidated = invalidated_.exchange(false, std::memory_order_relaxed);
    const bool repeat = !invalidated && bottom > top && bottom == bottom_ && top == top_ && width == width_ &&
                        orientation == orientation_ && fullMode == HalDisplay::FAST_REFRESH;
    top_ = top;
    bottom_ = bottom;
    width_ = width;
    orientation_ = orientation;
    if (repeat && renderer.supportsMonochromeProgressWindow() &&
        renderer.displayWindow(0, top, width, bottom - top, false)) {
      return;
    }
    renderer.displayBuffer(fullMode);
  }

 private:
  std::atomic<bool> invalidated_{true};
  int top_ = 0, bottom_ = 0, width_ = 0;
  GfxRenderer::Orientation orientation_{};
};
