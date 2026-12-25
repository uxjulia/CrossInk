#include <gtest/gtest.h>

#include "TouchActionButtons.h"

TEST(DenseTouchActionButtons, UsesTheFullScaledHeightForDrawingAndTaps) {
  static_assert(TouchActionButtons::kDefaultHeight == 84);
  static_assert(TouchActionButtons::heightForDensity(44) == 66);
  static_assert(TouchActionButtons::heightForDensity(52) == 78);

  const Rect panel{20, 20, 644, 644};  // Vertical space of a landscape Metalio.
  const auto layout = TouchActionButtons::vertical(panel, 4);
  ASSERT_EQ(layout.count, 4);
  EXPECT_EQ(layout.buttons[3].y + layout.buttons[3].height, panel.y + panel.height);
  EXPECT_GE(layout.buttons[0].y, panel.y);
  for (int i = 0; i < layout.count; ++i) {
    const auto& button = layout.buttons[i];
    EXPECT_EQ(button.height, 84);
    EXPECT_EQ(TouchActionButtons::indexAt(layout, button.x + 5, button.y), i);
    EXPECT_EQ(TouchActionButtons::indexAt(layout, button.x + 5, button.y + 83), i);
    EXPECT_EQ(TouchActionButtons::indexAt(layout, button.x + 5, button.y + 84), -1);
  }
}

TEST(DenseTouchActionButtons, TallerButtonKeepsTheSameBottomAnchor) {
  const Rect portrait{20, 0, 644, 1192};
  const auto layout = TouchActionButtons::vertical(portrait, 1);
  EXPECT_EQ(layout.buttons[0].y, 1108);
  EXPECT_EQ(TouchActionButtons::indexAt(layout, 342, 1115), 0);
  EXPECT_EQ(TouchActionButtons::indexAt(layout, 342, 1192), -1);
}
