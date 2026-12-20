#pragma once

#include <cstdint>

class EpubRelayoutPreviewBudget {
 public:
  explicit constexpr EpubRelayoutPreviewBudget(const uint32_t now) : started(now), lastPageWritten(now) {}

  // Verified font I/O would also be needed by the exact layout. Give it a
  // bounded allowance without extending the budget for ordinary parsing.
  constexpr void noteFontLoad(const uint32_t duration) {
    const uint32_t remaining = MAX_FONT_LOAD_MS - fontLoadMs;
    const uint32_t credit = duration < remaining ? duration : remaining;
    fontLoadMs += credit;
    started += credit;
    lastPageWritten += credit;
  }

  constexpr void notePageWritten(const uint32_t now) {
    lastPageWritten = now;
    if (pagesWritten < MIN_PROGRESS_PAGES) ++pagesWritten;
  }

  constexpr bool shouldCancel(const uint32_t now) const {
    const uint32_t elapsed = now - started;
    if (elapsed >= HARD_LIMIT_MS) return true;
    if (elapsed < INITIAL_LIMIT_MS) return false;
    return pagesWritten < MIN_PROGRESS_PAGES || now - lastPageWritten >= IDLE_LIMIT_MS;
  }

 private:
  static constexpr uint32_t INITIAL_LIMIT_MS = 2000;
  static constexpr uint32_t HARD_LIMIT_MS = 4000;
  static constexpr uint32_t IDLE_LIMIT_MS = 1000;
  static constexpr uint8_t MIN_PROGRESS_PAGES = 2;

  static constexpr uint32_t MAX_FONT_LOAD_MS = 4000;
  uint32_t fontLoadMs = 0;
  uint32_t started;
  uint32_t lastPageWritten;
  uint8_t pagesWritten = 0;
};
