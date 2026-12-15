#pragma once

namespace HalDisplay {
enum RefreshMode { FAST_REFRESH, HALF_REFRESH };
}

struct GfxRenderer {
  enum class Orientation { Portrait, Landscape };
  Orientation orientation{};
  int width = 480, height = 800;
  bool supports = true, windowSucceeds = true;
  mutable int full = 0, windows = 0, lastTop = -1, lastHeight = -1;
  int getScreenHeight() const { return height; }
  int getScreenWidth() const { return width; }
  Orientation getOrientation() const { return orientation; }
  bool supportsMonochromeProgressWindow() const { return supports; }
  bool displayWindow(int, int top, int, int requestedHeight, bool preserveGray) const {
    if (preserveGray) return false;
    windows++;
    lastTop = top;
    lastHeight = requestedHeight;
    return windowSucceeds;
  }
  void displayBuffer(HalDisplay::RefreshMode) const { full++; }
};
