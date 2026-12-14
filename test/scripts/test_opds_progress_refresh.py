#!/usr/bin/env python3
"""Exercise the actual OPDS refresh selection with a display double."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "src/activities/browser/OpdsBookBrowserActivity.cpp").read_text()
start = source.index("  const auto mode = screenTransitionRefresh.modeFor(")
tail = source[start:source.index("\n}", start)]

fixture = r'''
#include <cassert>
#include <cstdint>
struct Rect { int x = 0, y = 0, width = 0, height = 0; };
enum class BrowserState { BROWSING, DOWNLOADING, ERROR };
struct ScreenTransition {
  uint8_t modeFor(uint8_t state) { return state; }
};
struct Renderer {
  int full = 0, partial = 0, orientation = 0;
  bool supported = true, valid = true;
  int getOrientation() const { return orientation; }
  bool supportsBoundedMonochromeWindow() const { return supported; }
  bool displayWindow(int x, int y, int w, int h, bool gray) {
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && !gray);
    ++partial;
    return valid;
  }
  void displayBuffer(uint8_t) { ++full; }
};
struct Browser {
  Renderer renderer;
  ScreenTransition screenTransitionRefresh;
  BrowserState state = BrowserState::DOWNLOADING;
  Rect downloadProgressRect{50, 100, 380, 16};
  Rect lastDownloadProgressRect;
  int lastDownloadOrientation = 0;
  void render() {
'''
scenarios = r'''
};
int main() {
  Browser b;
  b.render();
  assert(b.renderer.full == 1 && b.renderer.partial == 0); // first download frame
  b.render();
  assert(b.renderer.full == 1 && b.renderer.partial == 1); // progress on same frame
  b.renderer.orientation = 1;
  b.render();
  assert(b.renderer.full == 2 && b.renderer.partial == 1);
  b.downloadProgressRect.y++;
  b.render();
  assert(b.renderer.full == 3 && b.renderer.partial == 1);
  b.renderer.valid = false;
  b.render();
  assert(b.renderer.full == 4 && b.renderer.partial == 2); // invalid window fallback
  b.renderer.supported = false;
  b.render();
  assert(b.renderer.full == 5 && b.renderer.partial == 2); // other controller
  b.state = BrowserState::ERROR;
  b.render();
  assert(b.renderer.full == 6 && b.renderer.partial == 2);
  b.state = BrowserState::DOWNLOADING;
  b.renderer.supported = true;
  b.renderer.valid = true;
  b.render();
  assert(b.renderer.full == 7 && b.renderer.partial == 2); // transition back
  b.downloadProgressRect.width = 0;
  b.render();
  b.render();
  assert(b.renderer.full == 9 && b.renderer.partial == 2); // empty region
}
'''

with tempfile.TemporaryDirectory() as temp:
    path = Path(temp)
    (path / "test.cpp").write_text(fixture + tail + "\n}" + scenarios)
    exe = path / "test"
    subprocess.run(
        [os.environ.get("CXX", "c++"), "-std=c++20", str(path / "test.cpp"), "-o", str(exe)],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
