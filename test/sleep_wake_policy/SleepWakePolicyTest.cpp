#include <gtest/gtest.h>

#include "SleepWakePolicy.h"

namespace {
constexpr size_t kExpectedFrameBytes = 52272;
}

TEST(SleepWakePolicy, Uc8279X3OrdinaryWakeWithoutFrameIsNotSeamless) {
  EXPECT_FALSE(SleepWakePolicy::shouldInitializeSeamlessly(SleepWakePolicy::Resume::SplashlessWake,
                                                           /*isUc8279X3=*/true, /*hasValidFrame=*/false));
}

TEST(SleepWakePolicy, Uc8279X3QuickResumeWithValidFrameIsSeamless) {
  const bool validFrame =
      SleepWakePolicy::hasValidSavedFrame(/*exists=*/true, kExpectedFrameBytes, kExpectedFrameBytes);
  EXPECT_TRUE(validFrame);
  EXPECT_TRUE(SleepWakePolicy::shouldInitializeSeamlessly(SleepWakePolicy::Resume::SplashlessWake,
                                                          /*isUc8279X3=*/true, validFrame));
}

TEST(SleepWakePolicy, ColdBootIsNotSeamless) {
  EXPECT_FALSE(SleepWakePolicy::shouldInitializeSeamlessly(SleepWakePolicy::Resume::Splash,
                                                           /*isUc8279X3=*/true, /*hasValidFrame=*/true));
}

TEST(SleepWakePolicy, SilentRestartRetainsExistingSeamlessBehavior) {
  EXPECT_TRUE(SleepWakePolicy::shouldInitializeSeamlessly(SleepWakePolicy::Resume::Silent,
                                                          /*isUc8279X3=*/true, /*hasValidFrame=*/false));
}

TEST(SleepWakePolicy, OtherProfilesRetainExistingSplashlessBehavior) {
  EXPECT_TRUE(SleepWakePolicy::shouldInitializeSeamlessly(SleepWakePolicy::Resume::SplashlessWake,
                                                          /*isUc8279X3=*/false, /*hasValidFrame=*/false));
}

TEST(SleepWakePolicy, MissingOrWrongSizedFrameIsInvalid) {
  EXPECT_FALSE(SleepWakePolicy::hasValidSavedFrame(/*exists=*/false, kExpectedFrameBytes, kExpectedFrameBytes));
  EXPECT_FALSE(SleepWakePolicy::hasValidSavedFrame(/*exists=*/true, kExpectedFrameBytes - 1, kExpectedFrameBytes));
  EXPECT_FALSE(SleepWakePolicy::hasValidSavedFrame(/*exists=*/true, kExpectedFrameBytes + 1, kExpectedFrameBytes));
}

TEST(SleepWakePolicy, OnlyOrdinarySplashlessReaderWakeCanCombineStateSaves) {
  using SleepWakePolicy::canCombineSplashRearmWithReaderGuard;
  EXPECT_TRUE(canCombineSplashRearmWithReaderGuard(true, false, false, false, false, false));
  EXPECT_FALSE(canCombineSplashRearmWithReaderGuard(false, false, false, false, false, false));  // Home / crash guard
  EXPECT_FALSE(canCombineSplashRearmWithReaderGuard(true, true, false, false, false, false));    // Pending firmware
  EXPECT_FALSE(canCombineSplashRearmWithReaderGuard(true, false, true, false, false, false));    // Panic
  EXPECT_FALSE(canCombineSplashRearmWithReaderGuard(true, false, false, true, false, false));    // Quick Resume
  EXPECT_FALSE(canCombineSplashRearmWithReaderGuard(true, false, false, false, true, false));    // Frame recovery
  EXPECT_FALSE(canCombineSplashRearmWithReaderGuard(true, false, false, false, false, true));    // Fading fix
}

TEST(SleepWakePolicy, EarlyDisplayStartupRequiresNormalVerifiedWake) {
  using SleepWakePolicy::canOverlapDisplayWithStorage;
  EXPECT_TRUE(canOverlapDisplayWithStorage(true, false, false, false, false));
  EXPECT_FALSE(canOverlapDisplayWithStorage(false, false, false, false, false));
  EXPECT_FALSE(canOverlapDisplayWithStorage(true, true, false, false, false));
  EXPECT_FALSE(canOverlapDisplayWithStorage(true, false, true, false, false));
  EXPECT_FALSE(canOverlapDisplayWithStorage(true, false, false, true, false));
  EXPECT_FALSE(canOverlapDisplayWithStorage(true, false, false, false, true));
}
