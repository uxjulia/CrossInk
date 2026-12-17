#include <gtest/gtest.h>

#include "src/components/themes/lyra/LyraCarouselVerticalLayout.h"

namespace {
using lyra_carousel_layout::place;

TEST(LyraCarouselLayout, CentersCompleteGroupBetweenStatusAndIcons) {
  const auto result = place(28, 756, 724, 70, 48, 316, 488, 448);
  EXPECT_EQ(result.coverW, 316);
  EXPECT_EQ(result.coverH, 488);
  EXPECT_EQ(result.top - 28, 756 - (result.top + 70 + result.coverH + 48));
}

TEST(LyraCarouselLayout, LeavesMenuLabelClearWhenCoverMustShrink) {
  const auto result = place(34, 410, 375, 84, 51, 458, 707, 740);
  EXPECT_GT(result.coverW, 0);
  EXPECT_LT(result.coverW, 458);
  EXPECT_EQ(result.coverH, result.coverW * 707 / 458);
  EXPECT_GE(result.top, 34);
  EXPECT_LE(result.top + 84 + result.coverH + 51, 375);
}

TEST(LyraCarouselLayout, AccountsForSafeWidthAndShiftedHeader) {
  const auto result = place(69, 740, 711, 78, 57, 316, 488, 288);
  EXPECT_EQ(result.coverW, 288);
  EXPECT_GE(result.top, 69);
  EXPECT_LE(result.top + 78 + result.coverH + 57, 711);
}

TEST(LyraCarouselLayout, RejectsViewportWithoutCoverRoom) {
  const auto result = place(23, 150, 125, 60, 54, 316, 488, 448);
  EXPECT_EQ(result.coverW, 0);
  EXPECT_EQ(result.coverH, 0);
}
}  // namespace
