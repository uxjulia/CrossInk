#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>

#include "src/activities/reader/ImageZoomGeometry.h"

using namespace ImageZoomGeometry;

TEST(ImageZoomGeometry, FitKeepsAspectRatioAndEnlargesSmallImages) {
  const Size wide = fit({2000, 1000}, {480, 800});
  EXPECT_EQ(wide.width, 480);
  EXPECT_EQ(wide.height, 240);
  const Size tall = fit({100, 400}, {480, 800});
  EXPECT_EQ(tall.width, 200);
  EXPECT_EQ(tall.height, 800);
  const Size line = fit({30000, 1}, {480, 800});
  EXPECT_EQ(line.width, 480);
  EXPECT_EQ(line.height, 1);
  EXPECT_EQ(fit({0, 10}, {480, 800}).width, 0);
}

TEST(ImageZoomGeometry, ClampCentersSmallAndKeepsLargeCoveringScreen) {
  EXPECT_EQ(clampOrigin(-50, 240, 800), 280);
  EXPECT_EQ(clampOrigin(30, 960, 480), 0);
  EXPECT_EQ(clampOrigin(-900, 960, 480), -480);
  EXPECT_EQ(clampOrigin(-100, 960, 480), -100);
}

TEST(ImageZoomGeometry, ZoomKeepsTappedPointUnderFinger) {
  EXPECT_EQ(zoomOrigin(0, 480, 960, 480, 240), -240);
  EXPECT_EQ(zoomOrigin(-240, 960, 1920, 480, 100), -580);
  // Corners, and taps in the margin beside the image, stay within its edges.
  EXPECT_EQ(zoomOrigin(0, 480, 960, 480, 0), 0);
  EXPECT_EQ(zoomOrigin(280, 240, 960, 800, 790), -160);
  EXPECT_EQ(zoomOrigin(0, 0, 240, 800, 0), 280);
}

TEST(ImageZoomGeometry, ScalesFullScreenSizeByPercent) {
  const Size size = scaled({480, 321}, 150);
  EXPECT_EQ(size.width, 720);
  EXPECT_EQ(size.height, 481);
  EXPECT_EQ(scaled({480, 321}, 100).height, 321);
  EXPECT_EQ(scaled({3, 1}, 100).height, 1);
}

TEST(ImageZoomGeometry, PinchZoomFollowsFingerDistance) {
  EXPECT_EQ(pinchPercent(100, 200, 300, 300), 150);
  EXPECT_EQ(pinchPercent(150, 300, 200, 300), 100);
  // Never below the full-screen size or above the limit, and a zero start distance changes nothing.
  EXPECT_EQ(pinchPercent(150, 300, 100, 300), 100);
  EXPECT_EQ(pinchPercent(200, 100, 400, 300), 300);
  EXPECT_EQ(pinchPercent(170, 0, 400, 300), 170);
}

TEST(ImageZoomGeometry, PinchKeepsTheImagePointBetweenTheFingers) {
  // The fingers start around screen x 240, which is image pixel 300 of 720. Doubling the image puts that point at
  // pixel 600, so with the fingers at 250 the origin is 250 - 600.
  EXPECT_EQ(pinchOrigin(-60, 720, 240, 1440, 250, 480), -350);
  // The result is clamped like any origin: an edge never comes inside the screen, a small image is centered.
  EXPECT_EQ(pinchOrigin(0, 720, 10, 1440, 400, 480), 0);
  EXPECT_EQ(pinchOrigin(-60, 720, 240, 400, 250, 480), 40);
}

// The renderer's screen-to-panel mapping for each GfxRenderer::Orientation, restated.
static void toPanel(const int rotation, const int x, const int y, const Size panel, int& panelX, int& panelY) {
  switch (rotation) {
    case 0:
      panelX = y;
      panelY = panel.height - 1 - x;
      break;
    case 1:
      panelX = panel.width - 1 - x;
      panelY = panel.height - 1 - y;
      break;
    case 2:
      panelX = panel.width - 1 - y;
      panelY = x;
      break;
    default:
      panelX = x;
      panelY = y;
  }
}

TEST(ImageZoomGeometry, PanelPlacementMatchesRendererRotation) {
  const Size panel{800, 480};
  const Size image{720, 1100};
  for (int rotation = 0; rotation < 4; ++rotation) {
    const int originX = -130;
    const int originY = -75;
    int ax = 0, ay = 0, bx = 0, by = 0;
    toPanel(rotation, originX, originY, panel, ax, ay);
    toPanel(rotation, originX + image.width - 1, originY + image.height - 1, panel, bx, by);
    const Placement placement = panelPlacement(rotation, image, originX, originY, panel);
    EXPECT_EQ(placement.x, std::min(ax, bx)) << rotation;
    EXPECT_EQ(placement.y, std::min(ay, by)) << rotation;
    EXPECT_EQ(placement.size.width, std::abs(ax - bx) + 1) << rotation;
    EXPECT_EQ(placement.size.height, std::abs(ay - by) + 1) << rotation;
  }
}

TEST(ImageZoomGeometry, BlitCopiesAnyBitOffsetAndClips) {
  const Size sourceSize{37, 9};
  const int sourceStride = 5;
  const Size targetSize{29, 7};
  const int targetStride = 4;
  uint8_t source[5 * 9];
  for (size_t i = 0; i < sizeof(source); ++i) source[i] = static_cast<uint8_t>(i * 73 + 41);
  const auto bitAt = [](const uint8_t* data, const int stride, const int x, const int y) {
    return (data[y * stride + (x >> 3)] >> (7 - (x & 7))) & 1;
  };

  for (int y = -10; y <= 8; ++y) {
    for (int x = -40; x <= 30; ++x) {
      uint8_t target[4 * 7];
      memset(target, 0xA5, sizeof(target));
      uint8_t before[sizeof(target)];
      memcpy(before, target, sizeof(target));
      blitBits(target, targetStride, targetSize, source, sourceStride, sourceSize, x, y);
      // Every bit of every byte, the padding bits after the last column included.
      for (int row = 0; row < targetSize.height; ++row) {
        for (int column = 0; column < targetStride * 8; ++column) {
          const bool inside = column < targetSize.width && column >= x && column < x + sourceSize.width && row >= y &&
                              row < y + sourceSize.height;
          const int expected =
              inside ? bitAt(source, sourceStride, column - x, row - y) : bitAt(before, targetStride, column, row);
          ASSERT_EQ(bitAt(target, targetStride, column, row), expected)
              << x << "," << y << " at " << column << "," << row;
        }
      }
    }
  }
}

TEST(ImageZoomGeometry, ScaleDrawsNearestSourcePixelsAndClips) {
  // A 37x29 source of pseudo-random bits.
  constexpr Size source{37, 29};
  constexpr int sourceStride = (source.width + 7) / 8;
  uint8_t sourceBits[sourceStride * source.height];
  unsigned seed = 12345;
  for (auto& byte : sourceBits) {
    seed = seed * 1103515245u + 12345u;
    byte = static_cast<uint8_t>(seed >> 16);
  }
  const auto sourceBit = [&](const int x, const int y) {
    return (sourceBits[y * sourceStride + x / 8] >> (7 - x % 8)) & 1;
  };

  constexpr Size target{50, 40};
  constexpr int targetStride = (target.width + 7) / 8;
  // Smaller, equal and larger than the source, inside the target and across each edge.
  const Placement cases[] = {{3, 4, {20, 13}}, {0, 0, {37, 29}},  {-30, -25, {111, 87}}, {40, 30, {30, 30}},
                             {-5, 10, {9, 3}}, {60, 0, {10, 10}}, {5, 5, {0, 10}}};
  for (const Placement& at : cases) {
    uint8_t drawn[targetStride * target.height];
    memset(drawn, 0xA5, sizeof(drawn));
    scaleBits(drawn, targetStride, target, sourceBits, sourceStride, source, at);
    for (int y = 0; y < target.height; ++y) {
      for (int x = 0; x < target.width; ++x) {
        const int was = (0xA5 >> (7 - x % 8)) & 1;
        const bool inside = x >= at.x && x < at.x + at.size.width && y >= at.y && y < at.y + at.size.height;
        // Outside the stretched image nothing changes. Inside, the pixel comes from the same relative place.
        const int expected =
            inside ? sourceBit((x - at.x) * source.width / at.size.width, (y - at.y) * source.height / at.size.height)
                   : was;
        ASSERT_EQ((drawn[y * targetStride + x / 8] >> (7 - x % 8)) & 1, expected);
      }
    }
  }
}

TEST(ImageZoomGeometry, TapStepsFromAnyPinchLevelAndWraps) {
  EXPECT_EQ(nextZoom(100), 200);
  EXPECT_EQ(nextZoom(150), 200);
  EXPECT_EQ(nextZoom(199), 200);
  EXPECT_EQ(nextZoom(200), 300);
  EXPECT_EQ(nextZoom(300), 400);
  EXPECT_EQ(nextZoom(400), 100);
}

TEST(ImageZoomGeometry, ButtonsPanEitherAxisAndStopAtTheEdges) {
  const Size screen{480, 800};
  const auto moved = panByButton({0, 0}, {960, 1600}, screen, 2, 1, 0);
  EXPECT_EQ(moved.x, -240);
  EXPECT_EQ(moved.y, 0);
  EXPECT_EQ(panByButton({0, -790}, {480, 1600}, screen, 2, 1, 0).y, -800);
  EXPECT_EQ(panByButton({-400, 0}, {1920, 800}, screen, 4, 0, -1).x, -240);
  EXPECT_EQ(panByButton({-20, 0}, {1440, 800}, screen, 3, -1, 0).x, 0);
}
