#include <DarkModeSchedule.h>
#include <gtest/gtest.h>

namespace {
constexpr int64_t midnight = 1764547200;  // 2025-12-01T00:00:00Z
constexpr int64_t hour = 3600;
constexpr int64_t minute = 60;
constexpr uint8_t utc = 48;
constexpr uint8_t on = DarkModeSchedule::kDefaultOn;
constexpr uint8_t off = DarkModeSchedule::kDefaultOff;
using DarkModeSchedule::latestBoundary;

TEST(DarkModeSchedule, OvernightWindowAtBoundarySeconds) {
  const auto previousNight = latestBoundary(midnight, utc, on, off);
  ASSERT_TRUE(previousNight.on);
  EXPECT_EQ(latestBoundary(midnight + 7 * hour - 1, utc, on, off).key, previousNight.key);
  const auto daytime = latestBoundary(midnight + 7 * hour, utc, on, off);
  EXPECT_TRUE(daytime.isNew(previousNight.key));
  EXPECT_FALSE(daytime.on);
  EXPECT_EQ(latestBoundary(midnight + 22 * hour - 1, utc, on, off).key, daytime.key);
  const auto nextNight = latestBoundary(midnight + 22 * hour, utc, on, off);
  EXPECT_TRUE(nextNight.isNew(daytime.key));
  EXPECT_TRUE(nextNight.on);
  EXPECT_EQ(latestBoundary(midnight + 24 * hour, utc, on, off).key, nextNight.key);
}

TEST(DarkModeSchedule, DaytimeWindowAndQuarterHourTimezone) {
  constexpr uint8_t utcPlusFiveFortyFive = 71;
  EXPECT_FALSE(latestBoundary(midnight + 1 * hour + 45 * minute - 1, utcPlusFiveFortyFive, 15, 20).on);
  EXPECT_TRUE(latestBoundary(midnight + 1 * hour + 45 * minute, utcPlusFiveFortyFive, 15, 20).on);
  EXPECT_FALSE(latestBoundary(midnight + 4 * hour + 15 * minute, utcPlusFiveFortyFive, 15, 20).on);
  EXPECT_TRUE(latestBoundary(midnight + 3 * hour, 28, on, off).on);  // previous evening in UTC-5
}

TEST(DarkModeSchedule, PreservesManualOverrideThroughRebootUntilNextBoundary) {
  const auto initialNight = latestBoundary(midnight + 2 * hour, utc, on, off);
  const auto persisted = initialNight.key;
  EXPECT_FALSE(latestBoundary(midnight + 6 * hour, utc, on, off).isNew(persisted));
  EXPECT_TRUE(latestBoundary(midnight + 8 * hour, utc, on, off).isNew(persisted));
  const auto wokeAfterMoreThanOneDay = latestBoundary(midnight + 26 * hour, utc, on, off);
  EXPECT_TRUE(wokeAfterMoreThanOneDay.isNew(persisted));
  EXPECT_TRUE(wokeAfterMoreThanOneDay.on);
}

TEST(DarkModeSchedule, ConfigurationChangeTakesEffectEvenAtSameBoundary) {
  const auto previous = latestBoundary(midnight, utc, on, off);
  EXPECT_TRUE(latestBoundary(midnight, utc, on, off + 1).isNew(previous.key));
  EXPECT_TRUE(latestBoundary(midnight, utc + 4, on + 2, off).isNew(previous.key));
  EXPECT_TRUE(previous.isNew(0));  // Reenabled explicitly.
}

TEST(DarkModeSchedule, RejectsInvalidClockAndSchedule) {
  EXPECT_FALSE(latestBoundary(0, utc, on, off).isNew(0));
  EXPECT_FALSE(latestBoundary(INT64_MAX, utc, on, off).isNew(0));
  EXPECT_FALSE(latestBoundary(midnight, 105, on, off).isNew(0));
  EXPECT_FALSE(latestBoundary(midnight, utc, 48, off).isNew(0));
  EXPECT_FALSE(latestBoundary(midnight, utc, on, on).isNew(0));
}
}  // namespace
