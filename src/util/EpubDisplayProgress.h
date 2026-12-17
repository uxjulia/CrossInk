#pragma once

#include <algorithm>

namespace EpubDisplayProgress {

constexpr bool isFinalPage(int spine, int spineCount, int page, int pageCount, bool completeLayout) {
  return completeLayout && spineCount > 0 && spine == spineCount - 1 && pageCount > 0 && page == pageCount - 1;
}

constexpr float pageEndFraction(int page, int pageCount) {
  return pageCount > 0 ? std::clamp((static_cast<float>(page) + 1.0f) / static_cast<float>(pageCount), 0.0f, 1.0f)
                       : 0.0f;
}

// Only cap a number that would otherwise round to 100 at the requested precision.
constexpr float percent(float value, bool confirmedFinal, int precision) {
  if (confirmedFinal) return 100.0f;
  const double step = precision <= 0 ? 1.0 : precision == 1 ? 0.1 : 0.01;
  return static_cast<double>(value) >= 100.0 - step / 2 ? static_cast<float>(100.0 - step)
                                                        : std::clamp(value, 0.0f, 100.0f);
}

}  // namespace EpubDisplayProgress
