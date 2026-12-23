#include <gtest/gtest.h>

#include "activities/network/UsbDriveUnplugDetector.h"

TEST(UsbDriveUnplugDetectorTest, DebouncesKnownPowerLossAfterCableWasPresent) {
  UsbDriveUnplugDetector detector;
  EXPECT_TRUE(detector.sampleDue(0));
  EXPECT_FALSE(detector.observe(0, true, true));
  EXPECT_FALSE(detector.sampleDue(249));
  EXPECT_TRUE(detector.sampleDue(250));
  EXPECT_FALSE(detector.observe(250, true, false));
  EXPECT_FALSE(detector.observe(500, true, false));
  EXPECT_TRUE(detector.observe(750, true, false));
}

TEST(UsbDriveUnplugDetectorTest, DoesNotExitIfCableWasNeverObservedOrRemainsPowered) {
  UsbDriveUnplugDetector detector;
  EXPECT_FALSE(detector.observe(0, true, false));
  EXPECT_FALSE(detector.observe(250, true, false));
  EXPECT_FALSE(detector.observe(750, true, false));
  EXPECT_FALSE(detector.observe(1000, true, true));
  EXPECT_FALSE(detector.observe(1250, true, true));
  EXPECT_FALSE(detector.observe(5000, true, true));
}

TEST(UsbDriveUnplugDetectorTest, AFailedReadOrRestoredPowerResetsTheDebounce) {
  UsbDriveUnplugDetector detector;
  EXPECT_FALSE(detector.observe(0, true, true));
  EXPECT_FALSE(detector.observe(250, true, false));
  EXPECT_FALSE(detector.observe(500, false, false));
  EXPECT_FALSE(detector.observe(750, true, false));
  EXPECT_FALSE(detector.observe(1000, true, true));
  EXPECT_FALSE(detector.observe(1250, true, false));
  EXPECT_FALSE(detector.observe(1500, true, false));
  EXPECT_TRUE(detector.observe(1750, true, false));
}

TEST(UsbDriveUnplugDetectorTest, PollingAndDebounceSurviveMillisecondRollover) {
  UsbDriveUnplugDetector detector;
  EXPECT_FALSE(detector.observe(UINT32_MAX - 499, true, true));
  EXPECT_FALSE(detector.observe(UINT32_MAX - 249, true, false));
  EXPECT_FALSE(detector.sampleDue(UINT32_MAX));
  EXPECT_TRUE(detector.sampleDue(0));
  EXPECT_FALSE(detector.observe(0, true, false));
  EXPECT_TRUE(detector.observe(250, true, false));
}
