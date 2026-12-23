#pragma once

#include <Memory.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "ComplexShaper.h"
#include "EpdFont.h"
#include "EpdFontData.h"

class HalFile;

// On-disk binary format version for .cpfont files. Defined as a preprocessor
// macro (rather than a constexpr) so it can be stringified into the SD-fonts
// release URL — see FONT_MANIFEST_URL in FontDownloadActivity.h. No integer
// suffix because stringification would include it (e.g. `4U` → `"4U"`).
//
// The canonical version for the build tooling lives in
// lib/EpdFont/scripts/cpfont_version.py. This firmware-side copy must be
// bumped manually when the firmware is updated to support a new format.
// Reader enforcement: SdCardFont::load().
#define CPFONT_VERSION 4

class SdCardFont {
 public:
  static constexpr uint16_t MAX_PAGE_GLYPHS = 512;
  static constexpr uint8_t MAX_STYLES = 4;

  SdCardFont() = default;
  ~SdCardFont();

  // Measurement needs glyph metrics, not pixels. Nested renderer measurements
  // share the same scope; drawing outside it retains the normal bitmap path.
  class MetricsScope {
   public:
    explicit MetricsScope(SdCardFont* font) : font_(font) {
      if (font_) ++font_->metricsDepth_;
    }
    ~MetricsScope() {
      if (font_) --font_->metricsDepth_;
    }
    MetricsScope(const MetricsScope&) = delete;
    MetricsScope& operator=(const MetricsScope&) = delete;

   private:
    SdCardFont* font_;
  };

  static bool takeCorruptGlyphNotice() { return corruptGlyphNotice_.exchange(false); }
  // Owns raw buffers freed in dtor — no shallow-copy semantics. Make any
  // accidental pass-by-value or move a compile-time error.
  SdCardFont(const SdCardFont&) = delete;
  SdCardFont& operator=(const SdCardFont&) = delete;
  SdCardFont(SdCardFont&&) = delete;
  SdCardFont& operator=(SdCardFont&&) = delete;

  // Load .cpfont file: reads header + intervals into RAM, records file layout offsets.
  // Supports v4 (multi-style) format.
  // Returns true on success.
  // A nonzero internal-RAM ceiling is for optional content sizes: includes this object,
  // compact/shared interval and ligature residency, and one reusable bitmap sized
  // to the largest glyph (at most 4KB), plus a 3KB glyph-metrics cache.
  // A lazy bitmap cache uses spare bytes inside this ceiling on C3, or PSRAM on S3.
  // Optional reserves are checked after inspecting glyphs, before allocating tables/scratch.
  // The font object already exists; its size is excluded from the remaining allocation.
  bool load(const char* path, size_t residentLimit = 0, size_t freeHeapReserve = 0, size_t maxAllocHeapReserve = 0);

  // Allocation-free preflight for optional sizes. Returns the mandatory
  // resident-byte ceiling, or 0 if unreadable, oversized, or above limit.
  static size_t contentResidentBytes(const char* path, size_t limit);

  // Pre-read glyphs needed for the given UTF-8 text from SD card.
  // styleMask: bitmask of styles to prewarm (bit 0=regular, 1=bold, 2=italic, 3=bolditalic).
  // Default 0x0F = all present styles.
  // When metadataOnly=true, only glyph metrics are loaded (no bitmap data).
  // When includeKerning=false, ligatures remain active but persistent kern
  // classes and per-page mini matrices are skipped (dictionary-modal policy).
  // Returns number of glyphs that couldn't be loaded (0 on full success).
  int prewarm(const char* utf8Text, uint8_t styleMask = 0x0F, bool metadataOnly = false, bool includeKerning = true);

  // Prewarm a sorted, unique codepoint span. Reader scans already collect this
  // form, so bitmap rendering can skip a UTF-8 encode/decode and a second pass
  // over duplicate characters.
  int prewarmCodepoints(const uint32_t* codepoints, uint32_t cpCount, uint8_t styleMask = 0x0F,
                        bool metadataOnly = false, bool includeKerning = true);

  // Build a compact advance-only table for layout measurement.
  // Extracts ALL unique codepoints from words (no MAX_PAGE_GLYPHS cap),
  // batch-reads advanceX from SD, stores in a sorted per-style table.
  // extraText: optional additional codepoints to warm in the same SD pass
  // (e.g. shaped Arabic presentation forms the measurement path will look up).
  // Returns number of codepoints not found in font coverage.
  int buildAdvanceTable(const char* utf8Text, uint8_t styleMask = 0x0F, const char* extraText = nullptr);
  int buildAdvanceTable(const std::deque<std::string>& words, bool includeHyphen, uint8_t styleMask = 0x0F,
                        const char* extraText = nullptr);
  int buildAdvanceTableForCodepoints(const uint32_t* codepoints, uint32_t cpCount, bool includeSpace,
                                     bool includeHyphen, uint8_t styleMask = 0x0F);

  // Look up advanceX for a codepoint from the advance table.
  // Returns the 12.4 fixed-point advance, or 0 if not found.
  struct LayoutMetrics {
    uint16_t advanceX = 0;
    uint8_t leftClass = 0;
    uint8_t rightClass = 0;
  };
  LayoutMetrics getLayoutMetrics(uint32_t codepoint, uint8_t style) const;
  uint16_t getAdvance(uint32_t codepoint, uint8_t style) const;
  int8_t getLayoutKerning(uint8_t style, uint8_t leftClass, uint8_t rightClass) const;
  void beginLayoutKerning() { layoutKernActive_ = true; }
  void releaseLayoutKerning();
  bool readAdvance(uint32_t codepoint, uint8_t style, uint16_t* outAdvance) const;

  // Returns true if advance table is populated for at least one style.
  bool hasAdvanceTable() const;

  // Reset mini data for all styles and restore stub EpdFontData. Page-sized
  // allocations may be retained when heap is healthy; the persistent advance
  // cache is also preserved so repeated layout passes can reuse fetched metrics.
  void clearCache();

  // Shed discardable bitmap storage (and any mini metadata coupled to it).
  // Keeps advances, standalone metrics, and shaping state. True if storage
  // was freed; only call when there are no borrowed glyph or bitmap pointers.
  bool releaseBitmapCachesForLowMemory();

  // Release optional resident caches before memory-heavy work such as EPUB
  // image extraction. Keeps the font loaded and usable, but future layout or
  // rendering may need to re-read font metadata from SD.
  void releaseForLowMemory(bool preserveAdvanceTable = false);

  // Drop the persistent advance cache. Call when unloading the SD font or
  // when font/size/family/glyph-table state changes.
  void clearPersistentCache();

  // Returns pointer to the managed EpdFont for a given style.
  // Returns nullptr if the style is not present.
  EpdFont* getEpdFont(uint8_t style = 0);

  // Resolve requested style bits to the closest present style.
  uint8_t resolveStyle(uint8_t style) const;

  // Resolve every requested style bit through fallback and return the actual
  // styles that need cache/advance preparation.
  uint8_t resolveStyleMask(uint8_t styleMask) const;

  // Number of styles present in this font file.
  uint8_t styleCount() const { return styleCount_; }

  // Returns true if the glyph pointer points into the overflow buffer.
  bool isOverflowGlyph(const EpdGlyph* glyph) const;

  // Returns the bitmap for an on-demand-loaded (overflow) glyph.
  const uint8_t* getOverflowBitmap(const EpdGlyph* glyph) const;

  // Extract SdCardFont* from an opaque glyphMissCtx pointer.
  // Used by GfxRenderer::getGlyphBitmap() to recover the SdCardFont from EpdFontData::glyphMissCtx.
  static SdCardFont* fromMissCtx(void* ctx);

  struct Stats {
    uint32_t prewarmTotalMs = 0;
    uint32_t sdReadTimeMs = 0;
    uint32_t seekCount = 0;
    uint32_t uniqueGlyphs = 0;
    uint32_t bitmapBytes = 0;
  };
  void logStats(const char* label = "SDCF");
  void resetStats();
  const Stats& getStats() const { return stats_; }
  bool lastPrewarmFailed() const { return lastPrewarmFailed_; }

  // Content hash of the file header + style TOC entries + shaping blobs (computed during load).
  // Used to generate deterministic font IDs for section cache invalidation.
  uint32_t contentHash() const { return contentHash_; }
  const char* loadedPath() const { return filePath_; }

 private:
  // Per-style metadata (parsed from file header/TOC)
  struct CpFontHeader {
    uint32_t intervalCount = 0;
    uint32_t glyphCount = 0;
    uint8_t advanceY = 0;
    int16_t ascender = 0;
    int16_t descender = 0;
    bool is2Bit = false;
    uint16_t kernLeftEntryCount = 0;
    uint16_t kernRightEntryCount = 0;
    uint8_t kernLeftClassCount = 0;
    uint8_t kernRightClassCount = 0;
    uint8_t ligaturePairCount = 0;
  };

  // All per-style data: file offsets, intervals, kern/lig, prewarm cache, EpdFont
  struct PerStyle {
    CpFontHeader header{};

    // File layout offsets for this style's data sections
    uint32_t intervalsFileOffset = 0;
    uint32_t glyphsFileOffset = 0;
    uint32_t kernLeftFileOffset = 0;
    uint32_t kernRightFileOffset = 0;
    uint32_t kernMatrixFileOffset = 0;
    uint32_t ligatureFileOffset = 0;
    uint32_t bitmapFileOffset = 0;

    // RAM lookup: compact sorted BMP prefix, then full-width suffix (on-disk records stay 12 bytes).
    EpdUnicodeInterval* fullIntervals = nullptr;
    EPD_PACKED_BEGIN
    struct BmpInterval16 {
      uint16_t first;
      uint16_t last;
      uint16_t offset;
    } EPD_PACKED_ATTR;
    EPD_PACKED_END
    static_assert(sizeof(BmpInterval16) == 6, "BmpInterval16 must remain compact");
    BmpInterval16* bmpIntervals = nullptr;
    uint16_t bmpIntervalCount = 0;  // At most MAX_INTERVALS (4096), keeping per-style padding unchanged.
    // True when bmpIntervals/fullIntervals above points at another style's table rather than
    // this style's own allocation. Regular/bold/italic weights of the same family almost always
    // cover the identical codepoint set, so a CJK font's multi-KB-per-style table is otherwise
    // paid for once per style. Only the owning style frees it -- see freeStyleAll().
    bool intervalsShared = false;

    // Address the split table in original file order for lookup and cross-style comparison.
    EpdUnicodeInterval intervalAt(uint32_t index) const {
      if (index < bmpIntervalCount) {
        const auto& iv = bmpIntervals[index];
        return {iv.first, iv.last, iv.offset};
      }
      return fullIntervals[index - bmpIntervalCount];
    }

    // Only ligatures remain resident; kerning classes stream in indexed blocks.
    EpdLigaturePair* ligaturePairs = nullptr;
    bool ligaturesLoaded = false;
    uint16_t* kernBlockIndex = nullptr;
    bool kernBlockIndexReady = false;

    // Stub EpdFontData returned when not prewarmed
    EpdFontData stubData{};

    // Mini cache survives PrewarmScopes: subset hits need no SD reads. A bounded
    // union extends it by copying resident glyphs and reading only missing data.
    // Incremental updates stage metadata and any growing bitmap until I/O succeeds;
    // cold rebuilds reuse capacities and free before growing under memory pressure.
    // resetStyleMiniData releases on low heap or sustained bitmap underuse.
    // freeStyleMiniData is the full teardown for style eviction/font unload.
    EpdFontData miniData{};
    EpdUnicodeInterval* miniIntervals = nullptr;
    EpdGlyph* miniGlyphs = nullptr;
    HeapByteBuffer miniBitmap;
    MemoryPool miniBitmapPool = MemoryPool::None;
    uint32_t miniIntervalCount = 0;
    uint32_t miniGlyphCount = 0;
    uint32_t miniIntervalCapacity = 0;
    uint32_t miniGlyphCapacity = 0;
    uint32_t miniBitmapCapacity = 0;
    uint32_t miniBitmapUsed = 0;
    uint8_t miniUnderuseRuns = 0;
    // True when the resident mini was built metadata-only (no bitmaps): it can
    // serve metadata requests but a full render request must rebuild.
    bool miniMetadataOnly = false;
    // Set by a rebuild, consumed by resetStyleMiniData: gates the underuse
    // hysteresis to one evaluation per rebuild (scopes reset twice, and subset
    // hits load nothing new to judge).
    bool miniHysteresisPending = false;

    // Per-page mini kern matrix (built by buildMiniKernMatrix on each full
    // prewarm). miniKernLeftClasses/miniKernRightClasses map ONLY the codepoints
    // used on the current page to renumbered class IDs (1..miniKern*ClassCount).
    // miniKernMatrix is a small miniKernLeftClassCount × miniKernRightClassCount
    // flat matrix. Typical Latin page: ~25×25 matrix = ~625 bytes per style vs
    // ~36KB for the full Literata matrix — ~50× reduction.
    EpdKernClassEntry* miniKernLeftClasses = nullptr;
    EpdKernClassEntry* miniKernRightClasses = nullptr;
    uint16_t miniKernLeftEntryCount = 0;
    uint16_t miniKernRightEntryCount = 0;
    uint8_t miniKernLeftClassCount = 0;
    uint8_t miniKernRightClassCount = 0;
    int8_t* miniKernMatrix = nullptr;
    uint16_t miniKernLeftCapacity = 0;
    uint16_t miniKernRightCapacity = 0;
    uint32_t miniKernMatrixCapacity = 0;
    bool miniKernBuilt = false;  // Covers every resident glyph, including no-pair pages.

    // Optional shaping section (see docs/file-formats.md): the layout font
    // the shaper shapes complex-script runs with. The shaper loads it on first
    // use and drops it in releaseResidentCaches().
    uint32_t shapingBlobOffset = 0;
    uint32_t shapingBlobLength = 0;
    uint32_t shapingBlobKey = 0;  // content hash from the section header
    std::unique_ptr<ComplexShaper> shaper;

    // The EpdFont whose data pointer we manage
    EpdFont epdFont{&stubData};

    bool present = false;
  };

  PerStyle styles_[MAX_STYLES] = {};
  uint8_t styleCount_ = 0;

  // Optional sizes never allocate page caches or full per-style advance tables.
  // Their shared metrics and bounded bitmap cache fit the resident ceiling.
  // 4KB covers normal content glyphs through 44pt; larger files are rejected
  // before registration so layout falls back to a supported physical size.
  friend class SdCardFontManager;
  // Only the manager shares scratch, after all sizes have been admitted. The
  // owner and borrowers remain registered until unloadAll; teardown never
  // dereferences these links. Bitmap caches and measurement caches stay private.
  void shareContentScratchWith(SdCardFont& owner);
  SdCardFont* contentScratchOwner_ = nullptr;
  SdCardFont* contentScratchUser_ = nullptr;
  std::unique_ptr<uint8_t[]> contentBitmap_;
  uint16_t contentBitmapBytes_ = 0;
  bool leanContent_ = false;
  char filePath_[128] = {};

  // Overflow context: glyphMissHandler needs to know which style it's serving
  struct OverflowContext {
    SdCardFont* self;
    uint8_t styleIdx;
  };
  OverflowContext overflowCtx_[MAX_STYLES] = {};

  // Shared on-demand overflow buffer (ring buffer of glyphs loaded via glyphMissHandler)
  static constexpr uint32_t OVERFLOW_CAPACITY = 8;
  struct OverflowEntry {
    EpdGlyph glyph;
    uint8_t* bitmap = nullptr;
    uint32_t codepoint = 0;
    uint8_t styleIdx = 0;
  };
  OverflowEntry overflow_[OVERFLOW_CAPACITY] = {};
  uint32_t overflowCount_ = 0;
  uint32_t overflowNext_ = 0;

  // Compact advance and kerning classes for layout measurement (per-style).
  // Built by buildAdvanceTable(), queried by getAdvance().
  struct AdvanceEntry {
    uint32_t codepoint;
    uint16_t advanceX;  // 12.4 fixed-point
    uint8_t leftClass;
    uint8_t rightClass;
  };
  static_assert(sizeof(AdvanceEntry) == 8, "Layout classes must fit the existing advance table padding");
  // Optional content sizes cannot afford the body's per-style advance tables.
  // One shared, fixed-size associative cache keeps metric lookups off the SD card.
  struct ContentMetricsEntry {
    uint32_t codepoint = 0;
    EpdGlyph glyph{};
    uint8_t style : 7 = MAX_STYLES;  // Invalid until a successful read.
    uint8_t recentlyUsed : 1 = 0;    // Body metrics only; leaves bitmap eviction unchanged.
    bool bitmapValid = false;
    uint16_t bitmapOffset = 0;  // Packed cache offset; uses the entry's existing padding.
  };
  static_assert(sizeof(ContentMetricsEntry) == 24, "Content metrics must retain their 3KB budget");
  static constexpr uint32_t CONTENT_METRICS_CACHE_SIZE = 128;
  static constexpr size_t CONTENT_METRICS_CACHE_BYTES = CONTENT_METRICS_CACHE_SIZE * sizeof(ContentMetricsEntry);
  std::unique_ptr<ContentMetricsEntry[]> contentMetrics_;
  // Packed FIFO storage reuses metric keys, with no per-glyph allocations.
  // PSRAM keeps its 64KB cap; C3 uses at most 8KB of the remaining resident
  // ceiling. Both retain the single-bitmap fallback when the cache cannot fit.
  static constexpr uint16_t CONTENT_BITMAP_SLOT_MAX = 512;
  HeapByteBuffer contentBitmaps_;
  uint32_t contentBitmapCapacity_ = 0;
  uint32_t contentBitmapNext_ = 0;
  uint16_t contentBitmapInternalLimit_ = 0;
  bool contentBitmapsAttempted_ = false;
  bool bodyMetricsAttempted_ = false;
  mutable uint8_t bodyMetricsClock_ = 0;
  uint16_t metricsDepth_ = 0;
  ContentMetricsEntry* contentGlyphMetrics(uint32_t codepoint, uint8_t styleIdx, int32_t glyphIndex) const;
  void prepareContentBitmaps();
  int contentMetricsIndex(const EpdGlyph* glyph) const;
  // Per-style advance table. Sorted by codepoint for binary lookup.
  // Bounded to ADVANCE_CACHE_LIMIT entries; persists across layout passes
  // (across calls to clearCache()) so repeated indexing of the same font
  // amortizes SD reads. Cleared only on font unload or clearPersistentCache().
  // Keep this conservative: the cache is resident per style, so large caps
  // quickly eat heap on the ESP32-C3.
  static constexpr uint32_t ADVANCE_CACHE_LIMIT = 256;
  AdvanceEntry* advanceTable_[MAX_STYLES] = {};
  uint32_t advanceTableSize_[MAX_STYLES] = {};
  uint32_t advanceTableCapacity_[MAX_STYLES] = {};
  // One budget across the four style tables rather than a per-style cap.
  static constexpr uint32_t LAYOUT_KERN_MAX_BYTES = 20 * 1024;
  struct LayoutKern {
    std::unique_ptr<uint16_t[]> storage;
    uint8_t rows = 0;
    uint8_t columns = 0;
    bool attempted = false;
  };
  LayoutKern layoutKern_[MAX_STYLES];
  uint32_t layoutKernBytes_ = 0;
  bool layoutKernActive_ = false;
  void prepareLayoutKerning(uint8_t styleMask);
  void loadLayoutKerning(uint8_t styleIdx);
  bool fillLayoutKernClasses(PerStyle& s, HalFile& file, AdvanceEntry* entries, uint32_t count);
  const AdvanceEntry* findAdvance(uint8_t styleIdx, uint32_t codepoint) const;
  bool advanceTableLookup(uint8_t styleIdx, uint32_t codepoint, uint16_t* outAdvance) const;
  // Grow geometrically so normal layout batches reuse the persistent table
  // instead of repeatedly replacing it. New storage is allocated before the
  // old table is released, preserving the working cache on OOM.
  bool ensureAdvanceTableCapacity(uint8_t styleIdx, uint32_t needed);
  // Merge sortedNew (sorted by codepoint, no overlap with existing) into the
  // advance table for styleIdx, preserving sort order; cap-truncates the tail.
  void mergeIntoAdvanceTable(uint8_t styleIdx, const AdvanceEntry* sortedNew, uint32_t newCount);

  Stats stats_;
  uint32_t contentHash_ = 0;
  uint64_t fileSize_ = 0;
  mutable uint8_t corruptGlyphsLogged_ = 0;
  static inline std::atomic<bool> corruptGlyphNotice_{false};
  bool loaded_ = false;
  bool lastPrewarmFailed_ = false;

  // Per-style helpers
  void freeStyleMiniData(PerStyle& s);
  bool ensureBitmapCapacity(PerStyle& s, uint32_t needed, bool preserveInternalReserve);
  void resetStyleMiniData(PerStyle& s);
  void freeStyleAll(PerStyle& s);
  void freeStyleLigatures(PerStyle& s);
  void freeStyleMiniKern(PerStyle& s);
  bool loadStyleLigatures(PerStyle& s);
  bool buildMiniKernMatrix(PerStyle& s, const uint32_t* codepoints, uint32_t cpCount);
  void applyKernLigaturePointers(PerStyle& s, EpdFontData& data, bool includeKerning) const;
  void applyGlyphMissCallback(uint8_t styleIdx);
  int32_t findGlobalGlyphIndex(const PerStyle& s, uint32_t codepoint) const;
  bool glyphEntryValid(const PerStyle& s, const EpdGlyph& glyph, uint32_t codepoint) const;
  int fetchAdvancesForCodepoints(uint32_t* codepoints, uint32_t cpCount, uint8_t styleMask);
  int failPrewarm(int missed);
  int prewarmCodepointSet(uint32_t* codepoints, uint32_t cpCount, uint8_t styleMask, bool metadataOnly,
                          bool includeKerning, unsigned long startMs);
  template <typename Iter>
  int buildAdvanceTableRange(Iter begin, Iter end, bool includeSpace, bool includeHyphen, uint8_t styleMask,
                             const char* extraText = nullptr);
  int prewarmStyle(uint8_t styleIdx, const uint32_t* codepoints, uint32_t cpCount, bool metadataOnly,
                   bool includeKerning, bool pageOnlyUnderPressure = false);

  // Global helpers
  void freeAll();
  void clearOverflow();
  static void computeStyleFileOffsets(PerStyle& s, uint32_t baseOffset);

  // Static callback for EpdFontData::glyphMissHandler (per-style via OverflowContext)
  static const EpdGlyph* onGlyphMiss(void* ctx, uint32_t codepoint);

  // Static callback for EpdFontData::shapeHandler (per-style via OverflowContext).
  static bool onShape(void* ctx, const char* utf8, std::string* out);
  // ComplexShaper::BlobLoader: maps or reads this style's layout font.
  static bool loadShapingBlob(void* ctx, ComplexShaper::Blob* out);
  // Reads and validates the shaping section header of style `styleIdx`.
  bool loadShapingSection(HalFile& file, uint8_t styleIdx, uint32_t sectionOffset);

  // Static callback for EpdFontData::coverageHandler: answers hasCodepoint()
  // from the RAM-resident full interval table, without SD I/O.
  static bool onCoverageQuery(void* ctx, uint32_t codepoint);
};
