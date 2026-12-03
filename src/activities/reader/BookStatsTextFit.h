#pragma once

#include <array>
#include <climits>
#include <cstring>
#include <string>

namespace BookStatsTextFit {
template <size_t N, typename Measure>
int chooseFont(const std::array<int, N>& fonts, const char* text, int available, Measure measure) {
  for (int font : fonts) {
    if (measure(font, text) <= available) return font;
  }
  return fonts.back();
}

// A rare long value can occupy two lines without dropping digits or units.
// Only break at a word gap, not in the middle of a UTF-8 word or shaping run.
template <typename Measure>
std::array<std::string, 2> split(const char* text, int available, Measure measure) {
  std::array<std::string, 2> best;
  int bestWidth = INT_MAX;
  std::string first(text);
  for (const char* gap = std::strchr(text, ' '); gap; gap = std::strchr(gap + 1, ' ')) {
    if (gap == text || !gap[1] || gap[1] == ' ' || gap[-1] == ' ') continue;
    first.resize(static_cast<size_t>(gap - text));
    const int a = measure(first.c_str());
    if (a > available) break;
    const int b = measure(gap + 1);
    const int widest = a > b ? a : b;
    if (b <= available && widest < bestWidth) {
      bestWidth = widest;
      best = {first, gap + 1};
    }
    first.assign(text);
  }
  return best;
}
}  // namespace BookStatsTextFit
