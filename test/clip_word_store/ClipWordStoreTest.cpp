#include <gtest/gtest.h>

#include <string>
#include <type_traits>
#include <vector>

#include "ClippingStore.h"
#include "Epub/Epub/ReaderRenderSpec.h"
#include "activities/reader/ClipSelectionPaging.h"
#include "activities/reader/FocusReadingText.h"
#include "activities/reader/WordRef.h"
#include "clippings/ClipTextBuilder.h"
#include "clippings/ClippingHighlightGeometry.h"
#include "clippings/ClippingMatchTracker.h"
#include "clippings/ClippingTextMatcher.h"

TEST(ClipWordStore, StoresNullTerminatedUtf8TextWithStableOffsets) {
  ClipWordStore store;
  WordRef first;
  WordRef second;

  ASSERT_TRUE(store.appendText(first, "first"));
  ASSERT_TRUE(store.appendText(second, "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D"));  // Hebrew UTF-8

  EXPECT_EQ(first.textOffset, 0);
  EXPECT_EQ(first.textLength, 5);
  EXPECT_STREQ(store.text(first), "first");
  EXPECT_STREQ(store.text(second), "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D");
  EXPECT_TRUE(std::is_trivially_copyable_v<WordRef>);
}

TEST(ClipWordStore, RejectsTextPastTheUint16PoolBoundary) {
  ClipWordStore store;
  WordRef longWord;
  const std::string text(ClipWordStore::MAX_TEXT_POOL_BYTES - 1, 'x');

  ASSERT_TRUE(store.appendText(longWord, text.c_str()));
  EXPECT_EQ(store.textPool.size(), ClipWordStore::MAX_TEXT_POOL_BYTES);

  WordRef overflow;
  EXPECT_FALSE(store.appendText(overflow, "x"));
}

TEST(ClipSelectionPaging, AdvancesOnlyAfterTheFinalWordOfTheCurrentPage) {
  std::vector<WordRef> words(5);
  words[0].pageIdx = 0;
  words[1].pageIdx = 0;
  words[2].pageIdx = 1;
  words[3].pageIdx = 1;
  words[4].pageIdx = 2;
  const uint16_t order[] = {0, 1, 2, 3, 4};

  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndex(words, order, std::size(order), 0), -1);
  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndex(words, order, std::size(order), 1), 2);
  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndex(words, order, std::size(order), 3), 4);
  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndex(words, order, std::size(order), 4), -1);
}

TEST(ClipSelectionPaging, RequiresARealDragBeforePaging) {
  EXPECT_FALSE(ClipSelectionPaging::hasDraggedFrom(10, 20, 10, 20));
  EXPECT_FALSE(ClipSelectionPaging::hasDraggedFrom(10, 20, 13, 17));
  EXPECT_TRUE(ClipSelectionPaging::hasDraggedFrom(10, 20, 14, 20));
  EXPECT_TRUE(ClipSelectionPaging::hasDraggedFrom(10, 20, 10, 16));
}

TEST(ClipSelectionPaging, RequiresAHoldAtTheFinalDraggedWordBeforePaging) {
  std::vector<WordRef> words(3);
  words[0].pageIdx = 0;
  words[1].pageIdx = 0;
  words[2].pageIdx = 1;
  const uint16_t order[] = {0, 1, 2};

  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndexForTouchDrag(false, 0, words, order, std::size(order), 1), -1);
  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndexForTouchDrag(true, 2, words, order, std::size(order), 1), -1);
  EXPECT_EQ(ClipSelectionPaging::nextPageStartIndexForTouchDrag(true, 0, words, order, std::size(order), 1), 2);
  EXPECT_FALSE(ClipSelectionPaging::hasHeldPageEndLongEnough(999, 0));
  EXPECT_TRUE(ClipSelectionPaging::hasHeldPageEndLongEnough(1000, 0));
}

TEST(ClipSelectionPaging, AllowsOnlySmallPageEndDwellTouchJitter) {
  WordRef word;
  word.x = 100;
  word.y = 200;
  word.w = 20;
  word.h = 10;

  EXPECT_TRUE(ClipSelectionPaging::isWithinPageEndDwellSlop(word, 95, 195));
  EXPECT_TRUE(ClipSelectionPaging::isWithinPageEndDwellSlop(word, 127, 217));
  EXPECT_FALSE(ClipSelectionPaging::isWithinPageEndDwellSlop(word, 91, 200));
  EXPECT_FALSE(ClipSelectionPaging::isWithinPageEndDwellSlop(word, 120, 218));
}

TEST(ClipTextBuilder, JoinsInsertedHyphenAcrossParagraphBoundary) {
  ClipWordStore store;
  WordRef prefix;
  prefix.pageIdx = 0;
  prefix.pageWordIndex = 0;
  prefix.endsWithInsertedHyphen = true;
  ASSERT_TRUE(store.appendText(prefix, "hyphen-"));
  store.words.push_back(prefix);

  WordRef suffix;
  suffix.pageIdx = 1;
  suffix.pageWordIndex = 0;
  suffix.paragraphStart = true;  // Layout-derived marker at the start of the next page.
  ASSERT_TRUE(store.appendText(suffix, "ated"));
  store.words.push_back(suffix);

  const uint16_t order[] = {0, 1};
  const ClippingResult result = ClipTextBuilder::build(store, order, 0, 1, 0, 2);

  EXPECT_EQ(result.text, "hyphenated");
}

TEST(ClipTextBuilder, RespectsAuthoredSpacesAfterHyphensAtLineWraps) {
  const struct {
    const char* prefix;
    const char* suffix;
    bool spaceBeforeSuffix;
    bool insertedHyphen;
    const char* expected;
  } cases[] = {
      {"short-", "and long-term plans.", true, false, "short- and long-term plans."},
      {"short-", "term", false, false, "short-term"},
      {"hyphen-", "ated", false, true, "hyphenated"},
  };
  for (const auto& test : cases) {
    SCOPED_TRACE(test.expected);
    ClipWordStore store;
    WordRef prefix;
    prefix.x = 100;
    prefix.y = 10;
    prefix.w = 40;
    prefix.h = 20;
    prefix.endsWithInsertedHyphen = test.insertedHyphen;
    ASSERT_TRUE(store.appendText(prefix, test.prefix));
    store.words.push_back(prefix);

    WordRef suffix;
    suffix.y = 30;
    suffix.h = 20;
    suffix.pageWordIndex = 1;
    suffix.hasSpaceBefore = test.spaceBeforeSuffix;
    ASSERT_TRUE(store.appendText(suffix, test.suffix));
    store.words.push_back(suffix);

    const uint16_t order[] = {0, 1};
    EXPECT_EQ(ClipTextBuilder::build(store, order, 0, 1, 0, 1).text, test.expected);
  }
}

TEST(ClipTextBuilder, PreservesNarrowSpacesAndAttachedFragmentsInEitherLineOrder) {
  ClipWordStore store;
  const char* texts[] = {"master", "’s", "tools"};
  for (uint16_t i = 0; i < 3; ++i) {
    WordRef word;
    word.x = 12 * i;
    word.w = 10;
    word.pageWordIndex = i;
    word.hasSpaceBefore = i == 2;
    ASSERT_TRUE(store.appendText(word, texts[i]));
    store.words.push_back(word);
  }

  const uint16_t forward[] = {0, 1, 2};
  EXPECT_EQ(ClipTextBuilder::build(store, forward, 0, 2, 0, 1).text, "master’s tools");

  // An RTL line is visited in reverse layout order. The space still belongs to the same pair.
  const uint16_t reverse[] = {2, 1, 0};
  EXPECT_EQ(ClipTextBuilder::build(store, reverse, 0, 2, 0, 1).text, "tools ’smaster");
}

TEST(ClipTextBuilder, JoinsMaxTrackingStyleFragmentsWithoutLosingExplicitSpaces) {
  ClipWordStore store;
  const char* texts[] = {"master", "’s", "tools", "next"};
  for (uint16_t i = 0; i < 4; ++i) {
    WordRef word;
    word.x = 15 * i;
    word.w = 10;
    word.pageWordIndex = i;
    word.followsWordInBlock = i == 1 || i == 2;
    word.trackingJoinSlack = 3;
    word.hasSpaceBefore = i == 2;
    ASSERT_TRUE(store.appendText(word, texts[i]));
    store.words.push_back(word);
  }

  const uint16_t forward[] = {0, 1, 2, 3};
  EXPECT_EQ(ClipTextBuilder::build(store, forward, 0, 3, 0, 1).text, "master’s tools next");
  const uint16_t reverse[] = {3, 2, 1, 0};
  EXPECT_EQ(ClipTextBuilder::build(store, reverse, 0, 3, 0, 1).text, "next tools ’smaster");

  store.words[1].trackingJoinSlack = 0;
  EXPECT_EQ(ClipTextBuilder::build(store, forward, 0, 1, 0, 1).text, "master ’s");
}

TEST(ClipTextBuilder, KeepsAnAuthoredHyphenInAPartialSelectionOfALayoutHyphenatedWord) {
  ClipWordStore store;
  WordRef word;
  word.sourceStart = 90;
  word.sourceEnd = 98;
  word.endsWithInsertedHyphen = true;
  ASSERT_TRUE(store.appendText(word, "wëll-kno-"));
  store.words.push_back(word);
  const uint16_t order[] = {0};
  const ClipTextBuilder::SelectionBounds bounds{0, 0, 0, 0, 0, 6};
  const auto result = ClipTextBuilder::build(store, order, 0, 0, 0, 1, &bounds);
  EXPECT_EQ(result.text, "wëll-");
  EXPECT_EQ(result.sourceStart, 90U);
  EXPECT_EQ(result.sourceEnd, 95U);

  const ClipTextBuilder::SelectionBounds completeBounds{0, 0, 0, 0, 0, word.textLength};
  EXPECT_EQ(ClipTextBuilder::build(store, order, 0, 0, 0, 1, &completeBounds).text, "wëll-kno");
}

TEST(ClipTextBuilder, DoesNotJoinAfterAnAuthoredHyphenSelectedFirstInReverseOrder) {
  ClipWordStore store;
  WordRef leading;
  leading.paragraphStart = true;
  ASSERT_TRUE(store.appendText(leading, "other"));
  store.words.push_back(leading);
  WordRef trailing;
  trailing.pageWordIndex = 1;
  trailing.endsWithInsertedHyphen = true;
  ASSERT_TRUE(store.appendText(trailing, "well-kno-"));
  store.words.push_back(trailing);
  const uint16_t reverse[] = {1, 0};
  const ClipTextBuilder::SelectionBounds bounds{0, 0, 0, 0, 1, 5};
  EXPECT_EQ(ClipTextBuilder::build(store, reverse, 0, 1, 0, 1, &bounds).text, "well-\nother");
}

TEST(ClipTextBuilder, AppliesDictionaryFragmentBoundsToTheirOwnPages) {
  ClipWordStore store;
  WordRef first;
  first.pageIdx = 0;
  first.pageWordIndex = 0;
  first.x = 0;
  first.w = 5;
  ASSERT_TRUE(store.appendText(first, "start"));
  store.words.push_back(first);

  WordRef middle;
  middle.pageIdx = 0;
  middle.pageWordIndex = 1;
  middle.x = 10;
  middle.w = 6;
  ASSERT_TRUE(store.appendText(middle, "middle"));
  store.words.push_back(middle);

  WordRef last;
  last.pageIdx = 1;
  last.pageWordIndex = 0;
  ASSERT_TRUE(store.appendText(last, "finish"));
  store.words.push_back(last);

  const uint16_t order[] = {0, 1, 2};
  const ClipTextBuilder::SelectionBounds bounds{0, 0, 4, 1, 0, 1};
  const ClippingResult result = ClipTextBuilder::build(store, order, 0, 2, 0, 2, &bounds);

  EXPECT_EQ(result.text, "t middle f");
}

TEST(ClipTextBuilder, KeepsVerticalTableSelectionsInTheirColumn) {
  ClipWordStore store;
  constexpr uint16_t leftColumn = 8;
  constexpr uint16_t rightColumn = 9;
  const char* texts[] = {"left-top", "right-top", "left-bottom", "right-bottom"};
  const uint16_t columns[] = {leftColumn, rightColumn, leftColumn, rightColumn};
  const int xs[] = {0, 100, 0, 100};
  const int ys[] = {0, 0, 20, 20};
  for (uint16_t i = 0; i < 4; ++i) {
    WordRef word;
    word.pageWordIndex = i;
    word.tableSelection = columns[i];
    word.x = xs[i];
    word.y = ys[i];
    word.w = 20;
    word.h = 10;
    ASSERT_TRUE(store.appendText(word, texts[i]));
    store.words.push_back(word);
  }

  const uint16_t order[] = {0, 1, 2, 3};
  const ClippingResult result = ClipTextBuilder::build(store, order, 1, 3, 0, 1, nullptr, rightColumn);

  EXPECT_EQ(result.text, "right-top\nright-bottom");
  EXPECT_EQ(result.wordCount, 2);
  EXPECT_EQ(result.startPageWordIndex, 1);
  EXPECT_EQ(result.endPageWordIndex, 3);
  EXPECT_EQ(result.tableSelection, rightColumn);
}

TEST(ClipTextBuilder, RetainsSelectionMetadata) {
  ClipWordStore store;
  WordRef first;
  first.pageIdx = 1;
  first.pageWordIndex = 2;
  first.tableSelection = 7;
  ASSERT_TRUE(store.appendText(first, "first"));
  store.words.push_back(first);

  WordRef last;
  last.pageIdx = 3;
  last.pageWordIndex = 5;
  last.tableSelection = 7;
  last.x = 10;
  ASSERT_TRUE(store.appendText(last, "last"));
  store.words.push_back(last);

  const uint16_t order[] = {0, 1};
  const ClippingResult result = ClipTextBuilder::build(store, order, 0, 1, 10, 8, nullptr, 7);

  EXPECT_EQ(result.text, "first last");
  EXPECT_EQ(result.sectionPage, 11);
  EXPECT_EQ(result.endSectionPage, 13);
  EXPECT_EQ(result.sectionPageCount, 8);
  EXPECT_EQ(result.startPageWordIndex, 2);
  EXPECT_EQ(result.endPageWordIndex, 5);
  EXPECT_EQ(result.paragraphIndex, UINT16_MAX);
  EXPECT_EQ(result.tableSelection, 7);
  EXPECT_EQ(result.wordCount, 2);
}

TEST(ClippingTextMatcher, MatchesLayoutInsertedHyphenFragmentsAsOneToken) {
  constexpr char token[] = "correctly";
  EXPECT_EQ(ClippingTextMatcher::matchTokenFragment("cor-", true, token, sizeof(token) - 1, 0),
            ClippingTextMatcher::TokenFragmentMatch::CONTINUES_TOKEN);
  EXPECT_EQ(ClippingTextMatcher::matchTokenFragment("rectly", false, token, sizeof(token) - 1, 3),
            ClippingTextMatcher::TokenFragmentMatch::COMPLETES_TOKEN);
}

TEST(ClippingTextMatcher, MatchesAdjacentDisplayFragmentsAsOneToken) {
  constexpr char token[] = "it\xE2\x80\xA6";
  EXPECT_EQ(ClippingTextMatcher::matchTokenFragment("it", false, token, sizeof(token) - 1, 0),
            ClippingTextMatcher::TokenFragmentMatch::CONTINUES_TOKEN);
  EXPECT_EQ(ClippingTextMatcher::matchTokenFragment("\xE2\x80\xA6", false, token, sizeof(token) - 1, 2),
            ClippingTextMatcher::TokenFragmentMatch::COMPLETES_TOKEN);
}

TEST(ClippingTextMatcher, MatchesNonBreakingSpaceBeforeAdjacentEllipsisFragment) {
  constexpr char token[] = "it \xE2\x80\xA6";
  const auto firstFragment =
      ClippingTextMatcher::matchTokenFragmentWithLength("it", false, token, sizeof(token) - 1, 0);
  EXPECT_EQ(firstFragment.match, ClippingTextMatcher::TokenFragmentMatch::CONTINUES_TOKEN);
  EXPECT_EQ(firstFragment.tokenBytes, 2);

  const auto ellipsisFragment = ClippingTextMatcher::matchTokenFragmentWithLength(
      "\xC2\xA0\xE2\x80\xA6", false, token, sizeof(token) - 1, firstFragment.tokenBytes);
  EXPECT_EQ(ellipsisFragment.match, ClippingTextMatcher::TokenFragmentMatch::COMPLETES_TOKEN);
  EXPECT_EQ(ellipsisFragment.tokenBytes, 4);
}

TEST(ClippingHighlightGeometry, TightSpacingUsesAdjacentNonOverlappingBands) {
  const auto first = ClippingHighlightGeometry::lineBand(100, 35, 0, 70);
  const auto next = ClippingHighlightGeometry::lineBand(125, 35, 0, 70);
  EXPECT_EQ(first.y, 105);
  EXPECT_EQ(first.height, 25);
  EXPECT_EQ(first.y + first.height, next.y);
}

TEST(ClippingHighlightGeometry, NormalAndLooseSpacingFollowLayoutRounding) {
  const auto normal = ClippingHighlightGeometry::lineBand(100, 35, 0, 100);
  EXPECT_EQ(normal.y, 100);
  EXPECT_EQ(normal.height, 35);
  const auto loose = ClippingHighlightGeometry::lineBand(100, 35, 0, 200);
  EXPECT_EQ(loose.y, 100);
  EXPECT_EQ(loose.height, 70);
}

TEST(ClippingHighlightGeometry, ExplicitMixedFontAndTableHeightsTakePrecedence) {
  const auto mixed = ClippingHighlightGeometry::lineBand(100, 50, 38, 70);
  EXPECT_EQ(mixed.y, 106);
  EXPECT_EQ(mixed.height, 38);
  const auto table = ClippingHighlightGeometry::lineBand(100, 35, 24, 70);
  EXPECT_EQ(table.y, 105);
  EXPECT_EQ(table.height, 24);
  const auto ruby = ClippingHighlightGeometry::lineBand(100, 35, 42, 70);
  EXPECT_EQ(ruby.y, 100);
  EXPECT_EQ(ruby.height, 42);
}

TEST(ClippingHighlightGeometry, BridgesVisibleWordsSeparatedByHiddenLayoutSpace) {
  const ClippingHighlightGeometry::WordRect wordBeforeEllipsis{12, 100, 200, 32, 20};
  const ClippingHighlightGeometry::WordRect ellipsis{13, 140, 200, 10, 20};
  ClippingHighlightGeometry::GapRect gap;

  ASSERT_TRUE(ClippingHighlightGeometry::gapBetweenAdjacentWords(wordBeforeEllipsis, ellipsis, gap));
  EXPECT_EQ(gap.x, 132);
  EXPECT_EQ(gap.y, 200);
  EXPECT_EQ(gap.width, 8);
  EXPECT_EQ(gap.height, 20);
}

TEST(ClippingHighlightGeometry, DoesNotBridgeDifferentLinesOrUnselectedWords) {
  const ClippingHighlightGeometry::WordRect first{12, 100, 200, 32, 20};
  ClippingHighlightGeometry::GapRect gap;

  EXPECT_FALSE(ClippingHighlightGeometry::gapBetweenAdjacentWords(first, {13, 140, 220, 10, 20}, gap));
  EXPECT_FALSE(ClippingHighlightGeometry::gapBetweenAdjacentWords(first, {14, 140, 200, 10, 20}, gap));
}

TEST(ClippingHighlightGeometry, KeepsTextFallbackInTheMatchedTableColumn) {
  constexpr uint16_t rightColumn = 9;
  EXPECT_TRUE(ClippingHighlightGeometry::matchesTableSelection(rightColumn, rightColumn));
  EXPECT_FALSE(ClippingHighlightGeometry::matchesTableSelection(rightColumn, 8));
  EXPECT_TRUE(ClippingHighlightGeometry::matchesTableSelection(UINT16_MAX, 8));
  EXPECT_TRUE(ClippingHighlightGeometry::isTableColumnCandidate(rightColumn));
  EXPECT_FALSE(ClippingHighlightGeometry::isTableColumnCandidate(UINT16_MAX));
  EXPECT_TRUE(ClippingHighlightGeometry::matchesTableColumn(rightColumn, 17, 8));
  EXPECT_FALSE(ClippingHighlightGeometry::matchesTableColumn(rightColumn, 8, 8));
}

TEST(FocusReadingText, DrawsClippingPrefixWithThePrewarmedBoldStyle) {
  struct Run {
    int x;
    std::string text;
    EpdFontFamily::Style style;
  };
  std::vector<Run> runs;

  ASSERT_TRUE(FocusReadingText::drawSplitRuns(
      "reader", 6, 2, 100, 18, EpdFontFamily::REGULAR, false,
      [&runs](const int x, const char* text, const EpdFontFamily::Style style) { runs.push_back({x, text, style}); }));

  ASSERT_EQ(runs.size(), 2U);
  EXPECT_EQ(runs[0].x, 100);
  EXPECT_EQ(runs[0].text, "re");
  EXPECT_EQ(runs[0].style, EpdFontFamily::BOLD);
  EXPECT_EQ(runs[1].x, 118);
  EXPECT_EQ(runs[1].text, "ader");
  EXPECT_EQ(runs[1].style, EpdFontFamily::REGULAR);
}

TEST(FocusReadingText, DrawsTheRegularSuffixFirstForRtlClippings) {
  struct Run {
    int x;
    std::string text;
    EpdFontFamily::Style style;
  };
  std::vector<Run> runs;

  ASSERT_TRUE(FocusReadingText::drawSplitRuns(
      "reader", 6, 2, 100, 18, EpdFontFamily::REGULAR, true,
      [&runs](const int x, const char* text, const EpdFontFamily::Style style) { runs.push_back({x, text, style}); }));

  ASSERT_EQ(runs.size(), 2U);
  EXPECT_EQ(runs[0].x, 100);
  EXPECT_EQ(runs[0].text, "ader");
  EXPECT_EQ(runs[0].style, EpdFontFamily::REGULAR);
  EXPECT_EQ(runs[1].x, 118);
  EXPECT_EQ(runs[1].text, "re");
  EXPECT_EQ(runs[1].style, EpdFontFamily::BOLD);
}

TEST(FocusReadingText, PreservesAnEndBoundaryAsABoldRun) {
  struct Run {
    int x;
    std::string text;
    EpdFontFamily::Style style;
  };
  std::vector<Run> runs;

  ASSERT_TRUE(FocusReadingText::drawSplitRuns(
      "reader", 6, 6, 100, 18, EpdFontFamily::REGULAR, false,
      [&runs](const int x, const char* text, const EpdFontFamily::Style style) { runs.push_back({x, text, style}); }));

  ASSERT_EQ(runs.size(), 2U);
  EXPECT_EQ(runs[0].x, 100);
  EXPECT_EQ(runs[0].text, "reader");
  EXPECT_EQ(runs[0].style, EpdFontFamily::BOLD);
  EXPECT_EQ(runs[1].x, 118);
  EXPECT_EQ(runs[1].text, "");
  EXPECT_EQ(runs[1].style, EpdFontFamily::REGULAR);
}

TEST(ClippingTextMatcher, RejectsAuthoredHyphensAndMismatchedInsertedSuffixes) {
  constexpr char token[] = "correctly";
  constexpr char authoredHyphenToken[] = "wellknown";
  EXPECT_EQ(ClippingTextMatcher::matchTokenFragment("well-known", false, authoredHyphenToken,
                                                    sizeof(authoredHyphenToken) - 1, 0),
            ClippingTextMatcher::TokenFragmentMatch::MISMATCH);
  EXPECT_EQ(ClippingTextMatcher::matchTokenFragment("rectify", false, token, sizeof(token) - 1, 3),
            ClippingTextMatcher::TokenFragmentMatch::MISMATCH);
}

TEST(ClippingLayout, RejectsStoredRangeWhenFontChangesWithoutChangingPageCount) {
  ReaderRenderSpec original;
  original.fontId = 12;
  original.viewportWidth = 760;
  original.viewportHeight = 430;

  ReaderRenderSpec changed = original;
  changed.fontId = 16;

  Clipping clipping;
  clipping.pageCount = 20;
  clipping.layoutSignature = clippingWordLayoutSignature(readerRenderSpecSignature(original));

  EXPECT_TRUE(
      clippingStoredRangeMatchesLayout(clipping, 20, clippingWordLayoutSignature(readerRenderSpecSignature(original))));
  EXPECT_FALSE(
      clippingStoredRangeMatchesLayout(clipping, 20, clippingWordLayoutSignature(readerRenderSpecSignature(changed))));
}

TEST(ClippingLayout, RejectsOldParagraphToggleCoordinates) {
  ReaderRenderSpec spec;
  spec.extraParagraphSpacing = true;
  Clipping clipping;
  clipping.pageCount = 20;
  // Pre-selector signature for the default spec with extra paragraph spacing.
  clipping.layoutSignature = clippingWordLayoutSignature(390707191U);
  EXPECT_FALSE(
      clippingStoredRangeMatchesLayout(clipping, 20, clippingWordLayoutSignature(readerRenderSpecSignature(spec))));
}

TEST(ClippingLayout, PreservesExactCoordinatesAcrossPaginationAndCacheRebuilds) {
  Clipping clipping;
  clipping.pageCount = 3;
  clipping.layoutSignature = clippingWordLayoutSignature(123);

  EXPECT_TRUE(clippingStoredRangeMatchesLayout(clipping, 3, clipping.layoutSignature));
  EXPECT_TRUE(clippingStoredRangeMatchesLayout(clipping, 4, clipping.layoutSignature));
  EXPECT_TRUE(clippingStoredRangeMatchesLayout(clipping, 2, clipping.layoutSignature));
  EXPECT_FALSE(clippingStoredRangeMatchesLayout(clipping, 0, clipping.layoutSignature));
  EXPECT_FALSE(clippingStoredRangeMatchesLayout(clipping, 4, clippingWordLayoutSignature(456)));
}

TEST(ClippingLayout, RejectsUnsignedLegacyRanges) {
  Clipping clipping;
  clipping.pageCount = 20;
  clipping.layoutSignature = 0;

  ReaderRenderSpec current;
  current.fontId = 12;
  EXPECT_FALSE(clippingStoredRangeMatchesLayout(clipping, 20, readerRenderSpecSignature(current)));
  EXPECT_FALSE(clippingStoredRangeMatchesLayout(clipping, 21, readerRenderSpecSignature(current)));
}

TEST(ClippingLayout, ChangesStoredRangeSignatureWhenWordTraversalChanges) {
  ReaderRenderSpec current;
  current.fontId = 12;
  current.viewportWidth = 760;
  current.viewportHeight = 430;

  const uint32_t readerSignature = readerRenderSpecSignature(current);
  const uint32_t clippingSignature = clippingWordLayoutSignature(readerSignature);
  EXPECT_NE(clippingSignature, readerSignature);

  Clipping clipping;
  clipping.pageCount = 20;
  clipping.layoutSignature = readerSignature;
  EXPECT_FALSE(clippingStoredRangeMatchesLayout(clipping, 20, clippingSignature));
  EXPECT_TRUE(clippingUsesLegacyWordLayout(clipping, 20, readerSignature));
  EXPECT_FALSE(clippingUsesLegacyWordLayout(clipping, 21, readerSignature));
}

TEST(ClippingLayout, CachesLegacyBoundaryRangesWithoutAHeapAllocation) {
  Clipping clipping;
  clipping.startPage = 2;
  clipping.endPage = 4;
  clipping.pageCount = 10;
  clipping.layoutSignature = 123;

  EXPECT_EQ(sizeof(Clipping), 92U);
  EXPECT_FALSE(clippingCachedRangeReadyOnPage(clipping, 2));
  EXPECT_TRUE(clippingCachedRangeReadyOnPage(clipping, 3));
  EXPECT_FALSE(clippingCachedRangeReadyOnPage(clipping, 4));

  EXPECT_TRUE(cacheClippingResolvedLayoutRange(clipping, 2, 7, 12, 456));
  EXPECT_EQ(clipping.startWordIndex, 7);
  EXPECT_EQ(clipping.layoutSignature, 123U);
  EXPECT_TRUE(clippingCachedRangeReadyOnPage(clipping, 2));
  EXPECT_FALSE(clippingCachedRangeReadyOnPage(clipping, 4));

  EXPECT_TRUE(cacheClippingResolvedLayoutRange(clipping, 4, 1, 9, 456));
  EXPECT_EQ(clipping.endWordIndex, 9);
  EXPECT_EQ(clipping.layoutSignature, 456U);
  EXPECT_TRUE(clippingCachedRangeReadyOnPage(clipping, 4));
}

TEST(ClippingLayout, CompletesSinglePageMigrationInOneMatch) {
  Clipping clipping;
  clipping.startPage = 3;
  clipping.endPage = 3;
  clipping.pageCount = 10;
  clipping.layoutSignature = 123;

  EXPECT_TRUE(cacheClippingResolvedLayoutRange(clipping, 3, 4, 8, 456));
  EXPECT_EQ(clipping.startWordIndex, 4);
  EXPECT_EQ(clipping.endWordIndex, 8);
  EXPECT_EQ(clipping.layoutSignature, 456U);
  EXPECT_EQ(clipping.resolvedLayoutBoundaries, CLIPPING_LAYOUT_BOUNDARIES_RESOLVED);
}

TEST(ClippingMatchTracker, RejectsRepeatedShortTextAtDifferentWordRanges) {
  ClippingMatchTracker matches;

  EXPECT_TRUE(matches.record(2, 3));
  EXPECT_TRUE(matches.unique());
  EXPECT_FALSE(matches.record(11, 12));
  EXPECT_TRUE(matches.found());
  EXPECT_FALSE(matches.unique());
  EXPECT_EQ(matches.startWord(), 2);
  EXPECT_EQ(matches.endWord(), 3);
}

TEST(ClippingMatchTracker, TreatsDuplicateCandidatesForTheSameRangeAsUnique) {
  ClippingMatchTracker matches;

  EXPECT_TRUE(matches.record(4, 6));
  EXPECT_FALSE(matches.record(4, 6));
  EXPECT_TRUE(matches.unique());
}

TEST(ClippingTextMatcher, RejectsCoincidentalShortPageBoundaryRuns) {
  // Issue #720: a page ends in "and", matching only the start of a longer clipping.
  EXPECT_FALSE(ClippingTextMatcher::isReliableRun(0, false, 1, 3));
  EXPECT_FALSE(ClippingTextMatcher::isReliableRun(0, false, 2, 3));
  // The inverse coincidence at the top of a page must not match a clipping tail.
  EXPECT_FALSE(ClippingTextMatcher::isReliableRun(5, true, 1, 3));
  EXPECT_FALSE(ClippingTextMatcher::isReliableRun(4, true, 2, 3));
  EXPECT_FALSE(ClippingTextMatcher::isReliableRun(2, false, 1, 3));
}

TEST(ClippingTextMatcher, PreservesCompleteShortClippingsAndLongerRelayoutRuns) {
  EXPECT_TRUE(ClippingTextMatcher::isReliableRun(0, true, 1, 1));
  EXPECT_TRUE(ClippingTextMatcher::isReliableRun(0, true, 2, 2));
  EXPECT_TRUE(ClippingTextMatcher::isReliableRun(0, false, 3, 3));
  EXPECT_TRUE(ClippingTextMatcher::isReliableRun(4, true, 3, 3));
  EXPECT_TRUE(ClippingTextMatcher::isReliableRun(4, false, 3, 3));
  EXPECT_FALSE(ClippingTextMatcher::isReliableRun(0, false, 0, 3));
}

TEST(ClipTextBuilder, BudgetsTheCompleteSelectionWithSingleBuffer) {
  ClipWordStore store;
  WordRef first;
  first.tableSelection = 1;
  ASSERT_TRUE(store.appendText(first, "first"));
  store.words.push_back(first);
  WordRef second;
  second.tableSelection = 2;
  ASSERT_TRUE(store.appendText(second, "second"));
  store.words.push_back(second);
  const uint16_t order[] = {0, 1};
  const auto budget = ClipTextBuilder::allocationBudget(store, order, 0, 1);
  EXPECT_EQ(budget.textCapacity, 13);
  EXPECT_FALSE(budget.fits(100000, 13));
  EXPECT_FALSE(budget.fits(1037, 100000));
  EXPECT_TRUE(budget.fits(1038, 14));
  EXPECT_EQ(ClipTextBuilder::allocationBudget(store, order, 0, 1, 1).textCapacity, 6);
  EXPECT_LE(ClipTextBuilder::build(store, order, 0, 1, 0, 1).text.size(), budget.textCapacity);
}

TEST(ClipTextBuilder, SingleBufferPreservesWhitespaceAndHyphenJoinState) {
  ClipWordStore store;
  const char* words[] = {"   café  \tend  ",
                         "\xe2\x80\x83"
                         "re-",
                         "\xc2\xa0\r\n",
                         "open",
                         "one \xe2\x80\xaf  two",
                         "a\r\n\tb"};
  for (uint16_t i = 0; i < std::size(words); ++i) {
    WordRef word;
    word.x = 100 * i;
    word.w = 10;
    word.pageWordIndex = i;
    word.endsWithInsertedHyphen = i == 1;
    ASSERT_TRUE(store.appendText(word, words[i]));
    store.words.push_back(word);
  }
  const uint16_t order[] = {0, 1, 2, 3, 4, 5};
  const auto budget = ClipTextBuilder::allocationBudget(store, order, 0, 5);
  const auto clip = ClipTextBuilder::build(store, order, 0, 5, 0, 1);
  // A whitespace-only token emits nothing but still resets previous-word
  // state, as before. Authored internal ASCII spaces keep their count.
  EXPECT_EQ(clip.text, "café  end\nre open one   two a b");
  EXPECT_LE(clip.text.size(), budget.textCapacity);
}

TEST(ClipTextBuilder, CapturesSourceRangeAcrossPagesAndRejectsMissingMetadata) {
  ClipWordStore store;
  store.words.reserve(2);
  for (uint16_t i = 0; i < 2; ++i) {
    WordRef word;
    word.pageIdx = i;
    word.sourceStart = 50 + i * 10;
    word.sourceEnd = word.sourceStart + 4;
    ASSERT_TRUE(store.appendText(word, "same"));
    store.words.push_back(word);
  }
  const uint16_t order[] = {0, 1};
  auto result = ClipTextBuilder::build(store, order, 0, 1, 0, 2);
  EXPECT_EQ(result.sourceStart, 50U);
  EXPECT_EQ(result.sourceEnd, 64U);
  store.words[1].sourceStart = store.words[1].sourceEnd = UINT32_MAX;
  result = ClipTextBuilder::build(store, order, 0, 1, 0, 2);
  EXPECT_EQ(result.sourceStart, UINT32_MAX);
  EXPECT_EQ(result.sourceEnd, UINT32_MAX);
}

TEST(ClipTextBuilder, SubwordBoundsMapToTheSelectedSourceCharacters) {
  ClipWordStore store;
  WordRef word;
  word.sourceStart = 50;
  word.sourceEnd = 62;
  ASSERT_TRUE(store.appendText(word, "before.after"));
  store.words.push_back(word);
  const uint16_t order[] = {0};
  const ClipTextBuilder::SelectionBounds bounds{0, 0, 7, 0, 0, 12};
  const auto result = ClipTextBuilder::build(store, order, 0, 0, 0, 1, &bounds);
  EXPECT_EQ(result.text, "after");
  EXPECT_EQ(result.sourceStart, 57U);
  EXPECT_EQ(result.sourceEnd, 62U);
}

TEST(ClipTextBuilder, AmbiguousNormalizedSubwordsCannotMigrateToTheirWholeOuterWord) {
  ClipWordStore store;
  WordRef word;
  word.sourceStart = 50;
  word.sourceEnd = 61;  // Source has a separate combining accent; display is NFC.
  ASSERT_TRUE(store.appendText(word, "café.after"));
  store.words.push_back(word);
  const uint16_t order[] = {0};
  const ClipTextBuilder::SelectionBounds bounds{0, 0, 6, 0, 0, 11};
  const auto result = ClipTextBuilder::build(store, order, 0, 0, 0, 1, &bounds);
  EXPECT_EQ(result.text, "after");
  EXPECT_EQ(result.sourceStart, UINT32_MAX);
  EXPECT_EQ(result.sourceEnd, 0U);
}

TEST(ClipWordStore, StreamPreservesPageMetadataAndHyphenAcrossThreePages) {
  ClipTextBuilder::Stream stream(4096);
  WordRef first, middle, last;
  first.pageWordIndex = 252;
  first.endsWithInsertedHyphen = true;
  first.sourceStart = 123;
  first.sourceEnd = 125;
  middle.pageIdx = 1;
  middle.sourceStart = 125;
  middle.sourceEnd = 129;
  last.pageIdx = 2;
  last.pageWordIndex = 2;
  last.sourceStart = 130;
  last.sourceEnd = 134;
  ASSERT_TRUE(stream.append(first, "re-"));
  ASSERT_TRUE(stream.append(middle, "flow"));
  ASSERT_TRUE(stream.append(last, "text"));
  const auto clip = stream.finish(7, 22);
  EXPECT_EQ(clip.text, "reflow text");
  EXPECT_EQ(clip.sectionPage, 7);
  EXPECT_EQ(clip.endSectionPage, 9);
  EXPECT_EQ(clip.startPageWordIndex, 252);
  EXPECT_EQ(clip.endPageWordIndex, 2);
  EXPECT_EQ(clip.wordCount, 3);
  EXPECT_EQ(clip.sourceStart, 123U);
  EXPECT_EQ(clip.sourceEnd, 134U);
}

TEST(ClipWordStore, StreamRejectsSelectionBeyondUtf8ByteLimit) {
  const WordRef word;
  const std::string twoBytes = "\xc3\xa9";
  std::string full;
  for (int i = 0; i < 2048; ++i) full += twoBytes;
  ClipTextBuilder::Stream exact(4096);
  ASSERT_TRUE(exact.append(word, full));
  EXPECT_EQ(exact.finish(0, 1).text, full);

  ClipTextBuilder::Stream tooLong(4096);
  EXPECT_FALSE(tooLong.append(word, full + twoBytes));
}
