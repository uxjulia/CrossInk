#include <gtest/gtest.h>

#include "BookReadingSpeed.h"

TEST(BookReadingSpeed, WeightsByReadingTimeAndWaitsForThreeMeaningfulPages) {
  BookReadingSpeed speed;
  speed.record(14, 2);  // A caption is not a prose sample.
  speed.record(300, 0);
  speed.record(80, 10);
  speed.record(100, 15);
  speed.record(119, 25);
  EXPECT_EQ(speed.wordsPerMinute(), 0u);
  speed.record(21, 30);
  EXPECT_EQ(speed.wordsPerMinute(), 240u);
  EXPECT_EQ(speed.samples, 3u);
  speed = {};
  EXPECT_EQ(speed.wordsPerMinute(), 0u);
}

TEST(BookReadingSpeed, CapsOverflowAndIgnoresImpossibleTotals) {
  BookReadingSpeed speed;
  speed.record(UINT32_MAX - 40, 1);
  speed.record(20, 1);
  speed.record(30, 1);  // Would overflow the word total; this is not a sample.
  EXPECT_EQ(speed.wordsPerMinute(), 0u);
  speed.record(20, 1);
  EXPECT_EQ(speed.wordsPerMinute(), UINT32_MAX);
}

TEST(ReadingSpeedWordCounter, JoinsStyleAndHyphenFragments) {
  ReadingSpeedWordCounter counter;
  counter.beginLine();
  counter.addToken(false, true, false);   // beginning of a styled word
  counter.addToken(false, true, false);   // same word with a different style
  counter.addToken(false, false, false);  // attached punctuation
  counter.addToken(true, true, true);     // beginning of a wrapped word
  counter.beginLine();
  counter.addToken(false, true, false);  // remainder of the wrapped word
  counter.addToken(true, true, true);    // wraps across page turn
  EXPECT_EQ(counter.result().words, 3u);
  ASSERT_TRUE(counter.result().endsWithInsertedHyphen);
  ReadingSpeedWordCounter next(counter.result().endsWithInsertedHyphen);
  next.beginLine();
  next.addToken(false, true, false);
  next.addToken(true, true, false);
  next.beginLine();
  next.addToken(false, true, false);
  EXPECT_EQ(next.result().words, 2u);
  EXPECT_FALSE(next.result().endsWithInsertedHyphen);
}

TEST(BookReadingSpeed, AvoidsLabelingUnsegmentedScriptsAsWords) {
  EXPECT_FALSE(readingSpeedHasWordBoundaries("zh-Hans"));
  EXPECT_FALSE(readingSpeedHasWordBoundaries("th"));
  EXPECT_FALSE(readingSpeedHasWordBoundaries("ja-JP"));
  EXPECT_TRUE(readingSpeedHasWordBoundaries("ko-KR"));
  EXPECT_TRUE(readingSpeedHasWordBoundaries("en-US"));
  EXPECT_TRUE(readingSpeedNeedsSegmentation(0x4E00));
  EXPECT_TRUE(readingSpeedNeedsSegmentation(0x3042));
  EXPECT_FALSE(readingSpeedNeedsSegmentation(0xD55C));
  EXPECT_FALSE(readingSpeedNeedsSegmentation(0x09AC));
}
