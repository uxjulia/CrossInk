#pragma once
#include <ShapingRecovery.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Epub.h"
#include "EpubCancellation.h"
#include "EpubRenderMode.h"
#include "ReaderRenderSpec.h"
#include "SectionPageIndex.h"

class Page;
class GfxRenderer;
class ChapterHtmlSlimParser;
class CssParser;

// Full builds can stop between parser chunks. Incremental setup uses the
// cancellation callback only during startBuild().
struct SectionBuildOptions : EpubCancellation {
  const char* previewAnchor = nullptr;
  uint16_t previewMaxPages = 0;
  uint16_t reflowBreakParagraph = 0;
  uint16_t relayoutPreviewParagraph = 0;  // Original one-based XHTML paragraph ordinal.
  uint32_t previewStartOffset = 0;        // Skip earlier paragraphs without laying them out.
  // Reflow can extend its soft deadline once disposable pages are being written.
  // Uses the same caller-owned context as shouldCancel.
  void (*onPreviewPageWritten)(void*) = nullptr;
  bool* cancellationObserved = nullptr;
  // Leave the whole-section font advance prewarm out of the first chunk so the first
  // page lays out sooner; the caller then runs it with prewarmSomeMore().
  bool deferAdvancePrewarm = false;
  bool streamFirstPage = false;
  bool retainReaderFontMetrics = false;
  bool paginateNavigationLinks = false;
  const shaping_recovery::Failures* expectedShapingRecovery = nullptr;
  // Stable-page coordinates stay in the manifest's word/character units until
  // the parser knows the spine's source-text length. This avoids treating page
  // density as uniform when selecting the rendered screen.
  uint32_t referenceUnitOffset = 0;
  uint32_t referenceUnitCount = 0;
  bool referenceUnitsAreCharacters = false;
  uint16_t* resolvedReferencePage = nullptr;

  // Full builds call this between parser steps with no storage lock held.
  // Callers retain responsibility for any render/display lock.
  void (*onBuildCheckpoint)() = nullptr;

  bool isPreview() const {
    return previewMaxPages > 0 && (relayoutPreviewParagraph || (previewAnchor && previewAnchor[0] != '\0'));
  }
};

class Section {
  std::shared_ptr<Epub> epubOwner;
  Epub* epub;
  const int spineIndex;
  GfxRenderer& renderer;
  std::string filePath;
  HalFile file;

  struct StagedChapter;
  struct BuildContext {
    BuildContext();
    ~BuildContext();

    std::unique_ptr<StagedChapter> stagedChapter;
    std::unique_ptr<CssParser> cssParser;
    std::unique_ptr<ChapterHtmlSlimParser> parser;
    SectionPageIndex pageIndex;
    std::string parsePath;
    std::string contentBase;
    std::string imageBasePath;
    std::string htmlPath;
    std::string tmpHtmlPath;
    std::string tmpSectionPath;
    bool reusedHtml = false;
    bool pageCompletionFailed = false;
    bool previousCacheCompatible = false;
    bool previousCacheCandidate = false;
    bool keepReplacementLayoutOnSuspend = false;
    bool previousBuildComplete = false;
    uint16_t previousPageCount = 0;
    uint16_t previousBuiltPageCount = 0;
    uint32_t previousProtectedImageUnits = 0;
    uint32_t previousBaseLayoutSignature = 0;
    bool previousPublisherFontsEnabled = false;
    uint32_t previousPublisherFontFaces = 0;
    uint32_t previousPublisherFaceSignature = 0;
    uint32_t previousPublisherLoadedFaces = 0;
    // HTML byte progress, for estimating the section's total page count while it's still building.
    uint32_t bytesConsumed = 0;
    uint32_t totalBytes = 0;
    // A resumed build replays the old partial from byte zero; retain its prior watermark for telemetry.
    uint32_t replayWatermarkBytes = 0;
    uint16_t replayWatermarkPages = 0;
    shaping_recovery::Failures shapingFailures;
    shaping_recovery::Readiness shapingReadiness;
    // Exponentially-smoothed page-count estimate (0 = not yet seeded) and the bytesConsumed at its
    // last update. The raw byte-ratio estimate jitters as the build crosses dense/sparse regions;
    // the EMA is stepped once per build advance (not per redraw) to damp that wobble.
    float smoothedEstimate = 0;
    uint32_t smoothedAtConsumed = 0;
    // Staging buffer for page serialization (see onPageComplete()).
    std::unique_ptr<uint8_t[]> pageWriteBuffer;
  };
  std::unique_ptr<BuildContext> build_;
  // createSectionFile()'s staging buffer while that full build runs; it owns the
  // allocation. Incremental builds use BuildContext::pageWriteBuffer instead.
  uint8_t* fullBuildPageWriteBuffer_ = nullptr;
  bool buildComplete_ = false;
  bool lastImagesWereSuppressed_ = false;
  bool lastLayoutAbortedForLowMemory_ = false;
  uint16_t imageEstimateViewportHeight_ = 0;
  uint16_t imageEstimateViewportWidth_ = 0;
  uint32_t protectedImageUnits_ = 0;
  // Pages laid out by the active build. Distinct from pageCount, which is the pages
  // available to read and may include a loaded partial file's pages.
  uint16_t builtPageCount_ = 0;
  bool partial_ = false;
  uint16_t partialPageCount_ = 0;
  uint32_t partialProtectedImageUnits_ = 0;
  uint32_t partialBytesConsumed_ = 0;
  uint32_t partialTotalBytes_ = 0;
  uint16_t reflowBreakParagraph_ = 0;
  int reflowFirstPage_ = -1;
  std::string activeBuildTmpSectionPath_;

  // The optional trailer is outside the page/LUT payload, so existing layouts
  // remain readable while a corrected staging file is built.
  uint32_t shapingTrailerOffset_ = 0;
  bool shapingTrailerKnown_ = false;
  shaping_recovery::Failures cachedShapingFailures_;
  shaping_recovery::Readiness cachedShapingReadiness_;

  uint32_t baseLayoutSignature_ = 0;
  bool publisherFontsEnabled_ = false;
  uint32_t publisherFontFaces_ = 0;
  uint32_t publisherFaceSignature_ = 0;
  uint32_t publisherLoadedFaces_ = 0;
  bool writePublisherFontState();
  bool hasCommittedCacheOnDisk() const;
  void resetLoadedCacheState();
  void restoreFailedBuildState(const BuildContext& context);
  bool writeSectionFileHeader(const ReaderRenderSpec& spec);
  uint32_t onPageComplete(std::unique_ptr<Page> page);
  bool ensureBuildFileOpen();
  bool finalizeBuild();
  // Write the LUTs/anchor map (and, for a partial, the watermark trailer), patch the
  // header, stamp the version byte, and swap the tmp .bin over filePath.
  bool commitBuildFile(uint8_t version, uint32_t bytesConsumed, uint32_t totalBytes);
  // Builds write here and are swapped over filePath only on commit, so a prior
  // partial/finalized file stays readable while a rebuild is in progress.
  std::string binTmpPath() const { return filePath + ".part"; }
  std::unique_ptr<Page> loadPageAt(int page, bool preferPsramText) const;
  std::optional<uint32_t> getTextOffsetForPage(uint16_t page, bool reference, uint32_t* textLength) const;
  // Read a page already laid out by the in-progress build (page < build LUT size), from
  // the partially-written tmp .bin without disturbing the build's write cursor.
  std::unique_ptr<Page> loadPageDuringBuild(int page);

 public:
  int reflowPage() const { return reflowFirstPage_; }
  enum class PreviewMatch { Incompatible, Extend, Ready };
  PreviewMatch alignToRelayoutPreview(const Section& preview);
  uint16_t reflowBreak() const { return reflowBreakParagraph_; }
  int getSpineIndex() const { return spineIndex; }
  uint32_t layoutSignature() const {
    return publisherFontFaces_ ? (baseLayoutSignature_ ^ publisherFaceSignature_) * 16777619U : baseLayoutSignature_;
  }
  uint16_t pageCount = 0;
  int currentPage = 0;

  explicit Section(const std::shared_ptr<Epub>& epub, int spineIndex, GfxRenderer& renderer,
                   const char* cacheSuffix = "");
  explicit Section(Epub& epub, int spineIndex, GfxRenderer& renderer, const char* cacheSuffix = "");
  ~Section();
  bool loadSectionFile(const ReaderRenderSpec& spec, bool* layoutMismatch = nullptr);
  static constexpr int ChaptersPerDirectory = 32;
  static std::string layoutDirectory(const Epub& epub, int spineIndex);
  static std::array<uint32_t, 3> completedLayoutIdentity(const Epub& epub, const ReaderRenderSpec& spec);
  bool collectPreparedFaces(uint32_t& faces) const;

  bool clearCache() const;
  static constexpr const char* RELAYOUT_PREVIEW_CACHE_SUFFIX = ".relayout-preview";
  bool discardRelayoutPreview() const;
  // Stamp a bounded retry before rebuilding. If it fails, the original page
  // and position data remain on disk and readable.
  bool claimShapingRecovery(const ReaderRenderSpec& spec, int targetPage = 0);
  const shaping_recovery::Failures& shapingRecoveryTarget() const { return cachedShapingFailures_; }
  bool createSectionFile(const ReaderRenderSpec& spec, const std::function<void()>& popupFn = nullptr,
                         bool* imagesWereSuppressed = nullptr, bool* layoutAbortedForLowMemory = nullptr,
                         SectionBuildOptions buildOptions = {});

  bool startBuild(const ReaderRenderSpec& spec, SectionBuildOptions buildOptions = {},
                  const std::function<void()>& popupFn = nullptr);
  // Idle work may yield after one parser input block, even before a page is finished.
  bool buildSomeMore(int maxPages, bool singleParseStep = false);
  // One slice of the build's deferred font advance prewarm; false when none is left.
  bool prewarmSomeMore();
  void releaseBuildFile();
#if CROSSINK_SCALABLE_FONTS
  uint32_t publisherBodyFontFamily();
#endif
  bool lastBuildImagesWereSuppressed() const { return lastImagesWereSuppressed_; }
  bool lastBuildLayoutAbortedForLowMemory() const { return lastLayoutAbortedForLowMemory_; }
  bool isBuilding() const { return static_cast<bool>(build_); }
  bool isBuildComplete() const { return buildComplete_; }
  // A suspended cache has no unfinished page to bound the last visible offset.
  bool builtPagesCover(uint32_t offset) const {
    return build_ && !build_->pageIndex.empty() &&
           build_->pageIndex[build_->pageIndex.size() - 1].visibleTextOffset >= offset;
  }
  bool activeBuildHasCaughtReadablePages() const { return !build_ || builtPageCount_ >= pageCount; }
  // Best-known total page count: the exact pageCount once finalized, or a smoothed byte-based
  // estimate (pages so far scaled by totalBytes/bytesConsumed, damped by an EMA) while a giant spine
  // is still building, so "page X of Y" / progress don't read off the small build watermark.
  uint16_t estimatedTotalPages() const;
  void abandonBuild();
  // Persist an in-progress build as a partial section file (version sentinel + LUTs +
  // watermark trailer) instead of discarding it, so the next open of this spine can show
  // its pages instantly and only rebuild in the background. Called by the destructor, so
  // any teardown path (exit, sleep, navigation) keeps the work already done. Keeps a
  // pre-existing partial when it covers more pages than this build reached. A
  // completed prefetch may replace a cache known to use different layout settings.
  void suspendBuild(bool replaceIncompatibleLayout = false);
  // The reader confirmed a layout mismatch and reached its target in the replacement.
  void keepReplacementLayoutOnSuspend();
  // True when a partial file was loaded: pageCount is a watermark, not the chapter total.
  bool isPartial() const { return partial_; }

  // Unified page read: from the active build if it has reached the page, otherwise from
  // the on-disk file (finalized section, or a partial the rebuild hasn't caught up to).
  std::unique_ptr<Page> loadPage(int page, bool preferPsramText = false);

  std::unique_ptr<Page> loadPageFromSectionFile();

  // Resolve an anchor from the in-progress build first, then the on-disk anchor map
  // (covers finalized sections and partials from a previous session).
  std::optional<uint16_t> findAnchor(const std::string& anchor) const;
  int getTocIndexForPage(int page) const;

  // True if this spine's unzipped HTML is already cached, so a build won't pay the (multi-second on a
  // giant spine) zip inflation. Lets the reader skip the indexing popup on a fast reopen/rebuild.
  // An incompatible layout can still supply a source paragraph for a preview.
  std::optional<uint16_t> resumeParagraph(uint16_t savedPage, uint32_t savedOffset) const;
  bool hasHtmlCache() const;
  void logFirstPageChapterStaging() const;
  bool hasLayoutCache() const;

  // Look up the page number for an anchor id from the section cache file.
  bool openAnchorMap(FsFile& f, uint16_t& count) const;
  std::optional<uint16_t> getPageForAnchor(const std::string& anchor) const;

  // Look up an anchor among the pages built so far by the in-progress build, so an anchor jump
  // (TOC / chapter select, usually the chapter top = page 0) can resolve without laying out the
  // whole chapter. Returns nullopt if the anchor hasn't been reached yet (build more) or no build.
  std::optional<uint16_t> findAnchorDuringBuild(const std::string& anchor) const;

  // Get the page count from the section cache file without fully loading it.
  std::optional<uint16_t> getCachedPageCount() const;

  // Image units already protected by laid-out pages, and the non-image units
  // projected through the section's XHTML byte density. Both accessors are
  // allocation-free and are used by grouped-chapter progress estimates.
  uint64_t estimatedProtectedImageUnits() const;
  uint64_t estimatedNonImageProjectionUnits() const;

  // Look up the page number for a synthetic paragraph index from XPath p[N].
  // Checks the active incremental build before falling back to the committed cache.
  std::optional<uint16_t> getPageForParagraphIndex(uint16_t pIndex) const;

  // Look up a synthetic paragraph among pages produced by the active build only.
  std::optional<uint16_t> findParagraphDuringBuild(uint16_t pIndex) const;

  // Look up the page number for a running list-item index from the li LUT.
  std::optional<uint16_t> getPageForListItemIndex(uint16_t liIndex) const;

  // Look up the synthetic paragraph index for the given rendered page.
  std::optional<uint16_t> getParagraphIndexForPage(uint16_t page) const;
  struct ParagraphPosition {
    uint16_t index;
    uint16_t offset;
    uint16_t span;
  };
  // Capture the contiguous paragraph run using one cache-file session.
  std::optional<ParagraphPosition> getParagraphPositionForPage(uint16_t page) const;

  // Look up the running list-item index for the given rendered page.
  std::optional<uint16_t> getListItemIndexForPage(uint16_t page) const;

  // Content coordinate recorded at the start of each rendered page. Available
  // for finalized sections and the readable prefix of incremental sections.
  std::optional<uint32_t> getVisibleTextOffsetForPage(uint16_t page) const;
  std::optional<uint32_t> getReferenceTextOffsetForPage(uint16_t page, uint32_t& textLength) const;
  std::optional<uint16_t> getPageForVisibleTextOffset(uint32_t offset, bool preferFirstAtOffset = false) const;
};
