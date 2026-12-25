#include "GfxRenderer.h"

#include <ComplexShaper.h>
#include <IndicReorder.h>
#include <ShapingTokens.h>
#include <TextScan.h>
#if CROSSINK_SCALABLE_FONTS
#include <HalScalableFont.h>
#endif

#include <BidiUtils.h>
#include <BuildScratch.h>
#include <FontDecompressor.h>
#include <HalGPIO.h>
#if defined(CROSSINK_LANGUAGE_BENCHMARK)
#include <LanguageBenchmark.h>
#endif
#include <Logging.h>
#include <SdCardFont.h>
#if !CROSSINK_SCALABLE_FONTS
#include <DropCapStrikeCache.h>
#endif
#include <Utf8.h>
#include <freertos/task.h>

#if CROSSINK_HAS_NATIVE_GRAY16
#include <esp_heap_caps.h>
#endif

#include <algorithm>
#include <cmath>

#include "FontCacheManager.h"
#include "GlyphBitmap.h"
#if defined(ARDUINO) || defined(ESP_PLATFORM) || defined(CROSSINK_ACCELERATED_IMAGES)
#include "ImagePackedWriter.h"
#endif
#include "ScaledGlyphBitmap.h"

namespace {

#ifdef CROSSINK_MEMORY_TEST
GfxRenderer::BwBufferAllocateForTest bwBufferAllocateForTest = nullptr;
GfxRenderer::BwBufferFreeForTest bwBufferFreeForTest = nullptr;
#endif

uint8_t* allocateBwSnapshotChunk(const size_t bytes) {
#ifdef CROSSINK_MEMORY_TEST
  if (bwBufferAllocateForTest) return bwBufferAllocateForTest(bytes);
#endif
  return static_cast<uint8_t*>(malloc(bytes));
}

void freeBwSnapshotChunk(void* buffer) {
#ifdef CROSSINK_MEMORY_TEST
  if (bwBufferFreeForTest) {
    bwBufferFreeForTest(buffer);
    return;
  }
#endif
  free(buffer);
}

/**
 * Resolves the requested style to the best available style in the given SD card font.
 * Falls back gracefully when the font lacks the requested variant.
 */
uint8_t resolveSdCardStyle(const SdCardFont& font, const EpdFontFamily::Style style) {
  return font.resolveStyle(static_cast<uint8_t>(style));
}

int32_t resolveSdCardAdvanceFP(const SdCardFont& sdFont, const EpdFontFamily& font, const uint32_t cp,
                               const EpdFontFamily::Style style, const uint8_t styleIdx,
                               SdCardFont::LayoutMetrics* metrics = nullptr) {
  if (utf8IsVariationSelector(cp)) return 0;
  if (syntheticGlyph::isZeroWidthSpace(cp)) return 0;
  // Missing codepoints may have a replacement advance in the table. Native
  // spaces keep the metadata-only fast path rather than loading glyph bitmaps.
  if (syntheticGlyph::isSpaceFallback(cp) && !font.hasCodepoint(cp, style)) return font.getSpaceAdvanceX(cp, style);

  const auto cached = sdFont.getLayoutMetrics(cp, styleIdx);
  if (metrics) *metrics = cached;
  uint16_t advanceFP = cached.advanceX;
  if (advanceFP != 0 || utf8IsCombiningMark(cp)) {
    return advanceFP;
  }
  if (sdFont.readAdvance(cp, styleIdx, &advanceFP)) {
    return advanceFP || !syntheticGlyph::isSpaceFallback(cp) ? advanceFP : font.getSpaceAdvanceX(cp, style);
  }

  const auto glyph = font.getGlyph(cp, style);
  return glyph ? glyph->advanceX : 0;
}

bool characterSpacingBoundary(const uint32_t left, const uint32_t right) {
  if (shaping::isGlyphToken(left) || shaping::isGlyphToken(right)) return false;
  const auto base = [](const uint32_t cp) {
    return cp > 0x20 && !syntheticGlyph::isSpaceFallback(cp) && !utf8IsCombiningMark(cp) &&
           !utf8IsVariationSelector(cp) && !BidiUtils::isTransparentMark(cp);
  };
  return base(left) && base(right);
}

int characterSpacingPixels(const int gaps, const int8_t level) {
  return fp4::toPixel(gaps * std::clamp<int>(level, -5, 5) * 8);
}

int32_t halfAdvanceFP(const int32_t advanceFP) { return (advanceFP + 1) / 2; }

int32_t smallCapsAdvanceFP(const int32_t advanceFP) {
  return advanceFP >= 0 ? (advanceFP * 3 + 2) / 4 : (advanceFP * 3 - 2) / 4;
}

int scaleSmallCapsMetric(const int value) { return value * 3 / 4; }

int smallCapsScaledExtent(const int value) { return (value * 3 + 3) / 4; }

int scaled75SourceEnd(const int dst, const int srcLimit) {
  const int srcStart = dst * 4 / 3;
  return std::min(srcLimit, std::max(srcStart + 1, ((dst + 1) * 4 + 2) / 3));
}

void draw2BitFontPixel(const GfxRenderer& renderer, const GfxRenderer::RenderMode renderMode, const int x, const int y,
                       uint8_t raw, const bool pixelState) {
#if CROSSINK_HAS_NATIVE_GRAY16
  if (renderMode == GfxRenderer::BW && renderer.nativeGrayFrameActive()) {
    renderer.drawNativeGrayGlyphPixel(x, y, raw, pixelState);
    return;
  }
#endif
  if (renderMode != GfxRenderer::BW) raw = textDarkness::coverage(raw, renderer.getTextDarkness());
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (renderer.isGrayPairTargetActive()) {
    renderer.drawGrayPairFontPixel(x, y, raw);
    return;
  }
#endif
  const uint8_t bmpVal = 3 - raw;
  if (renderer.grayPlanesAreAbsolute() && renderMode != GfxRenderer::BW) {
    if (raw) {
      const auto pixel = grayPlanePixel(pixelState ? bmpVal : raw, renderMode == GfxRenderer::GRAYSCALE_MSB, true);
      renderer.drawPixel(x, y, pixel.black);
    }
  } else if (renderMode == GfxRenderer::BW && bmpVal < 3) {
    renderer.drawPixel(x, y, pixelState);
  } else if (renderMode == GfxRenderer::GRAYSCALE_MSB && (bmpVal == 1 || bmpVal == 2)) {
    renderer.drawPixel(x, y, false);
  } else if (renderMode == GfxRenderer::GRAYSCALE_LSB && bmpVal == 1) {
    renderer.drawPixel(x, y, false);
  }
}

struct VisualText {
  const char* text;
  bool shaped;
};

// Appends the shaped visual form of every RTL token in `text` to `shapedOut`.
// getTextAdvanceX() measures the bidi-reordered, Arabic-shaped codepoint stream,
// so the SD advance table must be warmed with the presentation forms as well as
// the logical codepoints — otherwise every RTL word measurement misses the fast
// path and falls through to onGlyphMiss(), which opens the .cpfont and reads
// glyph metadata + bitmap into the 8-slot overflow ring, once per glyph.
// Tokens without RTL lead bytes (0xD6-0xDB) are skipped with a byte scan, so
// pure-LTR text pays almost nothing.
template <typename Sink>
void forEachShapedRtlToken(const char* text, std::string& tokenScratch, std::string& visualScratch, Sink&& sink) {
  const auto isBreak = [](const char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; };
  const char* p = text;
  while (*p) {
    while (*p && isBreak(*p)) ++p;
    const char* start = p;
    bool hasRtlBytes = false;
    while (*p && !isBreak(*p)) {
      const auto b = static_cast<unsigned char>(*p);
      hasRtlBytes = hasRtlBytes || (b >= 0xD6 && b <= 0xDB);
      ++p;
    }
    if (!hasRtlBytes) continue;
    tokenScratch.assign(start, p - start);
    if (BidiUtils::applyBidiVisual(tokenScratch.c_str(), visualScratch,
                                   static_cast<int>(BidiUtils::BidiBaseDir::AUTO))) {
      sink(visualScratch.c_str());
    }
  }
}

void appendShapedRtlTokens(const char* text, std::string& shapedOut) {
  std::string token;
  std::string visual;
  forEachShapedRtlToken(text, token, visual, [&shapedOut](const char* shaped) { shapedOut += shaped; });
}
}  // namespace

#ifdef CROSSINK_MEMORY_TEST
void GfxRenderer::setBwBufferAllocatorForTest(const BwBufferAllocateForTest allocate,
                                              const BwBufferFreeForTest release) {
  bwBufferAllocateForTest = allocate;
  bwBufferFreeForTest = release;
}
#endif

const uint8_t* GfxRenderer::getGlyphBitmap(const EpdFontFamily::GlyphData& resolved) const {
  const auto [fontData, glyph, glyphIndex] = resolved;
#if CROSSINK_SCALABLE_FONTS
  if (fontData->bitmapHandler) return fontData->bitmapHandler(fontData->glyphMissCtx, glyph);
#endif
  if (fontData->groups != nullptr) {
    auto* fd = fontCacheManager_ ? fontCacheManager_->getDecompressor() : nullptr;
    if (!fd) {
      LOG_ERR("GFX", "Compressed font but no FontDecompressor set");
      return nullptr;
    }
    // For page-buffer hits the pointer is stable for the page lifetime.
    // For hot-group hits it is valid only until the next getBitmap() call — callers
    // must consume it (draw the glyph) before requesting another bitmap.
    return fd->getBitmap(fontData, glyph, glyphIndex);
  }
  // For SD card fonts, check if the glyph was loaded on demand into the overflow
  // buffer.  getOverflowBitmap() returns:
  //   - bitmap pointer for overflow glyphs with bitmap data
  //   - nullptr for overflow glyphs without bitmap data (e.g. space: width=0, height=0)
  //   - nullptr for non-overflow glyphs (normal prewarmed path)
  // We distinguish overflow-with-no-bitmap from non-overflow by checking isOverflowGlyph().
  if (fontData->glyphMissCtx) {
    auto* sdFont = SdCardFont::fromMissCtx(fontData->glyphMissCtx);
    if (sdFont->isOverflowGlyph(glyph)) {
      return sdFont->getOverflowBitmap(glyph);  // may be nullptr for zero-width glyphs
    }
  }
  return fontData->bitmap ? &fontData->bitmap[glyph->dataOffset] : nullptr;
}

GfxRenderer::BitmapScratchLock::BitmapScratchLock(const GfxRenderer& renderer) : renderer_(renderer) {
  if (renderer_.bitmapScratchMutex_ == nullptr) {
    LOG_ERR("GFX", "!! Bitmap scratch mutex is not initialized");
    assert(false);
    return;
  }

  const auto takeResult = xSemaphoreTake(renderer_.bitmapScratchMutex_, portMAX_DELAY);
  if (takeResult != pdTRUE) {
    LOG_ERR("GFX", "!! Failed to acquire bitmap scratch mutex");
    assert(false);
    return;
  }

  locked_ = true;
}

GfxRenderer::BitmapScratchLock::~BitmapScratchLock() {
  if (!locked_) return;
  xSemaphoreGive(renderer_.bitmapScratchMutex_);
}

void GfxRenderer::ensureSdCardFontReady(int fontId, const char* utf8Text, uint8_t styleMask) const {
  auto it = sdCardFonts_.find(bitmapTextSize(fontId).sourceId);
  if (it != sdCardFonts_.end()) {
    std::string shaped;
    appendShapedRtlTokens(utf8Text, shaped);
    int missed = it->second->buildAdvanceTable(utf8Text, styleMask, shaped.empty() ? nullptr : shaped.c_str());
    if (missed > 0) {
      LOG_DBG("GFX", "ensureSdCardFontReady: %d glyph(s) not found", missed);
    }
  }
}

void GfxRenderer::ensureSdCardFontReady(int fontId, const std::deque<std::string>& words, bool includeHyphen,
                                        uint8_t styleMask) const {
  auto it = sdCardFonts_.find(bitmapTextSize(fontId).sourceId);
  if (it != sdCardFonts_.end()) {
    // Augment the persistent advance-only table for layout measurement.
    // The table survives across paragraphs/sections (capped per font), so
    // repeated indexing of the same SD font amortizes glyph-metric SD reads.
    std::string shaped;
    for (const auto& w : words) {
      appendShapedRtlTokens(w.c_str(), shaped);
    }
    int missed =
        it->second->buildAdvanceTable(words, includeHyphen, styleMask, shaped.empty() ? nullptr : shaped.c_str());
    if (missed > 0) {
      LOG_DBG("GFX", "ensureSdCardFontReady: %d glyph(s) not found", missed);
    }
  }
}

void GfxRenderer::ensureSdCardFontReady(int fontId, const uint32_t* codepoints, uint32_t cpCount, bool includeSpace,
                                        bool includeHyphen, uint8_t styleMask) const {
  auto it = sdCardFonts_.find(bitmapTextSize(fontId).sourceId);
  if (it != sdCardFonts_.end()) {
    int missed =
        it->second->buildAdvanceTableForCodepoints(codepoints, cpCount, includeSpace, includeHyphen, styleMask);
    if (missed > 0) {
      LOG_DBG("GFX", "ensureSdCardFontReady: %d glyph(s) not found", missed);
    }
  }
}

bool GfxRenderer::collectSdCardFontShapedRtlCodepoints(const char* utf8Text, uint32_t* codepoints, uint16_t& cpCount,
                                                       const uint16_t capacity, std::string& tokenScratch,
                                                       std::string& visualScratch) const {
  if (!utf8Text || !codepoints || cpCount >= capacity) return cpCount >= capacity;

  bool truncated = false;
  forEachShapedRtlToken(utf8Text, tokenScratch, visualScratch, [&](const char* shaped) {
    const auto* p = reinterpret_cast<const unsigned char*>(shaped);
    uint32_t cp = 0;
    while ((cp = utf8NextCodepoint(&p))) {
      if (utf8IsVariationSelector(cp)) continue;
      if (std::find(codepoints, codepoints + cpCount, cp) != codepoints + cpCount) continue;
      if (cpCount >= capacity) {
        truncated = true;
        return;
      }
      codepoints[cpCount++] = cp;
    }
  });
  return truncated;
}

bool GfxRenderer::releaseSdCardFontBitmapsForLowMemory(const int fontId) const {
  const auto it = sdCardFonts_.find(fontId);
  return it != sdCardFonts_.end() && it->second->releaseBitmapCachesForLowMemory();
}

bool GfxRenderer::releaseSdCardFontForLowMemory(int fontId, const bool preserveAdvanceTable) const {
  auto it = sdCardFonts_.find(fontId);
  if (it == sdCardFonts_.end()) return false;

  it->second->releaseForLowMemory(preserveAdvanceTable);
  ComplexShaper::releaseAll();
  return true;
}

void GfxRenderer::begin() {
  frameBuffer = display.getFrameBuffer();
  if (!frameBuffer) {
    LOG_ERR("GFX", "!! No framebuffer");
    assert(false);
  }
  panelWidth = display.getDisplayWidth();
  panelHeight = display.getDisplayHeight();
  panelWidthBytes = display.getDisplayWidthBytes();
  frameBufferSize = display.getBufferSize();
  freeBwBufferChunks();
  bwBufferChunks.assign((frameBufferSize + BW_BUFFER_CHUNK_SIZE - 1) / BW_BUFFER_CHUNK_SIZE, nullptr);
}

void GfxRenderer::freeBitmapScratchBuffers() {
  free(bitmapScratchOutputRow_);
  bitmapScratchOutputRow_ = nullptr;
  bitmapScratchOutputRowSize_ = 0;

  free(bitmapScratchRowBytes_);
  bitmapScratchRowBytes_ = nullptr;
  bitmapScratchRowBytesSize_ = 0;
}

bool GfxRenderer::bitmapScratchLockHeldByCurrentTask() const {
  if (bitmapScratchMutex_ == nullptr) return false;
  return xSemaphoreGetMutexHolder(bitmapScratchMutex_) == xTaskGetCurrentTaskHandle();
}

bool GfxRenderer::ensureBitmapScratchBuffers(const size_t outputRowSize, const size_t rowBytesSize) const {
  if (!bitmapScratchLockHeldByCurrentTask()) {
    LOG_ERR("GFX", "!! Bitmap scratch buffers used without holding scratch mutex");
    assert(false);
    return false;
  }

  if (outputRowSize > bitmapScratchOutputRowSize_) {
    auto* grownOutput = static_cast<uint8_t*>(realloc(bitmapScratchOutputRow_, outputRowSize));
    if (!grownOutput) {
      LOG_ERR("GFX", "!! Failed to grow BMP output row scratch buffer to %zu bytes", outputRowSize);
      return false;
    }
    bitmapScratchOutputRow_ = grownOutput;
    bitmapScratchOutputRowSize_ = outputRowSize;
  }

  if (rowBytesSize > bitmapScratchRowBytesSize_) {
    auto* grownRowBytes = static_cast<uint8_t*>(realloc(bitmapScratchRowBytes_, rowBytesSize));
    if (!grownRowBytes) {
      LOG_ERR("GFX", "!! Failed to grow BMP row-bytes scratch buffer to %zu bytes", rowBytesSize);
      return false;
    }
    bitmapScratchRowBytes_ = grownRowBytes;
    bitmapScratchRowBytesSize_ = rowBytesSize;
  }

  return true;
}

void GfxRenderer::releaseFrameBufferForBuild() {
  // Lend the framebuffer's bytes IN PLACE: the allocation is never freed, so
  // it cannot move and repeated loans cannot fragment the heap (the previous
  // free+realloc model measurably decayed the max contiguous block over a
  // session). The bytes are deposited in the build-scratch registry so
  // memory-hungry build phases (e.g. InflateStream's tinfl state + window)
  // can claim them instead of allocating.
  uint32_t size = 0;
  uint8_t* scratch;
#if FREEINK_FB_PSRAM && !defined(SIMULATOR)
  // The SDK holds a separate immutable logo snapshot until displayFinish.
  // Lend the writable frame directly: the ordinary SDK loan would first
  // drain the refresh. Keep rendering unavailable for the entire loan.
  if (display.bootLogoPending()) {
    scratch = frameBuffer;
    size = frameBufferSize;
  } else
#endif
  {
    scratch = display.lendFrameBufferStorage(&size);
  }
  frameBuffer = nullptr;
  ++frameBufferLoans;
  if (scratch) {
    buildscratch::lend(scratch, size);
  }
}

bool GfxRenderer::restoreFrameBufferAfterBuild() {
  buildscratch::reclaim();
  // No display calls are allowed during the loan. Pending remains set even
  // after the panel finishes, until the next SDK display operation.
#if FREEINK_FB_PSRAM && !defined(SIMULATOR)
  if (display.bootLogoPending()) {
    frameBuffer = display.getFrameBuffer();
    memset(frameBuffer, 0xff, frameBufferSize);
    return true;
  }
#endif
  display.returnFrameBufferStorage();  // cannot fail: the allocation was never freed
  frameBuffer = display.getFrameBuffer();
  return frameBuffer != nullptr;
}

GfxRenderer::FrameBufferLoan::FrameBufferLoan(GfxRenderer& renderer) : renderer_(renderer) {
  // Nesting guard: if the framebuffer is already lent out (an outer loan),
  // stay inert so this end() cannot return storage the outer loan still owns.
  if (!renderer_.hasFrameBuffer()) return;
  renderer_.releaseFrameBufferForBuild();
  active_ = true;
}

void GfxRenderer::FrameBufferLoan::end() {
  if (!active_) return;
  active_ = false;
  if (!renderer_.restoreFrameBufferAfterBuild()) {
    // Only reachable if the framebuffer never existed, which begin() already
    // asserts against; kept as a backstop since running blind helps nobody.
    LOG_ERR("GFX", "Framebuffer restore failed - restarting");
    ESP.restart();
  }
}

bool GfxRenderer::isFontCacheScanning() const { return fontCacheManager_ && fontCacheManager_->isScanning(); }

void GfxRenderer::insertFont(const int fontId, EpdFontFamily font) {
  ruledFontCached_ = false;
  auto result = fontMap.insert({fontId, font});
  if (!result.second) {
    LOG_ERR("GFX", "Font ID %d already registered, ignoring duplicate", fontId);
    return;
  }
#if !CROSSINK_SCALABLE_FONTS
  if (fontId && font.sizeFamilyId() && font.pointSize() >= 8 && font.pointSize() <= 44) {
    const auto slot = std::find(bitmapSizeSources_.begin(), bitmapSizeSources_.end(), 0);
    if (slot != bitmapSizeSources_.end()) *slot = fontId;
  }
#endif
}

bool GfxRenderer::publisherGlyphFallbackMatches(const int fontId, const int fallbackId) const {
  const auto font = fontMap.find(fontId);
  const auto fallback = fontMap.find(fallbackId);
  return font != fontMap.end() && font->second.publisherGlyphFallbackMatches(
                                      fallback != fontMap.end() && fallback != font ? &fallback->second : nullptr);
}

void GfxRenderer::setPublisherGlyphFallback(const int fontId, const int fallbackId) {
  const auto font = fontMap.find(fontId);
  if (font == fontMap.end()) return;
  const auto fallback = fontMap.find(fallbackId);
  font->second.setPublisherGlyphFallback(fallback != fontMap.end() && fallback != font ? &fallback->second : nullptr);
}

void GfxRenderer::removeFont(const int fontId) {
  ruledFontCached_ = false;
  const auto removed = fontMap.find(fontId);
  if (removed != fontMap.end()) {
    for (auto& [id, family] : fontMap) family.clearPublisherGlyphFallback(&removed->second);
    fontMap.erase(removed);
  }
  sdCardFonts_.erase(fontId);
#if !CROSSINK_SCALABLE_FONTS
  const auto slot = std::find(bitmapSizeSources_.begin(), bitmapSizeSources_.end(), fontId);
  if (slot != bitmapSizeSources_.end()) *slot = 0;
#endif
}

#if !CROSSINK_SCALABLE_FONTS
GfxRenderer::BitmapTextSize GfxRenderer::bitmapTextSize(const int fontId) const {
  const auto id = static_cast<uint32_t>(fontId);
  if ((id & 0xFFFF0000U) != BITMAP_SIZE_ID_BASE || fontMap.count(fontId)) return {fontId};
  const auto slot = (id & 0xFFFFU) >> 6;
  if (slot >= bitmapSizeSources_.size() || !bitmapSizeSources_[slot]) return {fontId};
  const int source = bitmapSizeSources_[slot];
  const auto it = fontMap.find(source);
  if (it == fontMap.end()) return {fontId};
  const int sourcePoints = it->second.pointSize();
  const int points = id & 63;
  if (points <= sourcePoints || points > 44) return {fontId};
  return {source, sourcePoints, points};
}
#endif

void GfxRenderer::prepareFilenameText(const int fontId, const char* text, const EpdFontFamily::Style style,
                                      const uint32_t cp) const {
#if CROSSINK_SCALABLE_FONTS
  if (filenameFontPrepare_) filenameFontPrepare_(*filenameFontOwner_, fontId, text, cp, style);
#else
  (void)fontId;
  (void)text;
  (void)style;
  (void)cp;
#endif
}

int GfxRenderer::filenameFontId(const int primaryFontId) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const auto it = filenameFontMap_.find(primaryFontId);
  return it == filenameFontMap_.end() ? primaryFontId : it->second;
}

bool GfxRenderer::setFilenameFallback(const int primaryFontId, const int compositeFontId, const EpdFont* regular,
                                      const EpdFont* bold) {
  const auto it = fontMap.find(primaryFontId);
  if (it == fontMap.end() || !regular || fontMap.count(compositeFontId)) {
    LOG_ERR("GFX", "Cannot register filename fallback %d", compositeFontId);
    return false;
  }
  insertFont(compositeFontId, it->second.withFallbackFonts(regular, bold));
  filenameFontMap_[primaryFontId] = compositeFontId;
  // Attach to the shared UI family too: every renderer path (including SDK
  // widgets) then measures and draws the same per-glyph fallback. Reader font
  // registrations are separate and retain their own glyphs.
  it->second = it->second.withFallbackFonts(regular, bold);
  return true;
}

void GfxRenderer::clearFilenameFallbacks() {
  for (const auto& entry : filenameFontMap_) {
    const auto primary = fontMap.find(entry.first);
    if (primary != fontMap.end()) primary->second = primary->second.withFallbackFonts(nullptr);
    removeFont(entry.second);
  }
  filenameFontMap_.clear();
}

// Translate logical (x,y) coordinates to physical panel coordinates based on current orientation
// This should always be inlined for better performance
static inline void rotateCoordinates(const GfxRenderer::Orientation orientation, const int x, const int y, int* phyX,
                                     int* phyY, const uint16_t panelWidth, const uint16_t panelHeight) {
  switch (orientation) {
    case GfxRenderer::Portrait: {
      // Logical portrait (480x800) → panel (800x480)
      // Rotation: 90 degrees clockwise
      *phyX = y;
      *phyY = panelHeight - 1 - x;
      break;
    }
    case GfxRenderer::LandscapeClockwise: {
      // Logical landscape (800x480) rotated 180 degrees (swap top/bottom and left/right)
      *phyX = panelWidth - 1 - x;
      *phyY = panelHeight - 1 - y;
      break;
    }
    case GfxRenderer::PortraitInverted: {
      // Logical portrait (480x800) → panel (800x480)
      // Rotation: 90 degrees counter-clockwise
      *phyX = panelWidth - 1 - y;
      *phyY = x;
      break;
    }
    case GfxRenderer::LandscapeCounterClockwise: {
      // Logical landscape (800x480) aligned with panel orientation
      *phyX = x;
      *phyY = y;
      break;
    }
  }
}

struct AlignedMemRect {
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t w = 0;
  uint16_t h = 0;
  bool valid = false;
};

static AlignedMemRect screenRectToAlignedMemRect(const GfxRenderer::Orientation orientation, const int sx, const int sy,
                                                 const int sw, const int sh, const uint16_t panelWidth,
                                                 const uint16_t panelHeight) {
  AlignedMemRect out;
  if (sw <= 0 || sh <= 0) return out;

  int x0, y0, x1, y1;
  rotateCoordinates(orientation, sx, sy, &x0, &y0, panelWidth, panelHeight);
  rotateCoordinates(orientation, sx + sw - 1, sy + sh - 1, &x1, &y1, panelWidth, panelHeight);

  const int memXLo = std::min(x0, x1);
  const int memYLo = std::min(y0, y1);
  const int memXHi = std::max(x0, x1) + 1;
  const int memYHi = std::max(y0, y1) + 1;

  int alignedXLo = memXLo & ~0x7;
  int alignedXHi = (memXHi + 7) & ~0x7;
  if (alignedXLo < 0) alignedXLo = 0;
  if (alignedXHi > panelWidth) alignedXHi = panelWidth;

  int clampedYLo = memYLo;
  int clampedYHi = memYHi;
  if (clampedYLo < 0) clampedYLo = 0;
  if (clampedYHi > panelHeight) clampedYHi = panelHeight;

  if (alignedXHi <= alignedXLo || clampedYHi <= clampedYLo) return out;
  out.x = static_cast<uint16_t>(alignedXLo);
  out.y = static_cast<uint16_t>(clampedYLo);
  out.w = static_cast<uint16_t>(alignedXHi - alignedXLo);
  out.h = static_cast<uint16_t>(clampedYHi - clampedYLo);
  out.valid = true;
  return out;
}

enum class TextRotation { None, Rotated90CW };

struct SyntheticSolidGlyphMetrics {
  uint16_t advanceX;
  int ascender;
  int left;
  int top;
  int width;
  int height;
};

static void fillRectClipped(const GfxRenderer& renderer, int x, int y, int width, int height, const bool pixelState) {
  if (width <= 0 || height <= 0) return;

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int x2 = x + width;
  const int y2 = y + height;
  if (x >= screenWidth || y >= screenHeight || x2 <= 0 || y2 <= 0) return;

  const int clippedX = std::max(0, x);
  const int clippedY = std::max(0, y);
  const int clippedX2 = std::min(screenWidth, x2);
  const int clippedY2 = std::min(screenHeight, y2);
  renderer.fillRect(clippedX, clippedY, clippedX2 - clippedX, clippedY2 - clippedY, pixelState);
}

static void drawPixelClipped(const GfxRenderer& renderer, const int x, const int y, const bool pixelState) {
  if (x < 0 || x >= renderer.getScreenWidth() || y < 0 || y >= renderer.getScreenHeight()) return;
  renderer.drawPixel(x, y, pixelState);
}

static SyntheticSolidGlyphMetrics getSyntheticSolidGlyphMetrics(const EpdFontFamily& font,
                                                                const EpdFontFamily::Style style, const uint32_t cp) {
  EpdGlyph decoded;
  const EpdFontData* data = font.getData(style);
  const uint16_t advanceX = syntheticGlyph::solidAdvanceX(data, font.getGlyph(decoded, 'M', style));
  const int height = syntheticGlyph::solidHeight(data, cp);
  const int width = syntheticGlyph::solidWidth(cp, advanceX, height);
  const int ascender = data && data->ascender > 0 ? data->ascender : height;
  return {
      advanceX, ascender, syntheticGlyph::solidLeft(cp, advanceX, width), syntheticGlyph::solidTop(data, cp, height),
      width,    height};
}

static SyntheticSolidGlyphMetrics getSyntheticGreekGlyphMetrics(const EpdFontFamily& font,
                                                                const EpdFontFamily::Style style, const uint32_t cp) {
  EpdGlyph decoded;
  const EpdFontData* data = font.getData(style);
  const uint16_t advanceX = syntheticGlyph::greekAdvanceX(data, font.getGlyph(decoded, 'M', style), cp);
  const int height = syntheticGlyph::greekHeight(data, cp);
  const int width = syntheticGlyph::greekWidth(cp, advanceX, height);
  const int ascender = data && data->ascender > 0 ? data->ascender : height;
  return {
      advanceX, ascender, syntheticGlyph::greekLeft(cp, advanceX, width), syntheticGlyph::greekTop(data, cp, height),
      width,    height};
}

static SyntheticSolidGlyphMetrics getSyntheticReplacementGlyphMetrics(const EpdFontFamily& font,
                                                                      const EpdFontFamily::Style style) {
  EpdGlyph decoded;
  const EpdFontData* data = font.getData(style);
  const uint16_t advanceX = syntheticGlyph::replacementAdvanceX(data, font.getGlyph(decoded, 'M', style));
  const int height = syntheticGlyph::replacementHeight(data);
  const int width = syntheticGlyph::replacementWidth(advanceX, height);
  const int ascender = data && data->ascender > 0 ? data->ascender : height;
  return {advanceX,
          ascender,
          syntheticGlyph::replacementLeft(advanceX, width),
          syntheticGlyph::replacementTop(data, height),
          width,
          height};
}

static void fillSyntheticSolidGlyph(const GfxRenderer& renderer, const SyntheticSolidGlyphMetrics& metrics,
                                    const int cursorX, const int baselineY, const bool pixelState) {
  fillRectClipped(renderer, cursorX + metrics.left, baselineY - metrics.top, metrics.width, metrics.height, pixelState);
}

static void fillSyntheticSolidGlyphRotated90CW(const GfxRenderer& renderer, const SyntheticSolidGlyphMetrics& metrics,
                                               const int cursorX, const int cursorY, const bool pixelState) {
  fillRectClipped(renderer, cursorX + metrics.ascender - metrics.top, cursorY - metrics.left - metrics.width + 1,
                  metrics.height, metrics.width, pixelState);
}

static int syntheticStroke(const SyntheticSolidGlyphMetrics& metrics) {
  const int minDim = metrics.width < metrics.height ? metrics.width : metrics.height;
  return minDim >= 14 ? 2 : 1;
}

static bool epsilonTemplatePixel(const int srcX, const int srcY) {
  static constexpr uint8_t EPSILON_7X7[] = {
      0b0111110, 0b1100000, 0b1000000, 0b1111100, 0b1000000, 0b1100000, 0b0111110,
  };
  return (EPSILON_7X7[srcY] & (1 << (6 - srcX))) != 0;
}

static bool questionTemplatePixel(const int srcX, const int srcY) {
  static constexpr uint8_t QUESTION_7X9[] = {
      0b0011100, 0b0100010, 0b0000010, 0b0000100, 0b0001000, 0b0001000, 0b0000000, 0b0001000, 0b0001000,
  };
  return (QUESTION_7X9[srcY] & (1 << (6 - srcX))) != 0;
}

static void drawSyntheticReplacementGlyph(const GfxRenderer& renderer, const SyntheticSolidGlyphMetrics& metrics,
                                          const int cursorX, const int baselineY, const bool pixelState) {
  const int x = cursorX + metrics.left;
  const int y = baselineY - metrics.top;
  const int w = metrics.width;
  const int h = metrics.height;
  if (w <= 0 || h <= 0) return;
  renderer.recordTextBounds(x, y, x + w - 1, y + h - 1);

  const int limit = w < h ? w : h;
  for (int gy = 0; gy < h; gy++) {
    for (int gx = 0; gx < w; gx++) {
      const int diamondX = abs((2 * gx + 1) - w);
      const int diamondY = abs((2 * gy + 1) - h);
      if (diamondX + diamondY <= limit) {
        drawPixelClipped(renderer, x + gx, y + gy, pixelState);
      }
    }
  }

  if (w < 7 || h < 9) return;
  const int qW = w > 10 ? 7 : 5;
  const int qH = h > 12 ? 9 : 7;
  const int qX = x + (w - qW) / 2;
  const int qY = y + (h - qH) / 2;
  for (int gy = 0; gy < qH; gy++) {
    for (int gx = 0; gx < qW; gx++) {
      if (questionTemplatePixel(gx * 7 / qW, gy * 9 / qH)) {
        drawPixelClipped(renderer, qX + gx, qY + gy, !pixelState);
      }
    }
  }
}

static void drawSyntheticReplacementGlyphRotated90CW(const GfxRenderer& renderer,
                                                     const SyntheticSolidGlyphMetrics& metrics, const int cursorX,
                                                     const int cursorY, const bool pixelState) {
  const int baseX = cursorX + metrics.ascender - metrics.top;
  const int baseY = cursorY - metrics.left;
  const int w = metrics.width;
  const int h = metrics.height;
  if (w <= 0 || h <= 0) return;

  const int limit = w < h ? w : h;
  for (int gy = 0; gy < h; gy++) {
    for (int gx = 0; gx < w; gx++) {
      const int diamondX = abs((2 * gx + 1) - w);
      const int diamondY = abs((2 * gy + 1) - h);
      if (diamondX + diamondY <= limit) {
        drawPixelClipped(renderer, baseX + gy, baseY - gx, pixelState);
      }
    }
  }

  if (w < 7 || h < 9) return;
  const int qW = w > 10 ? 7 : 5;
  const int qH = h > 12 ? 9 : 7;
  const int qLeft = (w - qW) / 2;
  const int qTop = (h - qH) / 2;
  for (int gy = 0; gy < qH; gy++) {
    for (int gx = 0; gx < qW; gx++) {
      if (questionTemplatePixel(gx * 7 / qW, gy * 9 / qH)) {
        drawPixelClipped(renderer, baseX + qTop + gy, baseY - (qLeft + gx), !pixelState);
      }
    }
  }
}

static void drawSyntheticGreekGlyph(const GfxRenderer& renderer, const SyntheticSolidGlyphMetrics& metrics,
                                    const uint32_t cp, const int cursorX, const int baselineY, const bool pixelState) {
  const int x = cursorX + metrics.left;
  const int y = baselineY - metrics.top;
  const int w = metrics.width;
  const int h = metrics.height;
  const int s = syntheticStroke(metrics);
  if (w <= 0 || h <= 0) return;
  renderer.recordTextBounds(x, y, x + w - 1, y + h - 1);

  if (cp == syntheticGlyph::GREEK_CAPITAL_GAMMA) {
    fillRectClipped(renderer, x, y, s, h, pixelState);
    fillRectClipped(renderer, x, y, w, s, pixelState);
  } else if (cp == syntheticGlyph::GREEK_SMALL_EPSILON) {
    for (int gy = 0; gy < h; gy++) {
      const int srcY = gy * 7 / h;
      for (int gx = 0; gx < w; gx++) {
        if (epsilonTemplatePixel(gx * 7 / w, srcY)) drawPixelClipped(renderer, x + gx, y + gy, pixelState);
      }
    }
  } else if (cp == syntheticGlyph::GREEK_SMALL_OMEGA) {
    const int mid = w / 2;
    fillRectClipped(renderer, x, y + s, s, h - 2 * s, pixelState);
    fillRectClipped(renderer, x + w - s, y + s, s, h - 2 * s, pixelState);
    fillRectClipped(renderer, x + s, y + h - s, mid - s, s, pixelState);
    fillRectClipped(renderer, x + mid, y + h - s, w - mid - s, s, pixelState);
    fillRectClipped(renderer, x + mid - s / 2, y + h / 2, s, h / 2, pixelState);
  }
}

static void drawSyntheticGreekGlyphRotated90CW(const GfxRenderer& renderer, const SyntheticSolidGlyphMetrics& metrics,
                                               const uint32_t cp, const int cursorX, const int cursorY,
                                               const bool pixelState) {
  const int baseX = cursorX + metrics.ascender - metrics.top;
  const int baseY = cursorY - metrics.left;
  const int s = syntheticStroke(metrics);
  for (int gy = 0; gy < metrics.height; gy++) {
    for (int gx = 0; gx < metrics.width; gx++) {
      bool draw = false;
      if (cp == syntheticGlyph::GREEK_CAPITAL_GAMMA) {
        draw = gx < s || gy < s;
      } else if (cp == syntheticGlyph::GREEK_SMALL_EPSILON) {
        draw = epsilonTemplatePixel(gx * 7 / metrics.width, gy * 7 / metrics.height);
      } else if (cp == syntheticGlyph::GREEK_SMALL_OMEGA) {
        draw = (gx < s && gy >= s && gy < metrics.height - s) ||
               (gx >= metrics.width - s && gy >= s && gy < metrics.height - s) ||
               (gy >= metrics.height - s && gx >= s && gx < metrics.width - s) ||
               (gx >= metrics.width / 2 - s / 2 && gx < metrics.width / 2 - s / 2 + s && gy >= metrics.height / 2);
      }
      if (draw) drawPixelClipped(renderer, baseX + gy, baseY - gx, pixelState);
    }
  }
}

// Shared glyph rendering logic for normal and rotated text.
// Coordinate mapping and cursor advance direction are selected at compile time via the template parameter.
// Render a glyph at 50% scale. Used for SUP/SUB.
//
// Each destination pixel represents a 2x2 source block. Drawing when that block
// contains ink preserves thin strokes that nearest-neighbor sampling can skip.
//
// The advance width is also halved in drawText() so layout reserves exactly the right
// horizontal space for the scaled glyph.
static void renderCharScaled(const GfxRenderer& renderer, GfxRenderer::RenderMode renderMode,
                             const EpdFontFamily& fontFamily, const uint32_t cp, int cursorX, int cursorY,
                             const bool pixelState, const EpdFontFamily::Style style) {
  EpdGlyph decoded;
  if (renderer.grayPlanesAreAbsolute()) renderMode = GfxRenderer::BW;
  const auto glyphData = fontFamily.getGlyphData(decoded, cp, style);
  const EpdGlyph* glyph = glyphData.glyph;
  const EpdFontData* fontData = glyphData.fontData;
  if (!glyph || !fontData) return;

  const int srcW = glyph->width;
  const int srcH = glyph->height;
  const int dstW = (srcW + 1) / 2;  // ceil so odd-width glyphs aren't clipped
  const int dstH = (srcH + 1) / 2;
  // Scale the glyph bearing by the same factor so the scaled glyph sits at the correct
  // pixel offset from the (already-shifted) cursor position.
  const int baseX = cursorX + glyph->left / 2;
  const int baseY = cursorY - glyph->top / 2;

  if (!renderer.glyphIntersectsStrip(baseX, baseY, baseX + dstW - 1, baseY + dstH - 1)) return;
  const uint8_t* bitmap = renderer.getGlyphBitmap(glyphData);
  if (!bitmap) return;

  if (fontData->is2Bit) {
    // 2-bit packed format: 4 pixels per byte, MSB first, 2 bits per pixel.
    // raw value: 0=white, 1=light-gray, 2=dark-gray, 3=black.
    for (int dstY = 0; dstY < dstH; dstY++) {
      const int srcY = dstY * 2;
      for (int dstX = 0; dstX < dstW; dstX++) {
        const int srcX = dstX * 2;
        uint8_t coverage = 0;
        uint8_t maxRaw = 0;
        for (int sampleY = 0; sampleY < 2 && srcY + sampleY < srcH; sampleY++) {
          for (int sampleX = 0; sampleX < 2 && srcX + sampleX < srcW; sampleX++) {
            const int pos = (srcY + sampleY) * srcW + srcX + sampleX;
            const uint8_t byte = bitmap[pos >> 2];
            const uint8_t raw = (byte >> ((3 - (pos & 3)) * 2)) & 0x3;
            coverage += raw;
            if (raw > maxRaw) maxRaw = raw;
          }
        }
        if (maxRaw >= 2 || coverage >= 2) {
          renderer.drawPixel(baseX + dstX, baseY + dstY, pixelState);
        }
      }
    }
  } else {
    // 1-bit packed format: 8 pixels per byte, MSB first.
    for (int dstY = 0; dstY < dstH; dstY++) {
      const int srcY = dstY * 2;
      for (int dstX = 0; dstX < dstW; dstX++) {
        const int srcX = dstX * 2;
        bool hasInk = false;
        for (int sampleY = 0; sampleY < 2 && srcY + sampleY < srcH; sampleY++) {
          for (int sampleX = 0; sampleX < 2 && srcX + sampleX < srcW; sampleX++) {
            const int pos = (srcY + sampleY) * srcW + srcX + sampleX;
            const uint8_t byte = bitmap[pos >> 3];
            const uint8_t bit = 7 - (pos & 7);
            if ((byte >> bit) & 1) {
              hasInk = true;
            }
          }
        }
        if (hasInk) {
          renderer.drawPixel(baseX + dstX, baseY + dstY, pixelState);
        }
      }
    }
  }
}

static void renderCharSmallCaps(const GfxRenderer& renderer, GfxRenderer::RenderMode renderMode,
                                const EpdFontFamily& fontFamily, const uint32_t cp, int cursorX, int cursorY,
                                const bool pixelState, const EpdFontFamily::Style style) {
  EpdGlyph decoded;
  const auto glyphData = fontFamily.getGlyphData(decoded, cp, style);
  const EpdGlyph* glyph = glyphData.glyph;
  const EpdFontData* fontData = glyphData.fontData;
  if (!glyph || !fontData) return;

  const int srcW = glyph->width;
  const int srcH = glyph->height;
  const int dstW = smallCapsScaledExtent(srcW);
  const int dstH = smallCapsScaledExtent(srcH);
  const int baseX = cursorX + scaleSmallCapsMetric(glyph->left);
  const int baseY = cursorY - scaleSmallCapsMetric(glyph->top);

  if (!renderer.glyphIntersectsStrip(baseX, baseY, baseX + dstW - 1, baseY + dstH - 1)) return;
  const uint8_t* bitmap = renderer.getGlyphBitmap(glyphData);
  if (!bitmap) return;

  if (fontData->is2Bit) {
    for (int dstY = 0; dstY < dstH; dstY++) {
      const int srcY = dstY * 4 / 3;
      const int srcYEnd = scaled75SourceEnd(dstY, srcH);
      for (int dstX = 0; dstX < dstW; dstX++) {
        const int srcX = dstX * 4 / 3;
        const int srcXEnd = scaled75SourceEnd(dstX, srcW);
        // A 3/4-scale pixel spans four thirds of a source pixel on
        // each axis. Weight samples by their exact overlap; out-of-glyph
        // coverage in the rounded-up edge pixels is transparent.
        unsigned coverage = 0;
        for (int sampleY = srcY; sampleY < srcYEnd; sampleY++) {
          const int weightY = std::min(4 * (dstY + 1), 3 * (sampleY + 1)) - std::max(4 * dstY, 3 * sampleY);
          for (int sampleX = srcX; sampleX < srcXEnd; sampleX++) {
            const int weightX = std::min(4 * (dstX + 1), 3 * (sampleX + 1)) - std::max(4 * dstX, 3 * sampleX);
            const int pos = sampleY * srcW + sampleX;
            const uint8_t byte = bitmap[pos >> 2];
            const uint8_t raw = (byte >> ((3 - (pos & 3)) * 2)) & 0x3;
            coverage += raw * weightX * weightY;
          }
        }
        // Keep the lightest shade for any ink so the monochrome base still
        // covers the same pixels, even when the average rounds to zero.
        const uint8_t raw = coverage ? std::max(1u, (coverage + 8u) / 16u) : 0;
        draw2BitFontPixel(renderer, renderMode, baseX + dstX, baseY + dstY, raw, pixelState);
      }
    }
  } else {
    for (int dstY = 0; dstY < dstH; dstY++) {
      const int srcY = dstY * 4 / 3;
      const int srcYEnd = scaled75SourceEnd(dstY, srcH);
      for (int dstX = 0; dstX < dstW; dstX++) {
        const int srcX = dstX * 4 / 3;
        const int srcXEnd = scaled75SourceEnd(dstX, srcW);
        bool hasInk = false;
        for (int sampleY = srcY; sampleY < srcYEnd && !hasInk; sampleY++) {
          for (int sampleX = srcX; sampleX < srcXEnd; sampleX++) {
            const int pos = sampleY * srcW + sampleX;
            const uint8_t byte = bitmap[pos >> 3];
            const uint8_t bit = 7 - (pos & 7);
            if ((byte >> bit) & 1) {
              hasInk = true;
              break;
            }
          }
        }
        if (hasInk) {
          renderer.drawPixel(baseX + dstX, baseY + dstY, pixelState);
        }
      }
    }
  }
}

template <TextRotation rotation = TextRotation::None>
static void renderCharImpl(const GfxRenderer& renderer, GfxRenderer::RenderMode renderMode,
                           const EpdFontFamily& fontFamily, const uint32_t cp, int cursorX, int cursorY,
                           const bool pixelState, const EpdFontFamily::Style style) {
  EpdGlyph decoded;
  const auto glyphData = fontFamily.getGlyphData(decoded, cp, style);
  const EpdGlyph* glyph = glyphData.glyph;
  const EpdFontData* fontData = glyphData.fontData;
  if (!glyph || !fontData) {
    LOG_ERR("GFX", "No glyph for codepoint %d", cp);
    return;
  }

  const bool is2Bit = fontData->is2Bit;
  const uint8_t width = glyph->width;
  const uint8_t height = glyph->height;
  const int left = glyph->left;
  const int top = glyph->top;

  // Tiled-grayscale band culling: if this glyph's physical y-extent is entirely
  // outside the active strip, skip it before the expensive bitmap decode. This
  // is what makes per-band re-rendering cheap. No-op outside strip mode.
  if constexpr (rotation == TextRotation::Rotated90CW) {
    const int ob = cursorX + fontData->ascender - top;
    const int ib = cursorY - left;
    if (!renderer.glyphIntersectsStrip(ob, ib - (width - 1), ob + height - 1, ib)) {
      return;
    }
  } else {
    const int gx0 = cursorX + left;
    const int gy0 = cursorY - top;
    if (!renderer.glyphIntersectsStrip(gx0, gy0, gx0 + width - 1, gy0 + height - 1)) {
      return;
    }
  }

  const uint8_t* bitmap = renderer.getGlyphBitmap(glyphData);
  if (bitmap == nullptr) return;

  // Logical placement of glyph pixel (0, 0) and the logical step for one move
  // along each glyph axis. Rotated text runs glyph x up the screen and glyph
  // y to the right.
  glyphBitmap::Frame frame;
  if constexpr (rotation == TextRotation::Rotated90CW) {
    frame = {cursorX + fontData->ascender - top, cursorY - left, 0, -1, 1, 0};
  } else {
    frame = {cursorX + left, cursorY - top, 1, 0, 0, 1};
  }
  renderer.drawGlyphBitmap(bitmap, width, height, frame, is2Bit, renderMode, pixelState);
}

#if !CROSSINK_SCALABLE_FONTS
// Sample the native glyph directly. A large heading can use both grayscale
// text planes without allocating a second bitmap or changing the glyph cache.
static void drawEnlargedGlyph(const GfxRenderer& renderer, GfxRenderer::RenderMode mode,
                              const EpdFontFamily::GlyphData& data, int left, int top, int width, int height,
                              bool black) {
  if (!data.glyph || !data.fontData || width <= 0 || height <= 0 ||
      !renderer.glyphIntersectsStrip(left, top, left + width - 1, top + height - 1))
    return;
  const auto* bitmap = renderer.getGlyphBitmap(data);
  if (!bitmap) return;
  const int srcWidth = data.glyph->width;
  const int srcHeight = data.glyph->height;
  const int stepX = (srcWidth << 16) / width;
  const int stepY = (srcHeight << 16) / height;
  for (int row = 0, sy = stepY / 2; row < height; ++row, sy += stepY) {
    const int srcRow = (sy >> 16) * srcWidth;
    for (int col = 0, sx = stepX / 2; col < width; ++col, sx += stepX) {
      const int index = srcRow + (sx >> 16);
      if (data.fontData->is2Bit) {
        const uint8_t raw = (bitmap[index >> 2] >> (6 - 2 * (index & 3))) & 3;
        draw2BitFontPixel(renderer, mode, left + col, top + row, raw, black);
      } else if (bitmap[index >> 3] & (0x80 >> (index & 7))) {
        renderer.drawPixel(left + col, top + row, black);
      }
    }
  }
}
#endif

static inline glyphBitmap::Plane glyphPlane(const GfxRenderer::RenderMode mode) {
  return mode == GfxRenderer::BW              ? glyphBitmap::Plane::BW
         : mode == GfxRenderer::GRAYSCALE_MSB ? glyphBitmap::Plane::GrayMSB
                                              : glyphBitmap::Plane::GrayLSB;
}

__attribute__((always_inline)) static inline glyphBitmap::Target glyphTarget(
    const GfxRenderer& renderer, const glyphBitmap::Frame& frame, const GfxRenderer::Orientation orientation,
    const int panelWidth, const int panelHeight, const int panelWidthBytes) {
  // Writes go to the framebuffer or to the active tiled grayscale strip.
  glyphBitmap::Target target{renderer.getWriteTarget(), panelWidth, panelWidthBytes, renderer.getWriteOriginY(),
                             renderer.getWriteRows(),   {}};
  // Rotate the glyph origin once, then derive the two physical axes by
  // rotating its neighbours along each logical axis. Together these encode
  // the text rotation and the panel orientation as one orthogonal transform.
  glyphBitmap::Frame& physical = target.frame;
  rotateCoordinates(orientation, frame.x, frame.y, &physical.x, &physical.y, panelWidth, panelHeight);
  int nextX, nextY;
  rotateCoordinates(orientation, frame.x + frame.dxX, frame.y + frame.dxY, &nextX, &nextY, panelWidth, panelHeight);
  physical.dxX = nextX - physical.x;
  physical.dxY = nextY - physical.y;
  rotateCoordinates(orientation, frame.x + frame.dyX, frame.y + frame.dyY, &nextX, &nextY, panelWidth, panelHeight);
  physical.dyX = nextX - physical.x;
  physical.dyY = nextY - physical.y;

  return target;
}

// Draw an unscaled glyph placed by a logical frame. Equivalent to calling
// drawPixel() for each ink pixel, but the clip test, orientation rotation,
// strip-band check and address math are resolved once per glyph rather than
// once per pixel.
void GfxRenderer::drawGlyphBitmap(const uint8_t* bitmap, const int width, const int height,
                                  const glyphBitmap::Frame& frame, const bool twoBit, const RenderMode mode,
                                  const bool state) const {
  // Apply the logical clip rectangle before rotating, in glyph-local pixels.
  glyphBitmap::Clip clip{0, 0, width, height};
  if (textClipActive_) {
    glyphBitmap::clipToRect(frame, textClipLeft_, textClipTop_, textClipRight_, textClipBottom_, clip);
  }

#if CROSSINK_HAS_NATIVE_GRAY16
  if (nativeGrayActive_ && mode == BW) {
    for (int row = clip.top; row < clip.bottom; ++row) {
      for (int col = clip.left; col < clip.right; ++col) {
        const int i = row * width + col;
        const uint8_t coverage =
            twoBit ? (bitmap[i >> 2] >> (6 - (i & 3) * 2)) & 3 : ((bitmap[i >> 3] & (0x80 >> (i & 7))) ? 3 : 0);
        if (coverage == 0) continue;
        drawNativeGrayGlyphPixel(frame.x + col * frame.dxX + row * frame.dyX,
                                 frame.y + col * frame.dxY + row * frame.dyY, coverage, state);
      }
    }
    return;
  }
#endif
  const auto target = glyphTarget(*this, frame, orientation, panelWidth, panelHeight, panelWidthBytes);
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (grayPairMsb_) {
    glyphBitmap::drawGrayPair(bitmap, width, height, twoBit, state, target, grayPairMsb_, clip, textDarkness_);
    return;
  }
#endif
  glyphBitmap::draw(bitmap, width, height, twoBit, glyphPlane(mode), state, target, clip, absoluteGrayPlanes,
                    textDarkness_);
}

#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
void GfxRenderer::drawGrayPairFontPixel(int x, int y, const uint8_t coverage) const {
  if (coverage == 2) {
    drawPixel(x, y, false);  // Dark gray writes both overlay masks.
  } else if (coverage == 1) {
    // Light gray only updates MSB. Reuse ordinary rotation and clip handling.
    auto* const low = _stripBuf;
    auto* const high = grayPairMsb_;
    _stripBuf = high;
    grayPairMsb_ = nullptr;
    drawPixel(x, y, false);
    grayPairMsb_ = high;
    _stripBuf = low;
  }
}
#endif

// IMPORTANT: This function is in critical rendering path and is called for every pixel. Please keep it as simple and
// efficient as possible.
bool GfxRenderer::isPixelBlack(const int x, const int y) const {
  int phyX = 0;
  int phyY = 0;
  rotateCoordinates(orientation, x, y, &phyX, &phyY, panelWidth, panelHeight);
  if (phyX < 0 || phyX >= panelWidth || phyY < 0 || phyY >= panelHeight) {
    return false;
  }

  const uint8_t* target = frameBuffer;
  uint32_t rowY = static_cast<uint32_t>(phyY);
  if (_stripActive) {
    if (phyY < _stripY0 || phyY >= _stripY0 + _stripRows) {
      return false;
    }
    target = _stripBuf;
    rowY = static_cast<uint32_t>(phyY - _stripY0);
  }

  const uint32_t byteIndex = rowY * panelWidthBytes + (phyX / 8);
  const uint8_t bitPosition = 7 - (phyX % 8);
  return (target[byteIndex] & (1 << bitPosition)) == 0;
}

// Check a logical rectangle in framebuffer bytes, including only the requested
// bits in the first and last bytes. Off-screen pixels and absent strip rows are white.
bool GfxRenderer::hasBlackPixels(int x, int y, int width, int height) const {
  if (width <= 0 || height <= 0) return false;
  int x0, y0, x1, y1;
  rotateCoordinates(orientation, x, y, &x0, &y0, panelWidth, panelHeight);
  rotateCoordinates(orientation, x + width - 1, y + height - 1, &x1, &y1, panelWidth, panelHeight);
  const int left = std::max(0, std::min(x0, x1));
  const int right = std::min<int>(panelWidth - 1, std::max(x0, x1));
  const int origin = getWriteOriginY();
  const int top = std::max(origin, std::min(y0, y1));
  const int bottom = std::min(origin + getWriteRows() - 1, std::max(y0, y1));
  if (left > right || top > bottom) return false;

  const int first = left / 8, last = right / 8;
  const uint8_t leftMask = 0xff >> (left % 8);
  const uint8_t rightMask = 0xff << (7 - right % 8);
  const uint8_t* row = getWriteTarget() + (top - origin) * panelWidthBytes;
  for (int py = top; py <= bottom; ++py) {
    if (first == last) {
      if (~row[first] & leftMask & rightMask) return true;
    } else {
      if ((~row[first] & leftMask) || (~row[last] & rightMask)) return true;
      for (int i = first + 1; i < last; ++i) {
        if (row[i] != 0xff) return true;
      }
    }
    row += panelWidthBytes;
  }
  return false;
}

void GfxRenderer::drawPixel(const int x, const int y, const bool state) const {
  if (textClipActive_ && (x < textClipLeft_ || x >= textClipRight_ || y < textClipTop_ || y >= textClipBottom_)) {
    return;
  }

  int phyX = 0;
  int phyY = 0;

  // Note: this call should be inlined for better performance
  rotateCoordinates(orientation, x, y, &phyX, &phyY, panelWidth, panelHeight);

  // Text glyphs and shapes may cross a clipping edge. This is a per-pixel hot
  // path, so logging here can turn one off-screen glyph into thousands of slow
  // serial writes and starve input/power handling for minutes.
  if (phyX < 0 || phyX >= panelWidth || phyY < 0 || phyY >= panelHeight) {
    return;
  }

  // Tiled grayscale: redirect writes to the strip scratch and clip to the
  // current band. Single predictable branch on the hot per-pixel path.
  uint8_t* target = frameBuffer;
  uint32_t rowY = static_cast<uint32_t>(phyY);
  if (_stripActive) {
    if (phyY < _stripY0 || phyY >= _stripY0 + _stripRows) {
      return;  // pixel outside the band currently being rendered
    }
    target = _stripBuf;
    rowY = static_cast<uint32_t>(phyY - _stripY0);
  }

#if CROSSINK_HAS_NATIVE_GRAY16
  if (nativeGrayActive_ && !_stripActive) nativeGrayInk_[static_cast<size_t>(phyY) * panelWidth + phyX] = 0xff;
#endif

  // Calculate byte position and bit position
  const uint32_t byteIndex = rowY * panelWidthBytes + (phyX / 8);
  const uint8_t bitPosition = 7 - (phyX % 8);  // MSB first
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (grayPairMsb_) {
    const uint8_t mask = 1u << bitPosition;
    if (state)
      grayPairMsb_[byteIndex] &= static_cast<uint8_t>(~mask);
    else
      grayPairMsb_[byteIndex] |= mask;
  }
#endif

  if (state) {
    target[byteIndex] &= ~(1 << bitPosition);  // Clear bit
  } else {
    target[byteIndex] |= 1 << bitPosition;  // Set bit
  }
}

namespace {

// Recognizes lowercase codepoints eligible for small-caps scaling: ASCII plus the
// accented Latin (Latin-1 Supplement, Latin Extended-A), Greek, and Cyrillic
// letters actually shipped in this repo's font builds (see EpdFont/scripts/
// fontconvert.py and fontconvert_sdcard.py's latin-ext/greek/cyrillic intervals).
// Ranges without a clean, single-codepoint uppercase pair (e.g. ß, digraphs) are
// left unscaled rather than guessed at.
bool isSmallCapsLowercase(const EpdFontFamily::Style style, const uint32_t cp) {
  if ((style & EpdFontFamily::SMALL_CAPS) == 0) return false;
  if (cp >= 'a' && cp <= 'z') return true;
  // Latin-1 Supplement: à-ö, ø-þ (÷ at 0x00F7 is not a letter), plus ÿ (paired below).
  if ((cp >= 0x00E0 && cp <= 0x00F6) || (cp >= 0x00F8 && cp <= 0x00FE) || cp == 0x00FF) return true;
  // Latin Extended-A: alternating lower/upper pairs, plus the ź/ż/ž tail whose
  // parity flips after the standalone Ÿ at 0x0178.
  if (cp >= 0x0101 && cp <= 0x0177 && (cp & 1) != 0) return true;
  if (cp == 0x017A || cp == 0x017C || cp == 0x017E) return true;
  // Greek: α-ω, including final sigma ς (mapped to Σ, not the unassigned 0x03A2).
  if (cp >= 0x03B1 && cp <= 0x03C9) return true;
  // Cyrillic: а-я, the ѐ-џ supplement row (Ukrainian є/і/ї among them), and ґ.
  if ((cp >= 0x0430 && cp <= 0x044F) || (cp >= 0x0450 && cp <= 0x045F) || cp == 0x0491) return true;
  return false;
}

uint32_t smallCapsUppercaseCodepoint(const uint32_t cp) {
  if (cp >= 'a' && cp <= 'z') return cp - ('a' - 'A');
  if (cp == 0x00FF) return 0x0178;                     // ÿ -> Ÿ (not contiguous with à-þ)
  if (cp >= 0x00E0 && cp <= 0x00FE) return cp - 0x20;  // à-þ
  if (cp >= 0x0101 && cp <= 0x0177) return cp - 1;     // Latin Extended-A pairs
  if (cp == 0x017A) return 0x0179;                     // ź -> Ź
  if (cp == 0x017C) return 0x017B;                     // ż -> Ż
  if (cp == 0x017E) return 0x017D;                     // ž -> Ž
  if (cp == 0x03C2) return 0x03A3;                     // ς -> Σ (final sigma)
  if (cp >= 0x03B1 && cp <= 0x03C9) return cp - 0x20;  // Greek base letters
  if (cp == 0x0491) return 0x0490;                     // ґ -> Ґ
  if (cp >= 0x0450 && cp <= 0x045F) return cp - 0x50;  // Cyrillic supplement row
  return cp - 0x20;                                    // Cyrillic main block (а-я)
}

const char* resolveBidiText(const char* text, std::string& visualBuffer, const BidiUtils::BidiBaseDir baseDir) {
  if (BidiUtils::applyBidiVisual(text, visualBuffer, static_cast<int>(baseDir)) && !visualBuffer.empty()) {
    return visualBuffer.c_str();
  }
  return text;
}

// Replaces codepoints in the shaping-token planes (ShapingTokens.h) with
// U+FFFD, the glyph fonts draw for a codepoint they lack, so the draw loops
// never read text as tokens. Only called for text utf8ScanText() found them in.
const char* replaceTokenPlanes(const char* text, std::string& visualBuffer) {
  std::string replaced;
  replaced.reserve(strlen(text));
  const auto* p = reinterpret_cast<const unsigned char*>(text);
  while (*p) {
    const unsigned char* start = p;
    if (shaping::inTokenPlanes(utf8NextCodepoint(&p))) {
      utf8AppendCodepoint(REPLACEMENT_GLYPH, replaced);
    } else {
      replaced.append(reinterpret_cast<const char*>(start), p - start);
    }
  }
  visualBuffer.swap(replaced);
  return visualBuffer.c_str();
}

// Draw, measure and prewarm all consume this stream, so every path sees the
// same bidi-reordered, Arabic-shaped codepoints and, for complex scripts, the
// same shaped glyph tokens. `shapingFont` is the resolved font the stream will
// be drawn with: glyph tokens are only meaningful to the font that made them.
// Fonts that cannot shape fall back to reordering Indic vowel signs. `text`
// contains a complex script (utf8ScanText).
VisualText resolveComplexText(const char* text, std::string& visualBuffer, const EpdFontData* shapingFont) {
  std::string rewritten;
  const bool shaped = shapingFont != nullptr && shapingFont->shapeHandler != nullptr &&
                      shapingFont->shapeHandler(shapingFont->glyphMissCtx, text, &rewritten);
  if (!shaped && !indicReorderForDisplay(text, rewritten)) return {text, false};
  visualBuffer.swap(rewritten);
  return {visualBuffer.c_str(), shaped};
}

VisualText resolveVisualText(const char* text, std::string& visualBuffer, const BidiUtils::BidiBaseDir baseDir,
                             const std::map<int, EpdFontFamily>& fonts, const int fontId,
                             const EpdFontFamily::Style style) {
  if (!text || *text == '\0') return {text, false};
  // Bidi reorders and mirrors codepoints but adds none from these ranges.
  const Utf8TextScan scan = utf8ScanText(text);
  const char* plain =
      scan.rtl || baseDir == BidiUtils::BidiBaseDir::RTL ? resolveBidiText(text, visualBuffer, baseDir) : text;
  if (scan.tokenPlanes) plain = replaceTokenPlanes(plain, visualBuffer);
  if (!scan.complexScript) return {plain, false};
  const auto font = fonts.find(fontId);
  return resolveComplexText(plain, visualBuffer, font == fonts.end() ? nullptr : font->second.shapingData(style));
}

}  // namespace

int GfxRenderer::getTextWidth(const int fontId, const char* text, const EpdFontFamily::Style style,
                              const BidiUtils::BidiBaseDir baseDir, const int8_t characterSpacing) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  if (text == nullptr || *text == '\0') {
    return 0;
  }

  prepareFilenameText(fontId, text, style);
  const auto size = bitmapTextSize(fontId);
  const int resolvedFontId = size.sourceId;
  const auto sdIt = sdCardFonts_.find(resolvedFontId);
  SdCardFont::MetricsScope metrics(sdIt == sdCardFonts_.end() ? nullptr : sdIt->second);

  std::string visualBuffer;
  const auto visual = resolveVisualText(text, visualBuffer, baseDir, fontMap, resolvedFontId, style);
  const char* textCursor = visual.text;
  if (visual.shaped || characterSpacing || (style & EpdFontFamily::SMALL_CAPS) != 0) {
    return getTextAdvanceX(fontId, text, style, 0, characterSpacing, textCursor);
  }

  // SD-card fonts can measure from their persistent advance table during layout.
  if (sdIt != sdCardFonts_.end() && sdIt->second->hasAdvanceTable()) {
    int32_t widthFP = 0;
    const uint8_t styleIdx = resolveSdCardStyle(*sdIt->second, style);
    const auto fontIt = fontMap.find(resolvedFontId);
    if (fontIt == fontMap.end()) {
      LOG_ERR("GFX", "Font %d not found", resolvedFontId);
      return 0;
    }
    const auto& font = fontIt->second;
    while (uint32_t cp = utf8NextCodepoint(reinterpret_cast<const uint8_t**>(&textCursor))) {
      if (utf8IsVariationSelector(cp)) continue;
      widthFP += resolveSdCardAdvanceFP(*sdIt->second, font, cp, style, styleIdx);
    }
    return size.scale(fp4::toPixel(widthFP));
  }

  const auto fontIt = fontMap.find(resolvedFontId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", resolvedFontId);
    return 0;
  }

  int w = 0, h = 0;
  fontIt->second.getTextDimensions(textCursor, &w, &h, style);
  return size.scale(w);
}

void GfxRenderer::selectRuledFont(int fontId) const {
  if (ruledFontCached_ && ruledFontId_ == fontId) return;
  ruledFontId_ = fontId;
  latinBodyValid_ = false;
  latinLetters_.fill({});
  ruledFontCached_ = true;
}

bool GfxRenderer::getLatinBodyBounds(int fontId, TextVerticalBounds& body, TextVerticalBounds& extent) const {
  EpdGlyph decoded;
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const std::lock_guard<std::mutex> lock(ruledFontMutex_);
  selectRuledFont(fontId);
  if (latinBodyValid_) {
    body = latinBody_;
    extent = latinExtent_;
    return true;
  }
  const auto failures = EpdFont::glyphLookupFailureCount();
  const auto size = bitmapTextSize(fontId);
  const auto it = fontMap.find(size.sourceId);
  if (it == fontMap.end()) return false;
  const auto sd = sdCardFonts_.find(size.sourceId);
  SdCardFont::MetricsScope metrics(sd == sdCardFonts_.end() ? nullptr : sd->second);
  const auto& font = it->second;
  const int baseline = font.getData(EpdFontFamily::REGULAR)->ascender;
  // The h stem spans the ordinary ascender-to-baseline band without a tail.
  const auto* stem = font.findGlyphData(decoded, 'h').glyph;
  if (!stem || !stem->width || !stem->height || stem->top <= 0) return false;
  body = {baseline - stem->top, baseline};
  extent = body;
  // Paired punctuation often reaches higher than capitals and lower than the baseline.
  for (const char cp : {'H', 'l', 'f', 'j', 'g', '(', ')', '[', ']'}) {
    const auto* glyph = font.findGlyphData(decoded, cp).glyph;
    if (glyph && glyph->width) extent.include(baseline - glyph->top, glyph->height);
  }
  body = {size.scale(body.top), size.scale(body.bottom)};
  extent = {size.scale(extent.top), size.scale(extent.bottom)};
  // A transient SD or scalable-font miss can leave the sampled extent incomplete.
  if (EpdFont::glyphLookupFailureCount() == failures) {
    latinBody_ = body;
    latinExtent_ = extent;
    latinBodyValid_ = true;
  }
  return true;
}

GfxRenderer::TextVerticalBounds GfxRenderer::getTextVerticalBounds(const int fontId, const char* text,
                                                                   EpdFontFamily::Style style,
                                                                   BidiUtils::BidiBaseDir baseDir, int8_t spacing,
                                                                   const char* display) const {
  TextVerticalBounds bounds;
  if (!text || !*text) return bounds;
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  prepareFilenameText(fontId, text, style);
  const auto sd = sdCardFonts_.find(bitmapTextSize(fontId).sourceId);
  SdCardFont::MetricsScope metrics(sd == sdCardFonts_.end() ? nullptr : sd->second);
  if (style == EpdFontFamily::REGULAR) {
    const std::lock_guard<std::mutex> lock(ruledFontMutex_);
    selectRuledFont(fontId);
    drawOrMeasureText(fontId, 0, 0, text, true, style, baseDir, spacing, &bounds, display, latinLetters_.data());
  } else {
    drawOrMeasureText(fontId, 0, 0, text, true, style, baseDir, spacing, &bounds, display);
  }
  return bounds;
}

void GfxRenderer::drawCenteredText(const int fontId, const int y, const char* text, const bool black,
                                   const EpdFontFamily::Style style, const BidiUtils::BidiBaseDir baseDir) const {
  const int x = (getScreenWidth() - getTextWidth(fontId, text, style, baseDir)) / 2;
  drawText(fontId, x, y, text, black, style, baseDir);
}

void GfxRenderer::beginTextClip(const int x, const int y, const int width, const int height) const {
  assert(!textClipActive_ && "nested GfxRenderer text clips are not supported");
  textClipActive_ = true;
  textClipLeft_ = x;
  textClipTop_ = y;
  textClipRight_ = x + std::max(0, width);
  textClipBottom_ = y + std::max(0, height);
}

void GfxRenderer::endTextClip() const {
  assert(textClipActive_ && "GfxRenderer text clip ended without begin");
  textClipActive_ = false;
}

void GfxRenderer::drawText(const int fontId, const int x, const int y, const char* text, const bool black,
                           const EpdFontFamily::Style style, const BidiUtils::BidiBaseDir baseDir,
                           const int8_t characterSpacing, const char* display) const {
  drawOrMeasureText(fontId, x, y, text, black, style, baseDir, characterSpacing, nullptr, display);
}

void GfxRenderer::drawOrMeasureText(const int fontId, const int x, const int y, const char* text, const bool black,
                                    const EpdFontFamily::Style style, const BidiUtils::BidiBaseDir baseDir,
                                    const int8_t characterSpacing, TextVerticalBounds* bounds, const char* display,
                                    LetterInk* letters) const {
  EpdGlyph decoded;
  // cannot draw a NULL / empty string
  if (text == nullptr || *text == '\0') {
    return;
  }

  prepareFilenameText(fontId, text, style);
  const auto size = bitmapTextSize(fontId);
  const int resolvedFontId = size.sourceId;
  const int yPos = y + getFontAscenderSize(resolvedFontId);
  int lastBaseX = x;
  int lastBaseLeft = 0;
  int lastBaseWidth = 0;
  int lastBaseTop = 0;
  int32_t prevAdvanceFP = 0;  // 12.4 fixed-point: prev glyph's advance + next kern for snap

  std::string visualBuffer;
  const auto visual = display ? VisualText{display, true}
                              : resolveVisualText(text, visualBuffer, baseDir, fontMap, resolvedFontId, style);
  const char* textCursor = visual.text;
  if (!bounds && fontCacheManager_ && fontCacheManager_->isScanning()) {
    fontCacheManager_->recordText(textCursor, resolvedFontId, style);
    return;
  }

#if CROSSINK_SCALABLE_FONTS
  // One lock for the whole word, instead of several for each letter.
  ScalableFontAccess access;
#endif
  const auto fontIt = fontMap.find(resolvedFontId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", resolvedFontId);
    return;
  }
  const auto& font = fontIt->second;
  const auto scaledX = [size, x](int sourceX) { return x + size.scale(sourceX - x); };
  const auto scaledY = [size, y](int sourceY) { return y + size.scale(sourceY - y); };
  const auto includeInk = [&](int top, int height) {
    const int scaledTop = scaledY(top);
    bounds->include(scaledTop, scaledY(top + height) - scaledTop);
  };
  const auto drawGlyph = [&](uint32_t cp, int cursorX, int baseline, bool supSub, bool smallCaps = false) {
#if !CROSSINK_SCALABLE_FONTS
    if (size.enlarged()) {
      const auto data = font.getGlyphData(decoded, cp, style);
      if (!data.glyph || !data.glyph->width || !data.glyph->height) return;
      const auto bearing = [supSub, smallCaps](int value) {
        return supSub ? value / 2 : smallCaps ? scaleSmallCapsMetric(value) : value;
      };
      const auto extent = [supSub, smallCaps](int value) {
        return supSub ? (value + 1) / 2 : smallCaps ? smallCapsScaledExtent(value) : value;
      };
      const int sourceLeft = cursorX + bearing(data.glyph->left);
      const int sourceTop = baseline - bearing(data.glyph->top);
      const int left = scaledX(sourceLeft);
      const int top = scaledY(sourceTop);
      drawEnlargedGlyph(*this, renderMode, data, left, top, scaledX(sourceLeft + extent(data.glyph->width)) - left,
                        scaledY(sourceTop + extent(data.glyph->height)) - top, black);
      return;
    }
#endif
    if (supSub)
      renderCharScaled(*this, renderMode, font, cp, cursorX, baseline, black, style);
    else if (smallCaps)
      renderCharSmallCaps(*this, renderMode, font, cp, cursorX, baseline, black, style);
    else
      renderCharImpl<TextRotation::None>(*this, renderMode, font, cp, cursorX, baseline, black, style);
  };
  const auto scaledSynthetic = [&](SyntheticSolidGlyphMetrics metrics, int cursorX, int baseline) {
    metrics.width = scaledX(cursorX + metrics.left + metrics.width) - scaledX(cursorX + metrics.left);
    metrics.height = scaledY(baseline - metrics.top + metrics.height) - scaledY(baseline - metrics.top);
    metrics.left = scaledX(cursorX + metrics.left) - scaledX(cursorX);
    metrics.top = scaledY(baseline) - scaledY(baseline - metrics.top);
    return metrics;
  };

#if CROSSINK_SCALABLE_FONTS
  if (letters && font.getData(style)->dynamicGlyphHandler) letters = nullptr;
#endif
  shaping::PendingGlyph position;
  uint32_t cp;
  int trackingGaps = 0;
  uint32_t prevCp = 0;
  bool prevScaledSmallCap = false;
  while ((cp = utf8NextCodepoint(reinterpret_cast<const uint8_t**>(&textCursor)))) {
    if (visual.shaped && position.consume(cp)) continue;
    if (visual.shaped && shaping::isGlyphToken(cp)) {
      if (prevCp) lastBaseX += fp4::toPixel(prevAdvanceFP);
      const bool scaled = (style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0;
      const int gx = lastBaseX + (scaled ? position.dx / 2 : position.dx);
      const int gy = yPos + (scaled ? position.dy / 2 : position.dy);
      const auto* glyph = font.getGlyph(decoded, cp, style);
      const int advance = position.advanceOr(glyph ? glyph->advanceX : 0);
      prevAdvanceFP = scaled ? halfAdvanceFP(advance) : advance;
      if (glyph && glyph->width && glyph->height) {
        if (bounds)
          includeInk(gy - (scaled ? glyph->top / 2 : glyph->top), scaled ? (glyph->height + 1) / 2 : glyph->height);
        else
          drawGlyph(cp, gx, gy, scaled);
      }
      position.reset();
      prevScaledSmallCap = false;
      prevCp = cp;
      continue;
    }
    if (utf8IsVariationSelector(cp)) continue;

    if (utf8IsCombiningMark(cp) || BidiUtils::isTransparentMark(cp)) {
      const EpdGlyph* combiningGlyph = font.getGlyph(decoded, cp, style);
      if (!combiningGlyph) continue;
      const auto anchor = combiningMark::anchorFor(cp);
      const int raiseBy =
          combiningMark::raiseAboveBase(anchor, combiningGlyph->top, combiningGlyph->height, lastBaseTop);
      const int combiningX = combiningMark::anchorOver(anchor, lastBaseX, lastBaseLeft, lastBaseWidth,
                                                       combiningGlyph->left, combiningGlyph->width);
      if (bounds) {
        if (combiningGlyph->width) includeInk(yPos - raiseBy - combiningGlyph->top, combiningGlyph->height);
      } else
        drawGlyph(cp, combiningX, yPos - raiseBy, false);
      continue;
    }

    const bool scaledSmallCap = isSmallCapsLowercase(style, cp);
    if (scaledSmallCap) {
      cp = smallCapsUppercaseCodepoint(cp);
    } else if (characterSpacing == 0) {
      cp = font.applyLigatures(cp, textCursor, style);
    }
    // A vertical-only measurement can consume the resolved metrics directly.
    // Do not carry an on-demand glyph pointer across the drawing path's kerning or raster lookups.
    // After ligature substitution, ordinary letters have the same vertical ink in
    // every word. Combining marks still need the preceding base glyph's original top.
    LetterInk* letter = letters && cp >= 32 && cp <= 126 ? &letters[cp - 32] : nullptr;
    if (letter && letter->encodedTop) {
      lastBaseTop = letter->encodedTop - 128;
      includeInk(yPos - lastBaseTop, letter->height);
      prevCp = cp;
      continue;
    }
    const uint32_t originalCp = cp;
    const auto failures = letter ? EpdFont::glyphLookupFailureCount() : 0;
    const EpdGlyph* measuredGlyph = nullptr;
    cp = font.getFallbackCodepoint(decoded, cp, style, bounds ? &measuredGlyph : nullptr);
    if (letter && measuredGlyph && cp == originalCp && measuredGlyph->top >= -127 && measuredGlyph->top <= 127 &&
        failures == EpdFont::glyphLookupFailureCount()) {
      letter->encodedTop = static_cast<uint8_t>(measuredGlyph->top + 128);
      letter->height = measuredGlyph->width ? measuredGlyph->height : 0;
    }
    const bool hasRealGlyph =
        bounds ? measuredGlyph != nullptr : font.findGlyphData(decoded, cp, style).glyph != nullptr;

    // Differential rounding: snap (previous advance + current kern) as one unit so
    // identical character pairs always produce the same pixel step regardless of
    // where they fall on the line.
    if (!bounds && prevCp != 0) {
      int32_t kernFP = shaping::isGlyphToken(prevCp) ? 0 : font.getKerning(prevCp, cp, style);  // 4.4 fixed-point kern
      if (prevScaledSmallCap || scaledSmallCap) {
        kernFP = smallCapsAdvanceFP(kernFP);
      }
      if (characterSpacing != 0 && characterSpacingBoundary(prevCp, cp)) {
        lastBaseX += characterSpacingPixels(trackingGaps + 1, characterSpacing) -
                     characterSpacingPixels(trackingGaps, characterSpacing);
        ++trackingGaps;
      }
      lastBaseX += fp4::toPixel(prevAdvanceFP + kernFP);  // snap 12.4 fixed-point to nearest pixel
    }

    if (syntheticGlyph::isBlankSpace(cp, hasRealGlyph)) {
      if (!bounds) prevAdvanceFP = font.getSpaceAdvanceX(cp, style);
      if ((style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0) prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
      lastBaseLeft = 0;
      lastBaseWidth = 0;
      lastBaseTop = 0;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isSolid(cp)) {
      const auto metrics = getSyntheticSolidGlyphMetrics(font, style, cp);
      if (bounds)
        includeInk(yPos - metrics.top, metrics.height);
      else
        fillSyntheticSolidGlyph(*this, scaledSynthetic(metrics, lastBaseX, yPos), scaledX(lastBaseX), scaledY(yPos),
                                black);
      lastBaseLeft = metrics.left;
      lastBaseWidth = metrics.width;
      lastBaseTop = metrics.top;
      prevAdvanceFP = metrics.advanceX;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isGreekFallback(cp)) {
      const auto metrics = getSyntheticGreekGlyphMetrics(font, style, cp);
      if (bounds)
        includeInk(yPos - metrics.top, metrics.height);
      else
        drawSyntheticGreekGlyph(*this, scaledSynthetic(metrics, lastBaseX, yPos), cp, scaledX(lastBaseX), scaledY(yPos),
                                black);
      lastBaseLeft = metrics.left;
      lastBaseWidth = metrics.width;
      lastBaseTop = metrics.top;
      prevAdvanceFP = metrics.advanceX;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isReplacementFallback(cp)) {
      const auto metrics = getSyntheticReplacementGlyphMetrics(font, style);
      if (bounds)
        includeInk(yPos - metrics.top, metrics.height);
      else
        drawSyntheticReplacementGlyph(*this, scaledSynthetic(metrics, lastBaseX, yPos), scaledX(lastBaseX),
                                      scaledY(yPos), black);
      lastBaseLeft = metrics.left;
      lastBaseWidth = metrics.width;
      lastBaseTop = metrics.top;
      prevAdvanceFP = metrics.advanceX;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    const EpdGlyph* glyph = bounds ? measuredGlyph : font.getGlyph(decoded, cp, style);

    if (!glyph) {
      // Advance was already flushed into lastBaseX above; clear base metrics so the
      // next character does not kern or attach to stale state.
      prevAdvanceFP = 0;
      lastBaseLeft = 0;
      lastBaseWidth = 0;
      lastBaseTop = 0;
      prevCp = 0;
      prevScaledSmallCap = false;
      continue;
    }

    lastBaseLeft = glyph->left;
    lastBaseWidth = glyph->width;
    lastBaseTop = glyph->top;
    prevAdvanceFP = glyph->advanceX;  // 12.4 fixed-point

    const bool isSupSub = (style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0;
    if (isSupSub) {
      prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
    } else if (scaledSmallCap) {
      prevAdvanceFP = smallCapsAdvanceFP(prevAdvanceFP);
    }

    if (bounds) {
      if (!glyph->width || !glyph->height) continue;
      const int top = isSupSub ? glyph->top / 2 : scaledSmallCap ? scaleSmallCapsMetric(glyph->top) : glyph->top;
      const int height = isSupSub         ? (glyph->height + 1) / 2
                         : scaledSmallCap ? smallCapsScaledExtent(glyph->height)
                                          : glyph->height;
      includeInk(yPos - top, height);
    } else {
      // yPos already carries the vertical offset applied by TextBlock::render().
      drawGlyph(cp, lastBaseX, yPos, isSupSub, scaledSmallCap);
    }
    prevCp = cp;
    prevScaledSmallCap = scaledSmallCap;
  }
}

void GfxRenderer::drawLine(int x1, int y1, int x2, int y2, const bool state) const {
  recordTextBounds(x1, y1, x2, y2);
  if (fontCacheManager_ && fontCacheManager_->isScanning()) return;
  const int sw = getScreenWidth();
  const int sh = getScreenHeight();
  if (x1 == x2) {
    if (x1 < 0 || x1 >= sw) return;
    if (y2 < y1) std::swap(y1, y2);
    y1 = std::max(y1, 0);
    y2 = std::min(y2, sh - 1);
    for (int y = y1; y <= y2; y++) {
      drawPixel(x1, y, state);
    }
  } else if (y1 == y2) {
    if (y1 < 0 || y1 >= sh) return;
    if (x2 < x1) std::swap(x1, x2);
    x1 = std::max(x1, 0);
    x2 = std::min(x2, sw - 1);
    for (int x = x1; x <= x2; x++) {
      drawPixel(x, y1, state);
    }
  } else {
    // Bresenham's line algorithm — integer arithmetic only
    int dx = x2 - x1;
    int dy = y2 - y1;
    int sx = (dx > 0) ? 1 : -1;
    int sy = (dy > 0) ? 1 : -1;
    dx = sx * dx;  // abs
    dy = sy * dy;  // abs

    int err = dx - dy;
    while (true) {
      drawPixel(x1, y1, state);
      if (x1 == x2 && y1 == y2) break;
      int e2 = 2 * err;
      if (e2 > -dy) {
        err -= dy;
        x1 += sx;
      }
      if (e2 < dx) {
        err += dx;
        y1 += sy;
      }
    }
  }
}

void GfxRenderer::drawLine(int x1, int y1, int x2, int y2, const int lineWidth, const bool state) const {
  for (int i = 0; i < lineWidth; i++) {
    drawLine(x1, y1 + i, x2, y2 + i, state);
  }
}

void GfxRenderer::drawRect(const int x, const int y, const int width, const int height, const bool state) const {
  drawLine(x, y, x + width - 1, y, state);
  drawLine(x + width - 1, y, x + width - 1, y + height - 1, state);
  drawLine(x + width - 1, y + height - 1, x, y + height - 1, state);
  drawLine(x, y, x, y + height - 1, state);
}

// Border is inside the rectangle
void GfxRenderer::drawRect(const int x, const int y, const int width, const int height, const int lineWidth,
                           const bool state) const {
  // Keep the border inside [x, x+width) like the thin overload: the previous
  // right/bottom edges at x+width / y+height sat one pixel outside the rect,
  // so stroked boxes looked shifted against fills computed from the rect.
  for (int i = 0; i < lineWidth; i++) {
    drawLine(x + i, y + i, x + width - 1 - i, y + i, state);
    drawLine(x + width - 1 - i, y + i, x + width - 1 - i, y + height - 1 - i, state);
    drawLine(x + width - 1 - i, y + height - 1 - i, x + i, y + height - 1 - i, state);
    drawLine(x + i, y + height - 1 - i, x + i, y + i, state);
  }
}

void GfxRenderer::drawArc(const int maxRadius, const int cx, const int cy, const int xDir, const int yDir,
                          const int lineWidth, const bool state) const {
  const int stroke = std::min(lineWidth, maxRadius);
  const int innerRadius = std::max(maxRadius - stroke, 0);
  const int outerRadius = maxRadius;

  if (outerRadius <= 0) {
    return;
  }

  const int outerRadiusSq = outerRadius * outerRadius;
  const int innerRadiusSq = innerRadius * innerRadius;

  int xOuter = outerRadius;
  int xInner = innerRadius;

  for (int dy = 0; dy <= outerRadius; ++dy) {
    while (xOuter > 0 && (xOuter * xOuter + dy * dy) > outerRadiusSq) {
      --xOuter;
    }
    // Keep the smallest x that still lies outside/at the inner radius,
    // i.e. (x^2 + y^2) >= innerRadiusSq.
    while (xInner > 0 && ((xInner - 1) * (xInner - 1) + dy * dy) >= innerRadiusSq) {
      --xInner;
    }

    if (xOuter < xInner) {
      continue;
    }

    const int x0 = cx + xDir * xInner;
    const int x1 = cx + xDir * xOuter;
    const int left = std::min(x0, x1);
    const int width = std::abs(x1 - x0) + 1;
    const int py = cy + yDir * dy;

    if (width > 0) {
      fillRect(left, py, width, 1, state);
    }
  }
};

// Border is inside the rectangle, rounded corners
void GfxRenderer::drawRoundedRect(const int x, const int y, const int width, const int height, const int lineWidth,
                                  const int cornerRadius, bool state) const {
  drawRoundedRect(x, y, width, height, lineWidth, cornerRadius, true, true, true, true, state);
}

// Border is inside the rectangle, rounded corners
void GfxRenderer::drawRoundedRect(const int x, const int y, const int width, const int height, const int lineWidth,
                                  const int cornerRadius, bool roundTopLeft, bool roundTopRight, bool roundBottomLeft,
                                  bool roundBottomRight, bool state) const {
  if (lineWidth <= 0 || width <= 0 || height <= 0) {
    return;
  }

  const int maxRadius = std::min({cornerRadius, width / 2, height / 2});
  if (maxRadius <= 0) {
    drawRect(x, y, width, height, lineWidth, state);
    return;
  }

  const int stroke = std::min(lineWidth, maxRadius);
  const int right = x + width - 1;
  const int bottom = y + height - 1;

  const int horizontalWidth = width - 2 * maxRadius;
  if (horizontalWidth > 0) {
    if (roundTopLeft || roundTopRight) {
      fillRect(x + maxRadius, y, horizontalWidth, stroke, state);
    }
    if (roundBottomLeft || roundBottomRight) {
      fillRect(x + maxRadius, bottom - stroke + 1, horizontalWidth, stroke, state);
    }
  }

  const int verticalHeight = height - 2 * maxRadius;
  if (verticalHeight > 0) {
    if (roundTopLeft || roundBottomLeft) {
      fillRect(x, y + maxRadius, stroke, verticalHeight, state);
    }
    if (roundTopRight || roundBottomRight) {
      fillRect(right - stroke + 1, y + maxRadius, stroke, verticalHeight, state);
    }
  }

  if (roundTopLeft) {
    drawArc(maxRadius, x + maxRadius, y + maxRadius, -1, -1, lineWidth, state);
  }
  if (roundTopRight) {
    drawArc(maxRadius, right - maxRadius, y + maxRadius, 1, -1, lineWidth, state);
  }
  if (roundBottomRight) {
    drawArc(maxRadius, right - maxRadius, bottom - maxRadius, 1, 1, lineWidth, state);
  }
  if (roundBottomLeft) {
    drawArc(maxRadius, x + maxRadius, bottom - maxRadius, -1, 1, lineWidth, state);
  }
}

void GfxRenderer::fillRect(const int x, const int y, const int width, const int height, const bool state) const {
  if (state) {
    fillRectImpl<Color::Black>(x, y, width, height);
  } else {
    fillRectImpl<Color::White>(x, y, width, height);
  }
}

// NOTE: Those are in critical path, and need to be templated to avoid runtime checks for every pixel.
// Any branching must be done outside the loops to avoid performance degradation.
template <>
void GfxRenderer::drawPixelDither<Color::Clear>(const int x, const int y) const {
  // Do nothing
}

template <>
void GfxRenderer::drawPixelDither<Color::Black>(const int x, const int y) const {
  drawPixel(x, y, true);
}

template <>
void GfxRenderer::drawPixelDither<Color::White>(const int x, const int y) const {
  drawPixel(x, y, false);
}

template <>
void GfxRenderer::drawPixelDither<Color::LightGray>(const int x, const int y) const {
  drawPixel(x, y, x % 2 == 0 && y % 2 == 0);
}

template <>
void GfxRenderer::drawPixelDither<Color::DarkGray>(const int x, const int y) const {
  drawPixel(x, y, (x + y) % 2 == 0);  // TODO: maybe find a better pattern?
}

void GfxRenderer::fillRectDither(const int x, const int y, const int width, const int height, Color color) const {
  switch (color) {
    case Color::Clear:
      break;
    case Color::Black:
      fillRectImpl<Color::Black>(x, y, width, height);
      break;
    case Color::White:
      fillRectImpl<Color::White>(x, y, width, height);
      break;
    case Color::LightGray:
      fillRectImpl<Color::LightGray>(x, y, width, height);
      break;
    case Color::DarkGray:
      fillRectImpl<Color::DarkGray>(x, y, width, height);
      break;
  }
}

template <Color C>
void GfxRenderer::fillRectImpl(const int x, const int y, const int width, const int height) const {
  if constexpr (C == Color::Clear) return;
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (grayPairMsb_) {
    auto* const low = _stripBuf;
    auto* const high = grayPairMsb_;
    grayPairMsb_ = nullptr;
    _stripBuf = high;
    fillRectImpl<C>(x, y, width, height);
    _stripBuf = low;
    fillRectImpl<C>(x, y, width, height);
    grayPairMsb_ = high;
    return;
  }
#endif
  if (width <= 0 || height <= 0) return;
  if (fontCacheManager_ && fontCacheManager_->isScanning()) return;

  recordTextBounds(x, y, x + width - 1, y + height - 1);

  // Clip in logical space.
  const int screenW = getScreenWidth();
  const int screenH = getScreenHeight();
  int lx0 = std::max(0, x);
  int ly0 = std::max(0, y);
  int lx1 = std::min(screenW, x + width);
  int ly1 = std::min(screenH, y + height);
  if (textClipActive_) {
    lx0 = std::max(lx0, textClipLeft_);
    ly0 = std::max(ly0, textClipTop_);
    lx1 = std::min(lx1, textClipRight_);
    ly1 = std::min(ly1, textClipBottom_);
  }
  if (lx0 >= lx1 || ly0 >= ly1) return;

  // Rotate the two opposing logical corners into physical-framebuffer space.
  // The bounding rect in physical space is the rect we need to fill — rotation
  // is rigid (no shear/stretch) so the bbox of the two corners IS the rect.
  int paX, paY, pbX, pbY;
  rotateCoordinates(orientation, lx0, ly0, &paX, &paY, panelWidth, panelHeight);
  rotateCoordinates(orientation, lx1 - 1, ly1 - 1, &pbX, &pbY, panelWidth, panelHeight);

  const int phyX0 = std::min(paX, pbX);
  const int phyX1 = std::max(paX, pbX);  // inclusive
  int phyY0 = std::min(paY, pbY);
  int phyY1 = std::max(paY, pbY);

  // Strip mode: clip Y range to the active band and redirect writes.
  uint8_t* target = getWriteTarget();
  const int originY = getWriteOriginY();
  const int writeRows = getWriteRows();
  phyY0 = std::max(phyY0, originY);
  phyY1 = std::min(phyY1, originY + writeRows - 1);
  if (phyY0 > phyY1) return;

#if CROSSINK_HAS_NATIVE_GRAY16
  if (nativeGrayActive_ && !_stripActive) resetNativeGrayInk(phyX0, phyY0, phyX1, phyY1);
#endif

  // Bit/byte layout: MSB-first within a byte, so phyX → bit (7 - (phyX & 7)).
  // Head and tail masks cover only the in-rect bits of the first/last byte.
  const int byteStart = phyX0 >> 3;
  const int byteEnd = phyX1 >> 3;  // inclusive
  const uint8_t headMask = static_cast<uint8_t>(0xFFu >> (phyX0 & 7));
  const uint8_t tailMask = static_cast<uint8_t>(0xFFu << (7 - (phyX1 & 7)));
  const int32_t panelStride = static_cast<int32_t>(panelWidthBytes);

  if constexpr (C == Color::Black || C == Color::White) {
    // Solid fill. Framebuffer: 0 = black, 1 = white.
    const uint8_t fillByte = (C == Color::Black) ? 0x00u : 0xFFu;
    for (int py = phyY0; py <= phyY1; ++py) {
      uint8_t* row = target + static_cast<int32_t>(py - originY) * panelStride;
      if (byteStart == byteEnd) {
        const uint8_t mask = headMask & tailMask;
        if constexpr (C == Color::Black) {
          row[byteStart] &= static_cast<uint8_t>(~mask);
        } else {
          row[byteStart] |= mask;
        }
      } else {
        if constexpr (C == Color::Black) {
          row[byteStart] &= static_cast<uint8_t>(~headMask);
          if (byteEnd > byteStart + 1) {
            memset(row + byteStart + 1, fillByte, byteEnd - byteStart - 1);
          }
          row[byteEnd] &= static_cast<uint8_t>(~tailMask);
        } else {
          row[byteStart] |= headMask;
          if (byteEnd > byteStart + 1) {
            memset(row + byteStart + 1, fillByte, byteEnd - byteStart - 1);
          }
          row[byteEnd] |= tailMask;
        }
      }
    }
  } else {
    // Dither (LightGray / DarkGray). Both patterns have period 2 in logical
    // (x, y), so per physical row we precompute one byte that represents the
    // pattern across an 8-pixel stretch — every full byte in the row uses
    // that same value.
    //
    // dlxPerPhyX / dlyPerPhyX: how logical (x, y) change as phyX increments
    // along a physical row. Derived from inverting rotateCoordinates.
    int dlxPerPhyX = 0, dlyPerPhyX = 0;
    switch (orientation) {
      case Portrait:
        dlxPerPhyX = 0;
        dlyPerPhyX = 1;
        break;
      case PortraitInverted:
        dlxPerPhyX = 0;
        dlyPerPhyX = -1;
        break;
      case LandscapeClockwise:
        dlxPerPhyX = -1;
        dlyPerPhyX = 0;
        break;
      case LandscapeCounterClockwise:
        dlxPerPhyX = 1;
        dlyPerPhyX = 0;
        break;
    }

    // The dither pattern has period 2 in logical space, and each orientation
    // maps py to logical coords with a fixed parity relationship. The
    // blackMask byte therefore repeats with period 2 in py. Precompute both
    // variants outside the row loop to eliminate the per-row switch + 8-bit
    // construction loop.
    uint8_t blackMasks[2];
    for (int parityIdx = 0; parityIdx < 2; ++parityIdx) {
      const int samplePy = phyY0 + parityIdx;
      int lxBase = 0, lyBase = 0;
      switch (orientation) {
        case Portrait:
          lxBase = panelHeight - 1 - samplePy;
          lyBase = byteStart * 8;
          break;
        case PortraitInverted:
          lxBase = samplePy;
          lyBase = panelWidth - 1 - byteStart * 8;
          break;
        case LandscapeClockwise:
          lxBase = panelWidth - 1 - byteStart * 8;
          lyBase = panelHeight - 1 - samplePy;
          break;
        case LandscapeCounterClockwise:
          lxBase = byteStart * 8;
          lyBase = samplePy;
          break;
      }
      uint8_t mask = 0;
      for (int b = 0; b < 8; ++b) {
        const int lx = lxBase + b * dlxPerPhyX;
        const int ly = lyBase + b * dlyPerPhyX;
        bool isBlack;
        if constexpr (C == Color::LightGray) {
          isBlack = ((lx & 1) == 0) && ((ly & 1) == 0);
        } else {  // DarkGray
          isBlack = (((lx + ly) & 1) == 0);
        }
        if (isBlack) mask |= static_cast<uint8_t>(1u << (7 - b));
      }
      blackMasks[samplePy & 1] = mask;
    }

    for (int py = phyY0; py <= phyY1; ++py) {
      const uint8_t blackMask = blackMasks[py & 1];
      const uint8_t whiteMask = static_cast<uint8_t>(~blackMask);

      // Dither writes BOTH inks (the slow path called drawPixel for every
      // pixel — setting or clearing — so we must do the same). Inside the
      // rect mask: write whiteMask (1s where white, 0s where black). Outside
      // the rect mask: leave the framebuffer untouched.
      uint8_t* row = target + static_cast<int32_t>(py - originY) * panelStride;
      if (byteStart == byteEnd) {
        const uint8_t rectMask = headMask & tailMask;
        row[byteStart] = static_cast<uint8_t>((row[byteStart] & ~rectMask) | (rectMask & whiteMask));
      } else {
        row[byteStart] = static_cast<uint8_t>((row[byteStart] & ~headMask) | (headMask & whiteMask));
        if (byteEnd > byteStart + 1) {
          // Period 2, so every full byte in this row is exactly whiteMask.
          memset(row + byteStart + 1, whiteMask, byteEnd - byteStart - 1);
        }
        row[byteEnd] = static_cast<uint8_t>((row[byteEnd] & ~tailMask) | (tailMask & whiteMask));
      }
    }
  }
}

template void GfxRenderer::fillRectImpl<Color::Black>(int, int, int, int) const;
template void GfxRenderer::fillRectImpl<Color::White>(int, int, int, int) const;
template void GfxRenderer::fillRectImpl<Color::LightGray>(int, int, int, int) const;
template void GfxRenderer::fillRectImpl<Color::DarkGray>(int, int, int, int) const;

void GfxRenderer::maskRoundedRectOutsideCorners(const int x, const int y, const int width, const int height,
                                                const int radius, const Color color) const {
  if (radius <= 0 || color == Color::Clear) {
    return;
  }

  const int rr = radius - 1;
  const int rr2 = rr * rr;
  for (int dy = 0; dy < radius; dy++) {
    for (int dx = 0; dx < radius; dx++) {
      const int tx = rr - dx;
      const int ty = rr - dy;
      if (tx * tx + ty * ty > rr2) {
        if (color == Color::White || color == Color::Black) {
          bool state = color == Color::Black;
          drawPixel(x + dx, y + dy, state);                           // top-left
          drawPixel(x + width - 1 - dx, y + dy, state);               // top-right
          drawPixel(x + dx, y + height - 1 - dy, state);              // bottom-left
          drawPixel(x + width - 1 - dx, y + height - 1 - dy, state);  // bottom-right
        } else if (color == Color::LightGray) {
          drawPixelDither<Color::LightGray>(x + dx, y + dy);                           // top-left
          drawPixelDither<Color::LightGray>(x + width - 1 - dx, y + dy);               // top-right
          drawPixelDither<Color::LightGray>(x + dx, y + height - 1 - dy);              // bottom-left
          drawPixelDither<Color::LightGray>(x + width - 1 - dx, y + height - 1 - dy);  // bottom-right
        } else if (color == Color::DarkGray) {
          drawPixelDither<Color::DarkGray>(x + dx, y + dy);                           // top-left
          drawPixelDither<Color::DarkGray>(x + width - 1 - dx, y + dy);               // top-right
          drawPixelDither<Color::DarkGray>(x + dx, y + height - 1 - dy);              // bottom-left
          drawPixelDither<Color::DarkGray>(x + width - 1 - dx, y + height - 1 - dy);  // bottom-right
        }
      }
    }
  }
}

template <Color color>
void GfxRenderer::fillArc(const int maxRadius, const int cx, const int cy, const int xDir, const int yDir) const {
  if (maxRadius <= 0) return;

  if constexpr (color == Color::Clear) {
    return;
  }

  const int radiusSq = maxRadius * maxRadius;

  // Avoid sqrt by scanning from outer radius inward while y grows.
  int x = maxRadius;
  for (int dy = 0; dy <= maxRadius; ++dy) {
    while (x > 0 && (x * x + dy * dy) > radiusSq) {
      --x;
    }
    if (x < 0) break;

    const int py = cy + yDir * dy;
    if (py < 0 || py >= getScreenHeight()) continue;

    int x0 = cx;
    int x1 = cx + xDir * x;
    if (x0 > x1) std::swap(x0, x1);
    const int width = x1 - x0 + 1;

    if (width <= 0) continue;

    if constexpr (color == Color::Black) {
      fillRect(x0, py, width, 1, true);
    } else if constexpr (color == Color::White) {
      fillRect(x0, py, width, 1, false);
    } else {
      // LightGray / DarkGray: use existing dithered fill path.
      fillRectDither(x0, py, width, 1, color);
    }
  }
}

void GfxRenderer::fillRoundedRect(const int x, const int y, const int width, const int height, const int cornerRadius,
                                  const Color color) const {
  fillRoundedRect(x, y, width, height, cornerRadius, true, true, true, true, color);
}

void GfxRenderer::fillRoundedRect(const int x, const int y, const int width, const int height, const int cornerRadius,
                                  bool roundTopLeft, bool roundTopRight, bool roundBottomLeft, bool roundBottomRight,
                                  const Color color) const {
  if (width <= 0 || height <= 0) {
    return;
  }

  // Assume if we're not rounding all corners then we are only rounding one side
  const int roundedSides = (!roundTopLeft || !roundTopRight || !roundBottomLeft || !roundBottomRight) ? 1 : 2;
  const int maxRadius = std::min({cornerRadius, width / roundedSides, height / roundedSides});
  if (maxRadius <= 0) {
    fillRectDither(x, y, width, height, color);
    return;
  }

  const int horizontalWidth = width - 2 * maxRadius;
  if (horizontalWidth > 0) {
    fillRectDither(x + maxRadius + 1, y, horizontalWidth - 2, height, color);
  }

  const int leftFillTop = y + (roundTopLeft ? (maxRadius + 1) : 0);
  const int leftFillBottom = y + height - 1 - (roundBottomLeft ? (maxRadius + 1) : 0);
  if (leftFillBottom >= leftFillTop) {
    fillRectDither(x, leftFillTop, maxRadius + 1, leftFillBottom - leftFillTop + 1, color);
  }

  const int rightFillTop = y + (roundTopRight ? (maxRadius + 1) : 0);
  const int rightFillBottom = y + height - 1 - (roundBottomRight ? (maxRadius + 1) : 0);
  if (rightFillBottom >= rightFillTop) {
    fillRectDither(x + width - maxRadius - 1, rightFillTop, maxRadius + 1, rightFillBottom - rightFillTop + 1, color);
  }

  auto fillArcTemplated = [this](int maxRadius, int cx, int cy, int xDir, int yDir, Color color) {
    switch (color) {
      case Color::Clear:
        break;
      case Color::Black:
        fillArc<Color::Black>(maxRadius, cx, cy, xDir, yDir);
        break;
      case Color::White:
        fillArc<Color::White>(maxRadius, cx, cy, xDir, yDir);
        break;
      case Color::LightGray:
        fillArc<Color::LightGray>(maxRadius, cx, cy, xDir, yDir);
        break;
      case Color::DarkGray:
        fillArc<Color::DarkGray>(maxRadius, cx, cy, xDir, yDir);
        break;
    }
  };

  if (roundTopLeft) {
    fillArcTemplated(maxRadius, x + maxRadius, y + maxRadius, -1, -1, color);
  }

  if (roundTopRight) {
    fillArcTemplated(maxRadius, x + width - maxRadius - 1, y + maxRadius, 1, -1, color);
  }

  if (roundBottomRight) {
    fillArcTemplated(maxRadius, x + width - maxRadius - 1, y + height - maxRadius - 1, 1, 1, color);
  }

  if (roundBottomLeft) {
    fillArcTemplated(maxRadius, x + maxRadius, y + height - maxRadius - 1, -1, 1, color);
  }
}

void GfxRenderer::drawImage(const uint8_t bitmap[], const int x, const int y, const int width, const int height) const {
  int rotatedX = 0;
  int rotatedY = 0;
  rotateCoordinates(orientation, x, y, &rotatedX, &rotatedY, panelWidth, panelHeight);
  // Rotate origin corner
  switch (orientation) {
    case Portrait:
      rotatedY = rotatedY - height;
      break;
    case PortraitInverted:
      rotatedX = rotatedX - width;
      break;
    case LandscapeClockwise:
      rotatedY = rotatedY - height;
      rotatedX = rotatedX - width;
      break;
    case LandscapeCounterClockwise:
      break;
  }
  // TODO: Rotate bits
  display.drawImage(bitmap, rotatedX, rotatedY, width, height);
}

void GfxRenderer::drawImageInverted(const uint8_t bitmap[], const int x, const int y, const int width,
                                    const int height) const {
  int rotatedX = 0;
  int rotatedY = 0;
  rotateCoordinates(orientation, x, y, &rotatedX, &rotatedY, panelWidth, panelHeight);
  switch (orientation) {
    case Portrait:
      rotatedY = rotatedY - height;
      break;
    case PortraitInverted:
      rotatedX = rotatedX - width;
      break;
    case LandscapeClockwise:
      rotatedY = rotatedY - height;
      rotatedX = rotatedX - width;
      break;
    case LandscapeCounterClockwise:
      break;
  }

  const int imageWidthBytes = width / 8;
  if (!frameBuffer || imageWidthBytes <= 0 || rotatedX < 0 || rotatedY < 0) return;

  const int destByteX = rotatedX / 8;
  for (int row = 0; row < height; row++) {
    const int destY = rotatedY + row;
    if (destY >= panelHeight) break;

    const int destOffset = destY * panelWidthBytes + destByteX;
    const int srcOffset = row * imageWidthBytes;
    for (int col = 0; col < imageWidthBytes; col++) {
      if (destByteX + col >= panelWidthBytes) break;
      frameBuffer[destOffset + col] = static_cast<uint8_t>(~bitmap[srcOffset + col]);
    }
  }
}

void GfxRenderer::drawIcon(const uint8_t bitmap[], const int x, const int y, const int size) const {
  drawIcon(bitmap, x, y, size, size);
}

void GfxRenderer::drawIcon(const uint8_t bitmap[], const int x, const int y, const int width, const int height) const {
  drawLegacyIcon(bitmap, x, y, width, height, true);
}

void GfxRenderer::drawIconInverted(const uint8_t bitmap[], const int x, const int y, const int size) const {
  drawIconInverted(bitmap, x, y, size, size);
}

void GfxRenderer::drawIconInverted(const uint8_t bitmap[], const int x, const int y, const int width,
                                   const int height) const {
  drawLegacyIcon(bitmap, x, y, width, height, false);
}

void GfxRenderer::drawLegacyIcon(const uint8_t bitmap[], const int x, const int y, const int width, const int height,
                                 const bool black) const {
  if (fontCacheManager_ && fontCacheManager_->isScanning()) return;

  // These small icons are packed for the portrait panel. Each source row
  // represents a logical column, starting at the right edge of the icon.
  const int stride = (height + 7) / 8;
  for (int row = 0; row < width; ++row) {
    const uint8_t* column = bitmap + row * stride;
    for (int dy = 0; dy < height; ++dy) {
      if ((column[dy / 8] & (0x80 >> (dy % 8))) == 0) {
        drawPixel(x + width - 1 - row, y + dy, black);
      }
    }
  }
}

bool GfxRenderer::drawBitmap(const Bitmap& bitmap, const int x, const int y, const int maxWidth, const int maxHeight,
                             const float cropX, const float cropY, const bool monochromeMask) const {
  if (fontCacheManager_ && fontCacheManager_->isScanning()) return false;
  // For 1-bit bitmaps, use optimized 1-bit rendering path (no crop support for 1-bit)
  if (bitmap.is1Bit() && cropX == 0.0f && cropY == 0.0f) {
    return drawBitmap1Bit(bitmap, x, y, maxWidth, maxHeight);
  }

  float scale = 1.0f;
  bool isScaled = false;
  int cropPixX = std::floor(bitmap.getWidth() * cropX / 2.0f);
  int cropPixY = std::floor(bitmap.getHeight() * cropY / 2.0f);

  const float croppedWidth = (1.0f - cropX) * static_cast<float>(bitmap.getWidth());
  const float croppedHeight = (1.0f - cropY) * static_cast<float>(bitmap.getHeight());
  bool hasTargetBounds = false;
  float fitScale = 1.0f;

  if (maxWidth > 0 && croppedWidth > 0.0f) {
    fitScale = static_cast<float>(maxWidth) / croppedWidth;
    hasTargetBounds = true;
  }

  if (maxHeight > 0 && croppedHeight > 0.0f) {
    const float heightScale = static_cast<float>(maxHeight) / croppedHeight;
    fitScale = hasTargetBounds ? std::min(fitScale, heightScale) : heightScale;
    hasTargetBounds = true;
  }

  if (hasTargetBounds && fitScale < 1.0f) {
    scale = fitScale;
    isScaled = true;
  }

  BitmapScratchLock scratchLock(*this);
  if (!scratchLock.isLocked()) return false;

  // Calculate output row size (2 bits per pixel, packed into bytes)
  // IMPORTANT: Use int, not uint8_t, to avoid overflow for images > 1020 pixels wide
  const int outputRowSize = (bitmap.getWidth() + 3) / 4;
  if (!ensureBitmapScratchBuffers(outputRowSize, bitmap.getRowBytes())) {
    return false;
  }
  auto* outputRow = bitmapScratchOutputRow_;
  auto* rowBytes = bitmapScratchRowBytes_;

#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
  // Keep BW white pixels transparent, while absolute gray must still write
  // white into both planes. Scaled/cropped logic stays in the original loop.
  const auto target =
      glyphTarget(*this, {x - cropPixX, 0, 1, 0, 0, 1}, orientation, panelWidth, panelHeight, panelWidthBytes);
  bool canPack = !isScaled && !monochromeMask && cropPixX >= 0 && cropPixY >= 0;
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  canPack = canPack && !grayPairMsb_;
#endif
  const int imageX = x - cropPixX;
  const int left = textClipActive_ ? std::max(0, textClipLeft_) : 0;
  const int right = textClipActive_ ? std::min(getScreenWidth(), textClipRight_) : getScreenWidth();
  const int top = textClipActive_ ? std::max(0, textClipTop_) : 0;
  const int bottom = textClipActive_ ? std::min(getScreenHeight(), textClipBottom_) : getScreenHeight();
  imagePacked::Writer packed(target, bitmap.getWidth(), std::max(cropPixX, left - imageX),
                             std::min(bitmap.getWidth() - cropPixX, right - imageX), top, bottom,
                             glyphPlane(renderMode), absoluteGrayPlanes, renderMode == BW, canPack);
#endif

  for (int bmpY = 0; bmpY < (bitmap.getHeight() - cropPixY); bmpY++) {
    // The BMP's (0, 0) is the bottom-left corner (if the height is positive, top-left if negative).
    // Screen's (0, 0) is the top-left corner.
    int screenY = -cropPixY + (bitmap.isTopDown() ? bmpY : bitmap.getHeight() - 1 - bmpY);
    if (isScaled) {
      screenY = std::floor(screenY * scale);
    }
    screenY += y;  // the offset should not be scaled

    if (bitmap.readNextRow(outputRow, rowBytes) != BmpReaderError::Ok) {
      LOG_ERR("GFX", "Failed to read row %d from bitmap", bmpY);
      return false;
    }

    if (screenY < 0 || screenY >= getScreenHeight()) {
      continue;
    }

    if (bmpY < cropPixY) {
      // Skip the row if it's outside the crop area
      continue;
    }

#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
    if (packed.writeRow(outputRow, screenY)) continue;
#endif
    for (int bmpX = cropPixX; bmpX < bitmap.getWidth() - cropPixX; bmpX++) {
      int screenX = bmpX - cropPixX;
      if (isScaled) {
        screenX = std::floor(screenX * scale);
      }
      screenX += x;  // the offset should not be scaled
      if (screenX >= getScreenWidth()) {
        break;
      }
      if (screenX < 0) {
        continue;
      }

      const uint8_t val = outputRow[bmpX / 4] >> (6 - ((bmpX * 2) % 8)) & 0x3;

      if (monochromeMask) {
        if (val < 3) drawPixel(screenX, screenY);
      } else if (renderMode == BW && val < 3) {
        drawPixel(screenX, screenY);
      } else if (renderMode == GRAYSCALE_LSB || renderMode == GRAYSCALE_MSB) {
        const auto pixel = grayPlanePixel(val, renderMode == GRAYSCALE_MSB, absoluteGrayPlanes);
        if (pixel.write) drawPixel(screenX, screenY, pixel.black);
      }
    }
  }

  const int sourceWidth = bitmap.getWidth() - cropPixX * 2;
  const int sourceHeight = bitmap.getHeight() - cropPixY * 2;
  const int renderedWidth = isScaled ? static_cast<int>(std::floor((sourceWidth - 1) * scale)) + 1 : sourceWidth;
  const int renderedHeight = isScaled ? static_cast<int>(std::floor((sourceHeight - 1) * scale)) + 1 : sourceHeight;
#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
  packed.flush();
#endif
  preserveImagePolarity(x, y, renderedWidth, renderedHeight);
  return true;
}

bool GfxRenderer::drawBitmap1Bit(const Bitmap& bitmap, const int x, const int y, const int maxWidth,
                                 const int maxHeight) const {
  float scale = 1.0f;
  bool isScaled = false;
  if (maxWidth > 0 && bitmap.getWidth() > maxWidth) {
    scale = static_cast<float>(maxWidth) / static_cast<float>(bitmap.getWidth());
    isScaled = true;
  }
  if (maxHeight > 0 && bitmap.getHeight() > maxHeight) {
    scale = std::min(scale, static_cast<float>(maxHeight) / static_cast<float>(bitmap.getHeight()));
    isScaled = true;
  }

  BitmapScratchLock scratchLock(*this);
  if (!scratchLock.isLocked()) return false;

  // For 1-bit BMP, output is still 2-bit packed (for consistency with readNextRow)
  const int outputRowSize = (bitmap.getWidth() + 3) / 4;
  if (!ensureBitmapScratchBuffers(outputRowSize, bitmap.getRowBytes())) {
    return false;
  }
  auto* outputRow = bitmapScratchOutputRow_;
  auto* rowBytes = bitmapScratchRowBytes_;

  for (int bmpY = 0; bmpY < bitmap.getHeight(); bmpY++) {
    // Read rows sequentially using readNextRow
    if (bitmap.readNextRow(outputRow, rowBytes) != BmpReaderError::Ok) {
      LOG_ERR("GFX", "Failed to read row %d from 1-bit bitmap", bmpY);
      return false;
    }

    // Calculate screen Y based on whether BMP is top-down or bottom-up
    const int bmpYOffset = bitmap.isTopDown() ? bmpY : bitmap.getHeight() - 1 - bmpY;
    int screenY = y + (isScaled ? static_cast<int>(std::floor(bmpYOffset * scale)) : bmpYOffset);
    if (screenY >= getScreenHeight()) {
      continue;  // Continue reading to keep row counter in sync
    }
    if (screenY < 0) {
      continue;
    }

    for (int bmpX = 0; bmpX < bitmap.getWidth(); bmpX++) {
      int screenX = x + (isScaled ? static_cast<int>(std::floor(bmpX * scale)) : bmpX);
      if (screenX >= getScreenWidth()) {
        break;
      }
      if (screenX < 0) {
        continue;
      }

      // Get 2-bit value (result of readNextRow quantization)
      const uint8_t val = outputRow[bmpX / 4] >> (6 - ((bmpX * 2) % 8)) & 0x3;

      // For 1-bit source: 0 or 1 -> map to black (0,1,2) or white (3)
      // val < 3 means black pixel (draw it)
      if (val < 3) {
        drawPixel(screenX, screenY, true);
      }
      // White pixels (val == 3) are not drawn (leave background)
    }
  }

  const int renderedWidth =
      isScaled ? static_cast<int>(std::floor((bitmap.getWidth() - 1) * scale)) + 1 : bitmap.getWidth();
  const int renderedHeight =
      isScaled ? static_cast<int>(std::floor((bitmap.getHeight() - 1) * scale)) + 1 : bitmap.getHeight();
  preserveImagePolarity(x, y, renderedWidth, renderedHeight);
  return true;
}

#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
bool GfxRenderer::DarkImageFrameScope::begin() {
  if (!renderer.display.isInverted() || renderer.darkImageFrameActive_) return false;
  renderer.display.setInverted(false);
  renderer.darkImageFrameActive_ = active = true;
  if (renderer.supportsAbsoluteGrayscale()) return true;
  end();
  return false;
}

void GfxRenderer::DarkImageFrameScope::setPhysical(const bool next) {
  if (!active || physical == next) return;
  renderer.invertScreen();
  physical = next;
}

void GfxRenderer::DarkImageFrameScope::end() {
  if (!active) return;
  setPhysical(false);
  renderer.darkImageFrameActive_ = active = false;
  renderer.display.setInverted(true);
}
#endif

void GfxRenderer::preserveImagePolarity(const int x, const int y, const int width, const int height) const {
  if (renderMode != BW || _stripActive) return;
  bool invertImage = display.isInverted();
#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
  invertImage = invertImage || darkImageFrameActive_;
#endif
  if (invertImage) invertRect(x, y, width, height);
}

void GfxRenderer::drawPerspectiveBitmap(const Bitmap& bitmap, const int x, const int y, const int w, const int hL,
                                        const int hR) const {
  if (fontCacheManager_ && fontCacheManager_->isScanning()) return;
  if (w <= 0 || hL <= 0 || hR <= 0) return;

  const int srcW = bitmap.getWidth();
  const int srcH = bitmap.getHeight();
  if (srcW <= 0 || srcH <= 0) return;

  const int hMax = std::max(hL, hR);
  const int screenW = getScreenWidth();
  const int screenH = getScreenHeight();
  const bool topDown = bitmap.isTopDown();

  BitmapScratchLock scratchLock(*this);
  if (!scratchLock.isLocked()) return;

  const int outputRowSize = (srcW + 3) / 4;
  if (!ensureBitmapScratchBuffers(outputRowSize, bitmap.getRowBytes())) {
    return;
  }
  auto* outputRow = bitmapScratchOutputRow_;
  auto* rowBytes = bitmapScratchRowBytes_;

  for (int srcY = 0; srcY < srcH; srcY++) {
    if (bitmap.readNextRow(outputRow, rowBytes) != BmpReaderError::Ok) {
      LOG_ERR("GFX", "Failed to read row %d from bitmap (perspective)", srcY);
      return;
    }
    const int srcRowIndex = topDown ? srcY : (srcH - 1 - srcY);

    for (int dx = 0; dx < w; dx++) {
      const int colH = (w == 1) ? hL : (hL + (hR - hL) * dx / (w - 1));
      if (colH <= 0) continue;
      const int colTop = (hMax - colH) / 2;
      const int screenX = x + dx;
      if (screenX < 0 || screenX >= screenW) continue;

      const int srcX = (dx * srcW) / w;
      const uint8_t val = (outputRow[srcX / 4] >> (6 - ((srcX * 2) % 8))) & 0x3;

      const int dstYStart = (srcRowIndex * colH) / srcH;
      const int dstYEnd = ((srcRowIndex + 1) * colH) / srcH;
      for (int dy = dstYStart; dy < dstYEnd; ++dy) {
        const int screenY = y + colTop + dy;
        if (screenY < 0 || screenY >= screenH) continue;

        if (renderMode == BW && val < 3) {
          drawPixel(screenX, screenY);
        } else if (renderMode == GRAYSCALE_MSB && (val == 1 || val == 2)) {
          drawPixel(screenX, screenY, false);
        } else if (renderMode == GRAYSCALE_LSB && val == 1) {
          drawPixel(screenX, screenY, false);
        }
      }
    }
  }

  if (renderMode == BW && display.isInverted() && !_stripActive) {
    for (int dx = 0; dx < w; ++dx) {
      const int colH = (w == 1) ? hL : (hL + (hR - hL) * dx / (w - 1));
      const int colTop = (hMax - colH) / 2;
      invertRect(x + dx, y + colTop, 1, colH);
    }
  }
}

void GfxRenderer::fillPolygon(const int* xPoints, const int* yPoints, int numPoints, bool state) const {
  if (numPoints < 3) return;

  // Find bounding box
  int minY = yPoints[0], maxY = yPoints[0];
  for (int i = 1; i < numPoints; i++) {
    if (yPoints[i] < minY) minY = yPoints[i];
    if (yPoints[i] > maxY) maxY = yPoints[i];
  }

  // Clip to screen
  if (minY < 0) minY = 0;
  if (maxY >= getScreenHeight()) maxY = getScreenHeight() - 1;

  // Allocate node buffer for scanline algorithm
  auto* nodeX = static_cast<int*>(malloc(numPoints * sizeof(int)));
  if (!nodeX) {
    LOG_ERR("GFX", "!! Failed to allocate polygon node buffer");
    return;
  }

  // Scanline fill algorithm
  for (int scanY = minY; scanY <= maxY; scanY++) {
    int nodes = 0;

    // Find all intersection points with edges
    int j = numPoints - 1;
    for (int i = 0; i < numPoints; i++) {
      if ((yPoints[i] < scanY && yPoints[j] >= scanY) || (yPoints[j] < scanY && yPoints[i] >= scanY)) {
        // Calculate X intersection using fixed-point to avoid float
        int dy = yPoints[j] - yPoints[i];
        if (dy != 0) {
          nodeX[nodes++] = xPoints[i] + (scanY - yPoints[i]) * (xPoints[j] - xPoints[i]) / dy;
        }
      }
      j = i;
    }

    // Sort nodes by X
    std::sort(nodeX, nodeX + nodes);

    // Fill between pairs of nodes
    for (int i = 0; i < nodes - 1; i += 2) {
      int startX = nodeX[i];
      int endX = nodeX[i + 1];

      // Clip to screen
      if (startX < 0) startX = 0;
      if (endX >= getScreenWidth()) endX = getScreenWidth() - 1;

      // Draw horizontal line
      for (int x = startX; x <= endX; x++) {
        drawPixel(x, scanY, state);
      }
    }
  }

  free(nodeX);
}

void GfxRenderer::clearScreen(const uint8_t color) const {
  if (_stripActive) {
    // Clear only the active band's scratch, not the shared framebuffer.
    memset(_stripBuf, color, static_cast<size_t>(panelWidthBytes) * _stripRows);
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
    if (grayPairMsb_) memset(grayPairMsb_, color, static_cast<size_t>(panelWidthBytes) * _stripRows);
#endif
    return;
  }
#if CROSSINK_HAS_NATIVE_GRAY16
  if (nativeGrayActive_) memset(nativeGrayInk_, 0xff, static_cast<size_t>(panelWidth) * panelHeight);
#endif
  display.clearScreen(color);
}

void GfxRenderer::beginStripTarget(uint8_t* scratch, int stripY0, int stripRows, uint8_t* imageMsb) const {
  imageMsb_ = imageMsb;
  // Band is caller-guaranteed in-bounds (the reader's grayscale loop computes
  // it); assert catches future misuse in debug before it mis-renders or wraps
  // the downstream uint16_t cast in writeGrayscalePlaneStrip.
  assert(scratch != nullptr && stripRows > 0 && stripY0 >= 0 && stripY0 <= static_cast<int>(panelHeight) - stripRows);
  _stripBuf = scratch;
  _stripY0 = stripY0;
  _stripRows = stripRows;
  _stripActive = true;
}

#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
void GfxRenderer::beginGrayPairTarget(uint8_t* lsb, uint8_t* msb) const {
  assert(!absoluteGrayPlanes && renderMode == GRAYSCALE_LSB && msb && lsb != msb);
  beginStripTarget(lsb, 0, panelHeight);
  grayPairMsb_ = msb;
}
#endif

void GfxRenderer::endStripTarget() const {
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  grayPairMsb_ = nullptr;
#endif
  _stripActive = false;
  _stripBuf = nullptr;
  imageMsb_ = nullptr;
  _stripY0 = 0;
  _stripRows = 0;
}

GfxRenderer::TextCullingScope::TextCullingScope(const GfxRenderer& renderer, const bool enabled) : renderer_(renderer) {
  assert(renderer_.textCullGeneration_ == 0);
  // Rendering is serialized by RenderLock. A process-wide generation also
  // prevents stale bounds if a renderer is recreated at the same address.
  static uint64_t nextGeneration = 0;
  if (enabled) renderer_.textCullGeneration_ = ++nextGeneration;
}

GfxRenderer::TextCullingScope::~TextCullingScope() {
  assert(renderer_.textBounds_ == nullptr);
  renderer_.textCullGeneration_ = 0;
}

void GfxRenderer::beginTextBounds(int* bounds) const {
  assert(textBounds_ == nullptr);
  bounds[0] = panelHeight;
  bounds[1] = -1;
  textBounds_ = bounds;
  textBoundsLookupFailures_ = EpdFont::glyphLookupFailureCount();
}

void GfxRenderer::endTextBounds() const {
  assert(textBounds_ != nullptr);
  if (textBoundsLookupFailures_ != EpdFont::glyphLookupFailureCount()) {
    // A temporary SD/TTF miss may have drawn a smaller fallback (or no mark).
    // Keep retrying this group in every strip instead of caching partial ink.
    textBounds_[0] = 0;
    textBounds_[1] = panelHeight - 1;
  }
  textBounds_ = nullptr;
}

void GfxRenderer::recordTextBounds(int x0, int y0, int x1, int y1) const {
  if (!textBounds_) return;
  int ax, ay, bx, by;
  rotateCoordinates(orientation, x0, y0, &ax, &ay, panelWidth, panelHeight);
  rotateCoordinates(orientation, x1, y1, &bx, &by, panelWidth, panelHeight);
  // Conservative, inclusive physical rows, before strip or text clipping.
  textBounds_[0] = std::min(textBounds_[0], std::min(ay, by));
  textBounds_[1] = std::max(textBounds_[1], std::max(ay, by));
}

bool GfxRenderer::glyphIntersectsStrip(int x0, int y0, int x1, int y1) const {
  recordTextBounds(x0, y0, x1, y1);
  if (!_stripActive) {
    return true;
  }
  // Rotate the two opposite bbox corners to physical coords. For 90-degree
  // orientations the physical bbox stays axis-aligned, so min/max of the two
  // rotated corners' Y bounds the glyph's physical y-extent.
  int ax, ay, bx, by;
  rotateCoordinates(orientation, x0, y0, &ax, &ay, panelWidth, panelHeight);
  rotateCoordinates(orientation, x1, y1, &bx, &by, panelWidth, panelHeight);
  const int minY = ay < by ? ay : by;
  const int maxY = ay > by ? ay : by;
  return !(maxY < _stripY0 || minY >= _stripY0 + _stripRows);
}

void GfxRenderer::invertScreen() const {
#if CROSSINK_HAS_NATIVE_GRAY16
  if (nativeGrayActive_) {
    const auto pixels = static_cast<size_t>(panelWidth) * panelHeight;
    for (size_t i = 0; i < pixels; ++i) {
      if (nativeGrayInk_[i] != 0xff) nativeGrayInk_[i] = 15 - nativeGrayInk_[i];
    }
  }
#endif
  for (uint32_t i = 0; i < frameBufferSize; i++) {
    frameBuffer[i] = ~frameBuffer[i];
  }
}

void GfxRenderer::invertRect(const int x, const int y, const int width, const int height) const {
  if (frameBuffer == nullptr || width <= 0 || height <= 0) return;
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (grayPairMsb_) {
    auto* const low = _stripBuf;
    auto* const high = grayPairMsb_;
    grayPairMsb_ = nullptr;
    _stripBuf = high;
    invertRect(x, y, width, height);
    _stripBuf = low;
    invertRect(x, y, width, height);
    grayPairMsb_ = high;
    return;
  }
#endif

  const int lx0 = std::max(0, x);
  const int ly0 = std::max(0, y);
  const int lx1 = std::min(getScreenWidth(), x + width);
  const int ly1 = std::min(getScreenHeight(), y + height);
  if (lx0 >= lx1 || ly0 >= ly1) return;

  int paX, paY, pbX, pbY;
  rotateCoordinates(orientation, lx0, ly0, &paX, &paY, panelWidth, panelHeight);
  rotateCoordinates(orientation, lx1 - 1, ly1 - 1, &pbX, &pbY, panelWidth, panelHeight);

  const int phyX0 = std::min(paX, pbX);
  const int phyX1 = std::max(paX, pbX);
  int phyY0 = std::min(paY, pbY);
  int phyY1 = std::max(paY, pbY);

  uint8_t* target = getWriteTarget();
  const int originY = getWriteOriginY();
  phyY0 = std::max(phyY0, originY);
  phyY1 = std::min(phyY1, originY + getWriteRows() - 1);
  if (phyY0 > phyY1) return;

  const int byteStart = phyX0 >> 3;
  const int byteEnd = phyX1 >> 3;
  const uint8_t headMask = static_cast<uint8_t>(0xFFu >> (phyX0 & 7));
  const uint8_t tailMask = static_cast<uint8_t>(0xFFu << (7 - (phyX1 & 7)));

  for (int py = phyY0; py <= phyY1; ++py) {
    uint8_t* row = target + static_cast<int32_t>(py - originY) * panelWidthBytes;
    if (byteStart == byteEnd) {
      row[byteStart] ^= headMask & tailMask;
      continue;
    }

    row[byteStart] ^= headMask;
    for (int byte = byteStart + 1; byte < byteEnd; ++byte) {
      row[byte] ^= 0xFFu;
    }
    row[byteEnd] ^= tailMask;
  }
}

#if CROSSINK_HAS_NATIVE_GRAY16
namespace {
// CrossPoint's settling table for UI edges. Large images use the SDK's
// normal picture waveform rather than building up shallow UI edge ink.
constexpr uint8_t kNativeUiLevels[16][3] = {{1, 2, 1},  {1, 0, 8},  {1, 0, 8},  {1, 0, 8}, {1, 0, 8}, {1, 0, 8},
                                            {1, 0, 8},  {1, 0, 8},  {1, 0, 8},  {1, 0, 8}, {2, 0, 9}, {2, 0, 9},
                                            {3, 0, 10}, {3, 0, 10}, {5, 0, 11}, {8, 0, 11}};
constexpr uint8_t kNativeEdgeInk[16] = {0, 0, 0, 0, 9, 9, 9, 9, 9, 12, 12, 12, 12, 12, 15, 15};
constexpr uint8_t kNativeImageDither[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
}  // namespace

bool GfxRenderer::ensureNativeGrayImage() const {
  if (panelWidth == 0 || panelHeight == 0 || (panelWidth & 1)) return false;
  if (!nativeGrayImage_) {
    nativeGrayImage_ = static_cast<uint8_t*>(
        heap_caps_malloc(static_cast<size_t>(panelWidth / 2) * panelHeight, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  return nativeGrayImage_ != nullptr;
}

bool GfxRenderer::beginNativeGrayFrame() const {
  if (nativeGrayActive_ || !frameBuffer || _stripActive || renderMode != BW || !supportsNativeGray16() ||
      !ensureNativeGrayImage())
    return false;
  const size_t pixels = static_cast<size_t>(panelWidth) * panelHeight;
  if (!nativeGrayInk_) {
    nativeGrayInk_ = static_cast<uint8_t*>(heap_caps_malloc(pixels, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!nativeGrayInk_) {
      free(nativeGrayImage_);
      nativeGrayImage_ = nullptr;
      return false;
    }
  }
  memset(nativeGrayInk_, 0xff, pixels);
  nativeGrayActive_ = true;
  return true;
}

void GfxRenderer::resetNativeGrayInk(const int x0, const int y0, const int x1, const int y1) const {
  for (int py = y0; py <= y1; ++py) {
    memset(nativeGrayInk_ + static_cast<size_t>(py) * panelWidth + x0, 0xff, x1 - x0 + 1);
  }
}

void GfxRenderer::drawNativeGrayGlyphPixel(const int x, const int y, const uint8_t coverage, const bool black) const {
  if (coverage == 0) return;
  if (textClipActive_ && (x < textClipLeft_ || x >= textClipRight_ || y < textClipTop_ || y >= textClipBottom_)) return;
  if (coverage >= 3) {
    drawPixel(x, y, black);
    return;
  }
  int px, py;
  rotateCoordinates(orientation, x, y, &px, &py, panelWidth, panelHeight);
  if (px < 0 || px >= panelWidth || py < 0 || py >= panelHeight) return;
  uint8_t& ink = nativeGrayInk_[static_cast<size_t>(py) * panelWidth + px];
  const uint8_t under = ink == 0xff ? (isPixelBlack(x, y) ? 15 : 0) : ink;
  // Retain the standard binary rendering as the fallback, including when
  // the SDK refuses a frame. Only the additional plane carries edge levels.
  drawPixel(x, y, black);
  ink = static_cast<uint8_t>((under * (3 - coverage) + (black ? 15 : 0) * coverage + 1) / 3);
}

bool GfxRenderer::displayNativeGrayFrame(const HalDisplay::RefreshMode refreshMode) const {
  if (!nativeGrayUiLevels_) {
    nativeGrayUiLevels_ = display.setNativeGray16Levels(kNativeUiLevels);
    if (!nativeGrayUiLevels_) return false;
  }
  const bool inverted = display.isInverted();
  for (int y = 0; y < panelHeight; ++y) {
    const uint8_t* monochrome = frameBuffer + static_cast<size_t>(y) * panelWidthBytes;
    const uint8_t* gray = nativeGrayInk_ + static_cast<size_t>(y) * panelWidth;
    uint8_t* packed = nativeGrayImage_ + static_cast<size_t>(y) * (panelWidth / 2);
    const auto level = [&](const int x) {
      const uint8_t ink = gray[x];
      if (ink == 0xff) return (monochrome[x >> 3] & (0x80 >> (x & 7))) ? 0 : 15;
      return inverted ? 15 - kNativeEdgeInk[15 - ink] : kNativeEdgeInk[ink];
    };
    for (int x = 0; x < panelWidth; x += 2) {
      packed[x / 2] = static_cast<uint8_t>((level(x) << 4) | level(x + 1));
    }
  }
  return display.displayNativeGray16(nativeGrayImage_, refreshMode == HalDisplay::FAST_REFRESH);
}

bool GfxRenderer::displayNativeGrayBitmap(const Bitmap& bitmap, const int x, const int y, const int maxWidth,
                                          const int maxHeight, const float cropX, const float cropY,
                                          const ScreenRect* monochromeOverlay) const {
  if (!supportsNativeGray16() || display.isInverted() || bitmap.getBpp() < 8 || !ensureNativeGrayImage()) return false;
  BitmapScratchLock scratchLock(*this);
  const int width = bitmap.getSourceWidth();
  const int height = bitmap.getSourceHeight();
  if (width <= 0 || height <= 0 || !scratchLock.isLocked() || !ensureBitmapScratchBuffers(width, bitmap.getRowBytes()))
    return false;
  const int stride = panelWidth / 2;
  memset(nativeGrayImage_, 0, static_cast<size_t>(stride) * panelHeight);

  const auto writeLevel = [&](const int px, const int py, const int level) {
    uint8_t& byte = nativeGrayImage_[static_cast<size_t>(py) * stride + (px >> 1)];
    const int shift = (px & 1) ? 0 : 4;
    byte = static_cast<uint8_t>((byte & ~(0x0f << shift)) | (level << shift));
  };
  // Match standard BMP crop/fit geometry, but read undithered luminance.
  const int cropPixX = static_cast<int>(std::floor(width * cropX / 2.0f));
  const int cropPixY = static_cast<int>(std::floor(height * cropY / 2.0f));
  const float scale = std::min({1.0f, maxWidth / (width * (1.0f - cropX)), maxHeight / (height * (1.0f - cropY))});
  const int screenWidth = getScreenWidth();
  const int screenHeight = getScreenHeight();
  for (int row = cropPixY; row < height - cropPixY; ++row) {
    const int screenY = y + static_cast<int>(std::floor((row - cropPixY) * scale));
    if (screenY < 0) continue;
    if (screenY >= screenHeight) break;
    if (bitmap.readRowGray(row, bitmapScratchOutputRow_, bitmapScratchOutputRowSize_, bitmapScratchRowBytes_,
                           bitmapScratchRowBytesSize_) != BmpReaderError::Ok)
      return false;
    for (int col = cropPixX; col < width - cropPixX; ++col) {
      const int screenX = x + static_cast<int>(std::floor((col - cropPixX) * scale));
      if (screenX < 0) continue;
      if (screenX >= screenWidth) break;
      int px, py;
      rotateCoordinates(orientation, screenX, screenY, &px, &py, panelWidth, panelHeight);
      const int fine = (255 - bitmapScratchOutputRow_[col]) * 15;
      const int ink = fine / 255 + ((fine % 255) * 32 > (kNativeImageDither[py & 3][px & 3] * 2 + 1) * 255);
      writeLevel(px, py, ink);
    }
  }
  // Transfer just the opaque badge from the existing BW buffer. This avoids
  // allocating a second full-screen grayscale plane or refreshing over the cover.
  if (monochromeOverlay) {
    const auto& overlay = *monochromeOverlay;
    const int right = std::min(screenWidth, overlay.x + overlay.width);
    const int bottom = std::min(screenHeight, overlay.y + overlay.height);
    for (int sy = std::max(0, overlay.y); sy < bottom; ++sy) {
      for (int sx = std::max(0, overlay.x); sx < right; ++sx) {
        int px, py;
        rotateCoordinates(orientation, sx, sy, &px, &py, panelWidth, panelHeight);
        writeLevel(px, py, isPixelBlack(sx, sy) ? 15 : 0);
      }
    }
  }
  // The previous table stays valid until the full image is ready to submit.
  if (nativeGrayUiLevels_) {
    if (!display.setNativeGray16Levels(nullptr)) return false;
    nativeGrayUiLevels_ = false;
  }
  return display.displayNativeGray16(nativeGrayImage_, false);
}
#endif

void GfxRenderer::displayBuffer(const HalDisplay::RefreshMode refreshMode, const bool turnOffScreen) const {
#if defined(CROSSINK_LANGUAGE_BENCHMARK)
  language_benchmark::DisplayScope timing;
#endif
#if CROSSINK_HAS_NATIVE_GRAY16
  if (nativeGrayActive_ && renderMode == BW && !_stripActive && displayNativeGrayFrame(refreshMode)) return;
#endif
  display.displayBuffer(refreshMode, fadingFix || turnOffScreen);
}

size_t GfxRenderer::readFramebufferRegion(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t* dst,
                                          size_t dstCapacity) const {
  if (frameBuffer == nullptr || dst == nullptr || w == 0 || h == 0) return 0;

  const AlignedMemRect mem = screenRectToAlignedMemRect(orientation, x, y, w, h, panelWidth, panelHeight);
  if (!mem.valid) return 0;

  const size_t rowBytes = mem.w / 8;
  const size_t needed = rowBytes * mem.h;
  if (needed > dstCapacity) return 0;

  for (uint16_t row = 0; row < mem.h; row++) {
    const uint8_t* srcRow = frameBuffer + (static_cast<uint32_t>(mem.y + row) * panelWidthBytes) + (mem.x / 8);
    uint8_t* dstRow = dst + (static_cast<size_t>(row) * rowBytes);
    memcpy(dstRow, srcRow, rowBytes);
  }
  return needed;
}

void GfxRenderer::writeFramebufferRegion(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t* src) {
  if (frameBuffer == nullptr || src == nullptr || w == 0 || h == 0) return;

  const AlignedMemRect mem = screenRectToAlignedMemRect(orientation, x, y, w, h, panelWidth, panelHeight);
  if (!mem.valid) return;

  const size_t rowBytes = mem.w / 8;
  for (uint16_t row = 0; row < mem.h; row++) {
    const uint8_t* srcRow = src + (static_cast<size_t>(row) * rowBytes);
    uint8_t* dstRow = frameBuffer + (static_cast<uint32_t>(mem.y + row) * panelWidthBytes) + (mem.x / 8);
    memcpy(dstRow, srcRow, rowBytes);
  }
}

void GfxRenderer::displayBufferAsync(const HalDisplay::RefreshMode refreshMode) const {
#if defined(CROSSINK_LANGUAGE_BENCHMARK)
  language_benchmark::DisplayScope timing;
#endif
  // The async path has no turn-off-screen hook, which the sunlight fading fix
  // relies on; keep those users on the blocking path.
  if (fadingFix) {
    display.displayBuffer(refreshMode, fadingFix);
    return;
  }
  display.displayBufferAsync(refreshMode);
}

void GfxRenderer::waitRefreshComplete() const {
#if defined(CROSSINK_LANGUAGE_BENCHMARK)
  language_benchmark::DisplayScope timing;
#endif
  display.waitRefreshComplete();
}

bool GfxRenderer::supportsAsyncRefresh() const { return !fadingFix && display.supportsAsyncRefresh(); }

bool GfxRenderer::supportsAsyncGrayscaleBase() const { return !fadingFix && display.supportsAsyncGrayscaleBase(); }

std::string GfxRenderer::truncatedText(const int fontId, const char* text, const int maxWidth,
                                       const EpdFontFamily::Style style) const {
  if (!text || maxWidth <= 0) return "";

  std::string item = text;
  // U+2026 HORIZONTAL ELLIPSIS (UTF-8: 0xE2 0x80 0xA6)
  const char* ellipsis = "\xe2\x80\xa6";
  int textWidth = getTextWidth(fontId, item.c_str(), style);
  if (textWidth <= maxWidth) {
    // Text fits, return as is
    return item;
  }

  size_t charCount = 0;
  for (const unsigned char c : item) {
    if ((c & 0xC0) != 0x80) ++charCount;
  }

  std::string candidate;
  candidate.reserve(item.size() + 3);
  const auto setCandidate = [&](const size_t characterCount) {
    size_t end = 0;
    for (size_t count = 0; end < item.size() && count < characterCount; ++count) {
      ++end;
      while (end < item.size() && (static_cast<unsigned char>(item[end]) & 0xC0) == 0x80) ++end;
    }
    candidate.assign(item.data(), end);
    candidate += ellipsis;
  };

  // Binary search avoids repeatedly measuring nearly the entire long title.
  size_t low = 0;
  size_t high = charCount;
  while (low < high) {
    const size_t mid = low + (high - low + 1) / 2;
    setCandidate(mid);
    if (getTextWidth(fontId, candidate.c_str(), style) < maxWidth) {
      low = mid;
    } else {
      high = mid - 1;
    }
  }

  setCandidate(low);
  return candidate;
}

std::vector<std::string> GfxRenderer::wrappedText(const int fontId, const char* text, const int maxWidth,
                                                  const int maxLines, const EpdFontFamily::Style style) const {
  std::vector<std::string> lines;

  if (!text || maxWidth <= 0 || maxLines <= 0) return lines;

  std::string remaining = text;
  std::string currentLine;

  while (!remaining.empty()) {
    if (static_cast<int>(lines.size()) == maxLines - 1) {
      // Last available line: combine any word already started on this line with
      // the rest of the text, then let truncatedText fit it with an ellipsis.
      std::string lastContent = currentLine.empty() ? remaining : currentLine + " " + remaining;
      lines.push_back(truncatedText(fontId, lastContent.c_str(), maxWidth, style));
      return lines;
    }

    // Find next word
    size_t spacePos = remaining.find(' ');
    std::string word;

    if (spacePos == std::string::npos) {
      word = remaining;
      remaining.clear();
    } else {
      word = remaining.substr(0, spacePos);
      remaining.erase(0, spacePos + 1);
    }

    std::string testLine = currentLine.empty() ? word : currentLine + " " + word;

    if (getTextWidth(fontId, testLine.c_str(), style) <= maxWidth) {
      currentLine = testLine;
    } else {
      if (!currentLine.empty()) {
        lines.push_back(currentLine);
        // If the carried-over word itself exceeds maxWidth, truncate it and
        // push it as a complete line immediately — storing it in currentLine
        // would allow a subsequent short word to be appended after the ellipsis.
        if (getTextWidth(fontId, word.c_str(), style) > maxWidth) {
          lines.push_back(truncatedText(fontId, word.c_str(), maxWidth, style));
          currentLine.clear();
          if (static_cast<int>(lines.size()) >= maxLines) return lines;
        } else {
          currentLine = word;
        }
      } else {
        // Single word wider than maxWidth: truncate and stop to avoid complicated
        // splitting rules (different between languages). Results in an aesthetically
        // pleasing end.
        lines.push_back(truncatedText(fontId, word.c_str(), maxWidth, style));
        return lines;
      }
    }
  }

  if (!currentLine.empty() && static_cast<int>(lines.size()) < maxLines) {
    lines.push_back(currentLine);
  }

  return lines;
}

// Note: Internal driver treats screen in command orientation; this library exposes a logical orientation
int GfxRenderer::getScreenWidth() const {
  switch (orientation) {
    case Portrait:
    case PortraitInverted:
      // 480px wide in portrait logical coordinates
      return panelHeight;
    case LandscapeClockwise:
    case LandscapeCounterClockwise:
      // 800px wide in landscape logical coordinates
      return panelWidth;
  }
  return panelHeight;
}

int GfxRenderer::getScreenHeight() const {
  switch (orientation) {
    case Portrait:
    case PortraitInverted:
      // 800px tall in portrait logical coordinates
      return panelWidth;
    case LandscapeClockwise:
    case LandscapeCounterClockwise:
      // 480px tall in landscape logical coordinates
      return panelHeight;
  }
  return panelWidth;
}

void GfxRenderer::tapToLogical(float nx, float ny, int& outX, int& outY) const {
  int phyX = static_cast<int>(nx * panelWidth);
  int phyY = static_cast<int>(ny * panelHeight);
  if (phyX < 0) phyX = 0;
  if (phyX > panelWidth - 1) phyX = panelWidth - 1;
  if (phyY < 0) phyY = 0;
  if (phyY > panelHeight - 1) phyY = panelHeight - 1;

  switch (orientation) {
    case Portrait:
      outX = panelHeight - 1 - phyY;
      outY = phyX;
      break;
    case PortraitInverted:
      outX = phyY;
      outY = panelWidth - 1 - phyX;
      break;
    case LandscapeClockwise:
      outX = panelWidth - 1 - phyX;
      outY = panelHeight - 1 - phyY;
      break;
    case LandscapeCounterClockwise:
    default:
      outX = phyX;
      outY = phyY;
      break;
  }
}

// Translate a logical rect through rotateCoordinates and take the bounding
// box of its four corners on the physical panel. Output coords are inclusive
// and clamped. Returns false if the rect ends up fully off-panel.
static bool logicalRectToPhysicalBounds(GfxRenderer::Orientation orientation, int lx, int ly, int lw, int lh,
                                        uint16_t panelWidth, uint16_t panelHeight, int* outX0, int* outY0, int* outX1,
                                        int* outY1) {
  if (lw <= 0 || lh <= 0) return false;
  int minX = INT32_MAX;
  int minY = INT32_MAX;
  int maxX = INT32_MIN;
  int maxY = INT32_MIN;
  const int corners[4][2] = {{lx, ly}, {lx + lw - 1, ly}, {lx, ly + lh - 1}, {lx + lw - 1, ly + lh - 1}};
  for (auto& c : corners) {
    int phyX;
    int phyY;
    rotateCoordinates(orientation, c[0], c[1], &phyX, &phyY, panelWidth, panelHeight);
    if (phyX < minX) minX = phyX;
    if (phyY < minY) minY = phyY;
    if (phyX > maxX) maxX = phyX;
    if (phyY > maxY) maxY = phyY;
  }
  if (minX < 0) minX = 0;
  if (minY < 0) minY = 0;
  if (maxX >= panelWidth) maxX = panelWidth - 1;
  if (maxY >= panelHeight) maxY = panelHeight - 1;
  if (minX > maxX || minY > maxY) return false;
  *outX0 = minX;
  *outY0 = minY;
  *outX1 = maxX;
  *outY1 = maxY;
  return true;
}

bool GfxRenderer::canUpdateGrayscaleWindow() const {
#ifdef SIMULATOR
  return false;
#else
  return display.canUpdateGrayscaleWindow();
#endif
}

bool GfxRenderer::supportsBoundedMonochromeWindow() const {
#ifdef SIMULATOR
  return false;
#else
  return !fadingFix && display.supportsBoundedMonochromeWindow();
#endif
}

bool GfxRenderer::supportsMonochromeProgressWindow() const {
#ifdef SIMULATOR
  return false;
#else
  return !fadingFix && display.supportsMonochromeProgressWindow();
#endif
}

bool GfxRenderer::displayWindow(const int x, const int y, const int width, const int height,
                                const bool preserveGrayscale) const {
  if (!frameBuffer) return false;
  if (preserveGrayscale) {
#ifdef SIMULATOR
    // The simulator's window API presents its monochrome framebuffer.
    return false;
#else
    int x0, y0, x1, y1;
    return logicalRectToPhysicalBounds(orientation, x, y, width, height, panelWidth, panelHeight, &x0, &y0, &x1, &y1) &&
           display.displayGrayscaleWindow(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
#endif
  }
  const auto rect = screenRectToAlignedMemRect(orientation, x, y, width, height, panelWidth, panelHeight);
  if (!rect.valid) return false;
#ifdef SIMULATOR
  display.displayWindow(rect.x, rect.y, rect.w, rect.h);
#else
  display.displayWindow(rect.x, rect.y, rect.w, rect.h, fadingFix);
#endif
  return true;
}

size_t GfxRenderer::getRegionByteSize(int lx, int ly, int lw, int lh) const {
  int x0, y0, x1, y1;
  if (!logicalRectToPhysicalBounds(orientation, lx, ly, lw, lh, panelWidth, panelHeight, &x0, &y0, &x1, &y1)) {
    return 0;
  }
  // x bounds are in pixels; widen to byte boundaries on either side so per-row
  // memcpy stays byte-aligned even when the logical rect doesn't.
  const int byteX0 = x0 / 8;
  const int byteX1 = x1 / 8;
  const int bytesPerRow = byteX1 - byteX0 + 1;
  const int rowCount = y1 - y0 + 1;
  return static_cast<size_t>(bytesPerRow) * static_cast<size_t>(rowCount);
}

bool GfxRenderer::copyRegionToBuffer(int lx, int ly, int lw, int lh, uint8_t* buf, size_t bufSize) const {
  int x0, y0, x1, y1;
  if (!logicalRectToPhysicalBounds(orientation, lx, ly, lw, lh, panelWidth, panelHeight, &x0, &y0, &x1, &y1)) {
    return false;
  }
  const int byteX0 = x0 / 8;
  const int byteX1 = x1 / 8;
  const int bytesPerRow = byteX1 - byteX0 + 1;
  const int rowCount = y1 - y0 + 1;
  const size_t needed = static_cast<size_t>(bytesPerRow) * static_cast<size_t>(rowCount);
  if (bufSize < needed || !frameBuffer || !buf) return false;
  for (int row = 0; row < rowCount; row++) {
    const uint8_t* src = frameBuffer + (y0 + row) * panelWidthBytes + byteX0;
    memcpy(buf + row * bytesPerRow, src, bytesPerRow);
  }
  return true;
}

bool GfxRenderer::copyBufferToRegion(int lx, int ly, int lw, int lh, const uint8_t* buf, size_t bufSize) const {
  int x0, y0, x1, y1;
  if (!logicalRectToPhysicalBounds(orientation, lx, ly, lw, lh, panelWidth, panelHeight, &x0, &y0, &x1, &y1)) {
    return false;
  }
  const int byteX0 = x0 / 8;
  const int byteX1 = x1 / 8;
  const int bytesPerRow = byteX1 - byteX0 + 1;
  const int rowCount = y1 - y0 + 1;
  const size_t needed = static_cast<size_t>(bytesPerRow) * static_cast<size_t>(rowCount);
  if (bufSize < needed || !frameBuffer || !buf) return false;
  for (int row = 0; row < rowCount; row++) {
    uint8_t* dst = frameBuffer + (y0 + row) * panelWidthBytes + byteX0;
    memcpy(dst, buf + row * bytesPerRow, bytesPerRow);
  }
  return true;
}

int GfxRenderer::getSpaceWidth(const int fontId, const EpdFontFamily::Style style) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const auto size = bitmapTextSize(fontId);
  // Advance table fast-path for SD card fonts during layout
  auto sdIt = sdCardFonts_.find(size.sourceId);
  if (sdIt != sdCardFonts_.end() && sdIt->second->hasAdvanceTable()) {
    const uint8_t resolvedStyle = resolveSdCardStyle(*sdIt->second, style);
    uint16_t advanceFP = sdIt->second->getAdvance(' ', resolvedStyle);
    if (advanceFP == 0) {
      sdIt->second->readAdvance(' ', resolvedStyle, &advanceFP);
    }
    return size.scale(fp4::toPixel(advanceFP));
  }

  const auto fontIt = fontMap.find(size.sourceId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", fontId);
    return 0;
  }

  const auto spaceGlyph = fontIt->second.getGlyph(' ', style);
  return spaceGlyph ? size.scale(fp4::toPixel(spaceGlyph->advanceX)) : 0;  // snap 12.4 fixed-point to nearest pixel
}

int GfxRenderer::getSpaceAdvance(const int fontId, const uint32_t leftCp, const uint32_t rightCp,
                                 const EpdFontFamily::Style style) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const auto size = bitmapTextSize(fontId);
  // Advance table fast-path for SD card fonts during layout.
  // Kern data is not loaded during layout (consistent with previous metadataOnly behavior),
  // so we return just the space advance without kerning.
  auto sdIt = sdCardFonts_.find(size.sourceId);
  if (sdIt != sdCardFonts_.end() && sdIt->second->hasAdvanceTable()) {
    const uint8_t resolvedStyle = resolveSdCardStyle(*sdIt->second, style);
    uint16_t advanceFP = sdIt->second->getAdvance(' ', resolvedStyle);
    if (advanceFP == 0) {
      sdIt->second->readAdvance(' ', resolvedStyle, &advanceFP);
    }
    return size.scale(fp4::toPixel(advanceFP));
  }

  const auto fontIt = fontMap.find(size.sourceId);
  if (fontIt == fontMap.end()) return 0;
  const auto& font = fontIt->second;
  const auto spaceGlyph = font.getGlyph(' ', style);
  const int32_t spaceAdvanceFP = spaceGlyph ? static_cast<int32_t>(spaceGlyph->advanceX) : 0;
  // Combine space advance + flanking kern into one fixed-point sum before snapping.
  // Snapping the combined value avoids the +/-1 px error from snapping each component separately.
  const int32_t kernFP = static_cast<int32_t>(font.getKerning(leftCp, ' ', style)) +
                         static_cast<int32_t>(font.getKerning(' ', rightCp, style));
  return size.scale(fp4::toPixel(spaceAdvanceFP + kernFP));
}

int GfxRenderer::getKerning(const int fontId, const uint32_t leftCp, const uint32_t rightCp,
                            const EpdFontFamily::Style style, const int8_t characterSpacing) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const auto size = bitmapTextSize(fontId);
  const auto fontIt = fontMap.find(size.sourceId);
  if (fontIt == fontMap.end()) return 0;
  const int kernFP = fontIt->second.getKerning(leftCp, rightCp, style);  // 4.4 fixed-point
  return size.scale(fp4::toPixel(kernFP) + (characterSpacing != 0 && characterSpacingBoundary(leftCp, rightCp)
                                                ? characterSpacingPixels(1, characterSpacing)
                                                : 0));  // snap 4.4 fixed-point to nearest pixel
}

int GfxRenderer::getTextAdvanceX(const int fontId, const char* text, const EpdFontFamily::Style style,
                                 const uint32_t followingCp, const int8_t characterSpacing, const char* display) const {
  EpdGlyph decoded;
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  prepareFilenameText(fontId, text, style);
  const auto size = bitmapTextSize(fontId);
  const int resolvedFontId = size.sourceId;
  const auto sdIt = sdCardFonts_.find(resolvedFontId);
  SdCardFont::MetricsScope metrics(sdIt == sdCardFonts_.end() ? nullptr : sdIt->second);

  // Measure the exact codepoint stream drawText renders: bidi-reordered and
  // Arabic-shaped (contextual presentation forms, Lam-Alef collapse).
  // Measuring the raw logical text counts the Alef a ligature absorbs and
  // uses base-letter advances instead of presentation-form advances, so RTL
  // lines come out wider than they draw — uneven word gaps and a ragged
  // right margin.
  std::string visual;
  const auto resolved =
      display ? VisualText{display, true}
              : resolveVisualText(text, visual, BidiUtils::BidiBaseDir::AUTO, fontMap, resolvedFontId, style);
  text = resolved.text;
  shaping::PendingGlyph position;

  // Advance table fast-path for SD card fonts during layout.
  // Only positive kerning is needed to stop words drawing wider than their slots.
  // Do not change the existing ligature policy of the metrics-only path.
  if (sdIt != sdCardFonts_.end() && sdIt->second->hasAdvanceTable()) {
    int widthPx = 0;
    int trackingGaps = 0;
    int32_t prevAdvanceFP = 0;
    const bool isSupSub = (style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0;
    const uint8_t styleIdx = resolveSdCardStyle(*sdIt->second, style);
    const auto fontIt = fontMap.find(resolvedFontId);
    if (fontIt == fontMap.end()) {
      LOG_ERR("GFX", "Font %d not found", resolvedFontId);
      return 0;
    }
    const auto& font = fontIt->second;
    uint32_t lastCp = 0;
    uint8_t lastLeftClass = 0;
    bool lastScaledSmallCap = false;
    while (uint32_t cp = utf8NextCodepoint(reinterpret_cast<const uint8_t**>(&text))) {
      if (resolved.shaped && position.consume(cp)) continue;
      if (resolved.shaped && shaping::isGlyphToken(cp)) {
        if (lastCp) widthPx += fp4::toPixel(prevAdvanceFP);
        prevAdvanceFP = position.advanceOr(0);
        if (style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
        position.reset();
        lastCp = cp;
        lastLeftClass = 0;
        lastScaledSmallCap = false;
        continue;
      }
      if (utf8IsVariationSelector(cp) || utf8IsCombiningMark(cp) || BidiUtils::isTransparentMark(cp)) {
        continue;
      }
      const bool scaledSmallCap = isSmallCapsLowercase(style, cp);
      if (scaledSmallCap) {
        cp = smallCapsUppercaseCodepoint(cp);
      }
      SdCardFont::LayoutMetrics metrics;
      const int32_t advFP = resolveSdCardAdvanceFP(*sdIt->second, font, cp, style, styleIdx, &metrics);
      // Snap each glyph separately, as drawing does; retain half-pixel tracking
      // accumulation independently so spacing does not round up at every gap.
      if (lastCp != 0) {
        int32_t kernFP = sdIt->second->getLayoutKerning(styleIdx, lastLeftClass, metrics.rightClass);
        if (lastScaledSmallCap || scaledSmallCap) kernFP = smallCapsAdvanceFP(kernFP);
        widthPx += fp4::toPixel(prevAdvanceFP + kernFP);
      }
      prevAdvanceFP = isSupSub ? halfAdvanceFP(advFP) : (scaledSmallCap ? smallCapsAdvanceFP(advFP) : advFP);
      if (characterSpacing != 0 && characterSpacingBoundary(lastCp, cp)) {
        widthPx += characterSpacingPixels(trackingGaps + 1, characterSpacing) -
                   characterSpacingPixels(trackingGaps, characterSpacing);
        ++trackingGaps;
      }
      lastCp = cp;
      lastLeftClass = metrics.leftClass;
      lastScaledSmallCap = scaledSmallCap;
    }
    if (followingCp != 0 && lastCp != 0) {
      uint32_t adjustedFollowingCp = followingCp;
      const bool followingScaledSmallCap = isSmallCapsLowercase(style, adjustedFollowingCp);
      if (followingScaledSmallCap) {
        adjustedFollowingCp = smallCapsUppercaseCodepoint(adjustedFollowingCp);
      }
      int32_t kernFP = shaping::isGlyphToken(lastCp) ? 0 : font.getKerning(lastCp, adjustedFollowingCp, style);
      const auto followingMetrics = sdIt->second->getLayoutMetrics(adjustedFollowingCp, styleIdx);
      const int32_t layoutKernFP = sdIt->second->getLayoutKerning(styleIdx, lastLeftClass, followingMetrics.rightClass);
      if (layoutKernFP > 0) kernFP = std::max(kernFP, layoutKernFP);
      if (lastScaledSmallCap || followingScaledSmallCap) {
        kernFP = smallCapsAdvanceFP(kernFP);
      }
      prevAdvanceFP += kernFP;
      if (characterSpacing != 0 && characterSpacingBoundary(lastCp, followingCp)) {
        widthPx += characterSpacingPixels(trackingGaps + 1, characterSpacing) -
                   characterSpacingPixels(trackingGaps, characterSpacing);
      }
    }
    return size.scale(widthPx + fp4::toPixel(prevAdvanceFP));
  }

  const auto fontIt = fontMap.find(resolvedFontId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", resolvedFontId);
    return 0;
  }

  uint32_t cp;
  int trackingGaps = 0;
  uint32_t prevCp = 0;
  int widthPx = 0;
  int32_t prevAdvanceFP = 0;  // 12.4 fixed-point: prev glyph's advance + next kern for snap
  bool prevScaledSmallCap = false;
  const auto& font = fontIt->second;
  while ((cp = utf8NextCodepoint(reinterpret_cast<const uint8_t**>(&text)))) {
    if (resolved.shaped && position.consume(cp)) continue;
    if (resolved.shaped && shaping::isGlyphToken(cp)) {
      if (prevCp) widthPx += fp4::toPixel(prevAdvanceFP);
      prevAdvanceFP = position.advanceOr(0);
      if (style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
      position.reset();
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }
    // RTL vowel marks (niqqud/harakat) are zero-advance overlays in drawText — no width.
    if (utf8IsVariationSelector(cp) || BidiUtils::isTransparentMark(cp)) {
      continue;
    }
    if (utf8IsCombiningMark(cp)) {
      continue;
    }
    const bool scaledSmallCap = isSmallCapsLowercase(style, cp);
    if (scaledSmallCap) {
      cp = smallCapsUppercaseCodepoint(cp);
    } else if (characterSpacing == 0) {
      cp = font.applyLigatures(cp, text, style);
    }
    cp = font.getFallbackCodepoint(cp, style);
    const bool hasRealGlyph = font.findGlyphData(decoded, cp, style).glyph != nullptr;

    // Differential rounding: snap (previous advance + current kern) together,
    // matching drawText so measurement and rendering agree exactly.
    if (prevCp != 0) {
      int32_t kernFP = shaping::isGlyphToken(prevCp) ? 0 : font.getKerning(prevCp, cp, style);  // 4.4 fixed-point kern
      if (prevScaledSmallCap || scaledSmallCap) {
        kernFP = smallCapsAdvanceFP(kernFP);
      }
      if (characterSpacing != 0 && characterSpacingBoundary(prevCp, cp)) {
        widthPx += characterSpacingPixels(trackingGaps + 1, characterSpacing) -
                   characterSpacingPixels(trackingGaps, characterSpacing);
        ++trackingGaps;
      }
      widthPx += fp4::toPixel(prevAdvanceFP + kernFP);  // snap 12.4 fixed-point to nearest pixel
    }

    if (syntheticGlyph::isBlankSpace(cp, hasRealGlyph)) {
      prevAdvanceFP = font.getSpaceAdvanceX(cp, style);
      if ((style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0) prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isSolid(cp)) {
      prevAdvanceFP = getSyntheticSolidGlyphMetrics(font, style, cp).advanceX;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isGreekFallback(cp)) {
      prevAdvanceFP = getSyntheticGreekGlyphMetrics(font, style, cp).advanceX;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isReplacementFallback(cp)) {
      prevAdvanceFP = getSyntheticReplacementGlyphMetrics(font, style).advanceX;
      prevCp = cp;
      prevScaledSmallCap = false;
      continue;
    }

    const EpdGlyph* glyph = font.getGlyph(decoded, cp, style);
    prevAdvanceFP = glyph ? glyph->advanceX : 0;
    if ((style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0) {
      prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
    } else if (scaledSmallCap) {
      prevAdvanceFP = smallCapsAdvanceFP(prevAdvanceFP);
    }
    prevCp = cp;
    prevScaledSmallCap = scaledSmallCap;
  }
  if (followingCp != 0 && prevCp != 0) {
    uint32_t adjustedFollowingCp = followingCp;
    const bool followingScaledSmallCap = isSmallCapsLowercase(style, adjustedFollowingCp);
    if (followingScaledSmallCap) {
      adjustedFollowingCp = smallCapsUppercaseCodepoint(adjustedFollowingCp);
    }
    adjustedFollowingCp = font.getFallbackCodepoint(adjustedFollowingCp, style);
    int32_t kernFP = shaping::isGlyphToken(prevCp)
                         ? 0
                         : font.getKerning(prevCp, adjustedFollowingCp, style);  // 4.4 fixed-point kern
    if (prevScaledSmallCap || followingScaledSmallCap) {
      kernFP = smallCapsAdvanceFP(kernFP);
    }
    if (characterSpacing != 0 && characterSpacingBoundary(prevCp, followingCp)) {
      widthPx += characterSpacingPixels(trackingGaps + 1, characterSpacing) -
                 characterSpacingPixels(trackingGaps, characterSpacing);
    }
    widthPx += fp4::toPixel(prevAdvanceFP + kernFP);
  } else {
    widthPx += fp4::toPixel(prevAdvanceFP);  // final glyph's advance
  }
  return size.scale(widthPx);
}

GfxRenderer::ShapingMemoScope::ShapingMemoScope(bool enabled, bool singleFace)
    : enabled_(enabled), critical(enabled && ComplexShaper::beginMemo(singleFace)) {}
GfxRenderer::ShapingMemoScope::~ShapingMemoScope() {
  if (enabled_) ComplexShaper::endMemo();
}

bool GfxRenderer::resolveForDisplay(int fontId, const char* text, EpdFontFamily::Style style,
                                    BidiUtils::BidiBaseDir dir, std::string& out) const {
  if (!indic::containsIndic(text)) return false;
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  prepareFilenameText(fontId, text, style);
  const int sourceId = bitmapTextSize(fontId).sourceId;
  const auto form = resolveVisualText(text, out, dir, fontMap, sourceId, style);
  if (form.text == text) {
    const auto font = fontMap.find(sourceId);
    if (font == fontMap.end() || !font->second.shapingData(style)->shapeHandler) return false;
    // A temporarily unavailable shaper must draw the same fallback layout measured.
    out = text;
  }
  return true;
}

bool GfxRenderer::getCodepointMetrics(const int fontId, const uint32_t cp, const EpdFontFamily::Style style,
                                      int32_t& advanceFP, int& top) const {
  EpdGlyph decoded;
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  prepareFilenameText(fontId, nullptr, style, cp);
  const auto size = bitmapTextSize(fontId);
  const auto fontIt = fontMap.find(size.sourceId);
  if (fontIt == fontMap.end()) return false;
  const auto sd = sdCardFonts_.find(size.sourceId);
  SdCardFont::MetricsScope metrics(sd == sdCardFonts_.end() ? nullptr : sd->second);
  if (syntheticGlyph::isBlankSpace(cp, cp == 0x1680 && fontIt->second.findGlyphData(decoded, cp, style).glyph)) {
    advanceFP = size.scale(fontIt->second.getSpaceAdvanceX(cp, style));
    top = 0;
    return true;
  }
  const EpdGlyph* glyph = fontIt->second.getGlyph(decoded, cp, style);
  if (!glyph) return false;
  advanceFP = size.scale(glyph->advanceX);
  top = size.scale(glyph->top);
  return true;
}

int GfxRenderer::drawScaledCodepoint(int fontId, const uint32_t cp, const EpdFontFamily::Style style, const int x,
                                     const int baselineY, int scale256, const bool pixelState) const {
  EpdGlyph decoded;
  const auto size = bitmapTextSize(fontId);
  fontId = size.sourceId;
  scale256 = size.scale(scale256);
  if (scale256 <= 0 || scale256 > 4096) return 0;
  if (fontCacheManager_ && fontCacheManager_->isScanning()) {
    char utf8[5] = {};
    utf8AppendCodepoint(utf8, cp);
    fontCacheManager_->recordText(utf8, fontId, style);
    return 0;
  }
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  prepareFilenameText(fontId, nullptr, style, cp);
  const auto fontIt = fontMap.find(fontId);
  if (fontIt == fontMap.end()) return 0;
  const EpdFontFamily& font = fontIt->second;
  if (syntheticGlyph::isBlankSpace(cp, cp == 0x1680 && font.findGlyphData(decoded, cp, style).glyph)) {
    return fp4::toPixel(static_cast<int32_t>(font.getSpaceAdvanceX(cp, style)) * scale256 / 256);
  }
  const auto resolved = font.getGlyphData(decoded, cp, style);
  const auto* fontData = resolved.fontData;
  const auto* glyph = resolved.glyph;
  if (!glyph || !fontData) return 0;
  const int advance = fp4::toPixel(static_cast<int32_t>(glyph->advanceX) * scale256 / 256);
  if (glyph->width == 0 || glyph->height == 0 || (renderMode != BW && !fontData->is2Bit)) return advance;

  const int dstW = glyphBitmap::scaledExtent(glyph->width, scale256);
  const int dstH = glyphBitmap::scaledExtent(glyph->height, scale256);
  const int left = x + glyph->left * scale256 / 256;
  const int top = baselineY - glyph->top * scale256 / 256;
  if (!glyphIntersectsStrip(left, top, left + dstW - 1, top + dstH - 1)) return advance;

  int srcW = glyph->width, srcH = glyph->height;
  int paintScale = scale256;
  int paintX = left, paintY = top;
  const uint8_t* bitmap = nullptr;
#if !CROSSINK_SCALABLE_FONTS
  if (dropCapStrikes_ && scale256 > 256 && fontData->is2Bit) {
    const auto sd = sdCardFonts_.find(fontId);
    const auto strike = dropCapStrikes_->locate(fontId, sd == sdCardFonts_.end() ? nullptr : sd->second->loadedPath(),
                                                font.pointSize(), cp, style & 3, scale256, glyph->width, glyph->height);
    if (strike.pixels) {
      // Preserve the cached drop cap's advance, original ink box and last
      // line baseline. Only replace its raster; install/remove needs no reflow.
      paintScale = std::min(dstW * 256 / strike.width, dstH * 256 / strike.height);
      if (paintScale > 0) {
        srcW = strike.width;
        srcH = strike.height;
        paintX += (dstW - glyphBitmap::scaledExtent(srcW, paintScale)) / 2;
        paintY += dstH - glyphBitmap::scaledExtent(srcH, paintScale);
        bitmap = strike.pixels;
      } else {
        paintScale = scale256;
      }
    }
  }
#endif
  if (!bitmap) bitmap = getGlyphBitmap(resolved);
  if (!bitmap) return advance;
  const glyphBitmap::Frame frame{paintX, paintY, 1, 0, 0, 1};
  glyphBitmap::Clip clip{0, 0, glyphBitmap::scaledExtent(srcW, paintScale),
                         glyphBitmap::scaledExtent(srcH, paintScale)};
  if (textClipActive_) {
    glyphBitmap::clipToRect(frame, textClipLeft_, textClipTop_, textClipRight_, textClipBottom_, clip);
  }
  const auto target = glyphTarget(*this, frame, orientation, panelWidth, panelHeight, panelWidthBytes);
  glyphBitmap::drawScaled(bitmap, srcW, srcH, paintScale, fontData->is2Bit, glyphPlane(renderMode), pixelState, target,
                          clip, scaledGlyphGrayscaleBase_, absoluteGrayPlanes, textDarkness_);
#if defined(BOARD_HAS_PSRAM) || (defined(FREEINK_FB_PSRAM) && FREEINK_FB_PSRAM) || defined(CROSSINK_MEMORY_TEST)
  if (grayPairMsb_) {
    auto second = target;
    second.buffer = grayPairMsb_;
    glyphBitmap::drawScaled(bitmap, srcW, srcH, paintScale, fontData->is2Bit, glyphBitmap::Plane::GrayMSB, pixelState,
                            second, clip, scaledGlyphGrayscaleBase_, absoluteGrayPlanes, textDarkness_);
  }
#endif
  return advance;
}

int GfxRenderer::getFontAscenderSize(const int fontId) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const auto size = bitmapTextSize(fontId);
  const auto fontIt = fontMap.find(size.sourceId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", fontId);
    return 0;
  }

  return size.scale(fontIt->second.getData(EpdFontFamily::REGULAR)->ascender);
}

int GfxRenderer::getLineHeight(const int fontId) const {
#if CROSSINK_SCALABLE_FONTS
  ScalableFontAccess access;
#endif
  const auto size = bitmapTextSize(fontId);
  const auto fontIt = fontMap.find(size.sourceId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", fontId);
    return 0;
  }

  return size.scale(fontIt->second.getData(EpdFontFamily::REGULAR)->advanceY);
}

int GfxRenderer::getTextHeight(const int fontId) const { return getFontAscenderSize(fontId); }

void GfxRenderer::drawTextRotated90CW(const int fontId, const int x, const int y, const char* text, const bool black,
                                      const EpdFontFamily::Style style) const {
  EpdGlyph decoded;
  // Cannot draw a NULL / empty string
  if (text == nullptr || *text == '\0') {
    return;
  }

  prepareFilenameText(fontId, text, style);
  const int resolvedFontId = fontId;
  const auto fontIt = fontMap.find(resolvedFontId);
  if (fontIt == fontMap.end()) {
    LOG_ERR("GFX", "Font %d not found", resolvedFontId);
    return;
  }

  const auto& font = fontIt->second;

  std::string buffer;
  const auto scan = utf8ScanText(text);
  if (scan.tokenPlanes) text = replaceTokenPlanes(text, buffer);
  const auto visual =
      scan.complexScript ? resolveComplexText(text, buffer, font.shapingData(style)) : VisualText{text, false};
  text = visual.text;
  shaping::PendingGlyph position;
  int lastBaseY = y;
  int lastBaseLeft = 0;
  int lastBaseWidth = 0;
  int lastBaseTop = 0;
  int32_t prevAdvanceFP = 0;  // 12.4 fixed-point: prev glyph's advance + next kern for snap

  uint32_t cp;
  uint32_t prevCp = 0;
  while ((cp = utf8NextCodepoint(reinterpret_cast<const uint8_t**>(&text)))) {
    if (visual.shaped && position.consume(cp)) continue;
    if (visual.shaped && shaping::isGlyphToken(cp)) {
      if (prevCp) lastBaseY -= fp4::toPixel(prevAdvanceFP);
      renderCharImpl<TextRotation::Rotated90CW>(*this, renderMode, font, cp, x + position.dy, lastBaseY - position.dx,
                                                black, style);
      prevAdvanceFP = position.advanceOr(0);
      prevCp = cp;
      position.reset();
      continue;
    }
    if (utf8IsVariationSelector(cp)) continue;

    // RTL vowel marks (Hebrew niqqud, Arabic harakat) ride the combining-mark
    // path: zero-advance overlays on the preceding base glyph (applyBidiVisual
    // emits base-then-marks per UAX#9 L3). anchorFor pins position-sensitive
    // niqqud (dagesh, shin/sin dots, holam) to their spot on the base; other
    // marks stay centered, raised above the base or (kasra) at their
    // font-native position. Fonts without their glyphs — the built-ins — miss
    // the getGlyph lookup and skip them, as before.
    if (utf8IsCombiningMark(cp) || BidiUtils::isTransparentMark(cp)) {
      const EpdGlyph* combiningGlyph = font.getGlyph(decoded, cp, style);
      if (!combiningGlyph) continue;
      const auto anchor = combiningMark::anchorFor(cp);
      const int raiseBy =
          combiningMark::raiseAboveBase(anchor, combiningGlyph->top, combiningGlyph->height, lastBaseTop);
      const int combiningX = x - raiseBy;
      const int combiningY = combiningMark::anchorOverRotated90CW(anchor, lastBaseY, lastBaseLeft, lastBaseWidth,
                                                                  combiningGlyph->left, combiningGlyph->width);
      renderCharImpl<TextRotation::Rotated90CW>(*this, renderMode, font, cp, combiningX, combiningY, black, style);
      continue;
    }

    cp = font.applyLigatures(cp, text, style);
    cp = font.getFallbackCodepoint(cp, style);
    const bool hasRealGlyph = font.findGlyphData(decoded, cp, style).glyph != nullptr;

    // Differential rounding: snap (previous advance + current kern) as one unit,
    // subtracting for the rotated coordinate direction.
    if (prevCp != 0) {
      const auto kernFP =
          shaping::isGlyphToken(prevCp) ? 0 : font.getKerning(prevCp, cp, style);  // 4.4 fixed-point kern
      lastBaseY -= fp4::toPixel(prevAdvanceFP + kernFP);  // snap 12.4 fixed-point to nearest pixel
    }

    if (syntheticGlyph::isBlankSpace(cp, hasRealGlyph)) {
      prevAdvanceFP = font.getSpaceAdvanceX(cp, style);
      if ((style & (EpdFontFamily::SUP | EpdFontFamily::SUB)) != 0) prevAdvanceFP = halfAdvanceFP(prevAdvanceFP);
      lastBaseLeft = 0;
      lastBaseWidth = 0;
      lastBaseTop = 0;
      prevCp = cp;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isSolid(cp)) {
      const auto metrics = getSyntheticSolidGlyphMetrics(font, style, cp);
      fillSyntheticSolidGlyphRotated90CW(*this, metrics, x, lastBaseY, black);
      lastBaseLeft = metrics.left;
      lastBaseWidth = metrics.width;
      lastBaseTop = metrics.top;
      prevAdvanceFP = metrics.advanceX;
      prevCp = cp;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isGreekFallback(cp)) {
      const auto metrics = getSyntheticGreekGlyphMetrics(font, style, cp);
      drawSyntheticGreekGlyphRotated90CW(*this, metrics, cp, x, lastBaseY, black);
      lastBaseLeft = metrics.left;
      lastBaseWidth = metrics.width;
      lastBaseTop = metrics.top;
      prevAdvanceFP = metrics.advanceX;
      prevCp = cp;
      continue;
    }

    if (!hasRealGlyph && syntheticGlyph::isReplacementFallback(cp)) {
      const auto metrics = getSyntheticReplacementGlyphMetrics(font, style);
      drawSyntheticReplacementGlyphRotated90CW(*this, metrics, x, lastBaseY, black);
      lastBaseLeft = metrics.left;
      lastBaseWidth = metrics.width;
      lastBaseTop = metrics.top;
      prevAdvanceFP = metrics.advanceX;
      prevCp = cp;
      continue;
    }

    const EpdGlyph* glyph = font.getGlyph(decoded, cp, style);

    if (!glyph) {
      // Advance was already flushed into lastBaseY above; clear base metrics so the
      // next character does not kern or attach to stale state.
      prevAdvanceFP = 0;
      lastBaseLeft = 0;
      lastBaseWidth = 0;
      lastBaseTop = 0;
      prevCp = 0;
      continue;
    }

    lastBaseLeft = glyph->left;
    lastBaseWidth = glyph->width;
    lastBaseTop = glyph->top;
    prevAdvanceFP = glyph->advanceX;  // 12.4 fixed-point

    renderCharImpl<TextRotation::Rotated90CW>(*this, renderMode, font, cp, x, lastBaseY, black, style);
    prevCp = cp;
  }
}

uint8_t* GfxRenderer::getFrameBuffer() const { return frameBuffer; }

size_t GfxRenderer::getBufferSize() const { return frameBufferSize; }

// unused
// void GfxRenderer::grayscaleRevert() const { display.grayscaleRevert(); }

void GfxRenderer::setReaderRefresh(RefreshContent content) const {
#ifndef SIMULATOR
  const bool image = content == RefreshContent::Image;
  // Some drivers combine grayscale only in reader mode, collapsing one image shade.
  // EEGO combines in both modes and uses the tone hint to keep both shades.
  const bool checkReaderOnlyWaveform = image && !combinesGrayscaleBase();
  display.setReaderRefresh(content != RefreshContent::Ui);
  if (checkReaderOnlyWaveform && combinesGrayscaleBase()) display.setReaderRefresh(false);
  display.setOverlayFullTone(image || content == RefreshContent::TwoToneText);
#else
  (void)content;
#endif
}

bool GfxRenderer::supportsTextGrayscale() const {
#ifdef SIMULATOR
  return !display.isInverted();
#else
  return display.grayscaleCapabilities(HalDisplay::GrayscaleMode::Overlay).supported();
#endif
}

bool GfxRenderer::combinesGrayscaleBase() const {
#ifdef SIMULATOR
  return false;
#else
  const auto caps = display.grayscaleCapabilities(HalDisplay::GrayscaleMode::Overlay);
  return caps.supported() && caps.base == HalDisplay::GrayscaleBase::Combined;
#endif
}

bool GfxRenderer::displayRetainedGrayscaleOverlay(int x, int y, int width, int height, bool restore) const {
  if (x < 0 || y < 0 || width <= 0 || height <= 0 || x >= getScreenWidth() || y >= getScreenHeight() ||
      width > getScreenWidth() - x || height > getScreenHeight() - y)
    return false;
#ifdef SIMULATOR
  return false;
#else
  int ax, ay, bx, by;
  rotateCoordinates(orientation, x, y, &ax, &ay, panelWidth, panelHeight);
  rotateCoordinates(orientation, x + width - 1, y + height - 1, &bx, &by, panelWidth, panelHeight);
  return display.displayRetainedGrayscaleOverlay(std::min(ax, bx), std::min(ay, by), std::abs(ax - bx) + 1,
                                                 std::abs(ay - by) + 1, restore);
#endif
}

void GfxRenderer::displayGrayscaleBase(HalDisplay::RefreshMode fallback, const bool turnOffScreen) const {
  absoluteGrayPlanes = false;
  display.displayGrayscaleBase(fallback, fadingFix || turnOffScreen);
}

void GfxRenderer::preconditionGrayscale() const { display.preconditionGrayscale(); }

void GfxRenderer::preconditionGrayscale(int x, int y, int w, int h) const {
  if (w <= 0 || h <= 0) return;
  // Rotate the logical rect's opposite corners to physical panel coords; the
  // physical bbox stays axis-aligned for all four orientations.
  int ax, ay, bx, by;
  rotateCoordinates(orientation, x, y, &ax, &ay, panelWidth, panelHeight);
  rotateCoordinates(orientation, x + w - 1, y + h - 1, &bx, &by, panelWidth, panelHeight);
  int x0 = ax < bx ? ax : bx, x1 = ax > bx ? ax : bx;
  int y0 = ay < by ? ay : by, y1 = ay > by ? ay : by;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 >= panelWidth) x1 = panelWidth - 1;
  if (y1 >= panelHeight) y1 = panelHeight - 1;
  if (x1 < x0 || y1 < y0) return;
  display.preconditionGrayscale(static_cast<uint16_t>(x0), static_cast<uint16_t>(y0),
                                static_cast<uint16_t>(x1 - x0 + 1), static_cast<uint16_t>(y1 - y0 + 1));
}

void GfxRenderer::copyGrayscaleLsbBuffers() const { display.copyGrayscaleLsbBuffers(frameBuffer); }

void GfxRenderer::copyGrayscaleMsbBuffers() const { display.copyGrayscaleMsbBuffers(frameBuffer); }

void GfxRenderer::displayGrayBuffer(const bool turnOffScreen) const {
#if defined(CROSSINK_LANGUAGE_BENCHMARK)
  language_benchmark::DisplayScope timing;
#endif
  display.displayGrayBuffer(fadingFix || turnOffScreen);
  absoluteGrayPlanes = false;
}

void GfxRenderer::writeGrayscalePlaneStrip(bool lsbPlane, const uint8_t* scratch, int yStart, int numRows) const {
  // Guard the uint16_t casts below: a negative would wrap to a huge length.
  assert(yStart >= 0 && numRows > 0 && yStart <= static_cast<int>(panelHeight) - numRows);
  display.writeGrayscalePlaneStrip(lsbPlane, scratch, static_cast<uint16_t>(yStart), static_cast<uint16_t>(numRows));
}

bool GfxRenderer::shouldSkipImageBlanking() const {
#ifdef SIMULATOR
  // The simulator has no UC8179 waveform/state model.
  return false;
#else
  return display.shouldSkipImageBlanking();
#endif
}

bool GfxRenderer::supportsStripGrayscale() const { return display.supportsStripGrayscale(); }

void GfxRenderer::freeBwBufferChunks() {
  for (auto& bwBufferChunk : bwBufferChunks) {
    if (bwBufferChunk) {
      freeBwSnapshotChunk(bwBufferChunk);
      bwBufferChunk = nullptr;
    }
  }
}

/**
 * This should be called before grayscale buffers are populated.
 * A `restoreBwBuffer` call should always follow the grayscale render if this method was called.
 * Uses chunked allocation to avoid needing 48KB of contiguous memory.
 * Returns true if buffer was stored successfully, false if allocation failed.
 */
bool GfxRenderer::storeBwBuffer() {
#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
  const uint32_t startMicros = micros();
  ++bwBufferSnapshotStats_.storeAttempts;
#endif
  if (!frameBuffer || frameBufferSize == 0 || bwBufferChunks.empty()) {
#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
    ++bwBufferSnapshotStats_.storeFailures;
    bwBufferSnapshotStats_.lastStoreMicros = micros() - startMicros;
    bwBufferSnapshotStats_.lastStoredBytes = 0;
#endif
    LOG_ERR("GFX", "BW snapshot unavailable: framebuffer=%p bytes=%u chunks=%u", frameBuffer,
            static_cast<unsigned>(frameBufferSize), static_cast<unsigned>(bwBufferChunks.size()));
    return false;
  }

  // Allocate and copy each chunk
  for (size_t i = 0; i < bwBufferChunks.size(); i++) {
    // Check if any chunks are already allocated
    if (bwBufferChunks[i]) {
      LOG_ERR("GFX", "BW snapshot chunk %u was still allocated; freeing it before reuse", static_cast<unsigned>(i));
      freeBwSnapshotChunk(bwBufferChunks[i]);
      bwBufferChunks[i] = nullptr;
    }

    const size_t offset = i * BW_BUFFER_CHUNK_SIZE;
    const size_t chunkSize = std::min(BW_BUFFER_CHUNK_SIZE, static_cast<size_t>(frameBufferSize - offset));
    bwBufferChunks[i] = allocateBwSnapshotChunk(chunkSize);

    if (!bwBufferChunks[i]) {
#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
      ++bwBufferSnapshotStats_.storeFailures;
      bwBufferSnapshotStats_.lastStoreMicros = micros() - startMicros;
      bwBufferSnapshotStats_.lastStoredBytes = static_cast<uint32_t>(offset);
      LOG_ERR("GFX", "BW snapshot allocation failed: chunk=%u/%u bytes=%u copied=%u free=%u max=%u attempt=%u",
              static_cast<unsigned>(i + 1), static_cast<unsigned>(bwBufferChunks.size()),
              static_cast<unsigned>(chunkSize), static_cast<unsigned>(offset), ESP.getFreeHeap(), ESP.getMaxAllocHeap(),
              bwBufferSnapshotStats_.storeAttempts);
#else
      LOG_ERR("GFX", "BW snapshot allocation failed: chunk=%u/%u bytes=%u copied=%u free=%u max=%u",
              static_cast<unsigned>(i + 1), static_cast<unsigned>(bwBufferChunks.size()),
              static_cast<unsigned>(chunkSize), static_cast<unsigned>(offset), ESP.getFreeHeap(),
              ESP.getMaxAllocHeap());
#endif
      // Free previously allocated chunks
      freeBwBufferChunks();
      return false;
    }

    memcpy(bwBufferChunks[i], frameBuffer + offset, chunkSize);
  }

#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
  bwBufferSnapshotStats_.lastStoreMicros = micros() - startMicros;
  bwBufferSnapshotStats_.lastStoredBytes = frameBufferSize;
  LOG_DBG("GFX", "BW snapshot stored: bytes=%u chunks=%u attempt=%u failures=%u elapsed=%uus free=%u max=%u",
          static_cast<unsigned>(frameBufferSize), static_cast<unsigned>(bwBufferChunks.size()),
          bwBufferSnapshotStats_.storeAttempts, bwBufferSnapshotStats_.storeFailures,
          bwBufferSnapshotStats_.lastStoreMicros, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
#endif
  return true;
}

/**
 * This can only be called if `storeBwBuffer` was called prior to the grayscale render.
 * It should be called to restore the BW buffer state after grayscale rendering is complete.
 * Uses chunked restoration to match chunked storage.
 */
void GfxRenderer::restoreBwBuffer() {
#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
  const uint32_t startMicros = micros();
  ++bwBufferSnapshotStats_.restoreAttempts;
#endif
  // Check if all chunks are allocated
  bool missingChunks = !frameBuffer || frameBufferSize == 0 || bwBufferChunks.empty();
  for (const auto& bwBufferChunk : bwBufferChunks) {
    if (!bwBufferChunk) {
      missingChunks = true;
      break;
    }
  }

  if (missingChunks) {
#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
    ++bwBufferSnapshotStats_.restoreFailures;
    bwBufferSnapshotStats_.lastRestoreMicros = micros() - startMicros;
    bwBufferSnapshotStats_.lastRestoredBytes = 0;
    LOG_ERR("GFX", "BW snapshot restore skipped: stored chunks are incomplete (attempt=%u failures=%u)",
            bwBufferSnapshotStats_.restoreAttempts, bwBufferSnapshotStats_.restoreFailures);
#else
    LOG_ERR("GFX", "BW snapshot restore skipped: stored chunks are incomplete");
#endif
    freeBwBufferChunks();
    return;
  }

  for (size_t i = 0; i < bwBufferChunks.size(); i++) {
    const size_t offset = i * BW_BUFFER_CHUNK_SIZE;
    const size_t chunkSize = std::min(BW_BUFFER_CHUNK_SIZE, static_cast<size_t>(frameBufferSize - offset));
    memcpy(frameBuffer + offset, bwBufferChunks[i], chunkSize);
  }

  display.cleanupGrayscaleBuffers(frameBuffer);

  freeBwBufferChunks();
#ifdef CROSSINK_GFX_BUFFER_DIAGNOSTICS
  bwBufferSnapshotStats_.lastRestoreMicros = micros() - startMicros;
  bwBufferSnapshotStats_.lastRestoredBytes = frameBufferSize;
  LOG_DBG("GFX", "BW snapshot restored: bytes=%u chunks=%u attempt=%u failures=%u elapsed=%uus",
          static_cast<unsigned>(frameBufferSize), static_cast<unsigned>(bwBufferChunks.size()),
          bwBufferSnapshotStats_.restoreAttempts, bwBufferSnapshotStats_.restoreFailures,
          bwBufferSnapshotStats_.lastRestoreMicros);
#endif
}

/**
 * Cleanup grayscale buffers using the current frame buffer.
 * Use this when BW buffer was re-rendered instead of stored/restored.
 */
void GfxRenderer::cleanupGrayscaleWithFrameBuffer() const {
  if (frameBuffer) {
    display.cleanupGrayscaleBuffers(frameBuffer);
  }
}

void GfxRenderer::getOrientedViewableTRBL(int* outTop, int* outRight, int* outBottom, int* outLeft) const {
  const auto insets = viewableInsets.rotated(static_cast<unsigned>(orientation));
  *outTop = insets.edges[0];
  *outRight = insets.edges[1];
  *outBottom = insets.edges[2];
  *outLeft = insets.edges[3];
}

bool GfxRenderer::supportsAbsoluteGrayscale() const {
#ifdef SIMULATOR
  return false;
#else
  return display.grayscaleCapabilities(HalDisplay::GrayscaleMode::Absolute).supported();
#endif
}

bool GfxRenderer::supportsDirectGrayscale() const {
#ifdef SIMULATOR
  return false;
#else
  return display.grayscaleCapabilities(HalDisplay::GrayscaleMode::Direct).supported();
#endif
}

bool GfxRenderer::displayAbsoluteGrayscaleBase(HalDisplay::RefreshMode fallback) const {
  absoluteGrayPlanes = false;
#ifdef SIMULATOR
  return false;
#else
  if (!display.displayGrayscaleBase(HalDisplay::GrayscaleMode::Absolute, fallback, fadingFix)) return false;
  absoluteGrayPlanes = true;
  return true;
#endif
}

bool GfxRenderer::displayDirectGrayscaleBase(HalDisplay::RefreshMode fallback) const {
  absoluteGrayPlanes = false;
#ifdef SIMULATOR
  return false;
#else
  if (!display.displayGrayscaleBase(HalDisplay::GrayscaleMode::Direct, fallback, fadingFix)) return false;
  // Direct uploads complete planes, so grayPlanePixel() must use the absolute
  // encoding rather than overlay masks.
  absoluteGrayPlanes = true;
  return true;
#endif
}

void GfxRenderer::setRenderMode(RenderMode mode) {
  if (mode == BW && absoluteGrayPlanes) {
    display.cleanupGrayscaleBuffers(nullptr);
    absoluteGrayPlanes = false;
  }
  renderMode = mode;
}

uint8_t GfxRenderer::getFontPointSize(const int fontId) const {
  const auto size = bitmapTextSize(fontId);
  if (size.enlarged()) return size.points;
  const auto it = fontMap.find(fontId);
  if (it != fontMap.end()) {
#if CROSSINK_SCALABLE_FONTS
    const auto* data = it->second.getData();
    if (data && data->sizeFamily) return data->pointSize;
#endif
    const uint8_t points = it->second.pointSize();
    return points >= 8 && points <= 44 ? points : 0;
  }
  return 0;
}

int GfxRenderer::getFontIdForSize(const int fontId, const uint8_t points) const {
  if (!points) return fontId;
  const auto baseSize = bitmapTextSize(fontId);
  if (baseSize.enlarged() && points == baseSize.points) return fontId;
  const auto it = fontMap.find(baseSize.sourceId);
  if (it == fontMap.end()) return fontId;
#if CROSSINK_SCALABLE_FONTS
  const auto* scalable = it->second.getData();
  if (scalable && scalable->sizeFamily) {
    if (scalable->pointSize == points) return fontId;
    // Families register their bounded size range before layout/rendering. This
    // lookup never opens files, mutates the map, or allocates in the render path.
    for (const auto& font : fontMap) {
      const auto* data = font.second.getData();
      if (data && data->sizeFamily == scalable->sizeFamily && data->pointSize == points) return font.first;
    }
    return fontId;
  }
#endif
  if (!it->second.sizeFamilyId()) return fontId;
  const auto& base = it->second;
  if (base.pointSize() < 8 || base.pointSize() > 44) return fontId;
  int chosenId = baseSize.sourceId;
  unsigned distance = 256;
  uint8_t chosenSize = 0;
  uint8_t largest = 0;
  // SD families may have only the body and one small-print strike resident.
  // Pick the nearest size; on a tie keep SD text from shrinking past the request.
  const bool preferLarger = points >= base.pointSize() || sdCardFonts_.count(baseSize.sourceId) != 0;
  for (const auto& [id, family] : fontMap) {
    if (family.sizeFamilyId() != base.sizeFamilyId() || !family.pointSize()) continue;
    const uint8_t size = family.pointSize();
    largest = std::max(largest, size);
    const unsigned delta = std::abs(int(size) - int(points));
    if (delta < distance || (delta == distance && (preferLarger ? size > chosenSize : size < chosenSize))) {
      chosenId = id;
      chosenSize = size;
      distance = delta;
    }
  }
#if !CROSSINK_SCALABLE_FONTS
  // Closest native size wins within the available range. When a request would
  // exceed that range or collapse into the body size, enlarge the bitmap we
  // already have. No font face, glyph buffer, or SD file is added for this size.
  if (points <= 44 && points > base.pointSize() && (points > largest || chosenSize == base.pointSize())) {
    const auto slot = std::find(bitmapSizeSources_.begin(), bitmapSizeSources_.end(), chosenId);
    if (slot != bitmapSizeSources_.end()) {
      const int alias = BITMAP_SIZE_ID_BASE + (static_cast<int>(slot - bitmapSizeSources_.begin()) << 6) + points;
      if (!fontMap.count(alias)) return alias;
    }
  }
#endif
  return chosenId;
}

bool GfxRenderer::supportsDeferredGrayscaleBase() const {
  return !fadingFix && display.supportsDeferredGrayscaleBase();
}

bool GfxRenderer::displayGrayscaleBaseAsync(HalDisplay::RefreshMode fallback) const {
  absoluteGrayPlanes = false;
  if (fadingFix) {
    displayGrayscaleBase(fallback);
    return false;
  }
  return display.displayGrayscaleBaseAsync(fallback);
}

void GfxRenderer::copyGrayscalePlanes(const uint8_t* lsb, const uint8_t* msb) const {
  display.copyGrayscaleBuffers(lsb, msb);
}
