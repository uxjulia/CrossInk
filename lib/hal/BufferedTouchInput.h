#pragma once

#include <algorithm>
#include <cstdint>

namespace buffered_touch_input {

// A buffered decoder exposes semantic edges one update at a time. Calling
// update() twice before handing the frame to the UI can erase a touch event
// while a simultaneous physical button is being debounced.
template <bool Buffered, typename Input, typename Delay>
void updateFrame(Input& input, Delay delay) {
  input.update();
  if constexpr (!Buffered) {
    if (input.isDebouncePending()) {
      delay(6);  // The SDK commits a button after more than 5 ms of stability.
      input.update();
    }
  }
}

// Keep the original idle deadline but let a buffered touch / IRQ wake the
// input loop early. Unsigned time subtraction handles the millis() rollover.
// The SDK owns its touch ISR; the app does not install a competing handler.
template <typename Clock, typename Wait, typename Pending>
bool wait(const uint32_t timeoutMs, Clock now, Wait waitSlice, Pending pending) {
  const uint32_t start = now();
  do {
    const uint32_t elapsed = now() - start;
    const uint32_t slice = std::min<uint32_t>(10, elapsed < timeoutMs ? timeoutMs - elapsed : 0);
    if (waitSlice(slice) || pending()) return true;
  } while (uint32_t(now() - start) < timeoutMs);
  return false;
}

}  // namespace buffered_touch_input
