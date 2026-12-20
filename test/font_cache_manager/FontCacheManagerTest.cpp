#include <gtest/gtest.h>

#include <cstdlib>
#include <initializer_list>
#include <map>
#include <new>
#include <string>

#include "FontCacheManager.h"
#include "FontDecompressor.h"
#include "SdCardFont.h"

namespace {

bool countHeapAllocations = false;
size_t heapAllocationCount = 0;

const SdCardFont::PrewarmCall* findCall(const SdCardFont& font, const uint8_t styleMask) {
  for (int i = 0; i < font.prewarmCallCount; i++) {
    if (font.prewarmCalls[i].styleMask == styleMask) return &font.prewarmCalls[i];
  }
  return nullptr;
}

void expectCodepoints(const uint32_t* actual, const uint16_t count, std::initializer_list<uint32_t> expected) {
  ASSERT_EQ(expected.size(), count);
  size_t index = 0;
  for (const uint32_t codepoint : expected) EXPECT_EQ(codepoint, actual[index++]);
}

}  // namespace

void* operator new(const size_t size) {
  if (countHeapAllocations) heapAllocationCount++;
  if (void* allocation = std::malloc(size)) return allocation;
  throw std::bad_alloc();
}

void operator delete(void* allocation) noexcept { std::free(allocation); }

void operator delete(void* allocation, size_t) noexcept { std::free(allocation); }

TEST(FontCacheManagerTest, PrewarmScopeBatchesEachFontAndResolvedStyleSeparately) {
  SdCardFont readerFont;
  SdCardFont fallbackFont;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{-17, &readerFont}, {23, &fallbackFont}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);

  auto scope = manager.createPrewarmScope();
  manager.recordText("A", -17, EpdFontFamily::REGULAR);
  manager.recordText("B", -17, EpdFontFamily::BOLD);
  manager.recordText("C", 23, EpdFontFamily::REGULAR);
  scope.endScanAndPrewarm();

  ASSERT_EQ(2, readerFont.prewarmCallCount);
  const auto* regularCall = findCall(readerFont, 0x01);
  ASSERT_NE(nullptr, regularCall);
  expectCodepoints(regularCall->codepoints, regularCall->count, {'A'});
  const auto* boldCall = findCall(readerFont, 0x02);
  ASSERT_NE(nullptr, boldCall);
  expectCodepoints(boldCall->codepoints, boldCall->count, {'B'});

  ASSERT_EQ(1, fallbackFont.prewarmCallCount);
  expectCodepoints(fallbackFont.prewarmCalls[0].codepoints, fallbackFont.prewarmCalls[0].count, {'C'});
  EXPECT_EQ(0x01, fallbackFont.prewarmCalls[0].styleMask);
}

TEST(FontCacheManagerTest, ReleasesEveryRebuildableFontCacheBeforeMemoryHeavyWork) {
  SdCardFont readerFont;
  SdCardFont fallbackFont;
  FontDecompressor decompressor;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{-17, &readerFont}, {23, &fallbackFont}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);
  manager.setFontDecompressor(&decompressor);

  manager.releaseSdFontCaches();

  EXPECT_EQ(1, decompressor.clearCacheCallCount);
  EXPECT_EQ(1, readerFont.releaseForLowMemoryCallCount);
  EXPECT_FALSE(readerFont.lastPreserveAdvanceTable);
  EXPECT_EQ(1, fallbackFont.releaseForLowMemoryCallCount);
  EXPECT_FALSE(fallbackFont.lastPreserveAdvanceTable);
}

TEST(FontCacheManagerTest, PrewarmScopeMergesStylesThatResolveToTheSameSdFontData) {
  SdCardFont font;
  font.resolvedStyles[EpdFontFamily::BOLD] = EpdFontFamily::REGULAR;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{7, &font}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);

  auto scope = manager.createPrewarmScope();
  manager.recordText("A", 7, EpdFontFamily::REGULAR);
  manager.recordText("B", 7, EpdFontFamily::BOLD);
  scope.endScanAndPrewarm();

  ASSERT_EQ(1, font.prewarmCallCount);
  expectCodepoints(font.prewarmCalls[0].codepoints, font.prewarmCalls[0].count, {'A', 'B'});
  EXPECT_EQ(0x01, font.prewarmCalls[0].styleMask);
}

TEST(FontCacheManagerTest, PrewarmScopeMergesBuiltInStylesThatShareFontData) {
  EpdFontData regularData{reinterpret_cast<const void*>(1)};
  EpdFontData boldData{reinterpret_cast<const void*>(1)};
  const EpdFontFamily family(&regularData, &boldData, &regularData, nullptr);
  const std::map<int, EpdFontFamily> builtinFonts{{5, family}};
  const std::map<int, SdCardFont*> noSdFonts;
  FontDecompressor decompressor;
  FontCacheManager manager(builtinFonts, noSdFonts);
  manager.setFontDecompressor(&decompressor);

  auto scope = manager.createPrewarmScope();
  manager.recordText("A", 5, EpdFontFamily::REGULAR);
  manager.recordText("B", 5, EpdFontFamily::BOLD);
  manager.recordText("C", 5, EpdFontFamily::ITALIC);
  scope.endScanAndPrewarm();

  ASSERT_EQ(2, decompressor.prewarmCallCount);
  const auto& first = decompressor.prewarmCalls[0];
  const auto& second = decompressor.prewarmCalls[1];
  const auto* regularCall = first.fontData == &regularData ? &first : &second;
  const auto* boldCall = first.fontData == &boldData ? &first : &second;
  expectCodepoints(regularCall->codepoints, regularCall->count, {'A', 'C'});
  expectCodepoints(boldCall->codepoints, boldCall->count, {'B'});
}

TEST(FontCacheManagerTest, PrewarmScopePreservesUniqueMultibyteCodepoints) {
  SdCardFont font;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{7, &font}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);

  auto scope = manager.createPrewarmScope();
  manager.recordText("\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80\xC3\xA9", 7, EpdFontFamily::REGULAR);
  scope.endScanAndPrewarm();

  ASSERT_EQ(1, font.prewarmCallCount);
  expectCodepoints(font.prewarmCalls[0].codepoints, font.prewarmCalls[0].count, {0x00E9, 0x4E2D, 0x1F600});
}

TEST(FontCacheManagerTest, PrewarmScopePreservesSmallCapsConversion) {
  SdCardFont font;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{7, &font}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);

  auto scope = manager.createPrewarmScope();
  manager.recordText("Small Caps", 7, EpdFontFamily::SMALL_CAPS);
  scope.endScanAndPrewarm();

  ASSERT_EQ(1, font.prewarmCallCount);
  expectCodepoints(font.prewarmCalls[0].codepoints, font.prewarmCalls[0].count, {' ', 'A', 'C', 'L', 'M', 'P', 'S'});
}

TEST(FontCacheManagerTest, RepeatedMixedScriptTextKeepsOneSortedCodepointSpan) {
  SdCardFont font;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{7, &font}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);
  std::string repeated;
  for (int i = 0; i < 500; ++i) repeated += "z\xE4\xB8\xad\xC3\xA9";

  auto scope = manager.createPrewarmScope();
  manager.recordText(repeated.c_str(), 7, EpdFontFamily::REGULAR);
  scope.endScanAndPrewarm();

  ASSERT_EQ(1, font.prewarmCallCount);
  expectCodepoints(font.prewarmCalls[0].codepoints, font.prewarmCalls[0].count, {'z', 0x00E9, 0x4E2D});
}

TEST(FontCacheManagerTest, PrewarmScanDoesNotAllocateHeapMemory) {
  SdCardFont font;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{7, &font}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);

  heapAllocationCount = 0;
  countHeapAllocations = true;
  auto scope = manager.createPrewarmScope();
  manager.recordText("Repeated text: \xC3\xA9 \xE4\xB8\xAD \xF0\x9F\x98\x80", 7, EpdFontFamily::REGULAR);
  scope.endScanAndPrewarm();
  countHeapAllocations = false;

  EXPECT_EQ(0U, heapAllocationCount);
}

TEST(FontCacheManagerTest, BackgroundReclaimPreservesActiveSdFontAndAliases) {
  SdCardFont activeFont;
  SdCardFont inactiveFont;
  FontDecompressor decompressor;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{-17, &activeFont}, {23, &inactiveFont}, {42, &activeFont}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);
  manager.setFontDecompressor(&decompressor);
  countHeapAllocations = true;
  heapAllocationCount = 0;
  manager.releaseInactiveSdFontCaches(-17);
  countHeapAllocations = false;
  EXPECT_EQ(0U, heapAllocationCount);
  EXPECT_EQ(1, decompressor.clearCacheCallCount);
  EXPECT_EQ(0, activeFont.releaseForLowMemoryCallCount);
  EXPECT_EQ(1, inactiveFont.releaseForLowMemoryCallCount);
  EXPECT_FALSE(inactiveFont.lastPreserveAdvanceTable);
}

TEST(FontCacheManagerTest, SpacingRelayoutEvictsBitmapsButKeepsOnlyActiveFontAdvances) {
  SdCardFont activeFont;
  SdCardFont inactiveFont;
  FontDecompressor decompressor;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{-17, &activeFont}, {23, &inactiveFont}, {42, &activeFont}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);
  manager.setFontDecompressor(&decompressor);

  manager.releaseSdFontCachesKeepingAdvances(-17);
  EXPECT_EQ(1, decompressor.clearCacheCallCount);
  EXPECT_EQ(1, activeFont.releaseForLowMemoryCallCount);
  EXPECT_TRUE(activeFont.lastPreserveAdvanceTable);
  EXPECT_EQ(1, inactiveFont.releaseForLowMemoryCallCount);
  EXPECT_FALSE(inactiveFont.lastPreserveAdvanceTable);

  manager.releaseSdFontCaches();
  EXPECT_FALSE(activeFont.lastPreserveAdvanceTable);
}

TEST(FontCacheManagerTest, BackgroundReclaimWithBuiltinFontReleasesInactiveSdFonts) {
  SdCardFont fallbackFont;
  const std::map<int, EpdFontFamily> noBuiltinFonts;
  const std::map<int, SdCardFont*> sdFonts{{23, &fallbackFont}};
  FontCacheManager manager(noBuiltinFonts, sdFonts);
  manager.releaseInactiveSdFontCaches(7);
  EXPECT_EQ(1, fallbackFont.releaseForLowMemoryCallCount);
}

TEST(FontCacheManagerTest, NoSlotContentionKeepsLegacyStylePreparationOrder) {
  EpdFontData regularData{reinterpret_cast<const void*>(1)};
  EpdFontData boldData{reinterpret_cast<const void*>(1)};
  const std::map<int, EpdFontFamily> fonts{{5, EpdFontFamily(&regularData, &boldData, nullptr, nullptr)}};
  const std::map<int, SdCardFont*> sdFonts;
  FontDecompressor decoder;
  FontCacheManager manager(fonts, sdFonts);
  manager.setFontDecompressor(&decoder);
  auto scope = manager.createPrewarmScope();
  manager.recordText("AAAAAAAAAA", 5, EpdFontFamily::REGULAR);
  manager.recordText("B", 5, EpdFontFamily::BOLD);
  ASSERT_TRUE(scope.endScanAndPrewarm());
  ASSERT_EQ(decoder.prewarmCallCount, 2);
  EXPECT_EQ(decoder.prewarmCalls[0].fontData, &boldData);
  EXPECT_EQ(decoder.prewarmCalls[1].fontData, &regularData);
}

TEST(FontCacheManagerTest, CompressedContentionPreservesNoncompressedStyleOrder) {
  EpdFontData data[5];
  for (auto& face : data) face.groups = reinterpret_cast<const void*>(1);
  const std::map<int, EpdFontFamily> fonts{{1, EpdFontFamily(&data[0], &data[1], &data[2], &data[3])},
                                           {2, EpdFontFamily(&data[4], nullptr, nullptr, nullptr)}};
  SdCardFont sd;
  const std::map<int, SdCardFont*> sdFonts{{3, &sd}};
  FontDecompressor decoder;
  FontCacheManager manager(fonts, sdFonts);
  manager.setFontDecompressor(&decoder);
  auto scope = manager.createPrewarmScope();
  manager.recordText("AAAAAAAAAAAAAAAA", 3, EpdFontFamily::REGULAR);
  manager.recordText("B", 3, EpdFontFamily::BOLD);
  manager.recordText("AAAAAAAAAA", 1, EpdFontFamily::REGULAR);
  manager.recordText("B", 1, EpdFontFamily::BOLD);
  manager.recordText("C", 1, EpdFontFamily::ITALIC);
  manager.recordText("D", 1, EpdFontFamily::BOLD_ITALIC);
  manager.recordText("E", 2, EpdFontFamily::REGULAR);
  ASSERT_TRUE(scope.endScanAndPrewarm());
  ASSERT_EQ(sd.prewarmCallCount, 2);
  EXPECT_EQ(sd.prewarmCalls[0].styleMask, 2);
  EXPECT_EQ(sd.prewarmCalls[1].styleMask, 1);
  ASSERT_EQ(decoder.prewarmCallCount, 5);
  EXPECT_EQ(decoder.prewarmCalls[0].fontData, &data[0]);
}
