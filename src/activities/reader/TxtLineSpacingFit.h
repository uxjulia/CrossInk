#pragma once

// Keep page boundaries fixed. Fit only small gaps on full pages and spread
// the pixels between rows, not after the last line.
namespace txt_line_spacing {
constexpr int gap(int viewport, int contentBottom, int rowHeight, int rows, bool fullPage) {
  const int spare = viewport - contentBottom;
  return fullPage && rows > 1 && spare > 0 && spare < rowHeight ? spare : 0;
}

constexpr int extraAfter(int row, int rows, int gap) {
  if (rows <= 1 || row >= rows - 1) return 0;
  return ((row + 1) * gap) / (rows - 1) - (row * gap) / (rows - 1);
}
}  // namespace txt_line_spacing
