#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ChapterXPathResolver.h"
#include "KOReaderXPath.h"
#include "ProgressMapper.h"
#include "XmlParserUtils.h"

namespace {
std::shared_ptr<Epub> epubWith(std::string xhtml) {
  std::vector<std::string> spine;
  spine.push_back(std::move(xhtml));
  return std::make_shared<Epub>(std::move(spine));
}

constexpr char kNestedFixture[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<html xmlns="http://www.w3.org/1999/xhtml"><body><div><section><p>Alpha bravo</p><p>Second <em>nested</em> tail</p></section></div></body></html>)";
constexpr char kNonVisibleInlineFixture[] =
    R"(<html><body><p><RP><span>hidden</span></RP>Visible text</p></body></html>)";
constexpr char kCommentBoundaryFixture[] = R"(<html><body><p>before<!--comment-->after</p></body></html>)";
constexpr char kProcessingInstructionBoundaryFixture[] = R"(<html><body><p>before<?marker?>after</p></body></html>)";
constexpr char kCdataBoundaryFixture[] = R"(<html><body><p>before<![CDATA[middle]]>after</p></body></html>)";
constexpr char kHiddenCdataFixture[] = R"(<html><body><p>before<rp><![CDATA[hidden]]></rp>after</p></body></html>)";
}  // namespace

namespace {
class KOReaderLongChapter : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_EQ(XmlTestHeap::live, 0u);
    XmlTestHeap::peak = 0;
    XmlTestHeap::limit = SIZE_MAX;
    std::string xhtml = "<?xml version='1.0'?><!DOCTYPE html><html><body><section>";
    for (int paragraph = 1; paragraph <= 480; ++paragraph) {
      xhtml += "<p><b>[P &#183; " + std::to_string(paragraph) + "]</b> " + std::string(450, 'a') + "</p>\n";
      if (paragraph < 472) lateOffset += 450 + 1 + 1 + 6 + std::to_string(paragraph).size();
    }
    xhtml += "</section></body></html>";
    epub = epubWith(std::move(xhtml));
  }
  void TearDown() override {
    EXPECT_EQ(XmlTestHeap::live, 0u);
    XmlTestHeap::limit = SIZE_MAX;
  }
  std::shared_ptr<Epub> epub;
  uint32_t lateOffset = 0;
};
}  // namespace

TEST_F(KOReaderLongChapter, PreservesLateWrapperAndInlineAnchorWithLimitedParserHeap) {
  XmlTestHeap::limit = 16 * 1024;
  CrossPointPosition position{0, 471, 480};
  position.hasVisibleTextOffset = true;
  position.visibleTextOffset = lateOffset + 3;
  const auto mapped = ProgressMapper::toKOReader(epub, position);
  EXPECT_TRUE(mapped.valid);
  EXPECT_EQ(mapped.xpath, "/body/DocFragment[1]/body/section[1]/p[472]/b[1]/text()[1].3");
}

TEST_F(KOReaderLongChapter, ReleasesCountingParserBeforeProgressResolution) {
  XmlTestHeap::limit = 16 * 1024;
  const auto xpath = ChapterXPathResolver::findXPathForProgress(epub, 0, 0.98f);
  EXPECT_FALSE(xpath.empty()) << "Expat peak: " << XmlTestHeap::peak;
  EXPECT_NE(xpath.find("/section[1]/p["), std::string::npos);
}

TEST_F(KOReaderLongChapter, RejectsPositionWhenParserRunsOutOfMemory) {
  XmlTestHeap::limit = 0;
  CrossPointPosition position{0, 471, 480};
  position.hasVisibleTextOffset = true;
  position.visibleTextOffset = lateOffset;
  position.hasParagraphIndex = true;
  position.paragraphIndex = 472;
  const auto mapped = ProgressMapper::toKOReader(epub, position);
  EXPECT_FALSE(mapped.valid);
  EXPECT_TRUE(mapped.xpath.empty());
  EXPECT_FALSE(mapped.needsReoptimization);
}

TEST_F(KOReaderLongChapter, RejectsUnreadableChapterInsteadOfGuessingParagraph) {
  epub->failRead = true;
  const auto mapped = ProgressMapper::toKOReader(epub, {0, 471, 480});
  EXPECT_FALSE(mapped.valid);
  EXPECT_TRUE(mapped.xpath.empty());
}

TEST_F(KOReaderLongChapter, RejectsUnreadableRemoteChapterInsteadOfGuessingPercentage) {
  epub->failRead = true;
  const auto mapped =
      ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/section[1]/p[472]/text()[1].1", 0.98f}, 0, 480);
  EXPECT_FALSE(mapped.valid);
}

TEST_F(KOReaderLongChapter, ResolvesBookmarkWithoutResidentPagination) {
  const KOReaderPosition remote{"/body/DocFragment[1]/body/section[1]/p[472]/text()[1].1", 0.4f};
  const auto mapped = ProgressMapper::toCrossPoint(epub, remote, -1, 0, PositionCoordinateSpace::CurrentDocument, 1000);
  EXPECT_TRUE(mapped.valid);
  EXPECT_EQ(mapped.spineIndex, 0);
  EXPECT_EQ(mapped.totalPages, 1000);
  EXPECT_GT(mapped.pageNumber, 950);
  EXPECT_TRUE(mapped.hasParagraphIndex);
  EXPECT_EQ(mapped.paragraphIndex, 472u);
}
TEST_F(KOReaderLongChapter, PreservesPercentageFallbackForMissingAnchorInReadableChapter) {
  const auto mapped =
      ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/section[1]/p[999]/text()[1].1", 0.5f}, 0, 480);
  EXPECT_TRUE(mapped.valid);
  const auto percentageOnly = ProgressMapper::toCrossPoint(epub, {"", 0.5f}, 0, 480);
  EXPECT_EQ(mapped.pageNumber, percentageOnly.pageNumber);
}

TEST_F(KOReaderLongChapter, PreservesReoptimizationReasonForMissingSourceMap) {
  epub->sourceMapRequired = true;
  const auto mapped = ProgressMapper::toKOReader(epub, {0, 471, 480}, PositionCoordinateSpace::SourceDocument);
  EXPECT_FALSE(mapped.valid);
  EXPECT_TRUE(mapped.xpath.empty());
  EXPECT_TRUE(mapped.needsReoptimization);
}

TEST(KOReaderXPathResolver, ResolvesExactOffsetWithFullAncestry) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kNestedFixture), 0, 6),
            "/body/DocFragment[1]/body/div[1]/section[1]/p[1]/text()[1].6");
}

TEST(KOReaderXPathResolver, PreservesNestedInlineTextNode) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kNestedFixture), 0, 26),
            "/body/DocFragment[1]/body/div[1]/section[1]/p[2]/text()[2].2");
}

TEST(KOReaderXPathResolver, EmitsDetailedAnchorForOffsetZero) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kNestedFixture), 0, 0),
            "/body/DocFragment[1]/body/div[1]/section[1]/p[1]/text()[1].0");
}

TEST(KOReaderXPathResolver, IgnoresNestedNonVisibleInlineText) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kNonVisibleInlineFixture), 0, 0),
            "/body/DocFragment[1]/body/p[1]/text()[1].0");
}

TEST(KOReaderXPathResolver, ResolvesProgressAfterNestedNonVisibleInlineText) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epubWith(kNonVisibleInlineFixture), 0, 1.0f),
            "/body/DocFragment[1]/body/p[1]/text()[1].12");
}

TEST(KOReaderXPathResolver, CountsUtf8CodepointsInsteadOfBytes) {
  const auto epub = epubWith(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?><html><body><p>A\xC3\xA9\xE4\xB8\xAD"
      "B</p></body></html>");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 3),
            "/body/DocFragment[1]/body/p[1]/text()[1].3");
}

TEST(KOReaderXPathResolver, SplitsTextNodesAroundComments) {
  const auto epub = epubWith(kCommentBoundaryFixture);
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 6),
            "/body/DocFragment[1]/body/p[1]/text()[2].0");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 7),
            "/body/DocFragment[1]/body/p[1]/text()[2].1");
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 11).empty());
}

TEST(KOReaderXPathResolver, SplitsTextNodesAroundProcessingInstructions) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kProcessingInstructionBoundaryFixture), 0, 7),
            "/body/DocFragment[1]/body/p[1]/text()[2].1");
}

TEST(KOReaderXPathResolver, SplitsTextNodesAroundCdata) {
  const auto epub = epubWith(kCdataBoundaryFixture);
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 7),
            "/body/DocFragment[1]/body/p[1]/text()[2].1");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 13),
            "/body/DocFragment[1]/body/p[1]/text()[3].1");
}

TEST(KOReaderXPathResolver, CountsVisibleCdataAndIgnoresHiddenCdata) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kHiddenCdataFixture), 0, 7),
            "/body/DocFragment[1]/body/p[1]/text()[2].1");
}

TEST(KOReaderXPathResolver, ResolvesDirectBodyTextNode) {
  EXPECT_EQ(
      ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith("<html><body>Direct text</body></html>"), 0, 0),
      "/body/DocFragment[1]/body/text()[1].0");
}

TEST(KOReaderXPathResolver, ReturnsEmptyForUnusableContent) {
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(""), 0, 0).empty());
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith("<html><body><p>broken"), 0, 100).empty());
}

TEST(KOReaderXPathResolver, KeepsParagraphOnlyResolutionUnchanged) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForParagraph(epubWith(kNestedFixture), 0, 2),
            "/body/DocFragment[1]/body/div[1]/section[1]/p[2]");
}

namespace {
// Inky keeps formatting whitespace around a split chapter's mapped children.
constexpr char kSplitFixture[] =
    "<html><body>\n\n <section>\n\n <p>Alpha</p>\n\n <p>Bravo</p>\n\n </section>\n</body></html>";
}  // namespace

TEST(KOReaderXPathResolver, SplitStartSkipsBodyAndContainerWhitespace) {
  const auto epub = epubWith(kSplitFixture);
  for (uint32_t offset = 0; offset <= 6; ++offset) {
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, offset, 2),
              "/body/DocFragment[1]/body/section[1]/p[1]/text()[1].0")
        << offset;
  }
  EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 0.0f, 2),
            "/body/DocFragment[1]/body/section[1]/p[1]/text()[1].0");
}

TEST(KOReaderXPathResolver, SplitInteriorRetainsExactOffset) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epubWith(kSplitFixture), 0, 8, 2),
            "/body/DocFragment[1]/body/section[1]/p[1]/text()[1].2");
}

TEST(KOReaderXPathResolver, SplitGapAdvancesToNextChild) {
  const auto epub = epubWith(kSplitFixture);
  for (uint32_t offset = 11; offset <= 14; ++offset) {
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, offset, 2),
              "/body/DocFragment[1]/body/section[1]/p[2]/text()[1].0")
        << offset;
  }
}

TEST(KOReaderXPathResolver, SplitEndUsesLastContentCharacter) {
  const auto epub = epubWith(kSplitFixture);
  for (uint32_t offset = 19; offset <= 23; ++offset) {
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, offset, 2),
              "/body/DocFragment[1]/body/section[1]/p[2]/text()[1].4")
        << offset;
  }
  EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f, 2),
            "/body/DocFragment[1]/body/section[1]/p[2]/text()[1].5");
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 100, 2).empty());
}

TEST(KOReaderXPathResolver, SplitWithoutMappedContentDoesNotInventAnchor) {
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(
                  epubWith("<html><body>\n<section>\n</section></body></html>"), 0, 0, 2)
                  .empty());
}

TEST(KOReaderXPathResolver, SplitDirectChildrenAndNestedInlineText) {
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(
                epubWith("<html><body>\n<p><em>Hello</em></p></body></html>"), 0, 0, 1),
            "/body/DocFragment[1]/body/p[1]/em[1]/text()[1].0");
}

TEST(KOReaderXPathResolver, ResolvesDivSpanTextAfterEmptyParagraph) {
  const auto epub = epubWith("<html><body><p id='anchor'/><div><span>Alpha</span> tail</div>End</body></html>");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 2),
            "/body/DocFragment[1]/body/div[1]/span[1]/text()[1].2");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 6),
            "/body/DocFragment[1]/body/div[1]/text()[1].1");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 11), "/body/DocFragment[1]/body/text()[1].1");
}

TEST(KOReaderXPathResolver, ResumesParentTextAfterNestedElements) {
  const auto epub = epubWith("<html><body>One<div>Two<span>Three</span>Four</div>Five</body></html>");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 12),
            "/body/DocFragment[1]/body/div[1]/text()[2].1");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 16), "/body/DocFragment[1]/body/text()[2].1");
}

TEST(KOReaderXPathResolver, SkipsWhitespaceAnchorsWithoutRenumberingNodes) {
  const auto epub = epubWith("<html><body> \n<div> \t<span>Alpha</span> \n<em/>Bravo</div> \n</body></html>");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 0),
            "/body/DocFragment[1]/body/div[1]/span[1]/text()[1].0");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 9),
            "/body/DocFragment[1]/body/div[1]/text()[3].0");
  EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f), "/body/DocFragment[1]/body/div[1]/text()[3].5");
}

TEST(KOReaderXPathResolver, TrimsProgressEndpointAcrossStreamChunkSizes) {
  const auto epub = epubWith("<html><body><div>Alpha\xC3\xA9 \t\n</div> \n</body></html>");
  for (const size_t chunk : {1, 2, 7, 1024}) {
    SCOPED_TRACE(chunk);
    epub->streamChunkSize = chunk;
    EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f),
              "/body/DocFragment[1]/body/div[1]/text()[1].6");
  }
}

TEST(KOReaderXPathResolver, PreservesLongTextNodeAcrossChunkAndUtf8Boundaries) {
  const auto epub =
      epubWith("<html><body><div>" + std::string(1007, 'a') + "\xC3\xA9<span>X</span>Tail</div></body></html>");
  for (const size_t chunk : {1, 7, 1024}) {
    SCOPED_TRACE(chunk);
    epub->streamChunkSize = chunk;
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 1007),
              "/body/DocFragment[1]/body/div[1]/text()[1].1007");
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 1010),
              "/body/DocFragment[1]/body/div[1]/text()[2].1");
  }
}

TEST(KOReaderXPathResolver, WhitespaceOnlyChapterDoesNotInventAnchor) {
  const auto epub = epubWith("<html><body> \n<div> \t</div></body></html>");
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 0).empty());
  EXPECT_TRUE(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f).empty());
  EXPECT_TRUE(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 0, 1).empty());
}

TEST(KOReaderXPathResolver, PreservesNonAsciiSpacesAsContent) {
  const auto epub = epubWith("<html><body><div>\xC2\xA0</div></body></html>");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 0),
            "/body/DocFragment[1]/body/div[1]/text()[1].0");
  EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f), "/body/DocFragment[1]/body/div[1]/text()[1].1");
}

TEST(KOReaderXPathResolver, SplitFallbackSkipsWhitespaceOnlyMappedChildren) {
  const auto epub = epubWith("<html><body><section><div>Alpha \t</div><div> \n</div> </section></body></html>");
  for (const size_t chunk : {1, 7, 1024}) {
    SCOPED_TRACE(chunk);
    epub->streamChunkSize = chunk;
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 9, 2),
              "/body/DocFragment[1]/body/section[1]/div[1]/text()[1].4");
    EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f, 2),
              "/body/DocFragment[1]/body/section[1]/div[1]/text()[1].5");
  }
}

TEST(KOReaderXPathResolver, IgnoresNonVisibleTagsOutsideParagraphs) {
  const auto epub = epubWith("<html><body><div>One<STYLE>hidden</STYLE><rt>hidden</rt>Two</div></body></html>");
  EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 4),
            "/body/DocFragment[1]/body/div[1]/text()[2].1");
  EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 1.0f), "/body/DocFragment[1]/body/div[1]/text()[2].3");
}

TEST(KOReaderXPathResolver, WhitespaceTargetsAreIndependentOfStreamChunkSize) {
  const auto epub = epubWith("<html><body><div>  Alpha   </div><p>Bravo</p></body></html>");
  const auto internal = epubWith("<html><body><div>Alpha   Bravo</div></body></html>");
  for (const size_t chunk : {1, 2, 7, 1024}) {
    SCOPED_TRACE(chunk);
    epub->streamChunkSize = chunk;
    internal->streamChunkSize = chunk;
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 0),
              "/body/DocFragment[1]/body/div[1]/text()[1].2");
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 8),
              "/body/DocFragment[1]/body/p[1]/text()[1].0");
    EXPECT_EQ(ChapterXPathResolver::findXPathForVisibleTextOffset(internal, 0, 6),
              "/body/DocFragment[1]/body/div[1]/text()[1].8");
    EXPECT_EQ(ChapterXPathResolver::findXPathForProgress(epub, 0, 0.5f), "/body/DocFragment[1]/body/p[1]/text()[1].0");
  }
}

TEST(KOReaderXPathResolver, PercentageOnlyPositionsDoNotRequireSourceLocators) {
  auto epub = epubWith(kNestedFixture);
  epub->sourceMapRequired = true;
  for (bool mapPresent : {false, true}) {
    epub->sourceMapPresent = mapPresent;
    const auto position =
        ProgressMapper::toCrossPoint(epub, {"", 0.5f}, 0, 10, PositionCoordinateSpace::SourceDocument);
    EXPECT_TRUE(position.valid);
    EXPECT_EQ(position.spineIndex, 0);
    EXPECT_GE(position.pageNumber, 4);
    EXPECT_LE(position.pageNumber, 5);
    // A real source locator still fails when its mapping is unavailable.
    const auto located = ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/p[1]", 0.5f}, 0, 10,
                                                      PositionCoordinateSpace::SourceDocument);
    EXPECT_FALSE(located.valid);
  }
}

TEST(KOReaderXPathResolver, AudiobookshelfPositionUsesPercentageInSplitAndUnsplitBooks) {
  for (const bool split : {false, true}) {
    auto epub = split ? std::make_shared<Epub>(std::vector<std::string>{kNestedFixture, kNestedFixture})
                      : epubWith(kNestedFixture);
    epub->sourceMapRequired = split;
    epub->sourceMapPresent = split;
    epub->splitSourceChapter = split;
    for (const auto space : {PositionCoordinateSpace::SourceDocument, PositionCoordinateSpace::CurrentDocument}) {
      for (const auto& [marker, fraction] : {std::pair{"audiobookshelf:297722", 0.297722f},
                                             {"audiobookshelf:0", 0.0f},
                                             {"audiobookshelf:1000000", 1.0f}}) {
        SCOPED_TRACE(marker);
        const auto fallback = ProgressMapper::toCrossPoint(epub, {"", fraction}, 0, 20, space);
        const auto resolved = ProgressMapper::toCrossPoint(epub, {marker, fraction}, 0, 20, space);
        ASSERT_TRUE(resolved.valid);
        EXPECT_EQ(resolved.spineIndex, fallback.spineIndex);
        EXPECT_EQ(resolved.pageNumber, fallback.pageNumber);
        EXPECT_GT(resolved.totalPages, 0);
        EXPECT_FALSE(resolved.hasVisibleTextOffset);
      }
    }
  }
}

TEST(KOReaderXPathResolver, DoesNotTreatMalformedLocatorAsAudiobookshelfProgress) {
  auto epub = epubWith(kNestedFixture);
  epub->sourceMapRequired = true;
  for (const char* marker : {"audiobookshelf:", "audiobookshelf:1000001", "audiobookshelf:42/path", "other:42"}) {
    SCOPED_TRACE(marker);
    const auto result =
        ProgressMapper::toCrossPoint(epub, {marker, 0.297722f}, 0, 20, PositionCoordinateSpace::SourceDocument);
    EXPECT_FALSE(result.valid);
  }
}

TEST(KOReaderXPathResolver, ResumesAllIndexedBodySpellingsAtExactTextOffset) {
  const auto epub = std::make_shared<Epub>(std::vector<std::string>{
      "<html><body><p>Wrong chapter</p></body></html>", "<html><body><p>First</p><p>Second marker</p></body></html>"});
  for (const std::string outer : {"body", "body[1]"}) {
    for (const std::string inner : {"body", "body[1]"}) {
      const auto xpath = "/" + outer + "/DocFragment[2]/" + inner + "/p[2]/text()[1].3";
      SCOPED_TRACE(xpath);
      const auto result = ProgressMapper::toCrossPoint(epub, {xpath, 0.0f}, 0, 10);
      ASSERT_TRUE(result.valid);
      EXPECT_EQ(result.spineIndex, 1);
      EXPECT_TRUE(result.hasVisibleTextOffset);
      EXPECT_EQ(result.visibleTextOffset, 8u);
      EXPECT_EQ(result.paragraphIndex, 2);
    }
  }
}

TEST(KOReaderXPathResolver, MapsIndexedBodyBeforeTranslatingSplitSourceChapter) {
  auto epub = std::make_shared<Epub>(std::vector<std::string>{"<html><body><p>Wrong chapter</p></body></html>",
                                                              "<html><body><p>First split</p></body></html>",
                                                              "<html><body><p>Second split marker</p></body></html>"});
  epub->sourceMapPresent = epub->sourceMapRequired = epub->splitSourceChapter = true;
  for (const std::string outer : {"body", "body[1]"}) {
    for (const std::string inner : {"body", "body[1]"}) {
      const auto xpath = "/" + outer + "/DocFragment[2]/" + inner + "/p[2]/text()[1].3";
      SCOPED_TRACE(xpath);
      const auto result =
          ProgressMapper::toCrossPoint(epub, {xpath, 0.0f}, 0, 10, PositionCoordinateSpace::SourceDocument);
      ASSERT_TRUE(result.valid);
      EXPECT_EQ(result.spineIndex, 2);
      EXPECT_TRUE(result.hasVisibleTextOffset);
      EXPECT_EQ(result.visibleTextOffset, 3u);
      EXPECT_EQ(result.paragraphIndex, 1);
    }
  }
}

TEST(KOReaderXPathResolver, IndexedChapterStartOverridesPercentage) {
  const auto epub = std::make_shared<Epub>(std::vector<std::string>{"<html><body><p>Wrong chapter</p></body></html>",
                                                                    "<html><body><p>Chapter start</p></body></html>"});
  for (const std::string xpath : {"/body/DocFragment[2]/body.0", "/body[1]/DocFragment[2]/body[1].0"}) {
    SCOPED_TRACE(xpath);
    const auto result = ProgressMapper::toCrossPoint(epub, {xpath, 1.0f}, 1, 10);
    ASSERT_TRUE(result.valid);
    EXPECT_EQ(result.spineIndex, 1);
    EXPECT_EQ(result.pageNumber, 0);
  }
}

TEST(KOReaderXPathResolver, OnlyNormalizesTheTwoFirstSiblingBodySteps) {
  for (const std::string input :
       {"", "/body[1]/p[1]", "/body[2]/DocFragment[2]/body[1]/p[1]", "/body/DocFragment[2]/body[2]/p[1]",
        "/body/DocFragment[2]/body[1]invalid", "xp:pdf-page:1"}) {
    auto normalized = input;
    normalizeEpubBodies(normalized);
    EXPECT_EQ(normalized, input);
  }
  std::string xpath = "/body[1]/DocFragment[2]/body[1]/div[1]/p[1]/text()[1].4";
  normalizeEpubBodies(xpath);
  normalizeEpubBodies(xpath);
  EXPECT_EQ(xpath, "/body/DocFragment[2]/body/div[1]/p[1]/text()[1].4");
}

TEST(KOReaderXPathResolver, ReverseTraversalSharesTextNodeBoundariesAndVisibleRules) {
  const auto epub = epubWith(
      "<html>\n<head><title>Ignored</title></head>\n<body>"
      "<p>One<span>Nested</span><!--comment-->Two<rt>ruby</rt>Three</p>"
      "<p>End</p></body>\n</html>");
  for (const size_t chunk : {1, 7, 1024}) {
    epub->streamChunkSize = chunk;
    const auto path = ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 11);
    ASSERT_EQ(path, "/body/DocFragment[1]/body/p[1]/text()[2].2");
    const auto mapped = ProgressMapper::toCrossPoint(epub, {path, 0.0f}, 0, 20);
    ASSERT_TRUE(mapped.valid);
    ASSERT_TRUE(mapped.hasVisibleTextOffset);
    EXPECT_EQ(mapped.visibleTextOffset, 11u);  // Exact round-trip boundary.
    EXPECT_EQ(mapped.paragraphIndex, 1u);
  }
}

TEST(KOReaderXPathResolver, ReverseDirectBodyTextAfterChild) {
  const auto epub = epubWith("<html><body>One<p>Two</p>Three</body></html>");
  const auto result = ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/text()[2].2", 0.0f}, 0, 20);
  ASSERT_TRUE(result.valid);
  ASSERT_TRUE(result.hasVisibleTextOffset);
  EXPECT_EQ(result.visibleTextOffset, 8u);
}

TEST(KOReaderXPathResolver, MalformedReadableChapterUsesPercentageFallback) {
  for (const char* html : {"<html><body><p>one</p><p>two</body></html>", "<html><body><p>one</p>"}) {
    const auto epub = epubWith(html);
    const KOReaderPosition remote{"/body/DocFragment[1]/body/p[1]/text()[1].1", 0.45f};
    const auto fallback = ProgressMapper::toCrossPoint(epub, {"", remote.percentage}, 0, 20);
    const auto result = ProgressMapper::toCrossPoint(epub, remote, 0, 20);
    EXPECT_TRUE(result.valid);
    EXPECT_FALSE(result.hasVisibleTextOffset);
    EXPECT_EQ(result.pageNumber, fallback.pageNumber);
    epub->failRead = true;
    EXPECT_FALSE(ProgressMapper::toCrossPoint(epub, remote, 0, 20).valid);
  }
}

TEST_F(KOReaderLongChapter, ReverseParserAllocationFailureDoesNotUsePercentageFallback) {
  XmlTestHeap::limit = 0;
  const auto result = ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/p[1]/text()[1].1", 0.45f}, 0, 20);
  EXPECT_FALSE(result.valid);
}

TEST(KOReaderXPathResolver, ExplicitZeroOffsetWaitsForDirectTextAfterChild) {
  const auto epub = epubWith("<html><body><p><span>First</span>Second</p></body></html>");
  const auto xpath = ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 5);
  ASSERT_EQ(xpath, "/body/DocFragment[1]/body/p[1]/text()[1].0");
  const auto mapped = ProgressMapper::toCrossPoint(epub, {xpath, 0.0f}, 0, 20);
  ASSERT_TRUE(mapped.valid);
  ASSERT_TRUE(mapped.hasVisibleTextOffset);
  EXPECT_EQ(mapped.visibleTextOffset, 5u);

  // A structural element-only locator still points to the element's start.
  const auto structural = ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/p[1]", 0.0f}, 0, 20);
  ASSERT_TRUE(structural.hasVisibleTextOffset);
  EXPECT_EQ(structural.visibleTextOffset, 0u);
}

TEST(KOReaderXPathResolver, ExplicitZeroOffsetDoesNotInventAbsentTextNode) {
  const auto epub = epubWith("<html><body><p><span>First</span></p><p>Second</p></body></html>");
  const auto mapped = ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/p[1]/text()[1].0", 0.45f}, 0, 20);
  const auto fallback = ProgressMapper::toCrossPoint(epub, {"", 0.45f}, 0, 20);
  EXPECT_TRUE(mapped.valid);
  EXPECT_FALSE(mapped.hasVisibleTextOffset);
  EXPECT_EQ(mapped.pageNumber, fallback.pageNumber);
}

TEST(KOReaderXPathResolver, ReverseRecoversOlderPathWithOmittedWrapper) {
  const auto epub = epubWith("<html><body><div><section><p>One</p><p>Two</p></section></div></body></html>");
  const auto result =
      ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/section[1]/p[2]/text()[1].2", 0.0f}, 0, 20);
  ASSERT_TRUE(result.valid);
  ASSERT_TRUE(result.hasVisibleTextOffset);
  EXPECT_EQ(result.visibleTextOffset, 5u);
  EXPECT_EQ(result.paragraphIndex, 2u);
}

TEST_F(KOReaderLongChapter, OutgoingOffsetStopsReadingOnceFound) {
  const auto path = ChapterXPathResolver::findXPathForVisibleTextOffset(epub, 0, 10);
  EXPECT_FALSE(path.empty());
  EXPECT_LT(epub->streamedBytes, epub->getBookSize() / 10);
}

TEST_F(KOReaderLongChapter, OutgoingStructuralAnchorStopsReadingOnceFound) {
  const auto path = ChapterXPathResolver::findXPathForParagraph(epub, 0, 1);
  EXPECT_FALSE(path.empty());
  EXPECT_LT(epub->streamedBytes, epub->getBookSize() / 10);
}

TEST(KOReaderXPathResolver, PageStartRoundTripDoesNotChoosePreviousPage) {
  const auto epub = epubWith("<html><body><p>First page.</p><p>Second page.</p></body></html>");
  constexpr uint32_t secondPageStart = 11;
  CrossPointPosition start{0, 1, 2};
  start.hasVisibleTextOffset = true;
  start.visibleTextOffset = secondPageStart;
  const auto remote = ProgressMapper::toKOReader(epub, start);
  ASSERT_TRUE(remote.valid);
  ASSERT_EQ(remote.xpath, "/body/DocFragment[1]/body/p[2]/text()[1].0");
  const auto restored = ProgressMapper::toCrossPoint(epub, remote, 0, 2);
  ASSERT_TRUE(restored.valid);
  ASSERT_TRUE(restored.hasVisibleTextOffset);
  // Section::getPageForVisibleTextOffset selects the last page start <= offset.
  // A one-character decrement resolves to page zero rather than page one.
  EXPECT_EQ(restored.visibleTextOffset, secondPageStart);
  EXPECT_EQ(restored.visibleTextOffset < secondPageStart ? 0 : 1, start.pageNumber);
}

TEST(KOReaderXPathResolver, LegacyParagraphCharacterOffsetRetainsHistoricalBoundary) {
  const auto epub = epubWith("<html><body><p>One</p><p>Two</p></body></html>");
  const auto result = ProgressMapper::toCrossPoint(epub, {"/body/DocFragment[1]/body/p[2].2", 0.0f}, 0, 10);
  ASSERT_TRUE(result.valid);
  ASSERT_TRUE(result.hasVisibleTextOffset);
  EXPECT_EQ(result.visibleTextOffset, 4u);
}
