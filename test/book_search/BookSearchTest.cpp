#include <gtest/gtest.h>

#include "BookSearchSelection.h"
#include "SearchText.h"

namespace {
void scan(BookTextScanner& scanner, const std::string& html, size_t chunk = 1024, uint16_t spine = 0) {
  scanner.beginChapter(spine);
  for (size_t pos = 0; pos < html.size(); pos += chunk) {
    if (!scanner.write(reinterpret_cast<const uint8_t*>(html.data() + pos), std::min(chunk, html.size() - pos))) break;
  }
  scanner.endChapter(html.size());
}

TEST(BookSearch, StreamsVisibleWholeWordsAcrossMarkupAndChunks) {
  for (size_t n : {1, 2, 7, 1024}) {
    BookTextScanner scanner;
    ASSERT_TRUE(scanner.setQuery("  QUIET reader "));
    scan(scanner,
         "<head>quiet reader</head><p>Unquiet reader quiet readers</p><script>quiet reader</script>"
         "<p>The qui<b>et</b>&nbsp;rea&shy;der is here.</p>",
         n, 4);
    ASSERT_EQ(scanner.hits.size(), 1);
    const auto& h = scanner.hits[0];
    EXPECT_EQ(h.spineIndex, 4);
    EXPECT_EQ(h.paragraphIndex, 2);
    EXPECT_STREQ(h.snippet, "The quiet reader is here.");
    EXPECT_EQ(h.snippetMatchOffset, 4);
    EXPECT_LT(h.chapterProgress, 1);
  }
}

TEST(BookSearch, IgnoresCommentsHiddenTreesAndQuotedAttributes) {
  BookTextScanner scanner;
  ASSERT_TRUE(scanner.setQuery("secret"));
  scan(
      scanner,
      R"(<p title="a > secret">visible</p><!-- <p>secret</p> --><p hidden="">secret</p><div hidden=""><p>secret</p></div><p>secret</p>)",
      1);
  ASSERT_EQ(scanner.hits.size(), 1);
  EXPECT_STREQ(scanner.hits[0].snippet, "secret");
  EXPECT_EQ(scanner.hits[0].paragraphIndex, 3);
}

TEST(BookSearch, SeparatesChaptersAndRetainsEarlierResults) {
  BookTextScanner scanner;
  ASSERT_TRUE(scanner.setQuery("reader"));
  scan(scanner, "reader rea");
  scan(scanner, "der READer", 1, 1);
  ASSERT_EQ(scanner.hits.size(), 2);
  EXPECT_EQ(scanner.hits[1].spineIndex, 1);
  EXPECT_STREQ(scanner.hits[0].snippet, "reader rea");
  EXPECT_STREQ(scanner.hits[1].snippet, "der READer");
}

TEST(BookSearch, SearchesVisibleCdataLiterallyAcrossChunks) {
  for (size_t n : {1, 7, 1024}) {
    BookTextScanner scanner;
    ASSERT_TRUE(scanner.setQuery("quiet reader"));
    scan(scanner, "<p hidden=''><![CDATA[quiet reader]]></p><p>qui<![CDATA[et reader <a> &amp; ]]]> end</p>", n);
    ASSERT_EQ(scanner.hits.size(), 1);
    EXPECT_STREQ(scanner.hits[0].snippet, "quiet reader <a> &amp; ] end");
  }
}

TEST(BookSearch, WildcardsAndBoundaries) {
  for (const auto& query : {"r^ader", "r**d*r", "*ader", "read*", "r*eader"}) {
    BookTextScanner scanner;
    ASSERT_TRUE(scanner.setQuery(query));
    scan(scanner, "<p>Reader reader</p>", 1);
    EXPECT_EQ(scanner.hits.size(), 2) << query;
  }
  BookTextScanner overlap;
  ASSERT_TRUE(overlap.setQuery("*a^a*"));
  scan(overlap, "<p>aaba</p>", 1);
  ASSERT_EQ(overlap.hits.size(), 1);
  EXPECT_EQ(overlap.hits[0].snippetMatchOffset, 1);
  BookTextScanner literal;
  ASSERT_TRUE(literal.setQuery("reader"));
  scan(literal, "re^der reader");
  EXPECT_EQ(literal.hits.size(), 1);
}

TEST(BookSearch, WildcardsConsumeCharactersAndOnlyCountTheGap) {
  BookTextScanner boundary;
  ASSERT_TRUE(boundary.setQuery("a^"));
  scan(boundary, "<p>a</p>", 1);
  EXPECT_TRUE(boundary.hits.empty());
  BookTextScanner unicode;
  ASSERT_TRUE(unicode.setQuery("a^b"));
  scan(unicode, "aéb a中b", 1);
  EXPECT_EQ(unicode.hits.size(), 2);
  EXPECT_TRUE(SearchText::wordMatchesWildcard("aéb", "a^b"));
  BookTextScanner retry;
  ASSERT_TRUE(retry.setQuery("a*bc"));
  scan(retry, "a bcx bc");
  EXPECT_EQ(retry.hits.size(), 1);
  BookTextScanner gap;
  const std::string suffix(49, 'b');
  ASSERT_TRUE(gap.setQuery("a*" + suffix));
  scan(gap, "a" + suffix + " a" + std::string(49, 'z') + suffix);
  EXPECT_EQ(gap.hits.size(), 1);
}

TEST(BookSearch, BoundedResultsSurvivePreviewRoundTrip) {
  BookTextScanner scanner;
  ASSERT_TRUE(scanner.setQuery("a"));
  std::string html;
  for (int i = 0; i < 500; ++i) html += "a ";
  scan(scanner, html, 17);
  ASSERT_TRUE(scanner.limitReached());
  ASSERT_EQ(scanner.hits.size(), 200);
  EXPECT_LT(scanner.hits[199].chapterProgress, 0.5f);
  BookSearchSelection preview;
  preview.listHits.swap(scanner.hits);
  EXPECT_TRUE(scanner.hits.empty());
  EXPECT_EQ(preview.listHits.size(), 200);
  preview.listHits.swap(scanner.hits);
  EXPECT_EQ(scanner.hits.size(), 200);
  preview.listHits.swap(scanner.hits);
  preview.releaseList();
  EXPECT_TRUE(preview.listHits.empty());
}

TEST(BookSearch, RejectsInvalidQueriesAndBoundsContext) {
  BookTextScanner scanner;
  EXPECT_FALSE(scanner.setQuery(" "));
  EXPECT_FALSE(scanner.setQuery("****"));
  EXPECT_FALSE(scanner.setQuery(std::string(65, 'x')));
  const std::string word(64, 'x');
  ASSERT_TRUE(scanner.setQuery(word));
  scan(scanner, std::string(400, 'y') + " " + word + " " + std::string(50, 'z'));
  ASSERT_EQ(scanner.hits.size(), 1);
  const auto& h = scanner.hits[0];
  EXPECT_LE(strlen(h.snippet), BookTextScanner::SNIPPET_BYTES);
  EXPECT_EQ(std::string(h.snippet + h.snippetMatchOffset, 64), word);
}
TEST(BookSearch, NormalizesEntitiesAndDoesNotJoinParagraphs) {
  BookTextScanner scanner;
  ASSERT_TRUE(scanner.setQuery("café noir"));
  scan(scanner, "<p>caf&eacute;</p><p>noir</p><p>caf&#233;&#160;no&#173;ir</p><p>café noir</p>", 1);
  ASSERT_EQ(scanner.hits.size(), 2);
  EXPECT_STREQ(scanner.hits[0].snippet, "café noir");
}

TEST(BookSearch, LineBreaksAndWildcardPreviewUseVisibleWords) {
  BookTextScanner scanner;
  ASSERT_TRUE(scanner.setQuery("the very"));
  scan(scanner, "<p>the<br/>very early bird</p>", 1);
  ASSERT_EQ(scanner.hits.size(), 1);
  BookTextScanner wildcard;
  ASSERT_TRUE(wildcard.setQuery("the*bird"));
  scan(wildcard, "<p>before the very early bird after</p>", 2);
  ASSERT_EQ(wildcard.hits.size(), 1);
  EXPECT_EQ(wildcard.hits[0].previewQuery("the*bird"), "the very early bird");
}

TEST(BookSearch, PreviewKeepsWildcardsWhenQueryHasOuterSpaces) {
  BookTextScanner scanner;
  const std::string query = "  *ead*  ";
  ASSERT_TRUE(scanner.setQuery(query));
  scan(scanner, "<p>reader</p>", 1);
  ASSERT_EQ(scanner.hits.size(), 1);
  EXPECT_EQ(scanner.hits[0].previewQuery(query), "*ead*");
}

TEST(BookSearch, ContextIdentifiesRepeatedWords) {
  uint16_t context[4];
  SearchText::contextFromSnippet("one two target three four", 8, 1, context);
  EXPECT_EQ(context[0], SearchText::wordHash("one"));
  EXPECT_EQ(context[1], SearchText::wordHash("two"));
  EXPECT_EQ(context[2], SearchText::wordHash("three"));
  EXPECT_EQ(context[3], SearchText::wordHash("four"));
  EXPECT_TRUE(SearchText::wordMatchesWildcard("target", "t^r*t"));
  EXPECT_FALSE(SearchText::wordMatchesWildcard("targets", "t^r*t"));
}
}  // namespace
