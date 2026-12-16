#pragma once

#include <cstdint>

// The second button-down must begin within the window. A caller cancels on
// holds, chords and context changes, and only passes qualifying short releases.
class DoublePress {
 public:
  enum class Event : uint8_t { None, Single, Double };
  static constexpr uint32_t WINDOW_MS = 280;

  Event update(const uint32_t now, const bool down, const bool released) {
    if (pending_ && down && now - firstRelease_ < WINDOW_MS) secondStarted_ = true;
    if (released) {
      if (pending_ && (secondStarted_ || now - firstRelease_ < WINDOW_MS)) {
        reset();
        return Event::Double;
      }
      const bool expired = pending_;
      pending_ = true;
      secondStarted_ = false;
      firstRelease_ = now;
      return expired ? Event::Single : Event::None;
    }
    if (pending_ && !down && now - firstRelease_ >= WINDOW_MS) {
      reset();
      return Event::Single;
    }
    return Event::None;
  }

  void reset() {
    pending_ = false;
    secondStarted_ = false;
  }

 private:
  uint32_t firstRelease_ = 0;
  bool pending_ = false;
  bool secondStarted_ = false;
};
