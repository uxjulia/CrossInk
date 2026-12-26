#include <gtest/gtest.h>

#include "Epub/OptimizerSizing.h"

// Include standard headers before the class/private macros below: libstdc++
// templates declared with `class` do not compile if first parsed under them.
#include <algorithm>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#define class struct
#define private public
#include "Epub/Section.h"
#include "Epub/parsers/ChapterHtmlSlimParser.h"
#include "activities/reader/SectionCacheRepairState.h"
#undef private
#undef class

#include <Arduino.h>
#include <GfxRenderer.h>

#include "Epub/css/CssImports.h"

extern uint32_t testHyphenationIdentity;
extern bool testShapingProbeReady;
extern std::vector<BookMetadataCache::TocEntry> testTocEntries;
extern std::string testSpineHref;
extern bool testStreamHtml;
extern std::string testStreamHtmlContents;
extern std::string testOriginalItemContents;
extern bool testParserBeginParse;
extern bool testParserEmitPage;
extern bool testParserPageEmitted;
extern int testParserEmitPageCount;
extern int testParserPagesEmitted;
extern std::vector<std::pair<std::string, uint16_t>> testParserAnchors;
extern std::string testParserReadPath;
extern ChapterHtmlSlimParser::ParseStatus testParserStatus;
extern int testParserCalls;
extern bool testParserMalformedMarkupTruncated;
extern uint32_t testMalformedInputCrcLength;
extern uint32_t testMalformedInputCrc;
extern void (*testBeforeParserPage)();

namespace {
Section* testActiveSection = nullptr;
std::string testProtectedCachePath;
std::vector<uint8_t> testProtectedCacheBytes;

void failActiveSectionPageWrite() {
  if (!testActiveSection) return;
  const std::string tmpPath =
      testActiveSection->build_ ? testActiveSection->build_->tmpSectionPath : testActiveSection->filePath + ".tmp";
  Storage.failWritesAt(tmpPath, testActiveSection->file.position());
}

void expectProtectedCacheUnchanged() { EXPECT_EQ(Storage.bytes(testProtectedCachePath), testProtectedCacheBytes); }

std::optional<size_t> findSerializedPageMarker(const std::vector<uint8_t>& bytes) {
  constexpr uint8_t marker[] = {0x45, 0x47, 0x41, 0x50};  // Page test stub: 0x50414745, little-endian.
  if (bytes.size() < sizeof(marker)) return std::nullopt;
  for (size_t offset = 0; offset <= bytes.size() - sizeof(marker); ++offset) {
    if (std::equal(marker, marker + sizeof(marker), bytes.begin() + static_cast<std::ptrdiff_t>(offset))) {
      return offset;
    }
  }
  return std::nullopt;
}
}  // namespace

namespace {
constexpr uint8_t kFullVersion = 140;
constexpr uint8_t kPreDashPunctuationFullVersion = 128;
constexpr uint8_t kPreDashPunctuationPartialVersion = 0x83;
constexpr uint8_t kPreCaseFixFullVersion = 129;
constexpr uint8_t kPreCaseFixPartialVersion = 0x84;
constexpr uint8_t kPreRoundingFullVersion = 100;
constexpr uint8_t kPreRoundingPartialVersion = 0xD5;
constexpr uint8_t kStablePageFullVersion = 99;
constexpr uint8_t kStablePagePartialVersion = 0xD4;
constexpr uint8_t kPreDropCapFullVersion = 98;
constexpr uint8_t kPreDropCapPartialVersion = 0xD3;
constexpr uint8_t kPreImageAlignmentFullVersion = 94;
constexpr uint8_t kPreImageAlignmentPartialVersion = 0xCF;
constexpr uint8_t kPreFieldsetFullVersion = 93;
constexpr uint8_t kPreFieldsetPartialVersion = 0xCE;
constexpr uint8_t kS3BitmapFullVersion = 90;
constexpr uint8_t kPartialVersion = 0xA7;
constexpr uint8_t kS3BitmapPartialVersion = 0xCB;
constexpr uint8_t kC3BitmapFullVersion = 89;
constexpr uint8_t kC3BitmapPartialVersion = 0xCA;
constexpr uint8_t kPreviousFullVersion = 87;
constexpr uint8_t kParagraphSpacingFullVersion = 85;
constexpr uint8_t kBorderSuppressionFullVersion = 84;
constexpr uint8_t kPreviousPartialVersion = 0xC8;
constexpr uint8_t kParagraphSpacingPartialVersion = 0xC6;
constexpr uint8_t kBorderSuppressionPartialVersion = 0xC5;
constexpr uint8_t kOlderFullVersion = 79;
constexpr uint8_t kOlderPartialVersion = 0xF4;
constexpr uint8_t kEarlierFullVersion = 78;
constexpr uint8_t kEarlierPartialVersion = 0xF2;
constexpr uint8_t kLastReleaseFullVersion = 83;
constexpr uint8_t kLastReleasePartialVersion = 0xC4;
constexpr uint8_t kPreviousReleasePrepPartialVersion = 0x80;

ReaderRenderSpec renderSpec() {
  ReaderRenderSpec spec;
  spec.fontId = 3;
  spec.viewportWidth = 480;
  spec.viewportHeight = 800;
  spec.hyphenationEnabled = true;
  spec.wordSpacing = 2;
  return spec;
}

struct SectionHarness {
  Epub epub{"/books/test.epub", "/cache"};
  GfxRenderer renderer;
  Section section;
  explicit SectionHarness(EpubRenderMode mode = EpubRenderMode::CrossInkDefault)
      : section(epub, 0, renderer, sectionCacheSuffixForRenderMode(mode)) {}
  ReaderRenderSpec spec = renderSpec();

  void begin(const std::vector<std::pair<std::string, uint16_t>>& anchors = {}) {
    auto context = makeUniqueNoThrow<Section::BuildContext>();
    ASSERT_NE(context, nullptr);
    context->tmpSectionPath = section.binTmpPath();
    context->parsePath = "/cache/test.html";
    context->parser = makeUniqueNoThrow<ChapterHtmlSlimParser>(
        epub, context->parsePath, renderer, spec.fontId, spec.lineCompression, spec.extraParagraphSpacing,
        spec.paragraphIndentation, spec.paragraphAlignment, spec.viewportWidth, spec.viewportHeight,
        spec.hyphenationEnabled, spec.focusReadingEnabled, spec.guideReadingEnabled, spec.wordSpacing,
        [](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) {}, spec.embeddedStyle, "", "",
        spec.imageRendering, std::vector<std::string>{}, nullptr, nullptr, spec.renderMode);
    ASSERT_NE(context->parser, nullptr);
    context->parser->anchorData.assign(anchors.begin(), anchors.end());
    section.build_ = std::move(context);
    ASSERT_TRUE(Storage.openFileForWrite("TEST", section.build_->tmpSectionPath, section.file));
    ASSERT_TRUE(section.writeSectionFileHeader(spec));
  }

  void appendPages(const size_t count) {
    for (size_t i = 0; i < count; ++i) {
      ASSERT_EQ(section.build_->pageIndex.prepareAppend(), SectionPageIndex::PrepareResult::Ready);
      const uint32_t offset = section.onPageComplete(std::make_unique<Page>());
      ASSERT_NE(offset, 0U);
      section.build_->pageIndex.appendPrepared({offset, static_cast<uint16_t>(i * 3U), static_cast<uint16_t>(i * 5U),
                                                static_cast<uint32_t>(i * 17U), static_cast<uint32_t>(i * 13U)});
    }
  }

  void appendOffsets(std::initializer_list<uint32_t> starts) {
    for (const uint32_t start : starts) {
      ASSERT_EQ(section.build_->pageIndex.prepareAppend(), SectionPageIndex::PrepareResult::Ready);
      const auto pos = section.onPageComplete(std::make_unique<Page>());
      section.build_->pageIndex.appendPrepared({pos, 0, 0, start});
    }
  }

  bool commit(const uint8_t version, const uint32_t consumed = 0, const uint32_t total = 0) {
    return section.commitBuildFile(version, consumed, total);
  }

  void finishSuccessfulCommit() {
    section.build_.reset();
    section.buildComplete_ = true;
  }
};

class SectionPersistenceTest : public testing::Test {
 protected:
  void SetUp() override {
    Storage.reset();
    ESP = {};
    testShapingProbeReady = true;
    testTocEntries.clear();
    testHyphenationIdentity = 1;
    testSpineHref = "chapter.xhtml";
    testStreamHtml = false;
    testStreamHtmlContents = "<html><body>chapter</body></html>";
    testOriginalItemContents = "<html><body>chapter</body></html>";
    testParserBeginParse = true;
    testParserEmitPage = false;
    testParserPageEmitted = false;
    testParserEmitPageCount = 1;
    testParserPagesEmitted = 0;
    testParserAnchors.clear();
    testParserReadPath.clear();
    testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
    testParserCalls = 0;
    testParserMalformedMarkupTruncated = false;
    testMalformedInputCrcLength = 0;
    testMalformedInputCrc = 0;
    testBeforeParserPage = nullptr;
    testActiveSection = nullptr;
    testProtectedCachePath.clear();
    testProtectedCacheBytes.clear();
  }
};

void storeText(const std::string& path, const std::string& contents) {
  Storage.put(path, std::vector<uint8_t>(contents.begin(), contents.end()));
}

TEST_F(SectionPersistenceTest, OnlyBooleanSizingChoicesBypassReaderMeasurement) {
  using OptimizerSizing::Result;
  auto parse = [](const std::string& features) {
    const std::string json = R"({"format":"crossink-optimizer","version":1,"features":)" + features + "}";
    return OptimizerSizing::parse(reinterpret_cast<const uint8_t*>(json.data()), json.size());
  };
  EXPECT_EQ(Result::Unreadable, parse("{"));
  EXPECT_EQ(Result::Specified, parse(R"({"normalizeBodyFontSize":true})"));
  EXPECT_EQ(Result::Specified, parse(R"({"normalizeBodyFontSize":false})"));
  EXPECT_EQ(Result::Legacy, parse(R"({"normalizeBodyFontSize":"false"})"));
  EXPECT_EQ(Result::Legacy, parse(R"({"normalizeBodyFontSize":0})"));
  EXPECT_EQ(Result::Legacy, parse(R"({"htmlNormalized":true})"));
}

TEST_F(SectionPersistenceTest, MeasureLegacyBooksOnPsramOnce) {
  SectionHarness inky, plain, constrained, unknown;
  SectionHarness legacy;
  legacy.epub.optimizerManifest = Epub::ManifestState::Legacy;
  EXPECT_TRUE(legacy.epub.beginBodyTextMeasurement(true));
  inky.epub.optimizerManifest = Epub::ManifestState::SizingSpecified;
  EXPECT_FALSE(inky.epub.beginBodyTextMeasurement(true));
  plain.epub.optimizerManifest = Epub::ManifestState::Absent;
  EXPECT_TRUE(plain.epub.beginBodyTextMeasurement(true));
  EXPECT_FALSE(plain.epub.beginBodyTextMeasurement(true));
  constrained.epub.optimizerManifest = Epub::ManifestState::Absent;
  EXPECT_FALSE(constrained.epub.beginBodyTextMeasurement(false));
  EXPECT_FALSE(unknown.epub.beginBodyTextMeasurement(true));
}

TEST_F(SectionPersistenceTest, ReadsLeadingImportsInOrderAndStopsAtBodyRules) {
  const std::string path = "/cache/style.css";
  storeText(path, R"css(@charset "UTF-8";
    /* @import "ignore.css"; */
    @import url("nested/base.css") screen;
    @import "print.css" print;
    @import url(data:text/css;base64,QUJD);
    @IMPORT '../accent.css' all;
    @import url(other.css);
    p { color: black; }
    @import "late.css";)css");
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", path, file));
  std::string link;
  for (const auto expected : {"nested/base.css", "../accent.css", "other.css", ""}) {
    ASSERT_TRUE(CssImports::next(file, file.size(), link));
    EXPECT_EQ(link, expected);
  }
  file.close();
}

void createPriorCache(SectionHarness& harness) {
  harness.begin({{"chapter", 0}});
  harness.appendPages(2);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
}

void expectReadablePriorCache(SectionHarness& harness, const std::vector<uint8_t>& bytes) {
  EXPECT_TRUE(Storage.exists(harness.section.filePath.c_str()));
  EXPECT_EQ(Storage.bytes(harness.section.filePath), bytes);
  EXPECT_EQ(harness.section.pageCount, 2);
  EXPECT_NE(harness.section.loadPage(1), nullptr);
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_EQ(reopened.pageCount, 2);
  EXPECT_NE(reopened.loadPage(1), nullptr);
}

void configureParserForOnePage(const std::string& htmlPath) {
  testParserBeginParse = true;
  testParserEmitPage = true;
  testParserEmitPageCount = 1;
  testParserReadPath = htmlPath;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
  testParserMalformedMarkupTruncated = false;
  testMalformedInputCrcLength = 0;
  testMalformedInputCrc = 0;
  testParserAnchors.clear();
  testBeforeParserPage = nullptr;
}

void createPriorPartialCache(SectionHarness& harness) {
  harness.begin({{"chapter", 0}, {"tail", 1}});
  harness.appendPages(2);
  ASSERT_TRUE(harness.commit(kPartialVersion, 123, 456));
  harness.finishSuccessfulCommit();
  ASSERT_TRUE(harness.section.loadSectionFile(harness.spec));
}

void expectReadablePartialCache(SectionHarness& harness, const std::vector<uint8_t>& bytes) {
  EXPECT_EQ(Storage.bytes(harness.section.filePath), bytes);
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_TRUE(reopened.isPartial());
  EXPECT_EQ(reopened.pageCount, 2);
  EXPECT_EQ(reopened.partialPageCount_, 2);
  EXPECT_EQ(reopened.partialBytesConsumed_, 123U);
  EXPECT_EQ(reopened.partialTotalBytes_, 456U);
  EXPECT_EQ(reopened.findAnchor("tail"), 1);
  EXPECT_NE(reopened.loadPage(1), nullptr);
}

void runFailedReadPreservesCache(const bool incremental) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  const std::string htmlPath = "/cache/content/0/0.html";
  storeText(htmlPath, "<html><body>read failure test</body></html>");
  configureParserForOnePage(htmlPath);
  Storage.failReadsAt(htmlPath, 0);

  ASSERT_TRUE(harness.section.loadSectionFile(harness.spec));
  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    EXPECT_FALSE(harness.section.buildSomeMore(1, true));
  } else {
    EXPECT_FALSE(harness.section.createSectionFile(harness.spec));
  }
  EXPECT_EQ(harness.section.pageCount, 2);
  expectReadablePriorCache(harness, previous);

  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(harness.section.createSectionFile(harness.spec));
  }
  Section retried(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(retried.loadSectionFile(harness.spec));
  EXPECT_EQ(retried.pageCount, 1);
  EXPECT_NE(retried.loadPage(0), nullptr);
}

void runFailedPageWritePreservesCache(const bool incremental) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  const std::string htmlPath = "/cache/content/0/0.html";
  storeText(htmlPath, "<html><body>write failure test</body></html>");
  configureParserForOnePage(htmlPath);
  testActiveSection = &harness.section;
  testBeforeParserPage = failActiveSectionPageWrite;

  ASSERT_TRUE(harness.section.loadSectionFile(harness.spec));
  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    EXPECT_FALSE(harness.section.buildSomeMore(1, true));
  } else {
    EXPECT_FALSE(harness.section.createSectionFile(harness.spec));
  }
  testBeforeParserPage = nullptr;
  testActiveSection = nullptr;
  EXPECT_EQ(testParserCalls, 1);
  EXPECT_EQ(harness.section.pageCount, 2);
  expectReadablePriorCache(harness, previous);

  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(harness.section.createSectionFile(harness.spec));
  }
  Section retried(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(retried.loadSectionFile(harness.spec));
  EXPECT_EQ(retried.pageCount, 1);
  EXPECT_NE(retried.loadPage(0), nullptr);
}

void runPartialCacheFailureAndRetry(const bool incremental, const bool failWrite) {
  SectionHarness harness;
  createPriorPartialCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  const std::string htmlPath = "/cache/content/0/0.html";
  storeText(htmlPath, "<html><body>partial recovery retry test</body></html>");
  testParserBeginParse = true;
  testParserEmitPage = true;
  testParserEmitPageCount = 4;  // Advance beyond the two-page committed watermark on retry.
  testParserReadPath = htmlPath;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
  testParserAnchors = {{"chapter", 0}, {"tail", 1}};
  if (failWrite) {
    testActiveSection = &harness.section;
    testBeforeParserPage = failActiveSectionPageWrite;
  } else {
    Storage.failReadsAt(htmlPath, 0);
  }

  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    EXPECT_FALSE(harness.section.buildSomeMore(1, true));
  } else {
    EXPECT_FALSE(harness.section.createSectionFile(harness.spec));
  }
  testBeforeParserPage = nullptr;
  testActiveSection = nullptr;
  EXPECT_EQ(testParserCalls, 1);
  EXPECT_TRUE(harness.section.isPartial());
  EXPECT_EQ(harness.section.pageCount, 2);
  EXPECT_EQ(harness.section.partialPageCount_, 2);
  EXPECT_EQ(harness.section.partialBytesConsumed_, 123U);
  EXPECT_EQ(harness.section.partialTotalBytes_, 456U);
  EXPECT_EQ(harness.section.findAnchor("tail"), 1);
  EXPECT_NE(harness.section.loadPage(1), nullptr);
  expectReadablePartialCache(harness, previous);

  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(harness.section.createSectionFile(harness.spec));
  }
  Section retried(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(retried.loadSectionFile(harness.spec));
  EXPECT_FALSE(retried.isPartial());
  EXPECT_EQ(retried.pageCount, 4);
  EXPECT_EQ(retried.findAnchor("tail"), 1);
  EXPECT_NE(retried.loadPage(3), nullptr);
}

void runFailedStreamFinalizePreservesCache(const bool incremental, const bool closeFailure) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  const std::string htmlPath = "/cache/content/0/0.html";
  const std::string tmpHtmlPath = "/cache/content/0/.tmp_0.html";
  const std::string tmpSectionPath = incremental ? harness.section.binTmpPath() : harness.section.filePath + ".tmp";
  testStreamHtml = true;
  testStreamHtmlContents = "<html><body>stream close test</body></html>";
  Storage.failSyncPath = closeFailure ? "" : tmpHtmlPath;
  Storage.failClosePath = closeFailure ? tmpHtmlPath : "";

  ASSERT_TRUE(harness.section.loadSectionFile(harness.spec));
  if (incremental) {
    EXPECT_FALSE(harness.section.startBuild(harness.spec));
  } else {
    EXPECT_FALSE(harness.section.createSectionFile(harness.spec));
  }
  EXPECT_EQ(harness.section.pageCount, 2);
  EXPECT_FALSE(Storage.exists(htmlPath.c_str()));
  EXPECT_FALSE(Storage.exists(tmpHtmlPath.c_str()));
  EXPECT_FALSE(Storage.exists(tmpSectionPath.c_str()));
  expectReadablePriorCache(harness, previous);

  Storage.failSyncPath.clear();
  Storage.failClosePath.clear();
  configureParserForOnePage("/cache/content/0/.tmp_0.html");
  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(harness.section.createSectionFile(harness.spec));
  }
  Section retried(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(retried.loadSectionFile(harness.spec));
  EXPECT_EQ(retried.pageCount, 1);
  EXPECT_NE(retried.loadPage(0), nullptr);
}

void runFailedReleasePreservesCache(const bool closeFailure) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  storeText("/cache/content/0/0.html", "<html><body>release failure test</body></html>");
  ASSERT_TRUE(harness.section.loadSectionFile(harness.spec));
  testParserEmitPage = true;
  testParserReadPath.clear();
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;
  ASSERT_TRUE(harness.section.startBuild(harness.spec));
  ASSERT_TRUE(harness.section.buildSomeMore(1, true));

  const std::string tmpPath = harness.section.binTmpPath();
  if (closeFailure) {
    Storage.failCloseAt(tmpPath);
  } else {
    Storage.failSyncAt(tmpPath);
  }
  harness.section.releaseBuildFile();
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
  harness.section.suspendBuild();

  EXPECT_EQ(harness.section.pageCount, 2);
  expectReadablePriorCache(harness, previous);
}

void runCorruptPageCacheRepair(const bool incremental) {
  SectionHarness baseline;
  createPriorCache(baseline);
  const std::string cachePath = baseline.section.filePath;
  const std::optional<size_t> pageMarker = findSerializedPageMarker(Storage.bytes(cachePath));
  ASSERT_TRUE(pageMarker.has_value());
  Storage.corruptByteAt(cachePath, *pageMarker, 0);
  const std::vector<uint8_t> damagedCache = Storage.bytes(cachePath);

  Section damaged(baseline.epub, 0, baseline.renderer);
  ASSERT_TRUE(damaged.loadSectionFile(baseline.spec));  // The header is valid; only the page payload is bad.
  EXPECT_EQ(damaged.pageCount, 2);
  EXPECT_EQ(damaged.loadPage(0), nullptr);
  EXPECT_EQ(Storage.bytes(cachePath), damagedCache);

  const std::string htmlPath = "/cache/content/0/0.html";
  storeText(htmlPath, "<html><body>source for damaged page rebuild</body></html>");
  testParserBeginParse = true;
  testParserEmitPage = true;
  testParserEmitPageCount = 4;
  testParserReadPath = htmlPath;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
  testProtectedCachePath = cachePath;
  testProtectedCacheBytes = damagedCache;
  testBeforeParserPage = expectProtectedCacheUnchanged;
  SectionCacheRepairState repairState;
  repairState.begin(0);

  // Match the reader's forced-repair path: create a fresh Section without loading
  // the damaged cache, then use the configured full or incremental indexing mode.
  Section repair(baseline.epub, 0, baseline.renderer);
  if (incremental) {
    ASSERT_TRUE(repair.startBuild(baseline.spec));
    ASSERT_TRUE(repair.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(repair.createSectionFile(baseline.spec));
  }
  testBeforeParserPage = nullptr;
  ASSERT_FALSE(repair.isBuilding());
  // Mirror the reader's durable-commit check; synchronous full builds do not set
  // isBuildComplete(), which is reserved for incremental build completion.
  if (!repair.isBuilding()) repairState.markCommitted(0);
  EXPECT_FALSE(repairState.shouldBypassCache(0));
  EXPECT_EQ(testParserPagesEmitted, 4);
  EXPECT_NE(Storage.bytes(cachePath), damagedCache);

  Section reopened(baseline.epub, 0, baseline.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(baseline.spec));
  EXPECT_FALSE(reopened.isPartial());
  EXPECT_EQ(reopened.pageCount, 4);
  EXPECT_NE(reopened.loadPage(0), nullptr);
  EXPECT_NE(reopened.loadPage(3), nullptr);
}

void runMisreportedCorruptReadPreservesLastGoodCache(const bool incremental, const bool priorPartial) {
  SectionHarness harness;
  if (priorPartial) {
    createPriorPartialCache(harness);
  } else {
    createPriorCache(harness);
  }
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  const std::string htmlPath = "/cache/content/0/0.html";
  const std::string source = "<html><body>" + std::string(96, 'x') + "</body></html>";
  testOriginalItemContents = source;
  storeText(htmlPath, source);
  configureParserForOnePage(htmlPath);
  testParserEmitPage = true;
  testParserEmitPageCount = 4;
  Storage.corruptReadsAt(htmlPath, 0, 1, 'X');  // Full read count with one corrupted byte, like masked SD EIO.

  ReaderRenderSpec changed = harness.spec;
  changed.fontId++;
  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(changed));
    EXPECT_FALSE(harness.section.buildSomeMore(1, true));
  } else {
    EXPECT_FALSE(harness.section.createSectionFile(changed));
  }
  EXPECT_EQ(Storage.bytes(harness.section.filePath), previous);
  EXPECT_FALSE(Storage.exists(htmlPath.c_str()));  // Only the proven-corrupt, rebuildable XHTML was dropped.

  Section oldLayout(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(oldLayout.loadSectionFile(harness.spec));
  EXPECT_EQ(oldLayout.isPartial(), priorPartial);
  EXPECT_EQ(oldLayout.pageCount, 2);
  if (priorPartial) {
    EXPECT_EQ(oldLayout.partialPageCount_, 2);
    EXPECT_EQ(oldLayout.partialBytesConsumed_, 123U);
    EXPECT_EQ(oldLayout.partialTotalBytes_, 456U);
  }
  EXPECT_NE(oldLayout.loadPage(1), nullptr);
  if (priorPartial) EXPECT_EQ(oldLayout.findAnchor("tail"), 1);

  // The one-shot corrupted read has been consumed. A healthy retry can replace
  // the layout under the changed font while the old bytes remain available.
  testParserMalformedMarkupTruncated = false;
  testParserPagesEmitted = 0;
  testStreamHtml = true;
  testStreamHtmlContents = source;
  testParserReadPath = "/cache/content/0/.tmp_0.html";
  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(changed));
    ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(harness.section.createSectionFile(changed));
  }
  Section retried(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(retried.loadSectionFile(changed));
  EXPECT_FALSE(retried.isPartial());
  EXPECT_EQ(retried.pageCount, 4);
  EXPECT_NE(retried.loadPage(3), nullptr);
}

void runVerifiedMalformedSourceCanRebuild(const bool incremental, const bool hasPriorCache) {
  SectionHarness harness;
  if (hasPriorCache) createPriorCache(harness);
  const std::string htmlPath = "/cache/content/0/0.html";
  const std::string malformedSource = "Xhtml><body>genuinely malformed but stable source</body>";
  testOriginalItemContents = malformedSource;
  storeText(htmlPath, malformedSource);
  configureParserForOnePage(htmlPath);
  testParserEmitPage = true;
  testParserEmitPageCount = 1;

  ReaderRenderSpec changed = harness.spec;
  if (hasPriorCache) changed.fontId++;
  if (incremental) {
    ASSERT_TRUE(harness.section.startBuild(changed));
    ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  } else {
    ASSERT_TRUE(harness.section.createSectionFile(changed));
  }
  Section rendered(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(rendered.loadSectionFile(changed));
  EXPECT_EQ(rendered.pageCount, 1);
  EXPECT_NE(rendered.loadPage(0), nullptr);
}

void runSuspendedIncompatibleBuildPreservesCompleteCache() {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  const std::string htmlPath = "/cache/content/0/0.html";
  storeText(htmlPath, "<html><body>valid source for suspended replacement</body></html>");
  configureParserForOnePage(htmlPath);
  testParserEmitPage = true;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;

  ReaderRenderSpec changed = harness.spec;
  changed.fontId++;
  ASSERT_TRUE(harness.section.startBuild(changed));
  ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  ASSERT_TRUE(harness.section.isBuilding());
  harness.section.suspendBuild();
  EXPECT_FALSE(harness.section.isBuilding());
  EXPECT_EQ(Storage.bytes(harness.section.filePath), previous);

  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
  testParserPagesEmitted = 0;
  testParserEmitPageCount = 4;
  ASSERT_TRUE(harness.section.startBuild(changed));
  ASSERT_TRUE(harness.section.buildSomeMore(1, true));
  Section completed(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(completed.loadSectionFile(changed));
  EXPECT_EQ(completed.pageCount, 4);
  EXPECT_NE(completed.loadPage(3), nullptr);
  EXPECT_NE(Storage.bytes(harness.section.filePath), previous);
}

TEST_F(SectionPersistenceTest, IsolatesChapterBucketsAndIgnoresLegacyFlatCaches) {
  SectionHarness harness;
  Section first(harness.epub, 31, harness.renderer);
  Section next(harness.epub, 32, harness.renderer);
  EXPECT_EQ(first.filePath, "/cache/layout/0/31.bin");
  EXPECT_EQ(next.filePath, "/cache/layout/1/32.bin");
  Storage.put("/cache/html/32.html", {1});
  Storage.put("/cache/sections/32.bin", {1});
  EXPECT_FALSE(next.hasHtmlCache());
  EXPECT_FALSE(next.loadSectionFile(harness.spec));
  Storage.put("/cache/content/1/32.html", {2});
  EXPECT_TRUE(next.hasHtmlCache());
  EXPECT_FALSE(first.hasHtmlCache());
}

TEST_F(SectionPersistenceTest, FullCommitReopensAndResolvesMetadataAcrossAChunkBoundary) {
  SectionHarness harness;
  harness.begin({{"chapter", 0}, {"boundary", 64}});
  harness.appendPages(65);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();

  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_FALSE(reopened.isPartial());
  EXPECT_EQ(reopened.pageCount, 65);
  EXPECT_EQ(reopened.findAnchor("boundary"), 64);
  EXPECT_EQ(reopened.getParagraphIndexForPage(63), 189);
  EXPECT_EQ(reopened.getParagraphIndexForPage(64), 192);
  EXPECT_EQ(reopened.getListItemIndexForPage(64), 320);
  EXPECT_EQ(reopened.getVisibleTextOffsetForPage(64), 1088U);
  EXPECT_EQ(reopened.getPageForParagraphIndex(192), 64);
  EXPECT_EQ(reopened.getPageForListItemIndex(320), 64);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(1088), 64);
  EXPECT_NE(reopened.loadPage(64), nullptr);
}

TEST_F(SectionPersistenceTest, ResumeParagraphRequiresMatchingPersistedTextPosition) {
  for (const bool partial : {false, true}) {
    SectionHarness harness;
    harness.begin({});
    harness.appendPages(65);
    ASSERT_TRUE(harness.commit(partial ? kPartialVersion : kFullVersion, 12345, 67890));
    harness.finishSuccessfulCommit();
    Section reopened(harness.epub, 0, harness.renderer);
    auto changed = harness.spec;
    ++changed.characterSpacing;
    bool mismatch = false;
    ASSERT_FALSE(reopened.loadSectionFile(changed, &mismatch));
    ASSERT_TRUE(mismatch);
    EXPECT_EQ(reopened.resumeParagraph(64, 1088), 186);
    EXPECT_FALSE(reopened.resumeParagraph(64, 1087));
    EXPECT_FALSE(reopened.resumeParagraph(65, 1105));
    EXPECT_FALSE(reopened.resumeParagraph(1, 17));
  }
}

TEST_F(SectionPersistenceTest, PartialCommitFiltersFutureAnchorsAndFallsBackBeyondTheLivePrefix) {
  SectionHarness harness;
  harness.begin({{"chapter", 0}, {"boundary", 64}, {"future", 65}});
  harness.appendPages(65);
  ASSERT_TRUE(harness.commit(kPartialVersion, 12345, 67890));
  harness.finishSuccessfulCommit();

  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  ASSERT_TRUE(reopened.isPartial());
  EXPECT_EQ(reopened.pageCount, 65);
  EXPECT_EQ(reopened.findAnchor("boundary"), 64);
  EXPECT_EQ(reopened.findAnchor("future"), std::nullopt);

  storeText("/cache/content/0/0.html", "<html><body>partial replay</body></html>");
  testParserEmitPage = true;
  testParserEmitPageCount = 10;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;
  ASSERT_TRUE(reopened.startBuild(harness.spec));
  ASSERT_TRUE(reopened.buildSomeMore(1, true));
  ASSERT_TRUE(reopened.isBuilding());

  EXPECT_EQ(reopened.getVisibleTextOffsetForPage(9), 288U);
  EXPECT_EQ(reopened.getVisibleTextOffsetForPage(64), 1088U);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(1088), 64);
  EXPECT_EQ(reopened.getParagraphIndexForPage(64), 192);
}

TEST_F(SectionPersistenceTest, PublishingOrClearingAChapterInvalidatesThePreparedLayout) {
  SectionHarness harness;
  const auto receipt = harness.epub.getCachePath() + "/layout/prepared.bin";
  storeText(receipt, "prepared");
  harness.begin();
  harness.appendPages(1);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  EXPECT_FALSE(Storage.exists(receipt.c_str()));

  storeText(receipt, "prepared");
  ASSERT_TRUE(harness.section.clearCache());
  EXPECT_FALSE(Storage.exists(receipt.c_str()));
}

TEST_F(SectionPersistenceTest, FailedCommitKeepsThePreviousReadableCache) {
  SectionHarness baseline;
  baseline.begin({{"chapter", 0}});
  baseline.appendPages(2);
  ASSERT_TRUE(baseline.commit(kFullVersion));
  baseline.finishSuccessfulCommit();
  const std::vector<uint8_t> previous = Storage.bytes(baseline.section.filePath);

  SectionHarness replacement;
  replacement.begin({{"chapter", 0}});
  replacement.appendPages(65);
  Storage.failWritesAt(replacement.section.build_->tmpSectionPath, replacement.section.file.position() + 4);
  EXPECT_FALSE(replacement.commit(kFullVersion));
  EXPECT_FALSE(Storage.exists(replacement.section.build_->tmpSectionPath.c_str()));
  ASSERT_TRUE(Storage.exists(replacement.section.filePath.c_str()));
  EXPECT_EQ(Storage.bytes(replacement.section.filePath), previous);
  replacement.section.build_.reset();
}

TEST_F(SectionPersistenceTest, FailedHeaderReadPreservesCacheAndCanBeRetried) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  Storage.failReadsAt(harness.section.filePath, 0);

  Section reopened(harness.epub, 0, harness.renderer);
  EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
  EXPECT_EQ(Storage.bytes(harness.section.filePath), previous);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_EQ(reopened.pageCount, 2);
  EXPECT_NE(reopened.loadPage(0), nullptr);
}

TEST_F(SectionPersistenceTest, RenderSettingMismatchPreservesCacheForMatchingRetry) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  Section reopened(harness.epub, 0, harness.renderer);
  ReaderRenderSpec mismatch = harness.spec;
  ++mismatch.fontId;

  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  ASSERT_EQ(reopened.pageCount, 2);
  EXPECT_FALSE(reopened.loadSectionFile(mismatch));
  EXPECT_EQ(Storage.bytes(harness.section.filePath), previous);
  EXPECT_EQ(reopened.pageCount, 0);
  EXPECT_EQ(reopened.loadPage(0), nullptr);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_EQ(reopened.pageCount, 2);
  EXPECT_NE(reopened.loadPage(0), nullptr);
}

TEST_F(SectionPersistenceTest, BookTextSizeAppliesToLayoutAndIdentityTogether) {
  storeText("/cache/content/0/0.html", "<html><body>text size test</body></html>");
  struct Case {
    bool embeddedStyle;
    EpubRenderMode mode;
    float zoom;
  };
  for (const auto& [embeddedStyle, mode, zoom] :
       {Case{true, EpubRenderMode::CrossInkDefault, 256.0f / 228}, Case{true, EpubRenderMode::Balanced, 256.0f / 192},
        Case{true, EpubRenderMode::Light, 1.0f}, Case{false, EpubRenderMode::CrossInkDefault, 1.0f}}) {
    SectionHarness harness(mode);
    harness.spec.embeddedStyle = embeddedStyle;
    harness.spec.renderMode = mode;
    const auto plain = Section::completedLayoutIdentity(harness.epub, harness.spec);
    harness.epub.bodyTextScales_ = {228, 192};
    EXPECT_EQ(Section::completedLayoutIdentity(harness.epub, harness.spec) != plain, zoom > 1.0f);
    ASSERT_TRUE(harness.section.startBuild(harness.spec));
    EXPECT_FLOAT_EQ(harness.section.build_->parser->bodyTextZoom, zoom);
  }
}

TEST_F(SectionPersistenceTest, TransientPageReadFailureCanRetryTheSameCache) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::string cachePath = harness.section.filePath;
  const std::vector<uint8_t> previous = Storage.bytes(cachePath);
  const std::optional<size_t> pageMarker = findSerializedPageMarker(previous);
  ASSERT_TRUE(pageMarker.has_value());

  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  Storage.failReadsAt(cachePath, *pageMarker);
  EXPECT_EQ(reopened.loadPage(0), nullptr);
  EXPECT_EQ(Storage.bytes(cachePath), previous);
  EXPECT_NE(reopened.loadPage(0), nullptr);
  EXPECT_EQ(Storage.bytes(cachePath), previous);
}

TEST_F(SectionPersistenceTest, FullIndexRebuildRepairsValidHeaderWithDamagedPagePayload) {
  runCorruptPageCacheRepair(false);
}

TEST_F(SectionPersistenceTest, IncrementalIndexRebuildRepairsValidHeaderWithDamagedPagePayload) {
  runCorruptPageCacheRepair(true);
}

TEST_F(SectionPersistenceTest, IncrementalRepairStaysStagedUntilCommitAndLatchesLaterFailure) {
  SectionHarness baseline;
  createPriorCache(baseline);
  const std::string cachePath = baseline.section.filePath;
  const std::optional<size_t> pageMarker = findSerializedPageMarker(Storage.bytes(cachePath));
  ASSERT_TRUE(pageMarker.has_value());
  Storage.corruptByteAt(cachePath, *pageMarker, 0);
  const std::vector<uint8_t> damagedCache = Storage.bytes(cachePath);
  storeText("/cache/content/0/0.html", "<html><body>staged repair failure</body></html>");
  testParserBeginParse = true;
  testParserEmitPage = true;
  testParserEmitPageCount = 1;
  testParserReadPath = "/cache/content/0/0.html";
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;

  SectionCacheRepairState repairState;
  repairState.begin(0);
  EXPECT_TRUE(repairState.shouldBypassCache(0));

  Section repair(baseline.epub, 0, baseline.renderer);  // Deliberately do not load the damaged cache.
  ASSERT_TRUE(repair.startBuild(baseline.spec));
  ASSERT_TRUE(repair.buildSomeMore(1, true));
  ASSERT_TRUE(repair.isBuilding());
  EXPECT_NE(repair.loadPage(0), nullptr);  // A readable staged page is not yet a durable repair.
  EXPECT_TRUE(repairState.isStaging(0));
  EXPECT_EQ(Storage.bytes(cachePath), damagedCache);

  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Error;
  EXPECT_FALSE(repair.buildSomeMore(1, true));
  repairState.markFailed(0);
  EXPECT_TRUE(repairState.hasFailed(0));
  EXPECT_FALSE(repairState.shouldBypassCache(0));
  EXPECT_EQ(Storage.bytes(cachePath), damagedCache);

  Section reopened(baseline.epub, 0, baseline.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(baseline.spec));
  EXPECT_EQ(reopened.loadPage(0), nullptr);
}

TEST_F(SectionPersistenceTest, FullAndIncrementalIndexingPreserveLastGoodPartialAfterMaskedReadEio) {
  for (const bool incremental : {false, true}) {
    runMisreportedCorruptReadPreservesLastGoodCache(incremental, true);
  }
}

TEST_F(SectionPersistenceTest, FullAndIncrementalIndexingPreserveLastGoodFullCacheAfterMaskedReadEio) {
  for (const bool incremental : {false, true}) {
    runMisreportedCorruptReadPreservesLastGoodCache(incremental, false);
  }
}

TEST_F(SectionPersistenceTest, StableMalformedSourceCanRebuildWithChangedSettings) {
  for (const bool incremental : {false, true}) {
    runVerifiedMalformedSourceCanRebuild(incremental, true);
  }
}

TEST_F(SectionPersistenceTest, FirstOpenMalformedSourceStillSalvagesInBothBuildModes) {
  for (const bool incremental : {false, true}) {
    runVerifiedMalformedSourceCanRebuild(incremental, false);
  }
}

TEST_F(SectionPersistenceTest, SuspendingIncompatibleBuildKeepsCompleteCacheUntilHealthyRetry) {
  runSuspendedIncompatibleBuildPreservesCompleteCache();
}

TEST_F(SectionPersistenceTest, ReusesCoveredReflowPagesAcrossSecondSleep) {
  SectionHarness harness;
  harness.begin();
  harness.appendPages(20);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();

  SectionHarness preview;
  preview.begin();
  preview.appendOffsets({85, 102, 119, 136});
  {
    Section cached(harness.epub, 0, harness.renderer);
    ASSERT_TRUE(cached.loadSectionFile(harness.spec));
    ASSERT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Ready);
    EXPECT_EQ(cached.reflowPage(), 5);
    EXPECT_FALSE(cached.isBuilding());
    cached.keepReplacementLayoutOnSuspend();
  }
  Section wake(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(wake.loadSectionFile(harness.spec));
  EXPECT_FALSE(wake.isPartial());
  EXPECT_EQ(wake.pageCount, 20);
  EXPECT_EQ(wake.getVisibleTextOffsetForPage(7), 119u);
  EXPECT_NE(wake.loadPage(19), nullptr);
  preview.section.abandonBuild();
}

TEST_F(SectionPersistenceTest, RejectsReflowPreviewWithDifferentPageBoundaries) {
  SectionHarness harness;
  harness.begin();
  harness.appendPages(10);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  Section cached(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(cached.loadSectionFile(harness.spec));
  SectionHarness preview;
  preview.begin();
  preview.appendOffsets({0, 17, 35});  // First two match, but the third should start at 34.
  EXPECT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Incompatible);
  EXPECT_EQ(cached.reflowPage(), -1);
  preview.section.abandonBuild();
}

TEST_F(SectionPersistenceTest, ReusesPartialOnlyWithMatchingBreakAndUnambiguousPreview) {
  SectionHarness harness;
  harness.begin();
  harness.section.reflowBreakParagraph_ = 42;
  harness.appendOffsets({0, 10, 20, 20, 20, 30, 40, 50});
  ASSERT_TRUE(harness.commit(kPartialVersion, 1234, 5678));
  harness.finishSuccessfulCommit();
  Section cached(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(cached.loadSectionFile(harness.spec));
  SectionHarness preview;
  preview.begin();
  preview.appendOffsets({20, 20, 20});
  preview.section.reflowBreakParagraph_ = 42;
  EXPECT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Incompatible);
  preview.appendOffsets({30});
  preview.section.reflowBreakParagraph_ = 43;
  EXPECT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Incompatible);
  preview.section.reflowBreakParagraph_ = 42;
  ASSERT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Ready);
  EXPECT_EQ(cached.reflowPage(), 2);
  preview.section.abandonBuild();
}

TEST_F(SectionPersistenceTest, ShortReplayKeepsPartialEndingInsidePreviewLookahead) {
  SectionHarness harness;
  harness.begin();
  harness.section.reflowBreakParagraph_ = 42;
  harness.appendPages(33);
  ASSERT_TRUE(harness.commit(kPartialVersion, 1234, 5678));
  harness.finishSuccessfulCommit();
  Section cached(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(cached.loadSectionFile(harness.spec));
  SectionHarness preview;
  preview.begin();
  preview.section.reflowBreakParagraph_ = 42;
  preview.appendOffsets({476, 493, 511, 527, 544, 561});
  EXPECT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Incompatible);
  preview.section.abandonBuild();
  preview.begin();
  preview.section.reflowBreakParagraph_ = 42;
  preview.appendOffsets({476, 493, 510, 527, 544, 561});  // Pages 28 through 33.
  EXPECT_EQ(cached.alignToRelayoutPreview(preview.section), Section::PreviewMatch::Extend);
  preview.section.abandonBuild();
  const std::string path = "/cache/content/0/0.html";
  storeText(path, "<html><body>extension</body></html>");
  configureParserForOnePage(path);
  testParserEmitPage = true;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;
  ASSERT_TRUE(cached.startBuild(harness.spec));
  ASSERT_TRUE(cached.buildSomeMore(1, true));
  cached.keepReplacementLayoutOnSuspend();
  cached.suspendBuild();
  Section wake(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(wake.loadSectionFile(harness.spec));
  EXPECT_EQ(wake.pageCount, 33);
  EXPECT_EQ(wake.getVisibleTextOffsetForPage(30), 510u);
}

TEST(SectionPersistence, ReflowHandoffOnlyClaimsOffsetsAvailableAfterSleep) {
  SectionHarness harness;
  harness.begin({});
  EXPECT_FALSE(harness.section.builtPagesCover(0));
  harness.appendPages(3);
  EXPECT_TRUE(harness.section.builtPagesCover(33));
  EXPECT_TRUE(harness.section.builtPagesCover(34));
  EXPECT_FALSE(harness.section.builtPagesCover(35));
  harness.section.suspendBuild(true);
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  ASSERT_TRUE(reopened.isPartial());
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(33), 1);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(34), 2);
  EXPECT_FALSE(reopened.getPageForVisibleTextOffset(35));
}

TEST(SectionPersistence, SuspendedForegroundReplacementIsReusableAfterLayoutMismatch) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::string htmlPath = "/cache/content/0/0.html";
  storeText(htmlPath, "<html><body>valid source for suspended replacement</body></html>");
  configureParserForOnePage(htmlPath);
  testParserEmitPage = true;
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;

  ReaderRenderSpec changed = harness.spec;
  changed.fontId++;
  {
    Section replacement(harness.epub, 0, harness.renderer);
    bool layoutMismatch = false;
    ASSERT_FALSE(replacement.loadSectionFile(changed, &layoutMismatch));
    ASSERT_TRUE(layoutMismatch);
    ASSERT_TRUE(replacement.startBuild(changed));
    ASSERT_TRUE(replacement.buildSomeMore(1, true));
    ASSERT_TRUE(replacement.isBuilding());
    ASSERT_NE(replacement.loadPage(0), nullptr);
    replacement.keepReplacementLayoutOnSuspend();
  }  // Leaving the reader suspends the build through the destructor.

  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(changed));
  ASSERT_TRUE(reopened.isPartial());
  EXPECT_EQ(reopened.pageCount, 1);
  EXPECT_NE(reopened.loadPage(0), nullptr);
}

TEST(SectionCacheRepairStateTest, RemainsStagingUntilCommitOrFailureAndClearsOnSpineChange) {
  SectionCacheRepairState state;
  state.begin(2);
  EXPECT_TRUE(state.shouldBypassCache(2));
  EXPECT_FALSE(state.hasFailed(2));

  state.markCommitted(2);
  EXPECT_FALSE(state.shouldBypassCache(2));
  EXPECT_FALSE(state.hasFailed(2));

  state.begin(2);
  state.markFailed(2);
  EXPECT_TRUE(state.hasFailed(2));
  state.resetForSpine(3);
  EXPECT_FALSE(state.hasFailed(3));
  EXPECT_FALSE(state.shouldBypassCache(3));
}

TEST_F(SectionPersistenceTest, FullIndexReadFailurePreservesAndRetriesLastGoodCache) {
  runFailedReadPreservesCache(false);
}

TEST_F(SectionPersistenceTest, IncrementalIndexReadFailurePreservesAndRetriesLastGoodCache) {
  runFailedReadPreservesCache(true);
}

TEST_F(SectionPersistenceTest, FullIndexWriteFailurePreservesAndRetriesLastGoodCache) {
  runFailedPageWritePreservesCache(false);
}

TEST_F(SectionPersistenceTest, IncrementalIndexWriteFailurePreservesAndRetriesLastGoodCache) {
  runFailedPageWritePreservesCache(true);
}

TEST_F(SectionPersistenceTest, FullIndexReadFailurePreservesPartialWatermarkAndRetriesPastIt) {
  runPartialCacheFailureAndRetry(false, false);
}

TEST_F(SectionPersistenceTest, IncrementalIndexReadFailurePreservesPartialWatermarkAndRetriesPastIt) {
  runPartialCacheFailureAndRetry(true, false);
}

TEST_F(SectionPersistenceTest, FullIndexWriteFailurePreservesPartialWatermarkAndRetriesPastIt) {
  runPartialCacheFailureAndRetry(false, true);
}

TEST_F(SectionPersistenceTest, IncrementalIndexWriteFailurePreservesPartialWatermarkAndRetriesPastIt) {
  runPartialCacheFailureAndRetry(true, true);
}

TEST_F(SectionPersistenceTest, FullIndexStreamSyncFailurePreservesAndRetriesLastGoodCache) {
  runFailedStreamFinalizePreservesCache(false, false);
}

TEST_F(SectionPersistenceTest, FullIndexStreamCloseFailurePreservesAndRetriesLastGoodCache) {
  runFailedStreamFinalizePreservesCache(false, true);
}

TEST_F(SectionPersistenceTest, IncrementalIndexStreamSyncFailurePreservesAndRetriesLastGoodCache) {
  runFailedStreamFinalizePreservesCache(true, false);
}

TEST_F(SectionPersistenceTest, IncrementalIndexStreamCloseFailurePreservesAndRetriesLastGoodCache) {
  runFailedStreamFinalizePreservesCache(true, true);
}

TEST_F(SectionPersistenceTest, FailedIncrementalSyncBeforeSuspendKeepsLastGoodCache) {
  runFailedReleasePreservesCache(false);
}

TEST_F(SectionPersistenceTest, FailedIncrementalCloseBeforeSuspendKeepsLastGoodCache) {
  runFailedReleasePreservesCache(true);
}

TEST_F(SectionPersistenceTest, FailedAppendCursorRestoreAbandonsTempAndKeepsLastGoodCache) {
  SectionHarness harness;
  createPriorCache(harness);
  const std::vector<uint8_t> previous = Storage.bytes(harness.section.filePath);
  storeText("/cache/content/0/0.html", "<html><body>append cursor failure test</body></html>");
  ASSERT_TRUE(harness.section.loadSectionFile(harness.spec));
  testParserEmitPage = true;
  testParserReadPath.clear();
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::More;
  ASSERT_TRUE(harness.section.startBuild(harness.spec));
  ASSERT_TRUE(harness.section.buildSomeMore(1, true));

  const std::string tmpPath = harness.section.binTmpPath();
  Storage.failSeeksAt(tmpPath, harness.section.file.position());
  EXPECT_EQ(harness.section.loadPage(0), nullptr);
  testParserStatus = ChapterHtmlSlimParser::ParseStatus::Done;
  EXPECT_FALSE(harness.section.buildSomeMore(1, true));
  EXPECT_EQ(harness.section.pageCount, 2);
  EXPECT_FALSE(Storage.exists(tmpPath.c_str()));
  expectReadablePriorCache(harness, previous);
}

TEST_F(SectionPersistenceTest, RejectsCachesFromPreviousLayoutRevisions) {
  for (const uint8_t staleVersion : {uint8_t{126},
                                     uint8_t{0xEF},
                                     uint8_t{125},
                                     uint8_t{0xEE},
                                     uint8_t{123},
                                     uint8_t{0xEC},
                                     uint8_t{122},
                                     uint8_t{0xEB},
                                     uint8_t{121},
                                     uint8_t{0xEA},
                                     uint8_t{115},
                                     uint8_t{0xE4},
                                     uint8_t{114},
                                     uint8_t{0xE3},
                                     uint8_t{113},
                                     uint8_t{0xE2},
                                     uint8_t{112},
                                     uint8_t{0xE1},
                                     uint8_t{111},
                                     uint8_t{0xE0},
                                     uint8_t{110},
                                     uint8_t{0xDF},
                                     uint8_t{109},
                                     uint8_t{0xDE},
                                     uint8_t{108},
                                     uint8_t{0xDD},
                                     uint8_t{107},
                                     uint8_t{0xDC},
                                     uint8_t{106},
                                     uint8_t{0xDB},
                                     uint8_t{105},
                                     uint8_t{0xDA},
                                     uint8_t{103},
                                     uint8_t{0xD8},
                                     uint8_t{102},
                                     uint8_t{0xD7},
                                     uint8_t{101},
                                     uint8_t{0xD6},
                                     uint8_t{104},
                                     uint8_t{0xD9},
                                     kPreRoundingFullVersion,
                                     kPreRoundingPartialVersion,
                                     kStablePageFullVersion,
                                     kStablePagePartialVersion,
                                     kPreDropCapFullVersion,
                                     kPreDropCapPartialVersion,
                                     uint8_t{97},
                                     uint8_t{0xD2},
                                     uint8_t{96},
                                     uint8_t{0xD1},
                                     uint8_t{95},
                                     uint8_t{0xD0},
                                     kPreImageAlignmentFullVersion,
                                     kPreImageAlignmentPartialVersion,
                                     kPreFieldsetFullVersion,
                                     kPreFieldsetPartialVersion,
                                     kS3BitmapFullVersion,
                                     kS3BitmapPartialVersion,
                                     kC3BitmapFullVersion,
                                     kC3BitmapPartialVersion,
                                     kPreviousFullVersion,
                                     kPreviousPartialVersion,
                                     kParagraphSpacingFullVersion,
                                     kParagraphSpacingPartialVersion,
                                     kBorderSuppressionFullVersion,
                                     kBorderSuppressionPartialVersion,
                                     kOlderFullVersion,
                                     kOlderPartialVersion,
                                     kEarlierFullVersion,
                                     kEarlierPartialVersion,
                                     kLastReleaseFullVersion,
                                     kLastReleasePartialVersion,
                                     kPreviousReleasePrepPartialVersion,
                                     uint8_t{77},
                                     uint8_t{0xF3},
                                     uint8_t{80},
                                     uint8_t{0xC1}}) {
    SectionHarness harness;
    harness.begin();
    harness.appendPages(1);
    ASSERT_TRUE(harness.commit(staleVersion, 12345, 67890));
    harness.finishSuccessfulCommit();

    Section reopened(harness.epub, 0, harness.renderer);
    EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
    EXPECT_FALSE(Storage.exists(harness.section.filePath.c_str()));
  }
}
TEST_F(SectionPersistenceTest, PositionLookupBatchesReadsAcrossALongChapter) {
  SectionHarness harness;
  harness.begin();
  harness.appendPages(1025);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  const size_t readsBefore = Storage.reads(reopened.filePath);
  const size_t seeksBefore = Storage.seeks(reopened.filePath);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(1024 * 17), 1024);
  // Five header reads plus ceil(1025/32) batches, and just three seeks.
  EXPECT_LE(Storage.reads(reopened.filePath) - readsBefore, 38U);
  EXPECT_LE(Storage.seeks(reopened.filePath) - seeksBefore, 3U);
}

TEST_F(SectionPersistenceTest, PositionLookupPreservesFirstAndLastDuplicateAcrossBatchBoundary) {
  SectionHarness harness;
  harness.begin();
  for (size_t i = 0; i < 66; ++i) {
    ASSERT_EQ(harness.section.build_->pageIndex.prepareAppend(), SectionPageIndex::PrepareResult::Ready);
    const uint32_t position = harness.section.onPageComplete(std::make_unique<Page>());
    const uint32_t offset = i < 31 ? 0 : (i <= 64 ? 100 : 200);
    harness.section.build_->pageIndex.appendPrepared({position, 0, 0, offset});
  }
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(0, true), 0);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(0), 30);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(100, true), 31);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(100), 64);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(150, true), 64);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(999), 65);
}

TEST_F(SectionPersistenceTest, PartialPositionLookupRejectsOffsetsBeyondCommittedPages) {
  SectionHarness harness;
  harness.begin();
  harness.appendPages(65);
  ASSERT_TRUE(harness.commit(kPartialVersion, 12345, 67890));
  harness.finishSuccessfulCommit();
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(1088), 64);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(1089), std::nullopt);
  EXPECT_EQ(reopened.getPageForVisibleTextOffset(1089, true), std::nullopt);
}

TEST_F(SectionPersistenceTest, PartialCacheResolvesSavedByteZeroButRejectsBeyondItsWatermark) {
  SectionHarness harness;
  createPriorPartialCache(harness);

  EXPECT_EQ(harness.section.getPageForVisibleTextOffset(0), 0);
  EXPECT_EQ(harness.section.getPageForVisibleTextOffset(18), std::nullopt);
}

}  // namespace

TEST_F(SectionPersistenceTest, SyncLookupsUseTheSelectedRenderModesCache) {
  const EpubRenderMode modes[] = {EpubRenderMode::CrossInkDefault, EpubRenderMode::Balanced, EpubRenderMode::Light};
  for (int i = 0; i < 3; ++i) {
    SectionHarness harness(modes[i]);
    harness.spec.renderMode = modes[i];
    harness.begin();
    harness.appendPages(i + 2);
    ASSERT_TRUE(harness.commit(kFullVersion));
    harness.finishSuccessfulCommit();
  }
  Epub epub{"/books/test.epub", "/cache"};
  GfxRenderer renderer;
  for (int i = 0; i < 3; ++i) {
    Section section(epub, 0, renderer, sectionCacheSuffixForRenderMode(modes[i]));
    EXPECT_EQ(section.getCachedPageCount(), i + 2);
    EXPECT_EQ(section.getPageForParagraphIndex((i + 1) * 3), i + 1);
  }
}

TEST_F(SectionPersistenceTest, RuledLayoutInvalidatesCompleteAndSuspendedSections) {
  for (const auto version : {kFullVersion, kPartialVersion}) {
    Storage.reset();
    SectionHarness harness;
    harness.spec.ruled = true;
    harness.begin();
    harness.appendPages(1);
    ASSERT_TRUE(harness.commit(version, version == kPartialVersion ? 100 : 0, 200));
    harness.finishSuccessfulCommit();
    {
      Section same(harness.epub, 0, harness.renderer);
      EXPECT_TRUE(same.loadSectionFile(harness.spec));
    }
    harness.spec.ruled = false;
    Section changed(harness.epub, 0, harness.renderer);
    EXPECT_FALSE(changed.loadSectionFile(harness.spec));
  }
}

TEST_F(SectionPersistenceTest, AutoFitLineSpacingDistinguishesCompleteAndSuspendedLayouts) {
  for (const auto version : {kFullVersion, kPartialVersion}) {
    for (const bool autoFit : {false, true}) {
      Storage.reset();
      SectionHarness harness;
      harness.spec.autoFitLineSpacing = autoFit;
      harness.begin();
      harness.appendPages(1);
      ASSERT_TRUE(harness.commit(version, version == kPartialVersion ? 100 : 0, 200));
      harness.finishSuccessfulCommit();

      Section reopened(harness.epub, 0, harness.renderer);
      auto changed = harness.spec;
      changed.autoFitLineSpacing = !autoFit;
      bool layoutMismatch = false;
      EXPECT_FALSE(reopened.loadSectionFile(changed, &layoutMismatch));
      EXPECT_TRUE(layoutMismatch);
      EXPECT_TRUE(reopened.loadSectionFile(harness.spec));
      EXPECT_EQ(reopened.pageCount, 1);
    }
  }
}

TEST_F(SectionPersistenceTest, ChangedPatternsInvalidateCompleteAndPartialSections) {
  for (const auto version : {kFullVersion, kPartialVersion}) {
    Storage.reset();
    testTocEntries.clear();
    testHyphenationIdentity = 41;
    SectionHarness harness;
    harness.begin();
    harness.appendPages(1);
    ASSERT_TRUE(harness.commit(version, version == kPartialVersion ? 100 : 0, 200));
    harness.finishSuccessfulCommit();
    testHyphenationIdentity = 42;
    Section reopened(harness.epub, 0, harness.renderer);
    EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
  }
}

TEST_F(SectionPersistenceTest, RejectsPreviousCompleteAndSuspendedLayoutVersions) {
  for (const bool partial : {false, true}) {
    Storage.reset();
    SectionHarness harness;
    harness.begin();
    harness.appendPages(1);
    ASSERT_TRUE(harness.commit(partial ? kPartialVersion : kFullVersion, partial ? 100 : 0, 200));
    harness.finishSuccessfulCommit();
    {
      Section current(harness.epub, 0, harness.renderer);
      ASSERT_TRUE(current.loadSectionFile(harness.spec));
      EXPECT_EQ(current.isPartial(), partial);
    }
    auto bytes = Storage.bytes(harness.section.filePath);
    ASSERT_GT(bytes.size(), sizeof(uint32_t));
    for (const auto version :
         {uint8_t{137}, uint8_t{0xA4}, uint8_t{136}, uint8_t{0xA3}, uint8_t{0xA2}, uint8_t{135}, uint8_t{0xA1},
          uint8_t{133}, uint8_t{0x86}, uint8_t{0xA0}, partial ? kPreCaseFixPartialVersion : kPreCaseFixFullVersion,
          partial ? kPreDashPunctuationPartialVersion : kPreDashPunctuationFullVersion}) {
      bytes[sizeof(uint32_t)] = version;
      Storage.put(harness.section.filePath, bytes);
      Section reopened(harness.epub, 0, harness.renderer);
      EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
    }
  }
}

TEST_F(SectionPersistenceTest, OldFocusReadingLayoutIdentityInvalidatesCompleteAndPartialSections) {
  for (const auto version : {kFullVersion, kPartialVersion}) {
    Storage.reset();
    SectionHarness harness;
    harness.spec.focusReadingEnabled = true;
    harness.begin();
    harness.appendPages(1);
    ASSERT_TRUE(harness.commit(version, version == kPartialVersion ? 100 : 0, 200));
    harness.finishSuccessfulCommit();
    {
      Section current(harness.epub, 0, harness.renderer);
      ASSERT_TRUE(current.loadSectionFile(harness.spec));
    }

    auto bytes = Storage.bytes(harness.section.filePath);
    constexpr size_t wordLayoutIdentityOffset =
        sizeof(uint32_t) + 2 * sizeof(uint8_t) + sizeof(int) + sizeof(float) + 3 * sizeof(bool) + 2 * sizeof(uint16_t);
    ASSERT_GE(bytes.size(), wordLayoutIdentityOffset + sizeof(testHyphenationIdentity));
    // The original 43% layout used only the hyphenation identity. The 44% branch added its own mask.
    for (const uint32_t oldFocusMask : {0u, 0x4652432Cu}) {
      const uint32_t oldIdentity = testHyphenationIdentity ^ oldFocusMask;
      memcpy(bytes.data() + wordLayoutIdentityOffset, &oldIdentity, sizeof(oldIdentity));
      Storage.put(harness.section.filePath, bytes);
      Section reopened(harness.epub, 0, harness.renderer);
      EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
    }
  }
}

TEST_F(SectionPersistenceTest, ProseAlignmentPolicyRejectsOldCompleteAndSuspendedOverrides) {
  for (const bool partial : {false, true}) {
    for (const auto align : {CssTextAlign::Justify, CssTextAlign::None}) {
      for (const bool embeddedStyle : {false, true}) {
        SCOPED_TRACE(::testing::Message() << partial << " " << static_cast<int>(align) << " " << embeddedStyle);
        Storage.reset();
        SectionHarness harness(EpubRenderMode::Light);
        harness.spec.renderMode = EpubRenderMode::Light;
        harness.spec.paragraphAlignment = static_cast<uint8_t>(align);
        harness.spec.embeddedStyle = embeddedStyle;
        harness.begin();
        harness.appendPages(1);
        if (partial)
          harness.section.suspendBuild();
        else
          ASSERT_TRUE(harness.section.finalizeBuild());
        {
          Section current(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
          ASSERT_TRUE(current.loadSectionFile(harness.spec));
          EXPECT_EQ(current.isPartial(), partial);
        }

        auto bytes = Storage.bytes(harness.section.filePath);
        constexpr size_t wordLayoutIdentityOffset = sizeof(uint32_t) + 2 * sizeof(uint8_t) + sizeof(int) +
                                                    sizeof(float) + 3 * sizeof(bool) + 2 * sizeof(uint16_t);
        ASSERT_GE(bytes.size(), wordLayoutIdentityOffset + sizeof(testHyphenationIdentity));
        // Keep the current justification stamp while removing the earlier prose override stamp.
        const uint32_t oldIdentity = testHyphenationIdentity ^ 0x4A535431u;
        memcpy(bytes.data() + wordLayoutIdentityOffset, &oldIdentity, sizeof(oldIdentity));
        Storage.put(harness.section.filePath, bytes);
        Section reopened(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
        EXPECT_EQ(reopened.loadSectionFile(harness.spec), !embeddedStyle || align == CssTextAlign::None);
      }
    }
  }
}

TEST_F(SectionPersistenceTest, ParagraphIndentationDistinguishesFullAndSuspendedLayoutWidths) {
  for (const bool partial : {false, true}) {
    Storage.reset();
    SectionHarness harness(EpubRenderMode::Light);
    harness.spec.paragraphIndentation = 4;
    harness.begin();
    harness.appendPages(1);
    if (partial)
      harness.section.suspendBuild();
    else
      ASSERT_TRUE(harness.section.finalizeBuild());
    {
      Section same(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
      ASSERT_TRUE(same.loadSectionFile(harness.spec));
      EXPECT_EQ(same.isPartial(), partial);
    }
    auto changed = harness.spec;
    changed.paragraphIndentation = 5;
    EXPECT_NE(readerRenderSpecSignature(changed), readerRenderSpecSignature(harness.spec));
    Section other(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
    EXPECT_FALSE(other.loadSectionFile(changed));
  }
}

TEST_F(SectionPersistenceTest, HardBreakSpacingOnlyInvalidatesLayoutsWithExtraParagraphSpacing) {
  for (const bool partial : {false, true}) {
    for (const bool extraSpacing : {false, true}) {
      SCOPED_TRACE(::testing::Message() << partial << " " << extraSpacing);
      Storage.reset();
      testHyphenationIdentity = 41;
      SectionHarness harness(EpubRenderMode::Light);
      harness.spec.renderMode = EpubRenderMode::Light;
      harness.spec.embeddedStyle = false;
      harness.spec.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
      harness.spec.extraParagraphSpacing = extraSpacing;
      harness.begin();
      harness.appendPages(1);
      if (partial)
        harness.section.suspendBuild();
      else
        ASSERT_TRUE(harness.section.finalizeBuild());
      {
        Section current(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
        ASSERT_TRUE(current.loadSectionFile(harness.spec));
        EXPECT_EQ(current.isPartial(), partial);
      }

      auto bytes = Storage.bytes(harness.section.filePath);
      constexpr size_t wordLayoutIdentityOffset = sizeof(uint32_t) + 2 * sizeof(uint8_t) + sizeof(int) + sizeof(float) +
                                                  3 * sizeof(bool) + 2 * sizeof(uint16_t);
      ASSERT_GE(bytes.size(), wordLayoutIdentityOffset + sizeof(testHyphenationIdentity));
      memcpy(bytes.data() + wordLayoutIdentityOffset, &testHyphenationIdentity, sizeof(testHyphenationIdentity));
      Storage.put(harness.section.filePath, bytes);
      Section reopened(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
      EXPECT_EQ(reopened.loadSectionFile(harness.spec), !extraSpacing);
    }
  }
}

TEST_F(SectionPersistenceTest, JustificationSpacingRejectsOnlyPotentiallyJustifiedOldPages) {
  for (const bool partial : {false, true}) {
    for (const bool embeddedStyle : {false, true}) {
      for (const auto alignment : {CssTextAlign::Left, CssTextAlign::Justify, CssTextAlign::None}) {
        Storage.reset();
        testHyphenationIdentity = 41;
        SectionHarness harness(EpubRenderMode::Light);
        harness.spec.renderMode = EpubRenderMode::Light;
        harness.spec.embeddedStyle = embeddedStyle;
        harness.spec.paragraphAlignment = static_cast<uint8_t>(alignment);
        harness.begin();
        harness.appendPages(1);
        if (partial)
          harness.section.suspendBuild();
        else
          ASSERT_TRUE(harness.section.finalizeBuild());
        Section current(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
        ASSERT_TRUE(current.loadSectionFile(harness.spec));

        auto bytes = Storage.bytes(harness.section.filePath);
        constexpr size_t offset = sizeof(uint32_t) + 2 * sizeof(uint8_t) + sizeof(int) + sizeof(float) +
                                  3 * sizeof(bool) + 2 * sizeof(uint16_t);
        // Simulate the layout identity from before the justification change.
        const uint32_t oldIdentity =
            testHyphenationIdentity ^ ((embeddedStyle && alignment != CssTextAlign::None) ? 0x50414C31u : 0u);
        ASSERT_GE(bytes.size(), offset + sizeof(oldIdentity));
        memcpy(bytes.data() + offset, &oldIdentity, sizeof(oldIdentity));
        Storage.put(harness.section.filePath, bytes);
        Section reopened(harness.epub, 0, harness.renderer, sectionCacheSuffixForRenderMode(EpubRenderMode::Light));
        EXPECT_EQ(reopened.loadSectionFile(harness.spec), !embeddedStyle && alignment == CssTextAlign::Left);
      }
    }
  }
}

TEST_F(SectionPersistenceTest, PatternChangesDoNotInvalidateDisabledHyphenation) {
  SectionHarness harness;
  harness.spec.hyphenationEnabled = false;
  harness.begin();
  harness.appendPages(1);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  testHyphenationIdentity = 99;
  Section reopened(harness.epub, 0, harness.renderer);
  EXPECT_TRUE(reopened.loadSectionFile(harness.spec));
}

TEST_F(SectionPersistenceTest, CharacterSpacingInvalidatesCompleteAndPartialSections) {
  for (const auto version : {kFullVersion, kPartialVersion}) {
    Storage.reset();
    testTocEntries.clear();
    SectionHarness harness;
    harness.spec.characterSpacing = -5;
    harness.begin();
    harness.appendPages(1);
    ASSERT_TRUE(harness.commit(version, version == kPartialVersion ? 100 : 0, 200));
    harness.finishSuccessfulCommit();
    Section reopened(harness.epub, 0, harness.renderer);
    EXPECT_TRUE(reopened.loadSectionFile(harness.spec));
    harness.spec.characterSpacing = 5;
    EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
  }
}

TEST_F(SectionPersistenceTest, ParagraphPositionMatchesLegacyWalkAcrossChunks) {
  SectionHarness harness;
  harness.begin();
  // A long paragraph crosses both 64-entry chunk boundaries.
  for (uint16_t i = 0; i < 150; ++i) {
    ASSERT_EQ(harness.section.build_->pageIndex.prepareAppend(), SectionPageIndex::PrepareResult::Ready);
    const auto offset = harness.section.onPageComplete(std::make_unique<Page>());
    harness.section.build_->pageIndex.appendPrepared({offset,
                                                      static_cast<uint16_t>(i < 2     ? 1
                                                                            : i < 140 ? 7
                                                                                      : 9),
                                                      0, i});
  }
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  const auto before = Storage.reads(reopened.filePath);
  const auto position = reopened.getParagraphPositionForPage(90);
  ASSERT_TRUE(position);
  EXPECT_EQ(position->index, 7);
  EXPECT_EQ(position->offset, 88);
  EXPECT_EQ(position->span, 138);
  EXPECT_LE(Storage.reads(reopened.filePath) - before, 6u);
  for (uint16_t page : {0, 1, 2, 63, 64, 90, 127, 128, 139, 140, 149}) {
    const auto index = reopened.getParagraphIndexForPage(page);
    ASSERT_TRUE(index);
    uint16_t start = page, end = page + 1;
    while (start > 0 && reopened.getParagraphIndexForPage(start - 1) == index) --start;
    while (end < reopened.pageCount && reopened.getParagraphIndexForPage(end) == index) ++end;
    const auto actual = reopened.getParagraphPositionForPage(page);
    ASSERT_TRUE(actual);
    EXPECT_EQ(actual->index, *index);
    EXPECT_EQ(actual->offset, page - start);
    EXPECT_EQ(actual->span, end - start);
  }
  EXPECT_FALSE(reopened.getParagraphPositionForPage(150));
}

TEST_F(SectionPersistenceTest, ParagraphPositionUsesLivePrefixAndRejectsInvalidDiskTable) {
  SectionHarness harness;
  harness.begin();
  const size_t headerSize = harness.section.file.position();
  harness.appendPages(5);
  ASSERT_TRUE(harness.commit(kPartialVersion, 100, 200));
  harness.finishSuccessfulCommit();
  Section reopened(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
  auto replay = makeUniqueNoThrow<Section::BuildContext>();
  for (uint16_t i = 0; i < 3; ++i) {
    ASSERT_EQ(replay->pageIndex.prepareAppend(), SectionPageIndex::PrepareResult::Ready);
    replay->pageIndex.appendPrepared({100u + i, 9, 0, 0});
  }
  reopened.build_ = std::move(replay);
  // Disk page 3 is also paragraph 9, but page 4 is paragraph 12.
  const auto position = reopened.getParagraphPositionForPage(1);
  ASSERT_TRUE(position);
  EXPECT_EQ(position->index, 9);
  EXPECT_EQ(position->offset, 1);
  EXPECT_EQ(position->span, 4);
  const auto diskPosition = reopened.getParagraphPositionForPage(3);
  ASSERT_TRUE(diskPosition);
  EXPECT_EQ(diskPosition->offset, 3);
  EXPECT_EQ(diskPosition->span, 4);
  reopened.build_.reset();
  auto bytes = Storage.bytes(reopened.filePath);
  const uint32_t invalid = UINT32_MAX;
  memcpy(bytes.data() + headerSize - 3 * sizeof(uint32_t), &invalid, sizeof(invalid));
  Storage.put(reopened.filePath, bytes);
  EXPECT_FALSE(reopened.getParagraphPositionForPage(1));
}

TEST_F(SectionPersistenceTest, PublisherFaceStateSurvivesCompleteAndPartialCommits) {
  for (const uint8_t version : {kFullVersion, kPartialVersion}) {
    Storage.reset();
    testTocEntries.clear();
    SectionHarness harness;
    harness.spec.publisherFonts = PublisherFonts::Accents;
    harness.begin();
    harness.renderer.publisherUsage = 1;
    harness.renderer.publisherSignature = 1111;
    harness.appendPages(1);
    const auto firstPageSignature = harness.section.layoutSignature();
    harness.renderer.publisherUsage = 3;
    harness.renderer.publisherSignature = 1234;
    harness.appendPages(1);
    EXPECT_NE(harness.section.layoutSignature(), firstPageSignature);
    // Closing the font provider before a suspended commit cannot erase page requirements.
    harness.renderer.publisherUsage = 0;
    harness.renderer.publisherSignature = 0;
    ASSERT_TRUE(harness.commit(version, 10, 100));
    harness.finishSuccessfulCommit();
    harness.renderer.publisherSignature = 1234;
    Section reopened(harness.epub, 0, harness.renderer);
    ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
    EXPECT_EQ(harness.renderer.restoredPublisherUsage, 3u);
    EXPECT_EQ(reopened.layoutSignature(), harness.section.layoutSignature());
    EXPECT_NE(reopened.layoutSignature(), readerRenderSpecSignature(harness.spec));
    EXPECT_EQ(reopened.isPartial(), version == kPartialVersion);
    harness.renderer.publisherSignature = 5678;
    EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
  }
}

TEST_F(SectionPersistenceTest, ContentsSelectsLatestSubchapterAcrossAnchorBatches) {
  SectionHarness h;
  std::vector<std::pair<std::string, uint16_t>> anchors;
  for (int i = 0; i < 70; ++i) {
    BookMetadataCache::TocEntry entry{};
    entry.spineIndex = 0;
    entry.anchor = "chapter" + std::to_string(i);
    anchors.emplace_back(entry.anchor, i);
    testTocEntries.push_back(entry);
  }
  h.begin(anchors);
  EXPECT_EQ(h.section.getTocIndexForPage(65), 65);
  h.appendPages(70);
  ASSERT_TRUE(h.commit(kFullVersion));
  h.finishSuccessfulCommit();
  EXPECT_EQ(h.section.getTocIndexForPage(65), 65);
  EXPECT_EQ(h.section.getTocIndexForPage(0), 0);
  EXPECT_EQ(h.section.getTocIndexForPage(100), 69);
}

TEST_F(SectionPersistenceTest, ReferenceCoordinatesSurviveCompletePartialAndLiveReplay) {
  for (const uint8_t version : {kFullVersion, kPartialVersion}) {
    Storage.reset();
    SectionHarness harness;
    harness.begin();
    harness.appendPages(65);
    harness.section.build_->parser->referenceTextOffset = 1000;
    uint32_t textLength = 0;
    EXPECT_EQ(harness.section.getReferenceTextOffsetForPage(64, textLength), 64U * 13U);
    EXPECT_EQ(textLength, 0U);
    ASSERT_TRUE(harness.commit(version, 100, 200));
    harness.finishSuccessfulCommit();
    Section reopened(harness.epub, 0, harness.renderer);
    ASSERT_TRUE(reopened.loadSectionFile(harness.spec));
    EXPECT_EQ(reopened.getReferenceTextOffsetForPage(64, textLength), 64U * 13U);
    EXPECT_EQ(textLength, version == kFullVersion ? 1000U : 0U);
    EXPECT_FALSE(reopened.getReferenceTextOffsetForPage(65, textLength));
    EXPECT_EQ(reopened.getVisibleTextOffsetForPage(64), 64U * 17U);
  }
}

TEST_F(SectionPersistenceTest, PreviousReferenceLessCachesAreRejected) {
  for (const uint8_t version : {uint8_t{98}, uint8_t{0xD3}}) {
    Storage.reset();
    SectionHarness harness;
    harness.begin();
    harness.appendPages(2);
    ASSERT_TRUE(harness.commit(version));
    harness.finishSuccessfulCommit();
    Section reopened(harness.epub, 0, harness.renderer);
    EXPECT_FALSE(reopened.loadSectionFile(harness.spec));
  }
}

TEST_F(SectionPersistenceTest, DegradedCompleteSectionRetainsPagesAndClaimsOnlyAfterHeapImproves) {
  SectionHarness harness;
  harness.begin({{"kept", 0}});
  harness.appendPages(2);
  auto& build = *harness.section.build_;
  build.shapingFailures.record(0x1235, 1, 40000, 20000);
  build.shapingFailures.record(0x789b, 1, 39999, 19999);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();

  ESP.freeHeap = 40000;
  ESP.largest = 20000;
  Section reopen(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopen.loadSectionFile(harness.spec));
  EXPECT_TRUE(reopen.cachedShapingFailures_.degraded);
  EXPECT_EQ(reopen.cachedShapingFailures_.faces[0].key, 0x1235u);
  EXPECT_EQ(reopen.cachedShapingFailures_.faces[1].scripts, 2u);
  EXPECT_FALSE(reopen.claimShapingRecovery(harness.spec));
  ESP.freeHeap += 17000;
  EXPECT_TRUE(reopen.claimShapingRecovery(harness.spec));
  EXPECT_FALSE(reopen.claimShapingRecovery(harness.spec));

  Section reopenedAfterAttempt(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopenedAfterAttempt.loadSectionFile(harness.spec));
  EXPECT_FALSE(reopenedAfterAttempt.claimShapingRecovery(harness.spec));
  EXPECT_NE(reopenedAfterAttempt.loadPage(1), nullptr);
  EXPECT_EQ(reopenedAfterAttempt.getVisibleTextOffsetForPage(1), 17u);
}

TEST_F(SectionPersistenceTest, SuspendedLayoutKeepsShapingStampSeparateFromWatermark) {
  SectionHarness harness;
  harness.begin({{"before", 0}});
  harness.appendPages(1);
  harness.section.build_->shapingFailures.record(0x3275, 2, 37000, 17000);
  harness.section.reflowBreakParagraph_ = 45;
  ASSERT_TRUE(harness.commit(kPartialVersion, 1234, 5678));
  harness.finishSuccessfulCommit();
  Section reopen(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(reopen.loadSectionFile(harness.spec));
  EXPECT_TRUE(reopen.isPartial());
  EXPECT_EQ(reopen.partialBytesConsumed_, 1234u);
  EXPECT_EQ(reopen.partialTotalBytes_, 5678u);
  EXPECT_EQ(reopen.reflowBreak(), 45);
  EXPECT_EQ(reopen.cachedShapingFailures_.faces[0].scripts, 4u);
  EXPECT_EQ(reopen.cachedShapingReadiness_.free, 37000u);
  const std::string path = "/cache/content/0/0.html";
  storeText(path, "<html><body>extension</body></html>");
  configureParserForOnePage(path);
  SectionBuildOptions options{};
  options.reflowBreakParagraph = 70;
  ASSERT_TRUE(reopen.startBuild(harness.spec, options));
  EXPECT_EQ(reopen.build_->parser->reflowBreak(), 45);
  reopen.abandonBuild();
}

TEST_F(SectionPersistenceTest, TransientSourceRetriesAtSameHeapOnlyAfterSuccessfulWitness) {
  SectionHarness harness;
  harness.begin({});
  harness.appendPages(1);
  harness.section.build_->shapingFailures.record(0x1235, 1, 40000, 20000, true);
  ASSERT_TRUE(harness.commit(kFullVersion));
  harness.finishSuccessfulCommit();
  ESP.freeHeap = 40000;
  ESP.largest = 20000;

  Section section(harness.epub, 0, harness.renderer);
  ASSERT_TRUE(section.loadSectionFile(harness.spec));
  testShapingProbeReady = false;
  EXPECT_FALSE(section.claimShapingRecovery(harness.spec));
  EXPECT_TRUE(section.cachedShapingFailures_.sourceUnavailable);
  EXPECT_NE(section.loadPage(0), nullptr);

  testShapingProbeReady = true;
  EXPECT_TRUE(section.claimShapingRecovery(harness.spec));
  EXPECT_FALSE(section.cachedShapingFailures_.sourceUnavailable);
  EXPECT_FALSE(section.claimShapingRecovery(harness.spec));
  EXPECT_NE(section.loadPage(0), nullptr);
}
