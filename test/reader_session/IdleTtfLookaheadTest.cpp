#include <gtest/gtest.h>

#include "IdleTtfLookahead.h"

TEST(IdleTtfLookahead, ReversalUsesTheTurnThatWasActuallyPresented) {
  IdleTtfLookahead lookahead;
  lookahead.presented(2, 6, 20);
  EXPECT_EQ(lookahead.targetPage(20), 7);

  lookahead.noteTurn(false, 2, 5);
  lookahead.presented(2, 5, 20);
  EXPECT_TRUE(lookahead.matches(2, 5));
  EXPECT_FALSE(lookahead.matches(2, 6));
  EXPECT_EQ(lookahead.targetPage(20), 4);
  lookahead.advance();
  EXPECT_EQ(lookahead.targetPage(20), 3);
  lookahead.presented(2, 5, 20);  // Redraw without a turn resets only the distance.
  EXPECT_EQ(lookahead.targetPage(20), 4);

  lookahead.noteTurn(true, 2, 6);
  lookahead.presented(2, 6, 20);
  EXPECT_EQ(lookahead.targetPage(20), 7);
}

TEST(IdleTtfLookahead, KeepsTargetsInsideSectionAndFivePageBudget) {
  IdleTtfLookahead lookahead;
  lookahead.presented(2, 2, 3);
  EXPECT_EQ(lookahead.targetPage(3), -1);

  lookahead.noteTurn(false, 2, 1);
  lookahead.presented(2, 1, 3);
  EXPECT_EQ(lookahead.targetPage(3), 0);
  lookahead.advance();
  EXPECT_EQ(lookahead.targetPage(3), -1);

  lookahead.noteTurn(false, 2, 0);
  lookahead.presented(2, 0, 3);
  EXPECT_EQ(lookahead.targetPage(3), 1);
  EXPECT_EQ(lookahead.targetPage(1), -1);

  lookahead.noteTurn(false, 1, -1);  // Back across a chapter boundary.
  lookahead.presented(1, 8, 9);
  for (int page = 7; page >= 3; --page) {
    EXPECT_EQ(lookahead.targetPage(9), page);
    lookahead.advance();
  }
  EXPECT_EQ(lookahead.targetPage(9), -1);
}

TEST(IdleTtfLookahead, JumpsAndReflowsDefaultToForward) {
  IdleTtfLookahead lookahead;
  lookahead.presented(2, 10, 20);
  lookahead.noteTurn(false, 2, 9);
  lookahead.presented(2, 9, 20);
  EXPECT_EQ(lookahead.targetPage(20), 8);

  lookahead.presented(2, 3, 20);  // Jump to earlier position, not a page turn.
  EXPECT_EQ(lookahead.targetPage(20), 4);
  lookahead.noteTurn(false, 2, 2);
  lookahead.presented(1, 5, 10);  // Unmatched pending turn must not affect the jump.
  EXPECT_EQ(lookahead.targetPage(10), 6);
  lookahead.presented(2, 2, 20);
  EXPECT_EQ(lookahead.targetPage(20), 3);
}

TEST(IdleTtfLookahead, BackFromEndOfBookKeepsBackwardDirectionOnTheSameLastPage) {
  IdleTtfLookahead lookahead;
  lookahead.presented(4, 11, 12);
  EXPECT_EQ(lookahead.targetPage(12), -1);
  lookahead.noteTurn(false, 4, -1);
  lookahead.presented(4, 11, 12);
  EXPECT_EQ(lookahead.targetPage(12), 10);
}
