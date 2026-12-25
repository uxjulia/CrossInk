#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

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

// Avoid newlib's persistent floating-point printf scratch in the reader
// render task. Scale the original float in double (exact for 0..100 and the
// supported scales), then use printf's default round-to-nearest/even semantics.
inline void formatStatusPercentage(char* out, size_t len, float value, int precision) {
  if (precision < 0 || precision > 2 || !(value >= 0.0f && value <= 100.0f) || std::signbit(value)) {
    // Preserve formatting even for unexpected settings or progress values.
    std::snprintf(out, len, "%.*f%%", precision, static_cast<double>(value));
    return;
  }
  const unsigned scale = precision == 0 ? 1 : precision == 1 ? 10 : 100;
  const double scaled = static_cast<double>(value) * scale;
  unsigned rounded = static_cast<unsigned>(scaled);
  const double fraction = scaled - rounded;
  if (fraction > 0.5 || (fraction == 0.5 && rounded % 2 != 0)) ++rounded;
  if (precision == 0) {
    std::snprintf(out, len, "%u%%", rounded);
  } else {
    std::snprintf(out, len, "%u.%0*u%%", rounded / scale, precision, rounded % scale);
  }
}

}  // namespace EpubDisplayProgress
