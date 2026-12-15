#include <cassert>

#include "activities/RegionalProgressRefresh.h"

int main() {
  RegionalProgressRefresh refresh;
  GfxRenderer renderer;
  auto draw = [&](int start = 400, int end = 900, HalDisplay::RefreshMode mode = HalDisplay::FAST_REFRESH) {
    refresh.present(renderer, mode, start, end);
  };
  draw();  // First progress frame establishes chrome.
  assert(renderer.full == 1 && renderer.windows == 0);
  draw();  // Repeated progress frame is clipped to the screen.
  assert(renderer.full == 1 && renderer.windows == 1 && renderer.lastTop == 400 && renderer.lastHeight == 400);
  draw(390);  // Layout changed.
  assert(renderer.full == 2 && renderer.windows == 1);
  renderer.orientation = GfxRenderer::Orientation::Landscape;
  draw(390);
  assert(renderer.full == 3 && renderer.windows == 1);
  draw(390, 900, HalDisplay::HALF_REFRESH);  // Cleanup still wins.
  assert(renderer.full == 4 && renderer.windows == 1);
  renderer.supports = false;
  draw(390);
  assert(renderer.full == 5 && renderer.windows == 1);
  renderer.supports = true;
  renderer.windowSucceeds = false;
  draw(390);
  assert(renderer.full == 6 && renderer.windows == 2);
  draw(0, 0);  // Finish/error clears the repeat state.
  draw(390);
  assert(renderer.full == 8 && renderer.windows == 2);
  refresh.reset();
  draw(390);
  assert(renderer.full == 9 && renderer.windows == 2);
}
