#include <Arduino.h>
#include <CssParser.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <limits>

struct CssArenaBackingTest : testing::Test {
  void SetUp() override {
    fakeheap::reset();
    Storage.reset();
  }
  void TearDown() override {
    EXPECT_TRUE(fakeheap::live.empty());
    Storage.reset();
  }
  void createCache() {
    const std::string text =
        "p { text-align: center; margin-top: 12px; font-size: 150%; } .em { font-weight: bold; } div p { font-style: "
        "italic; } "
        ".plain { list-style-type: none; visibility:hidden; background-color:black; }";
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
    CssParser css("book");
    ASSERT_TRUE(css.loadFromStream(file));
    file.close();
    ASSERT_TRUE(css.saveToCache());
  }
  void checkStyle(CssParser& css) {
    EXPECT_FALSE(css.empty());
    EXPECT_EQ(css.ruleCount(), 3u);
    const auto style = css.resolveStyle("p", "em", {{0, "div", ""}});
    EXPECT_TRUE(style.hasFontWeight());
    EXPECT_TRUE(style.hasFontStyle());
    EXPECT_TRUE(style.hasTextAlign());
    EXPECT_TRUE(style.hasMarginTop());
    EXPECT_EQ(style.marginTop.value(), 12);
    ASSERT_TRUE(style.hasFontSize());
    EXPECT_EQ(style.fontSize.value(), 150);
    EXPECT_EQ(style.fontSize.unit, CssUnit::Percent);
    EXPECT_EQ(style.fontWeight, CssFontWeight::Bold);
    EXPECT_EQ(style.fontStyle, CssFontStyle::Italic);
    EXPECT_EQ(style.textAlign, CssTextAlign::Center);
    const auto listStyle = css.resolveStyle("ol", "plain");
    EXPECT_TRUE(listStyle.defined.visibility && listStyle.visibilityHidden);
    EXPECT_TRUE(listStyle.hasBackgroundBlack() && listStyle.backgroundBlack);
    EXPECT_TRUE(listStyle.hasListStyleType());
    EXPECT_EQ(listStyle.listStyleType, CssListStyleType::None);
  }
};
TEST_F(CssArenaBackingTest, IdenticalStylesForDefaultExternalAndDiskFallback) {
  for (int mode = 0; mode < 3; ++mode) {
    fakeheap::reset(mode != 0);
    createCache();
    CssParser css("book");
    if (mode == 2) fakeheap::external.fail = 1;
    ASSERT_TRUE(css.loadFromCache());
    checkStyle(css);
    if (mode == 2)
      EXPECT_TRUE(fakeheap::live.empty());
    else {
      ASSERT_EQ(fakeheap::live.size(), 1u);
      EXPECT_EQ(fakeheap::live.begin()->second.external, mode == 1);
    }
    css.clear();
    EXPECT_TRUE(css.empty());
    EXPECT_EQ(css.ruleCount(), 0u);
  }
}

TEST_F(CssArenaBackingTest, IncrementalLargeTableUsesExactDiskRulesOnlyWithoutPsram) {
  for (bool hasPsram : {false, true}) {
    fakeheap::reset(hasPsram);
    std::string text;
    for (unsigned i = 0; i < 345; ++i) {
      text += ".rule" + std::to_string(i) + "{text-align:center;font-weight:bold;}";
    }
    text += "div .rule344 { font-style: italic; }";
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
    CssParser writer("book");
    ASSERT_TRUE(writer.loadFromStream(file));
    ASSERT_TRUE(file.close());
    ASSERT_TRUE(writer.saveToCache());
    writer.clear();

    CssParser css("book");
    fakeheap::internal.free = fakeheap::internal.largest = 180 * 1024;
    ASSERT_TRUE(css.loadFromCache(CssParser::CacheLoadMode::PrioritizeLayoutHeap));
    EXPECT_EQ(css.ruleCount(), 345u);
    const auto style = css.resolveStyle("p", "rule344", {{0, "div", ""}});
    EXPECT_EQ(style.textAlign, CssTextAlign::Center);
    EXPECT_EQ(style.fontWeight, CssFontWeight::Bold);
    EXPECT_EQ(style.fontStyle, CssFontStyle::Italic);
    EXPECT_FALSE(css.hasCacheLookupFailure());
    if (hasPsram) {
      ASSERT_EQ(fakeheap::live.size(), 1u);
      EXPECT_TRUE(fakeheap::live.begin()->second.external);
    } else {
      EXPECT_TRUE(fakeheap::live.empty());
    }
    css.clear();
  }
}

TEST_F(CssArenaBackingTest, IncrementalSmallTableStillHydrates) {
  fakeheap::reset(false);

  createCache();
  CssParser css("book");
  fakeheap::internal.free = fakeheap::internal.largest = 128 * 1024;
  ASSERT_TRUE(css.loadFromCache(CssParser::CacheLoadMode::PrioritizeLayoutHeap));
  ASSERT_EQ(fakeheap::live.size(), 1u);
  checkStyle(css);
}

TEST_F(CssArenaBackingTest, LowHeapDiskCompilationRetainsLateRulesAndExactCascade) {
  fakeheap::reset(false);

  auto load = [](CssParser& css, const std::string& text) {
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    if (!Storage.openFileForRead("test", "input.css", file)) return false;
    const bool ok = css.loadFromStream(file);
    return file.close() && ok;
  };
  CssParser writer("book");
  writer.allowDiskCompilation();
  std::string css =
      ".Repeat { text-align:center; font-weight:bold; color:black; }"
      "div .repeat { font-style:italic; }";
  for (unsigned i = 0; i < 345; ++i) css += ".style" + std::to_string(i) + "{margin-left:2px;}";
  ASSERT_TRUE(load(writer, css));
  fakeheap::internal.free = 60 * 1024;
  fakeheap::internal.largest = 16 * 1024;
  css = ".early { display:none; } .REPEAT { text-align:right; font-size:150%; }";
  for (unsigned i = 345; i < 720; ++i) css += ".style" + std::to_string(i) + "{margin-left:3px;}";
  // Merging the first selector again after hundreds of later rules must not
  // disturb neighboring records or earlier surviving properties.
  css += ".repeat { margin-top:7px; font-variant:small-caps; }";
  ASSERT_TRUE(load(writer, css));
  EXPECT_TRUE(Storage.exists("book/css_rules.stage"));
  EXPECT_EQ(writer.ruleCount(), 722u);
  ASSERT_TRUE(writer.saveToCache());
  writer.clear();
  EXPECT_FALSE(Storage.exists("book/css_rules.stage"));

  CssParser reader("book");
  ASSERT_EQ(reader.inspectCache(), CssParser::CacheStatus::Complete);
  ASSERT_TRUE(reader.loadFromCache());
  EXPECT_EQ(reader.ruleCount(), 722u);
  const auto merged = reader.resolveStyle("p", "repeat", {{0, "div", "", ""}});
  EXPECT_EQ(merged.textAlign, CssTextAlign::Right);
  EXPECT_EQ(merged.fontWeight, CssFontWeight::Bold);
  EXPECT_EQ(merged.fontStyle, CssFontStyle::Italic);
  EXPECT_EQ(merged.fontSize.value(), 150);
  EXPECT_EQ(merged.marginTop.value(), 7);
  EXPECT_EQ(merged.fontVariantCaps, CssFontVariantCaps::SmallCaps);
  EXPECT_EQ(reader.resolveStyle("p", "early").display, CssDisplay::None);
  EXPECT_EQ(reader.resolveStyle("p", "style344").marginLeft.value(), 2);
  EXPECT_EQ(reader.resolveStyle("p", "style719").marginLeft.value(), 3);
  EXPECT_FALSE(reader.hasCacheLookupFailure());
}

TEST_F(CssArenaBackingTest, NextStylesheetPreflightCanSpillAlreadyParsedRules) {
  fakeheap::reset(false);
  auto load = [](CssParser& css, const std::string& text) {
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    if (!Storage.openFileForRead("test", "input.css", file)) return false;
    const bool ok = css.loadFromStream(file);
    return file.close() && ok;
  };
  CssParser writer("book");
  writer.allowDiskCompilation();
  EXPECT_FALSE(writer.spillParsedRulesForHeap());  // No map to reclaim.
  ASSERT_TRUE(load(writer, "p { text-align:center; font-weight:bold; }"));
  fakeheap::internal.free = 40 * 1024;  // Not enough for temporary stage index + existing reserve.
  fakeheap::internal.largest = 16 * 1024;
  EXPECT_FALSE(writer.spillParsedRulesForHeap());
  EXPECT_EQ(writer.ruleCount(), 1u);
  EXPECT_FALSE(Storage.exists("book/css_rules.stage"));
  fakeheap::internal.free = 60 * 1024;  // Next stylesheet preflight is below its 64 KiB floor.
  ASSERT_TRUE(writer.spillParsedRulesForHeap());
  EXPECT_FALSE(writer.spillParsedRulesForHeap());  // Never allocate another stage.
  EXPECT_EQ(writer.ruleCount(), 1u);
  ASSERT_TRUE(load(writer, "P { text-align:right; } .later { display:none; }"));
  ASSERT_TRUE(writer.saveToCache());
  writer.clear();

  CssParser reader("book");
  ASSERT_TRUE(reader.loadFromCache());
  const auto style = reader.resolveStyle("p", "");
  EXPECT_EQ(style.textAlign, CssTextAlign::Right);
  EXPECT_EQ(style.fontWeight, CssFontWeight::Bold);
  EXPECT_EQ(reader.resolveStyle("p", "later").display, CssDisplay::None);
}

TEST_F(CssArenaBackingTest, DamagedDiskStageNeverReplacesPublishedCss) {
  fakeheap::reset(false);

  createCache();
  const auto originalCache = Storage.bytes("book/css_rules.cache");
  {
    auto load = [](CssParser& css, const std::string& text) {
      Storage.put("input.css", {text.begin(), text.end()});
      FsFile file;
      if (!Storage.openFileForRead("test", "input.css", file)) return false;
      const bool ok = css.loadFromStream(file);
      return file.close() && ok;
    };
    CssParser writer("book");
    writer.allowDiskCompilation();
    ASSERT_TRUE(load(writer, ".foo {display:none;}"));
    fakeheap::internal.free = 60 * 1024;
    fakeheap::internal.largest = 16 * 1024;
    ASSERT_TRUE(load(writer, ".bar {font-weight:bold;}"));
    ASSERT_TRUE(Storage.exists("book/css_rules.stage"));
    // Fail the overwrite of the earlier selector in the staged file.
    Storage.failWritesAt("book/css_rules.stage", 7);
    EXPECT_FALSE(load(writer, ".foo {margin-top:2px;}"));
    EXPECT_FALSE(writer.saveToCache(false));
    EXPECT_EQ(Storage.bytes("book/css_rules.cache"), originalCache);
  }
  EXPECT_FALSE(Storage.exists("book/css_rules.stage"));
  EXPECT_EQ(Storage.bytes("book/css_rules.cache"), originalCache);
}

TEST_F(CssArenaBackingTest, LowHeapDemotionKeepsHydratedCssStylesExact) {
  fakeheap::reset(false);
  createCache();
  CssParser css("book");
  fakeheap::internal.free = 128 * 1024;
  fakeheap::internal.largest = 128 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  ASSERT_EQ(fakeheap::live.size(), 1u);
  const size_t hydratedArenaBytes = fakeheap::live.begin()->second.bytes;
  checkStyle(css);

  // Model the text-layout guard crossing after the CSS arena was materialized.
  fakeheap::internal.free = 43 * 1024;
  fakeheap::internal.largest = 32 * 1024;
  const size_t freeBeforeDemotion = fakeheap::internal.free;
  ASSERT_TRUE(css.demoteHydratedRulesForLowMemory());
  EXPECT_EQ(fakeheap::internal.free, freeBeforeDemotion + hydratedArenaBytes);
  EXPECT_GE(ESP.getFreeHeap(), 44U * 1024U);
  EXPECT_TRUE(fakeheap::live.empty());
  EXPECT_FALSE(css.hasCacheLookupFailure());
  checkStyle(css);
}

TEST_F(CssArenaBackingTest, FailedDemotionReadKeepsHydratedCssAndCanRetry) {
  fakeheap::reset(false);
  createCache();
  CssParser css("book");
  fakeheap::internal.free = 128 * 1024;
  fakeheap::internal.largest = 128 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  ASSERT_FALSE(fakeheap::live.empty());
  const size_t allocationsBeforeDemotion = fakeheap::live.size();

  fakeheap::internal.free = 43 * 1024;
  fakeheap::internal.largest = 32 * 1024;
  Storage.data("book/css_rules.cache").readFailAt = 8;  // Fail the bulk selector-index read.
  EXPECT_FALSE(css.demoteHydratedRulesForLowMemory());
  EXPECT_EQ(fakeheap::live.size(), allocationsBeforeDemotion);
  EXPECT_FALSE(css.hasCacheLookupFailure());
  checkStyle(css);

  Storage.data("book/css_rules.cache").readFailAt = std::numeric_limits<size_t>::max();
  ASSERT_TRUE(css.demoteHydratedRulesForLowMemory());
  EXPECT_FALSE(css.hasCacheLookupFailure());
  checkStyle(css);
}

TEST_F(CssArenaBackingTest, CorruptIndexPresentAtHydrationCannotDemoteStyles) {
  fakeheap::reset(false);
  createCache();
  // Keep the cache header and rule count intact, but change one serialized
  // selector offset. Hydration reads the rule records themselves, so only the
  // record-derived CRC can catch this before switching to disk lookup.
  Storage.data("book/css_rules.cache").bytes[8 + sizeof(uint32_t)] ^= 1;

  CssParser css("book");
  fakeheap::internal.free = 128 * 1024;
  fakeheap::internal.largest = 128 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  ASSERT_EQ(fakeheap::live.size(), 1u);
  fakeheap::internal.free = 43 * 1024;
  fakeheap::internal.largest = 32 * 1024;

  EXPECT_FALSE(css.demoteHydratedRulesForLowMemory());
  ASSERT_EQ(fakeheap::live.size(), 1u);
  EXPECT_FALSE(css.hasCacheLookupFailure());
  checkStyle(css);
  css.clear();
}

TEST_F(CssArenaBackingTest, ValidEmptyStylesheetCacheLoadsAsNoCss) {
  CssParser writer("empty-book");
  ASSERT_TRUE(writer.saveToCache());
  CssParser css("empty-book");
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_TRUE(css.empty());
  EXPECT_EQ(css.ruleCount(), 0u);
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Complete);
}

TEST_F(CssArenaBackingTest, FailedHydrationClearsPartialRulesAndKeepsCacheForRetry) {
  const std::string text = ".good { display: none; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile source;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", source));
  CssParser writer("book");
  ASSERT_TRUE(writer.loadFromStream(source));
  source.close();
  ASSERT_TRUE(writer.saveToCache());
  writer.clear();

  const auto original = Storage.data("book/css_rules.cache").bytes;
  // The simple-rule payload starts after the 8-byte header and one 8-byte
  // selector-index entry. Stop partway through its selector text to exercise
  // rollback after cache hydration has begun.
  Storage.data("book/css_rules.cache").readFailAt = 8 + sizeof(uint32_t) * 2 + 3;
  CssParser css("book");
  EXPECT_FALSE(css.loadFromCache());
  EXPECT_TRUE(css.empty());
  EXPECT_EQ(css.ruleCount(), 0u);
  EXPECT_EQ(Storage.data("book/css_rules.cache").bytes, original);
  EXPECT_TRUE(fakeheap::live.empty());

  Storage.data("book/css_rules.cache").readFailAt = std::numeric_limits<size_t>::max();
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_EQ(css.resolveStyle("div", "good").display, CssDisplay::None);
}

TEST_F(CssArenaBackingTest, DiskRuleReadFailureIsReportedAndCanBeRetried) {
  fakeheap::reset(false);
  createCache();
  const auto originalCache = Storage.data("book/css_rules.cache").bytes;
  fakeheap::internal.free = 40 * 1024;  // Force the bounded SD-index fallback on a C3-like heap.

  CssParser css("book");
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_FALSE(css.hasCacheLookupFailure());

  Storage.data("book/css_rules.cache").readFailAt = 0;
  const auto failedStyle = css.resolveStyle("ol", "plain");
  EXPECT_FALSE(failedStyle.hasListStyleType());
  EXPECT_TRUE(css.hasCacheLookupFailure());

  Storage.data("book/css_rules.cache").readFailAt = std::numeric_limits<size_t>::max();
  css.clear();
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_FALSE(css.hasCacheLookupFailure());
  const auto recoveredStyle = css.resolveStyle("ol", "plain");
  EXPECT_TRUE(recoveredStyle.hasListStyleType());
  EXPECT_EQ(recoveredStyle.listStyleType, CssListStyleType::None);

  css.clear();
  ASSERT_TRUE(css.loadFromCache());  // Start with an empty disk memo for the open-failure case.
  ASSERT_TRUE(Storage.remove("book/css_rules.cache"));
  EXPECT_FALSE(css.resolveStyle("ol", "plain").hasListStyleType());
  EXPECT_TRUE(css.hasCacheLookupFailure());

  Storage.put("book/css_rules.cache", originalCache);
  css.clear();
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_EQ(css.resolveStyle("ol", "plain").listStyleType, CssListStyleType::None);
}

TEST_F(CssArenaBackingTest, CachedDescendantSpecificityAndSourceOrderStayStable) {
  const std::string text = "section p { margin-top: 10px; } section.chapter p { margin-top: 20px; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile source;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", source));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(source));
  source.close();
  const auto ancestors = std::vector<CssAncestorEntry>{{0, "section", "chapter"}};
  auto style = css.resolveStyle("p", "", ancestors);
  ASSERT_TRUE(style.hasMarginTop());
  EXPECT_EQ(style.marginTop.value(), 20);
  ASSERT_TRUE(css.saveToCache());

  css.clear();
  ASSERT_TRUE(css.loadFromCache());
  style = css.resolveStyle("p", "", ancestors);
  ASSERT_TRUE(style.hasMarginTop());
  EXPECT_EQ(style.marginTop.value(), 20);
}
TEST_F(CssArenaBackingTest, PreservesViewportUnitsAndExplicitAutomaticDimensionsThroughCache) {
  const std::string text =
      "img { height: 20px; width: 100%; } .chapter img { height: 90vh; width: auto; } "
      ".cover img { height: auto; width: 50vw; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile source;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", source));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(source));
  source.close();
  ASSERT_TRUE(css.saveToCache());
  css.clear();
  ASSERT_TRUE(css.loadFromCache());

  const auto chapter = css.resolveStyle("img", "", {{0, "section", "chapter"}});
  ASSERT_TRUE(chapter.hasImageHeight());
  EXPECT_FLOAT_EQ(chapter.imageHeight.toImagePixels(16, 800, 480, 800), 720);
  EXPECT_FALSE(chapter.hasImageWidth());

  auto cover = css.resolveStyle("img", "", {{0, "section", "cover"}});
  ASSERT_TRUE(cover.hasImageWidth());
  EXPECT_FLOAT_EQ(cover.imageWidth.toImagePixels(16, 400, 480, 800), 240);
  EXPECT_FALSE(cover.hasImageHeight());

  cover.applyOver(CssParser::parseInlineStyle("width: AUTO; height: 25px"));
  EXPECT_FALSE(cover.hasImageWidth());
  ASSERT_TRUE(cover.hasImageHeight());
  EXPECT_FLOAT_EQ(cover.imageHeight.toImagePixels(16, 800, 480, 800), 25);
}

TEST_F(CssArenaBackingTest, ExternalHydrationPreservesInternalAndExternalReserves) {
  createCache();
  for (bool internalPressure : {false, true}) {
    fakeheap::reset();
    CssParser css("book");
    if (internalPressure)
      fakeheap::internal.free = 79 * 1024;
    else
      fakeheap::external.free = 128 * 1024;
    ASSERT_TRUE(css.loadFromCache());
    checkStyle(css);
    EXPECT_TRUE(fakeheap::live.empty());
  }
}

TEST_F(CssArenaBackingTest, LargerSourceAllowanceRequiresPsram) {
  EXPECT_EQ(CssParser::maxSourceBytes(), 512u * 1024u);
  fakeheap::reset(false);
  EXPECT_EQ(CssParser::maxSourceBytes(), 128u * 1024u);
}

TEST_F(CssArenaBackingTest, LargeStreamPreservesHiddenRulesThroughCache) {
  // Publisher comments can make a stylesheet exceed the old 128 KiB limit
  // without needing a large rule map. The parser must reach the hidden rule.
  const std::string text = "/*" + std::string(191327, ' ') + "*/\n.modal { display: none; }";
  ASSERT_LT(text.size(), CssParser::maxSourceBytes());
  Storage.put("large.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "large.css", file));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(file));
  file.close();
  EXPECT_EQ(css.resolveStyle("div", "modal").display, CssDisplay::None);
  ASSERT_TRUE(css.saveToCache());
  css.clear();
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_EQ(css.resolveStyle("div", "modal").display, CssDisplay::None);
}

TEST_F(CssArenaBackingTest, PreviousCacheVersionIsInvalidated) {
  CssParser css("book");
  ASSERT_TRUE(css.saveToCache());
  FsFile file;
  // Obtain a valid empty cache, then mark it as the prior cache revision.
  ASSERT_TRUE(Storage.openFileForRead("test", "book/css_rules.cache", file));
  std::vector<uint8_t> bytes(file.size());
  ASSERT_EQ(file.read(bytes.data(), bytes.size()), static_cast<int>(bytes.size()));
  file.close();
  bytes[4] = CssParser::CSS_CACHE_VERSION - 1;
  Storage.put("book/css_rules.cache", bytes);
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Invalid);
}

TEST_F(CssArenaBackingTest, TransientCacheInspectionFailuresAreNotClassifiedAsInvalid) {
  createCache();
  const auto original = Storage.data("book/css_rules.cache").bytes;
  auto& cachedFile = Storage.data("book/css_rules.cache");

  cachedFile.openFail = true;
  CssParser css("book");
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::ReadError);
  EXPECT_EQ(cachedFile.bytes, original);

  cachedFile.openFail = false;
  cachedFile.readFailAt = 0;
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::ReadError);
  EXPECT_EQ(cachedFile.bytes, original);

  cachedFile.readFailAt = std::numeric_limits<size_t>::max();
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Complete);
}

TEST_F(CssArenaBackingTest, PsramParsingMergesSelectorsAndReleasesAllSlabs) {
  const std::string text = ".modal { display: none; } .MODAL { font-weight: bold; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(file));
  file.close();
  EXPECT_EQ(css.ruleCount(), 1u);
  EXPECT_EQ(css.resolveStyle("div", "modal").display, CssDisplay::None);
  EXPECT_EQ(css.resolveStyle("div", "modal").fontWeight, CssFontWeight::Bold);
  ASSERT_FALSE(fakeheap::live.empty());
  for (const auto& allocation : fakeheap::live) EXPECT_TRUE(allocation.second.external);
  css.clear();
  EXPECT_TRUE(fakeheap::live.empty());
}

TEST_F(CssArenaBackingTest, PsramParsingAllocationFailureStopsSafely) {
  const std::string text = ".modal { display: none; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  fakeheap::external.fail = 1;
  EXPECT_FALSE(css.loadFromStream(file));
  file.close();
  EXPECT_TRUE(css.empty());
  EXPECT_TRUE(fakeheap::live.empty());
  EXPECT_EQ(fakeheap::internal.attempts, 0u);
}

TEST_F(CssArenaBackingTest, ManyRulesSurviveArenaGrowthAndCacheRoundTrip) {
  std::string text;
  for (int i = 0; i < 1303; ++i) text += ".rule" + std::to_string(i) + " { display: none; }\n";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(file));
  file.close();
  ASSERT_EQ(css.ruleCount(), 1303u);
  for (int i = 0; i < 1303; ++i)
    EXPECT_EQ(css.resolveStyle("div", "rule" + std::to_string(i)).display, CssDisplay::None);
  ASSERT_TRUE(css.saveToCache());
  css.clear();
  ASSERT_TRUE(css.loadFromCache());
  ASSERT_EQ(css.ruleCount(), 1303u);
  for (int i = 0; i < 1303; ++i)
    EXPECT_EQ(css.resolveStyle("div", "rule" + std::to_string(i)).display, CssDisplay::None);
}

TEST_F(CssArenaBackingTest, BorderSuppressionSurvivesHydrationAndDiskFallback) {
  for (int mode = 0; mode < 3; ++mode) {
    fakeheap::reset(mode != 0);
    const std::string text =
        "hr.transition { border: none; } hr.visible { border: none; border-top: 1px solid; } "
        "div hr { border-width: 0; }";
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
    CssParser css("book");
    ASSERT_TRUE(css.loadFromStream(file));
    file.close();
    EXPECT_TRUE(css.resolveStyle("hr", "transition").suppressesHorizontalRule());
    EXPECT_FALSE(css.resolveStyle("hr", "visible").suppressesHorizontalRule());
    ASSERT_TRUE(css.saveToCache());
    css.clear();
    if (mode == 2) fakeheap::external.fail = 1;
    ASSERT_TRUE(css.loadFromCache());
    if (mode == 2) EXPECT_TRUE(fakeheap::live.empty());
    EXPECT_TRUE(css.resolveStyle("hr", "transition").suppressesHorizontalRule());
    EXPECT_FALSE(css.resolveStyle("hr", "visible").suppressesHorizontalRule());
    EXPECT_TRUE(css.resolveStyle("hr", "", {{0, "div", ""}}).suppressesHorizontalRule());
  }
}

TEST_F(CssArenaBackingTest, ImageBackedDividersSurviveHydrationAndDiskFallback) {
  for (int mode = 0; mode < 3; ++mode) {
    fakeheap::reset(mode != 0);
    const std::string text =
        "hr { border: none; } "
        "hr.transition { background: url(../images/asterisks.jpg) no-repeat center; } "
        "hr.cleared { background-image: url(ornament.jpg); background-image: none; } "
        "hr.reset { background-image: url(ornament.jpg); background: white; }";
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
    CssParser css("book");
    ASSERT_TRUE(css.loadFromStream(file));
    file.close();
    EXPECT_FALSE(css.resolveStyle("hr", "transition").suppressesHorizontalRule());
    ASSERT_TRUE(css.saveToCache());
    css.clear();
    if (mode == 2) fakeheap::external.fail = 1;
    ASSERT_TRUE(css.loadFromCache());
    if (mode == 2) EXPECT_TRUE(fakeheap::live.empty());
    EXPECT_FALSE(css.resolveStyle("hr", "transition").suppressesHorizontalRule());
    EXPECT_TRUE(css.resolveStyle("hr", "cleared").suppressesHorizontalRule());
    EXPECT_TRUE(css.resolveStyle("hr", "reset").suppressesHorizontalRule());
    EXPECT_TRUE(css.resolveStyle("hr", "").suppressesHorizontalRule());
  }
}

TEST_F(CssArenaBackingTest, PublisherDecorationsAndContextSurviveAllCacheBackings) {
  for (int mode = 0; mode < 3; ++mode) {
    fakeheap::reset(mode != 0);
    const std::string text =
        "section#Chapter > p.Note.Wide { border: 2px dashed; background: #ddd; white-space: pre-wrap; } "
        "p.Note::first-letter { initial-letter: 3; float: left; }";
    Storage.put("input.css", {text.begin(), text.end()});
    FsFile file;
    ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
    CssParser css("book");
    ASSERT_TRUE(css.loadFromStream(file));
    file.close();
    ASSERT_TRUE(css.saveToCache());
    css.clear();
    if (mode == 2) fakeheap::external.fail = 1;
    ASSERT_TRUE(css.loadFromCache());
    auto style = css.resolveStyle("p", "WIDE Note", {{0, "section", "", "Chapter"}});
    EXPECT_EQ(style.borders[0].width, 2);
    EXPECT_EQ(style.borders[0].style, CssBorderStyle::Dashed);
    EXPECT_TRUE(style.shaded);
    EXPECT_TRUE(style.preserveWhitespace);
    auto cap = css.resolveStyle("p", "Note", {}, {}, true);
    EXPECT_EQ(cap.initialLetter, 3);
    EXPECT_TRUE(cap.floatLeft);
  }
}

TEST_F(CssArenaBackingTest, PublisherFacesShareTheRulesCacheAndDetectTruncation) {
  const std::string source =
      "@font-face {font-family: Body; src:url(../font.ttf);font-weight:bold} p {font-family:Body}";
  Storage.put("input.css", {source.begin(), source.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(file, "EPUB/css/"));
  file.close();
  ASSERT_TRUE(css.saveToCache());
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Complete);
  std::vector<CssFontFace> faces;
  ASSERT_TRUE(CssParser::loadFontFaces("book", faces));
  ASSERT_EQ(faces.size(), 1u);
  EXPECT_EQ(faces[0].family, CssParser::hashFontFamily("Body"));
  EXPECT_EQ(faces[0].href, "EPUB/css/../font.ttf");
  EXPECT_TRUE(faces[0].bold);
  EXPECT_TRUE(css.loadFromCache());
  Storage.data("book/css_rules.cache").bytes.pop_back();
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Invalid);
  EXPECT_FALSE(CssParser::loadFontFaces("book", faces));
  EXPECT_TRUE(faces.empty());
}

TEST_F(CssArenaBackingTest, EmptyPublisherManifestIsValidAndRequired) {
  CssParser css("book");
  ASSERT_TRUE(css.saveToCache());
  std::vector<CssFontFace> faces;
  ASSERT_TRUE(CssParser::loadFontFaces("book", faces));
  EXPECT_TRUE(faces.empty());
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Complete);
  auto& bytes = Storage.data("book/css_rules.cache").bytes;
  bytes.resize(bytes.size() - 5);
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Invalid);
}

TEST_F(CssArenaBackingTest, PublisherMetadataRespectsInternalReserve) {
  fakeheap::reset(false);
  fakeheap::internal.free = 64 * 1024;
  const std::string source = "@font-face {font-family: Body; src:url(font.ttf)}";
  Storage.put("input.css", {source.begin(), source.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  EXPECT_FALSE(css.loadFromStream(file));
  file.close();
  ASSERT_TRUE(css.saveToCache());
  std::vector<CssFontFace> faces;
  ASSERT_TRUE(CssParser::loadFontFaces("book", faces));
  EXPECT_TRUE(faces.empty());
}

TEST_F(CssArenaBackingTest, BitmapSizeHintsPreferPublisherHeadingsWithoutHydratingRules) {
  std::string text = "h1 { font-size: 1.33em; } h2 { font-size: 117%; } p { font-size: 1em; }";
  for (unsigned i = 0; i < 100; ++i) text += ".note" + std::to_string(i) + " { font-size: .75em; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  {
    CssParser writer("book");
    ASSERT_TRUE(writer.loadFromStream(file));
    file.close();
    ASSERT_TRUE(writer.saveToCache());
  }
  fakeheap::reset(false);
  fakeheap::internal.fail = 1;  // No arena allocation is allowed for the summary.
  CssParser css("book");
  const auto sizes = css.contentFontSizeScales();
  EXPECT_EQ(sizes, (std::array<uint16_t, 2>{340, 300}));
  EXPECT_TRUE(css.empty());
  EXPECT_TRUE(fakeheap::live.empty());
  EXPECT_EQ(fakeheap::internal.fail, 1u);
  EXPECT_EQ(Storage.openHandles("book/css_rules.cache"), 0);
  Storage.data("book/css_rules.cache").bytes[5] = 1;  // A valid partial cache is useful too.
  EXPECT_EQ(css.contentFontSizeScales(), sizes);
  // This is the supplied EPUB's 10pt case: nearest files are 13pt and 12pt.
  EXPECT_EQ((10 * sizes[0] + 128) / 256, 13);
  EXPECT_EQ((10 * sizes[1] + 128) / 256, 12);
}

TEST_F(CssArenaBackingTest, BitmapSizeHintsSupportUnitsDescendantsAndStableOrdering) {
  const std::string text = "section h1.title { font-size: 24px; } h2 { font-size: 15pt; } p { font-size: 100%; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(file));
  file.close();
  ASSERT_TRUE(css.saveToCache());
  css.clear();
  EXPECT_EQ(css.contentFontSizeScales(), (std::array<uint16_t, 2>{384, 320}));
  EXPECT_EQ(css.contentFontSizeScales(), (std::array<uint16_t, 2>{384, 320}));
}

TEST_F(CssArenaBackingTest, BitmapSizeHintsFallBackOnMissingOrInterruptedCache) {
  CssParser css("book");
  const std::array<uint16_t, 2> defaults{512, 192};
  EXPECT_EQ(css.contentFontSizeScales(), defaults);
  createCache();
  const auto original = Storage.data("book/css_rules.cache").bytes;
  for (size_t length = 0; length < original.size(); ++length) {
    Storage.put("book/css_rules.cache", {original.begin(), original.begin() + length});
    EXPECT_EQ(css.contentFontSizeScales(), defaults) << length;
  }
  Storage.put("book/css_rules.cache", original);
  Storage.data("book/css_rules.cache").bytes[4] = 0;  // Old format.
  EXPECT_EQ(css.contentFontSizeScales(), defaults);
}

TEST_F(CssArenaBackingTest, SmallPrintHintsPreserveDefaultHeadingEnlargement) {
  const std::string text = ".footnote { font-size: 75%; } .caption { font-size: 83%; }";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  ASSERT_TRUE(css.loadFromStream(file));
  file.close();
  ASSERT_TRUE(css.saveToCache());
  css.clear();
  const auto scales = css.contentFontSizeScales();
  EXPECT_LT(scales[0], 256);
  EXPECT_EQ(scales[1], 512);
}

TEST_F(CssArenaBackingTest, StylesSurviveLowHeapWithHydratedAndDiskBackedRules) {
  for (bool hydrated : {false, true}) {
    fakeheap::reset(false);
    createCache();
    {
      CssParser css("book");
      if (!hydrated) fakeheap::internal.free = 40 * 1024;
      ASSERT_TRUE(css.loadFromCache());
      for (size_t free : {size_t(48 * 1024), size_t(48 * 1024 - 1), size_t(24 * 1024)}) {
        fakeheap::internal.free = free;
        checkStyle(css);
      }
    }
    EXPECT_TRUE(fakeheap::live.empty());
  }
}

TEST_F(CssArenaBackingTest, CompactLengthsPreservePrecisionAndCacheBytes) {
  EXPECT_EQ(sizeof(CssLength), 5u);
  EXPECT_EQ(sizeof(CssStyle), 100u);
  for (const bool psram : {false, true}) {
    fakeheap::reset(psram);
    const std::string text = "p { font-size: 137.125%; margin-left: -1.2345em; padding-top: 2.75pt; }";
    Storage.put("compact.css", {text.begin(), text.end()});
    FsFile source;
    ASSERT_TRUE(Storage.openFileForRead("test", "compact.css", source));
    CssParser css("compact");
    ASSERT_TRUE(css.loadFromStream(source));
    source.close();
    const auto before = css.resolveStyle("p", "");
    ASSERT_TRUE(css.saveToCache());
    css.clear();
    ASSERT_TRUE(css.loadFromCache());
    const auto after = css.resolveStyle("p", "");
    EXPECT_FLOAT_EQ(after.fontSize.value(), 137.125f);
    EXPECT_FLOAT_EQ(after.marginLeft.toPixels(20), before.marginLeft.toPixels(20));
    EXPECT_FLOAT_EQ(after.paddingTop.toPixels(20), before.paddingTop.toPixels(20));
    EXPECT_EQ(after.fontSize.unit, CssUnit::Percent);
    EXPECT_EQ(after.marginLeft.unit, CssUnit::Em);
    EXPECT_EQ(after.paddingTop.unit, CssUnit::Points);
  }
}

TEST_F(CssArenaBackingTest, DiskMemoReusesExactSelectorsWithoutFurtherReads) {
  fakeheap::reset(false);
  createCache();
  CssParser css("book");
  fakeheap::internal.free = 40 * 1024;  // Deny whole-rule hydration, allow bounded memo.
  ASSERT_TRUE(css.loadFromCache());
  checkStyle(css);
  const auto before = Storage.data("book/css_rules.cache").readBytes;
  for (int i = 0; i < 100; ++i) checkStyle(css);
  EXPECT_EQ(Storage.data("book/css_rules.cache").readBytes, before);
  RecordProperty("repeated_100_query_read_bytes",
                 std::to_string(Storage.data("book/css_rules.cache").readBytes - before));
  EXPECT_EQ(css.resolveStyle("P", "EM").fontWeight, CssFontWeight::Bold);
  EXPECT_EQ(Storage.data("book/css_rules.cache").readBytes, before);
}

TEST_F(CssArenaBackingTest, DiskMemoDeniedUnderSeverePressurePreservesStyles) {
  fakeheap::reset(false);
  createCache();
  CssParser css("book");
  fakeheap::internal.free = 16 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  checkStyle(css);
  const auto before = Storage.data("book/css_rules.cache").readBytes;
  for (int i = 0; i < 100; ++i) checkStyle(css);
  EXPECT_GT(Storage.data("book/css_rules.cache").readBytes, before);
  RecordProperty("repeated_100_query_read_bytes",
                 std::to_string(Storage.data("book/css_rules.cache").readBytes - before));
}

TEST_F(CssArenaBackingTest, DiskMemoClearsWhenReloadingReplacedRules) {
  fakeheap::reset(false);
  createCache();
  CssParser css("book");
  fakeheap::internal.free = 40 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_EQ(css.resolveStyle("p", "").fontSize.value(), 150);
  fakeheap::internal.free = 256 * 1024;
  const std::string text = "p { font-size: 200%; }";
  Storage.put("replacement", {text.begin(), text.end()});
  FsFile source;
  ASSERT_TRUE(Storage.openFileForRead("test", "replacement", source));
  CssParser replacement("book");
  ASSERT_TRUE(replacement.loadFromStream(source));
  ASSERT_TRUE(replacement.saveToCache());
  fakeheap::internal.free = 40 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_EQ(css.resolveStyle("p", "").fontSize.value(), 200);
  css.clear();
  EXPECT_FALSE(css.resolveStyle("p", "").hasFontSize());
}

TEST_F(CssArenaBackingTest, DiskMemoDoesNotCacheReadFailuresOrCrossBooks) {
  fakeheap::reset(false);
  createCache();
  CssParser css("book");
  fakeheap::internal.free = 40 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  Storage.data("book/css_rules.cache").readFailAt = 0;
  EXPECT_FALSE(css.resolveStyle("p", "").hasFontSize());
  EXPECT_TRUE(css.hasCacheLookupFailure());
  Storage.data("book/css_rules.cache").readFailAt = std::numeric_limits<size_t>::max();
  css.clear();
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_EQ(css.resolveStyle("p", "").fontSize.value(), 150);
  CssParser other("other");
  EXPECT_FALSE(other.loadFromCache());
  EXPECT_FALSE(other.resolveStyle("p", "").hasFontSize());
}

TEST_F(CssArenaBackingTest, DiskMemoEvictionAndLongSelectorsKeepDiskFallbackCorrect) {
  fakeheap::reset(false);
  std::string text;
  for (int i = 0; i < 9; ++i) text += ".c" + std::to_string(i) + " { font-size: " + std::to_string(100 + i) + "%; }";
  const std::string longClass(80, 'x');
  text += "." + longClass + " { font-size: 250%; }";
  Storage.put("input", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input", file));
  CssParser writer("book");
  ASSERT_TRUE(writer.loadFromStream(file));
  ASSERT_TRUE(writer.saveToCache());
  CssParser css("book");
  fakeheap::internal.free = 40 * 1024;
  ASSERT_TRUE(css.loadFromCache());
  for (int pass = 0; pass < 3; ++pass)
    for (int i = 0; i < 9; ++i) EXPECT_EQ(css.resolveStyle("p", "c" + std::to_string(i)).fontSize.value(), 100 + i);
  EXPECT_EQ(css.resolveStyle("p", longClass).fontSize.value(), 250);
  const auto before = Storage.data("book/css_rules.cache").readBytes;
  EXPECT_EQ(css.resolveStyle("p", longClass).fontSize.value(), 250);
  EXPECT_GT(Storage.data("book/css_rules.cache").readBytes, before);
}

TEST_F(CssArenaBackingTest, RuleCapIsTerminalOnlyWhenCallerConfirmsNoTransientFailure) {
  std::string text;
  for (unsigned i = 0; i < 1501; ++i) text += ".cap" + std::to_string(i) + "{font-weight:bold;}";
  Storage.put("input.css", {text.begin(), text.end()});
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  ASSERT_FALSE(css.loadFromStream(file));
  file.close();
  ASSERT_TRUE(css.ruleLimitReached());
  ASSERT_EQ(css.ruleCount(), 1500u);
  ASSERT_TRUE(css.saveToCache(false));
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Partial);
  ASSERT_TRUE(css.saveToCache(false, true));
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::RuleLimited);
  ASSERT_TRUE(css.loadFromCache());
  EXPECT_TRUE(css.isCachePartial());
  EXPECT_EQ(css.resolveStyle("p", "cap0").fontWeight, CssFontWeight::Bold);
  css.clear();
  EXPECT_FALSE(css.ruleLimitReached());
}

TEST_F(CssArenaBackingTest, ReadFailureIsTransientAndCanRetry) {
  const std::string text = "p{font-weight:bold;}";
  Storage.put("input.css", {text.begin(), text.end()});
  Storage.data("input.css").readFailAt = 0;
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  EXPECT_FALSE(css.loadFromStream(file));
  EXPECT_FALSE(css.ruleLimitReached());
  file.close();
  Storage.data("input.css").readFailAt = std::numeric_limits<size_t>::max();
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  EXPECT_TRUE(css.loadFromStream(file));
  file.close();
  ASSERT_TRUE(css.saveToCache(false, true));  // Caller cannot promote an IO stop to terminal.
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Partial);
}

TEST_F(CssArenaBackingTest, LowHeapStopCannotBePromotedToTerminal) {
  Storage.put("input.css",
              {'p', '{', 'f', 'o', 'n', 't', '-', 'w', 'e', 'i', 'g', 'h', 't', ':', 'b', 'o', 'l', 'd', ';', '}'});
  fakeheap::internal.free = 1;
  FsFile file;
  ASSERT_TRUE(Storage.openFileForRead("test", "input.css", file));
  CssParser css("book");
  EXPECT_FALSE(css.loadFromStream(file));
  EXPECT_FALSE(css.ruleLimitReached());
  file.close();
  fakeheap::internal.free = 200 * 1024;
  ASSERT_TRUE(css.saveToCache(false, true));
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Partial);
}

TEST_F(CssArenaBackingTest, TerminalFlagWithoutPartialIsMalformed) {
  createCache();
  Storage.data("book/css_rules.cache").bytes[5] = 2;
  CssParser css("book");
  EXPECT_EQ(css.inspectCache(), CssParser::CacheStatus::Invalid);
  EXPECT_FALSE(css.loadFromCache());
}

TEST_F(CssArenaBackingTest, SubjectPrefilterPreservesComplexCascadeAfterCacheLoad) {
  const std::string text =
      "div p.note#start { font-weight: light; } "
      "div.chapter p.note#start { font-weight: bold; } "
      "section.chapter p.note#start { font-weight: normal; } "
      "*#start { font-style: italic; } "
      "div.chapter > p.note.secondary#start { text-align: center; } "
      "p#other.note { margin-top: 1px; } "
      "p.note#missing { margin-bottom: 2px; } "
      "p.note.secondary { text-decoration: underline; } "
      "p.note::first-letter { initial-letter: 2; }";
  Storage.put("subject-prefilter.css", {text.begin(), text.end()});
  FsFile source;
  ASSERT_TRUE(Storage.openFileForRead("test", "subject-prefilter.css", source));
  CssParser writer("subject-prefilter-book");
  ASSERT_TRUE(writer.loadFromStream(source));
  source.close();
  const std::vector<CssAncestorEntry> ancestors{{0, "section", "chapter", ""}, {1, "div", "chapter", ""}};
  const auto parsed = writer.resolveStyle("P", "NOTE secondary", ancestors, "START");
  EXPECT_EQ(parsed.fontWeight, CssFontWeight::Normal);
  EXPECT_EQ(parsed.textAlign, CssTextAlign::Center);
  EXPECT_FALSE(parsed.defined.initialLetter);
  ASSERT_TRUE(writer.saveToCache());

  CssParser loaded("subject-prefilter-book");
  ASSERT_TRUE(loaded.loadFromCache());
  const auto style = loaded.resolveStyle("P", "NOTE secondary", ancestors, "START");
  EXPECT_EQ(style.fontWeight, CssFontWeight::Normal);  // Equal specificity keeps later source order.
  EXPECT_EQ(style.fontStyle, CssFontStyle::Italic);    // Wildcard tag with an exact ID still reaches full match.
  EXPECT_EQ(style.textAlign, CssTextAlign::Center);
  EXPECT_EQ(style.textDecoration, CssTextDecoration::Underline);
  EXPECT_FALSE(style.hasMarginTop());
  EXPECT_FALSE(style.hasMarginBottom());
  EXPECT_FALSE(style.defined.initialLetter);  // First-letter rules stay isolated from the element.

  const auto firstLetter = loaded.resolveStyle("P", "NOTE secondary", ancestors, "START", true);
  EXPECT_EQ(firstLetter.initialLetter, 2);

  const std::vector<CssAncestorEntry> unrelatedAncestors{{0, "article", "chapter", ""}};
  const auto unrelated = loaded.resolveStyle("P", "NOTE secondary", unrelatedAncestors, "START");
  EXPECT_FALSE(unrelated.hasFontWeight());
  EXPECT_TRUE(unrelated.hasFontStyle());  // The ancestor-free wildcard ID rule still applies.
  EXPECT_TRUE(unrelated.hasTextDecoration());
}
