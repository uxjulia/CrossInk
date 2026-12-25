#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "util/EpubDisplayProgress.h"

using namespace EpubDisplayProgress;

TEST(EpubDisplayProgress, OnlyCompletedLayoutConfirmsExactFinalPage) {
  EXPECT_TRUE(isFinalPage(3, 4, 6, 7, true));
  EXPECT_FALSE(isFinalPage(3, 4, 6, 7, false));
  EXPECT_FALSE(isFinalPage(3, 4, 5, 7, true));
  EXPECT_FALSE(isFinalPage(2, 4, 6, 7, true));
  EXPECT_FALSE(isFinalPage(4, 4, 0, 1, true));
  EXPECT_FALSE(isFinalPage(0, 1, -1, 0, true));
}

TEST(EpubDisplayProgress, CapsOnlyAtEachDisplayRoundingBoundary) {
  for (int precision = 0; precision <= 2; ++precision) {
    const float cap = precision == 0 ? 99.0f : precision == 1 ? 99.9f : 99.99f;
    EXPECT_FLOAT_EQ(percent(99.999f, false, precision), cap);
    EXPECT_FLOAT_EQ(percent(100.0f, false, precision), cap);
    EXPECT_FLOAT_EQ(percent(99.0f, false, precision), 99.0f);
    EXPECT_FLOAT_EQ(percent(65.0f, true, precision), 100.0f);
  }
  EXPECT_FLOAT_EQ(percent(99.499f, false, 0), 99.499f);
  EXPECT_FLOAT_EQ(percent(99.5f, false, 0), 99.0f);
  EXPECT_FLOAT_EQ(percent(99.949f, false, 1), 99.949f);
  EXPECT_FLOAT_EQ(percent(99.994f, false, 2), 99.994f);
}

TEST(EpubDisplayProgress, SamePageEndForReaderAndHome) {
  EXPECT_FLOAT_EQ(pageEndFraction(5, 7), 6.0f / 7);
  EXPECT_FLOAT_EQ(pageEndFraction(6, 7), 1.0f);
  EXPECT_FLOAT_EQ(pageEndFraction(0, 0), 0.0f);
  EXPECT_FLOAT_EQ(pageEndFraction(-1, 3), 0.0f);
  EXPECT_FLOAT_EQ(pageEndFraction(20, 7), 1.0f);
}

TEST(EpubDisplayProgress, StatusPercentageMatchesFloatPrintfAtRoundingBoundaries) {
  for (int precision = 0; precision <= 2; ++precision) {
    const int scale = precision == 0 ? 1 : precision == 1 ? 10 : 100;
    auto check = [precision](float value) {
      char expected[32], actual[32];
      std::snprintf(expected, sizeof(expected), "%.*f%%", precision, static_cast<double>(value));
      formatStatusPercentage(actual, sizeof(actual), value, precision);
      EXPECT_STREQ(actual, expected) << value << " at precision " << precision;
    };
    check(0.0f);
    check(100.0f);
    check(-0.0f);
    check(-1.25f);
    check(100.125f);
    check(std::numeric_limits<float>::infinity());
    check(std::numeric_limits<float>::quiet_NaN());
    for (int i = 0; i < 100 * scale; ++i) {
      const float boundary = (i + 0.5f) / scale;
      check(std::nextafter(boundary, 0.0f));
      check(boundary);
      check(std::nextafter(boundary, 100.0f));
    }
  }
}
