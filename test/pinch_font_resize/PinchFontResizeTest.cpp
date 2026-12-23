#include <gtest/gtest.h>

#include <cstdint>
#include <iterator>

#include "ReaderFontSizeStep.h"
#include "src/activities/reader/ReaderPinchGesture.h"

namespace {
using A = ReaderPinchGesture::Action;
}

TEST(ReaderPinchGesture, FirstFingerCanLandBeforePair) {
  ReaderPinchGesture gesture;
  EXPECT_EQ(gesture.endPair(1), A::None);
  gesture.update(0, 0, 100, 0);
  EXPECT_TRUE(gesture.isActive());
  EXPECT_EQ(gesture.endPair(0), A::None);
}

TEST(ReaderPinchGesture, PinchRequiresAbsoluteAndRelativeMovement) {
  ReaderPinchGesture gesture;
  gesture.update(0, 0, 100, 0);
  gesture.update(0, 0, 115, 0);
  gesture.update(0, 0, 115, 0);
  EXPECT_EQ(gesture.endPair(0), A::None);
  gesture.update(0, 0, 300, 0);
  gesture.update(0, 0, 325, 0);
  gesture.update(0, 0, 325, 0);
  EXPECT_EQ(gesture.endPair(0), A::None);
}

TEST(ReaderPinchGesture, SpreadCommitsAtFirstLiftOnly) {
  ReaderPinchGesture gesture;
  gesture.update(0, 0, 100, 0);
  gesture.update(-10, 0, 110, 0);
  gesture.update(-11, 0, 111, 0);
  EXPECT_EQ(gesture.endPair(1), A::Increase);
  gesture.update(0, 0, 100, 0);
  gesture.update(-20, 0, 120, 0);
  gesture.update(-22, 0, 122, 0);
  EXPECT_EQ(gesture.endPair(0), A::None);
  gesture.update(0, 0, 100, 0);
  gesture.update(-10, 0, 110, 0);
  gesture.update(-11, 0, 111, 0);
  EXPECT_EQ(gesture.endPair(0), A::Increase);
}

TEST(ReaderPinchGesture, ContractWithControllerSlotReorderingAndAngleDrift) {
  ReaderPinchGesture gesture;
  gesture.update(0, 0, 200, 0, 4, 6);
  gesture.update(150, 8, 0, 0, 6, 4);
  gesture.update(155, 7, 0, 0, 6, 4);
  EXPECT_EQ(gesture.endPair(0), A::Decrease);
}

TEST(ReaderPinchGesture, EarlyScaleWobbleDoesNotStealLaterRotation) {
  ReaderPinchGesture gesture;
  // At the first two ticks the span grows 14-16% (and >= 20 px),
  // but the angle has only moved 3-9 degrees. The old reader acts here.
  gesture.update(100, 100, 260, 100);
  gesture.update(89, 95, 271, 105);
  gesture.update(89, 86, 271, 114);
  // Continue twisting clockwise, with the span still inside the SDK's
  // rotation window. This must wipe the previously confirmed spread.
  gesture.update(104, 57, 256, 143);
  EXPECT_EQ(gesture.endPair(1), A::None);
  EXPECT_EQ(gesture.endPair(0), A::None);
}

TEST(ReaderPinchGesture, ClockwiseOrCounterclockwiseDriftCancelsEarlyContraction) {
  for (const int sign : {-1, 1}) {
    ReaderPinchGesture gesture;
    gesture.update(0, 0, 200, 0);
    gesture.update(12, -sign * 3, 188, sign * 3);
    gesture.update(13, -sign * 9, 187, sign * 9);
    gesture.update(24, -sign * 42, 176, sign * 42);
    EXPECT_EQ(gesture.endPair(0), A::None);
  }
}

TEST(ReaderPinchGesture, AmbiguousTwistBelowRotationTriggerDoesNotResize) {
  ReaderPinchGesture gesture;
  gesture.update(100, 100, 260, 100);
  gesture.update(89, 95, 271, 105);
  gesture.update(89, 86, 271, 114);
  // The final line has turned 16 degrees, below the SDK's 20-degree
  // rotation threshold but above the app's 12-degree pinch veto.
  gesture.update(91, 75, 269, 125);
  EXPECT_EQ(gesture.endPair(0), A::None);
}

TEST(ReaderPinchGesture, EarlySpreadDoesNotStealLaterParallelSwipe) {
  ReaderPinchGesture gesture;
  gesture.update(0, 0, 180, 0);
  gesture.update(-11, 0, 191, 0);
  gesture.update(-12, 0, 192, 0);
  gesture.update(40, 0, 245, 0);
  EXPECT_EQ(gesture.endPair(0), A::None);
}

TEST(ReaderPinchGesture, ReturningToNeutralOrOneNoisySampleDoesNotCommit) {
  for (const bool confirmed : {false, true}) {
    ReaderPinchGesture gesture;
    gesture.update(0, 0, 100, 0);
    gesture.update(-12, 0, 112, 0);
    if (confirmed) gesture.update(-13, 0, 113, 0);
    gesture.update(-4, 0, 104, 0);
    EXPECT_EQ(gesture.endPair(0), A::None);
  }
}

TEST(ReaderPinchGesture, CancelledGestureCannotCommitOnNextReaderLoop) {
  ReaderPinchGesture gesture;
  gesture.update(0, 0, 100, 0);
  gesture.update(-12, 0, 112, 0);
  gesture.update(-13, 0, 113, 0);
  gesture.cancel();  // SDK rotation/swipe, modal, or activity transition wins.
  EXPECT_EQ(gesture.endPair(1), A::None);
  EXPECT_EQ(gesture.endPair(0), A::None);
}

TEST(ReaderPinchGesture, ThirdContactOrReplacementCancelsUntilAllLift) {
  for (const bool replaceContact : {false, true}) {
    ReaderPinchGesture gesture;
    gesture.update(0, 0, 100, 0, 4, 6);
    gesture.update(-12, 0, 112, 0, 4, 6);
    gesture.update(-13, 0, 113, 0, 4, 6);
    if (replaceContact) {
      gesture.update(-13, 0, 113, 0, 4, 7);
    } else {
      EXPECT_EQ(gesture.endPair(3), A::None);
    }
    gesture.update(-17, 0, 117, 0, 4, 6);
    gesture.update(-18, 0, 118, 0, 4, 6);
    EXPECT_EQ(gesture.endPair(0), A::None);
  }
}

TEST(ReaderFontSizeStep, ClampStopsAtBothEndpoints) {
  constexpr uint8_t sizes[] = {10, 12, 16};
  uint8_t pointSize = 16;
  EXPECT_FALSE(changeReaderFontSizeStep(sizes, std::size(sizes), pointSize, true, FontSizeStepMode::Clamp));
  EXPECT_EQ(pointSize, 16);

  pointSize = 10;
  EXPECT_FALSE(changeReaderFontSizeStep(sizes, std::size(sizes), pointSize, false, FontSizeStepMode::Clamp));
  EXPECT_EQ(pointSize, 10);
}

TEST(ReaderFontSizeStep, UsesInstalledAdjacentSizesAndHandlesOneSizeFamilies) {
  constexpr uint8_t irregularSizes[] = {10, 12, 16};
  uint8_t pointSize = 10;
  EXPECT_TRUE(
      changeReaderFontSizeStep(irregularSizes, std::size(irregularSizes), pointSize, true, FontSizeStepMode::Clamp));
  EXPECT_EQ(pointSize, 12);
  EXPECT_TRUE(
      changeReaderFontSizeStep(irregularSizes, std::size(irregularSizes), pointSize, true, FontSizeStepMode::Clamp));
  EXPECT_EQ(pointSize, 16);

  constexpr uint8_t singleSize[] = {14};
  EXPECT_FALSE(changeReaderFontSizeStep(singleSize, std::size(singleSize), pointSize, true, FontSizeStepMode::Clamp));
}
