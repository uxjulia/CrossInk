#pragma once
#include <Epub.h>
#include <Epub/FootnoteEntry.h>
#include <Epub/Section.h>
#include <Epub/blocks/ImageBlock.h>
#include <I18nKeys.h>
#include <Memory.h>

#include "BackgroundBuildMemoryGuard.h"
#include "EpubRelayoutPreviewBudget.h"
#if CROSSINK_SCALABLE_FONTS
#include <FontCacheManager.h>

#include "IdleTtfLookahead.h"
#endif
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <string>

#include "AutoPageTurnInterval.h"
#include "BookLoadingFeedback.h"
#include "BookPageEstimate.h"
#include "BookReadingSpeed.h"
#include "BookReadingStats.h"
#include "BookSearchSelection.h"
#include "BookmarkStore.h"
#include "DailyReadingStats.h"
#include "DeferredGrayscale.h"
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
#include "TextPageHistory.h"
#endif
#include "EndOfBookOptions.h"
#include "EpubLinkReturnState.h"
#include "EpubReaderMenuModel.h"
#include "FootnoteLinkTargets.h"
#include "GlobalReadingStats.h"
#include "ManualPageTurnQueue.h"
#include "PluginReaderEvents.h"
#include "ReaderButtonShortcuts.h"
#include "ReaderProgressSaveDebouncer.h"
#include "ReadingSessionJournal.h"
#include "ReadingSessionStats.h"
#include "SectionCacheRepairState.h"
#include "StableReadingPace.h"
#include "activities/Activity.h"
#include "activities/reader/TouchReaderPreviewModel.h"
#include "components/OptionPopup.h"
#include "sync/KeptPosition.h"
#include "sync/SyncPending.h"
#include "util/ReaderBookProgress.h"
#if CROSSINK_APP_CAP_TOUCH
#include "activities/reader/ReaderPinchGesture.h"
#endif

struct ToastRect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
};

struct SleepSyncBook;

struct EpubReflowCheckpoint;

#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC || FREEINK_DEVICE_EEGO_A4 || \
     FREEINK_DEVICE_METALIO_EINK4_PLUS) &&                                         \
    !defined(SIMULATOR)
#define CROSSINK_EPUB_PRERENDER 1
#else
#define CROSSINK_EPUB_PRERENDER 0
#endif

class EpubReaderActivity final : public Activity {
  SleepSyncBook* sleepSyncBook = nullptr;
  PluginReaderEvents pluginEvents;
#ifdef SIMULATOR
  friend struct BookmarkListSmokeTest;
  friend struct ReaderMenuOrientationSmokeTest;
  friend struct EpubReaderCompletionSmokeTest;
  friend struct ScreenCalibrationSmokeTest;
  friend struct ClippingSelectionSmokeTest;
#endif
 public:
#if CROSSINK_SCALABLE_FONTS
  void requestUpdate(bool immediate = false) override {
    idleTtfReady.store(false, std::memory_order_relaxed);
    Activity::requestUpdate(immediate);
  }
#endif
  bool usesFullScreenReaderVerticalSwipes() const override { return true; }
  bool allowFrontlightPanelGesture() const override { return !contentsLinkPreview.load(); }

  struct ReaderSettingsSnapshot {
    uint8_t fontFamily = 0;
    uint8_t readerFontPointSize = DEFAULT_READER_POINT_SIZE;
    uint8_t lineHeightPercent = 100;
    uint8_t wordSpacing = 0;
    uint8_t characterSpacing = 5;
    uint8_t orientation = 0;
    uint8_t screenMarginVertical = 5;
    uint8_t screenMarginHorizontal = 5;
    uint8_t publisherPageNumbers = 0;
    uint8_t paragraphAlignment = 0;
    uint8_t embeddedStyle = 1;
    uint8_t publisherFonts = 0;
    uint8_t hyphenationEnabled = 0;
    uint8_t textAntiAliasing = 1;
    uint8_t textDarkness = 0;
    uint8_t ruledLines = 0;
    uint8_t epubAutoFitLineSpacing = 0;
    uint8_t twoToneTextAA = 0;
    uint8_t imageRendering = 0;
    uint8_t imageGrayscale = 1;
    uint8_t extraParagraphSpacing = 1;
    uint8_t forceParagraphIndents = 0;
    uint8_t focusReadingEnabled = 0;
    uint8_t guideReadingEnabled = 0;
    uint8_t epubRenderMode = 0;
    uint8_t indexingMethod = CrossPointSettings::INDEXING_INCREMENTAL;
    char sdFontFamilyName[64] = "";
  };

  struct BookReaderSettingsData {
    bool hasAutoPageTurnInterval = false;
    uint16_t autoPageTurnSeconds = 0;
    bool hasCustomReaderSettings = false;
    uint32_t readerSettingsOverrideMask = 0;
    bool hasSafeModeOverride = false;
    bool hasRenderModeOverride = false;
    bool hasDictionaryFontOverride = false;
    uint8_t renderMode = 0;
    // Fixed-size per-book state lives inside the already heap-owned reader
    // activity. It avoids a separate string allocation during dictionary use.
    char dictionarySdFontFamilyName[64] = "";
    // Zero follows the reader's current physical point size.
    uint8_t dictionaryFontPointSize = 0;
    uint8_t wordHoldAction = CrossPointSettings::WORD_HOLD_USE_GLOBAL;
    ReaderSettingsSnapshot readerSettings;
  };

 private:
  ReaderUtils::DeferredGrayscalePlanes deferredGrayscalePlanes;
#if CROSSINK_EPUB_PRERENDER
  struct PrerenderKey {
    int spine, page, pageCount, fontId, top, left;
    uint32_t layout;
    uint8_t orientation, darkness;
    bool operator==(const PrerenderKey&) const = default;
  };
  PrerenderKey prerenderKey(int page, int fontId, int top, int left) const;
  void prerenderAdjacentPage(int target, int fontId, int top, int left);
  HeapByteBuffer prerenderBw;
  size_t prerenderBwBytes = 0;
  std::optional<PrerenderKey> preparedTextPage;
  std::unique_ptr<Page> preparedPageData;
  int8_t prerenderTurnDirection = 0;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  std::optional<PrerenderKey> idlePrerender;
  bool idlePrerenderFontsReady = false;
  ReaderUtils::TextPageHistory<PrerenderKey> textHistory;
#endif
#endif
  // The on-disk settings record also carries the dictionary family. Keeping it
  // out of the long-lived reader object matters on the C3: this activity is
  // allocated immediately before an EPUB section needs its largest block.
  // Dictionary children load and own the fixed name only while they are open.
  struct ActiveBookReaderSettingsData {
    bool hasAutoPageTurnInterval = false;
    uint16_t autoPageTurnSeconds = 0;
    bool hasCustomReaderSettings = false;
    uint32_t readerSettingsOverrideMask = 0;
    bool hasSafeModeOverride = false;
    bool hasRenderModeOverride = false;
    uint8_t renderMode = 0;
    ReaderSettingsSnapshot readerSettings;

    ActiveBookReaderSettingsData() = default;
    explicit ActiveBookReaderSettingsData(const BookReaderSettingsData& source)
        : hasAutoPageTurnInterval(source.hasAutoPageTurnInterval),
          autoPageTurnSeconds(source.autoPageTurnSeconds),
          hasCustomReaderSettings(source.hasCustomReaderSettings),
          readerSettingsOverrideMask(source.readerSettingsOverrideMask),
          hasSafeModeOverride(source.hasSafeModeOverride),
          hasRenderModeOverride(source.hasRenderModeOverride),
          renderMode(source.renderMode),
          readerSettings(source.readerSettings) {}
  };

  std::shared_ptr<Epub> epub;
  ActiveBookReaderSettingsData initialBookReaderSettings;
  std::unique_ptr<Section> section = nullptr;
  int currentSpineIndex = 0;
  int nextPageNumber = 0;
  int activeSectionFontId = 0;
  std::optional<uint16_t> pendingPageJump;
  // Set when navigating to a footnote href with a fragment (e.g. #note1).
  // Cleared on the next render after the new section loads and resolves it to a page.
  std::string pendingAnchor;
  std::string pendingFootnotePreviewAnchor;
  bool activeFootnotePreview = false;
  std::atomic<bool> contentsLinkPreview{false};
  int pagesUntilFullRefresh = 0;
  // A Sync Progress return can leave non-reader UI on the panel. This is a
  // one-shot clean base for its first image page; normal image-page cleanup
  // uses pagesUntilFullRefresh independently.
  bool cleanImageBasePending = false;
  bool skipRecentBookUpdateOnEntry = false;
  bool recentBookUpdatePending = false;
  std::atomic<bool> firstOpenPagePresented{false};
  void flushFirstOpenRecents();
  bool removeRecentBookEntry();
  int cachedSpineIndex = 0;
  int cachedChapterPageNumber = 0;
  int cachedTocIndex = -1;  // resolved against the old layout before a settings-driven reset
  int cachedChapterTotalPageCount = 0;
  std::optional<uint32_t> cachedVisibleTextOffset;
  // Consecutive status-bar edits retain one content anchor until navigation.
  std::optional<uint32_t> statusBarRelayoutOffset;
  int statusBarRelayoutSpine = -1;
  int statusBarRelayoutPage = -1;
  struct ChapterGroupEstimateCache {
    int currentSpineIndex = -1;
    int firstSpineIndex = -1;
    int lastSpineIndex = -1;
    uint32_t settingsSignature = 0;
    uint64_t knownSiblingImageUnits = 0;
    uint64_t knownSiblingNonImageUnits = 0;
    uint32_t knownSiblingBytes = 0;
    uint32_t unknownSiblingBytes = 0;
    uint64_t precedingKnownImageUnits = 0;
    uint64_t precedingKnownNonImageUnits = 0;
    uint32_t precedingUnknownBytes = 0;
    uint16_t unknownSiblingCount = 0;
    uint16_t precedingUnknownCount = 0;
    bool siblingEstimateUsed = false;
    bool valid = false;
  } chapterGroupEstimate;
  // Temporary relayout window. Only the canonical section can publish progress,
  // stats, sync positions, or chapter counts.
  struct SectionAnchor {
    int page = -1;
    int toc = -1;
    std::optional<uint32_t> offset;
    uint16_t startParagraph = 0;
    Section::ParagraphPosition paragraph{UINT16_MAX, 0, 0};
  };
  SectionAnchor readSectionAnchor() const;
  // Own the displayed values, never the renderer's temporary string pointers.
  struct DisplayedProgress {
    int spine = -1;
    int page = -1;
    int total = 0;
    int chapterPage = 0;
    int chapterTotal = 0;
    float bookPercent = 0;
    ReaderTimeLeftLabels timeLeft;
  };
  mutable DisplayedProgress displayedProgress;
  struct RelayoutWindow {
    int statusPageOrigin = 0;
    char clock[16]{};
    bool alternateCache = false;
    std::unique_ptr<Section> preview;
    std::unique_ptr<Section> exact;
    ReaderRenderSpec spec;
    uint32_t visibleOffset = 0;
    uint32_t paintedOffset = 0;
    int paintedPage = -1;
    int checkpointedPage = -1;
    bool restoredOverCache = false;
    std::unique_ptr<Section> coveredSection;
    float percent = 0;
    uint32_t lastInteractionAt = 0;
    bool presented = false;
    bool readerMenuPaused = false;
    int edgeDirection = 0;
    int lastCheckedPageCount = -1;
    int last = 0;
    int pendingPage = -1;
  };
  std::unique_ptr<RelayoutWindow> relayoutWindow;
  bool hasReflowCheckpoint = false;
  std::atomic<bool> relayoutWindowActive{false};
  uint16_t relayoutWindowParagraph = 0;
  int pendingStatusPageDelta = 0;
  bool lastRelayoutEmbeddedStyle = false;
  enum class RelayoutWindowExit : uint8_t { None, NextPage, PreviousPage };
  RelayoutWindowExit relayoutWindowExit = RelayoutWindowExit::None;
  bool relayoutWindowExitPendingPaint = false;
  // Only the drawer's render task advances this private parser. A normal
  // reader render can take ownership after checking the committed layout.
  struct DrawerLayout {
    SectionAnchor anchor;
    ReaderRenderSpec spec;
    std::unique_ptr<RelayoutWindow> window;
    std::optional<EpubRelayoutPreviewBudget> budget;
    bool ready = false;
    ~DrawerLayout();
  };
  std::unique_ptr<DrawerLayout> drawerLayout;
  bool stageDrawerLayout(int fontId);
  bool advanceDrawerLayout();
  enum class PreviewStep { More, Ready, Failed };
  PreviewStep buildPreview(RelayoutWindow& window, uint16_t paragraph, uint32_t startOffset,
                           EpubRelayoutPreviewBudget& budget, bool idle, const EpubReflowCheckpoint* restore = nullptr);
  bool tryRelayoutWindow(const ReaderRenderSpec& spec, bool coveredResume = false);
  bool renderRelayoutWindow();
  void pauseRelayoutForReaderMenu();
  bool finishRelayoutReaderMenu(bool invalidateLayout, bool needsExactPosition, bool jumping = false);
  bool advanceRelayoutPreview();
  void selectRelayoutPreviewPage(int target);
  void handleReaderButtonShortcut(const ReaderButtonShortcuts::Result& side);
  void loopRelayoutWindow();
  bool finishIdleRelayoutWindow(uint32_t now);
  void turnRelayoutWindow(bool forward);
  bool advanceExactRelayout();
  void discardRelayoutForJump();
  void discardRelayoutWindow(bool useExact);
  bool resolveRelayoutWindowForSave();

  bool pendingRelayoutReposition = false;
  bool retainRelayoutFontMetrics = false;
  bool pendingSavedPositionResume = false;
  uint16_t cachedPageParagraphIndex = UINT16_MAX;
  uint16_t cachedPageParagraphOffset = 0;
  uint16_t cachedPageParagraphSpan = 0;
  std::atomic<uint8_t> pendingHeapShapeReaderRedrawStages{0};
  static constexpr uint8_t HEAP_SHAPE_REDRAW_CLIP = 1U << 0;
  static constexpr uint8_t HEAP_SHAPE_REDRAW_DICT = 1U << 1;
  unsigned long lastPageTurnTime = 0UL;
  AutoPageTurnDwell autoPageTurnDwell;
  std::atomic<unsigned long> pageTurnDuration{0};
  ManualPageTurnQueue pendingManualPageTurns;
  QueuedTurnRenderingState queuedTurnRendering;
  bool hyphenationPackChecked = false;
  bool checkHyphenationPack();
  // A position another reader left for this book (sync_parked.bin), offered
  // once the first page is on screen. Allocated only when one is found.
  std::unique_ptr<KeptPosition::Offer> keptOffer;
  bool keptOfferShown = false;
  bool openLookupPending = true;
  bool spineWarmupPending = true;
  bool homeCoverPending = true;
  bool offerKeptPosition();
  void applyKeptPosition(const KeptPosition::Offer& offer);
  unsigned long pageShownAtMs = 0UL;
  unsigned long lastRenderCompleteMs = 0UL;
#if CROSSINK_SCALABLE_FONTS
  // One fixed ~2 KiB job replaces retaining deserialized pages across loop ticks.
  FontCacheManager::IdleScalableJob idleTtfJob;
  std::atomic<bool> idleTtfReady{false};
  const Section* idleTtfSection = nullptr;
  IdleTtfLookahead idleTtfLookahead;
  int idleTtfFont = 0;
  void idlePrewarmTtf(int fontId, FontCacheManager& manager);
#endif
  int idlePrewarmSpine = -1;
  int idlePrewarmPage = -1;
  int idlePrewarmFontId = 0;
  bool paceSampleWarmupPending = true;
  uint32_t sessionStartPaceMillis = 0;
  uint16_t sessionStartPaceSampleCount = 0;
  uint32_t sessionPaceSampleSeconds = 0;
  uint16_t sessionPaceSampleCount = 0;
  BookPageEstimate bookPageEstimate;
  StableReadingPace stableReadingPace;
  // In-memory only: one opening of this book, independent of saved book totals.
  BookReadingSpeed sessionReadingSpeed;
  ReadingSpeedPageWords readingSpeedPageWords;
  bool readingSpeedContinuation = false;
  bool readingSpeedWarmupPending = true;
  // A display fallback while fresh text pace or chapter density is unavailable.
  mutable uint32_t lastBookTimeLeftSeconds = 0;
  mutable uint32_t lastChapterTimeLeftSeconds = 0;
  mutable int lastChapterTimeLeftSpine = -1;
  double stableTextPosition = 0;
  double stableTextTotal = 0;
  double pendingStableReadStart = 0;
  uint32_t pendingStableReadSeconds = 0;
  int pendingStableReadSpine = -1;
  int pendingStableReadPage = -1;
  bool hasStableTextPosition = false;
  uint8_t paceImageRendering = UINT8_MAX;
  int stableTextSpine = -1;
  int stableTextPage = -1;
  void refreshStableTextProgress();
  uint32_t sessionReadingSeconds = 0;
  DailyReadingStats::Session dailyReadingSession;
  ReadingSessionDates readingSessionDates;
  DeferredReadingStatsInterval deferredReadingStats;
  ReadingStatsSaveDelay statsSaveDelay;
  ReadingSessionJournal::Session readingSessionJournal;
  int16_t renderedProgressPermille = ReadingSessionJournal::UNKNOWN_PROGRESS;
  uint32_t statsCheckpointRevision = 0;
  void startDisplayedPageInterval(float percent);
  void startDailyReadingInterval();
  uint16_t lastAutoPageTurnIntervalSeconds = 0;
  bool bookHasCustomReaderSettings = false;
  bool bookHasAutoPageTurnInterval = false;
  bool bookHasRenderModeOverride = false;
  bool restoreGlobalReaderSettingsOnExit = false;
  ReaderSettingsSnapshot globalReaderSettingsBeforeBook;
  bool bookReaderSettingsSuspendedForGlobalEdit = false;
  ReaderSettingsSnapshot suspendedBookReaderSettings;
  BookReadingStats stats;
  ReaderGlobalStats globalStats;
  bool bookStatsEnabled = true;
  bool statsTrackingActive = true;
  bool paceDirty = false;
  bool pendingStatsCommit = false;
  void syncStatsTrackingState();
  void commitReadingStatsSession();
  void finalizeReadingStatsOnExit();
  uint32_t globalStatsResetRevisionAtPanelOpen = 0;
  uint32_t ttfRenderGenerationAtPanelOpen = 0;
  bool pendingTtfRenderRelayout = false;
  void relayoutAfterTtfRenderChange();
  // Signals that the next render should reposition within the newly loaded section
  // based on a cross-book percentage jump.
  bool pendingPercentJump = false;
  // Normalized 0.0-1.0 progress within the target spine item, computed from book percentage.
  float pendingSpineProgress = 0.0f;
  std::optional<uint32_t> pendingReferenceUnitOffset;
  uint32_t pendingReferenceUnitCount = 0;
  bool pendingReferenceUnitsAreCharacters = false;
  std::optional<uint16_t> pendingResolvedReferencePage;
  uint16_t pendingParagraphIndex = UINT16_MAX;
  ReaderDrawerState touchReaderDrawerState{};
#if CROSSINK_APP_CAP_TOUCH
  std::unique_ptr<TouchReaderPreviewModel> touchReaderPreviewModel;
  bool touchReaderPreviewAllocationAttempted = false;
#endif
  uint16_t pendingClippingIndex = UINT16_MAX;
  // Kept across a search result jump so Back from the chapter can show the same matches again.
  BookSearchSelection bookSearchSelection;
  // True from a search-result jump until the user turns a page or starts a new search;
  // tells drawSearchHighlight() whether to look for the matched word on the current page.
  std::atomic<bool> searchPreview{false};
  void endSearchPreview();
  // Retained for stepping and reopening the list.
  std::string searchHighlightQuery;
  // A search jump landed in a chapter that was still loading; resolveSearchHighlightOnJump()
  // runs once that chapter's section is ready, instead of right away like a same-chapter jump.
  bool pendingSearchHighlightResolve = false;
  // Where the user was right before the first jump of the current search session (see
  // captureSearchOrigin()/returnToSearchOrigin()). Only meaningful while a search session is
  // active (searchPreview, or bookSearchSelection.listHits still held for reopening).
  uint16_t searchOriginPage = 0;
  uint16_t searchOriginSpine = 0;
  int searchOriginPercent = 0;
  uint16_t searchStartWord = 0;
  uint8_t searchWordCount = 0;
  bool pendingScreenshot = false;
  void takePendingScreenshot();
  static constexpr uint32_t NO_PENDING_SAVE_ERROR = static_cast<uint32_t>(StrId::_COUNT);
  std::atomic<uint32_t> pendingSyncSaveError{NO_PENDING_SAVE_ERROR};
  void queueProgressSaveError() {
    auto none = NO_PENDING_SAVE_ERROR;
    pendingSyncSaveError.compare_exchange_strong(none, static_cast<uint32_t>(StrId::STR_SAVE_PROGRESS_FAILED),
                                                 std::memory_order_relaxed);
  }
  std::atomic<bool> automaticPageTurnActive{false};
  // Session-only display toggle. Layout continues to reserve the same status
  // lane, so switching it never changes the EPUB's page breaks.
  std::atomic<bool> statusBarVisible{true};
  bool longPressMenuHandled = false;
  bool longPressBackHandled = false;
  bool longPowerButtonHandled = false;
  OptionPopup quickActionsPopup;
  ReaderButtonShortcuts readerButtonShortcuts;
  bool touchDictionaryLookupHandled = false;
  int pageLoadRetryCount = 0;
  SectionCacheRepairState sectionCacheRepair;
  enum class BookmarkFeedbackType : uint8_t {
    Added,
    Removed,
    LimitReached,
    Unavailable,
  };
  bool pendingBookmarkFeedback = false;
  BookmarkFeedbackType bookmarkFeedbackType = BookmarkFeedbackType::Added;
  unsigned long bookmarkFeedbackShowTime = 0UL;
  bool pendingCompletedFeedback = false;
  bool completedFeedbackIsFinished = false;
  unsigned long completedFeedbackShowTime = 0UL;
  bool pendingTiltPageTurnFeedback = false;
  bool tiltPageTurnFeedbackEnabled = false;
  bool homeButtonInReaderFeedback = false;
  unsigned long tiltPageTurnFeedbackShowTime = 0UL;
  bool pendingRenderModeToast = false;
  bool renderModeToastShown = false;
  bool pendingSafeModeToast = false;
  bool pendingFontDamagedToast = false;
  bool safeModeToastShown = false;
  uint8_t renderModeToastMode = 0;
  unsigned long renderModeToastShowTime = 0UL;
  std::unique_ptr<uint8_t[]> renderModeToastRegionBuffer;
  size_t renderModeToastRegionBufferSize = 0;
  ToastRect renderModeToastRegion;
  bool renderModeToastRegionSaved = false;
  int completionTriggerSpineIndex = -1;
  float completionTriggerSpineProgress = 1.0f;
  bool completionPromptQueued = false;
  bool completionPromptShown = false;
  bool completionTriggerSeenBelow = false;
  bool completionTriggerCrossed = false;
  bool lastAtOrPastCompletionTrigger = false;

  // Tracks whether this book is currently removed from Recent Books by the
  // removeReadBooksFromRecents feature (set at End-of-Book, cleared if paged back in).
  bool recentsEntryRemoved = false;
  // Set when the reader is left at end-of-book and SETTINGS.moveFinishedToReadFolder is on.
  // Consumed in onExit() to relocate the finished book into /Read/.
  bool pendingReadFolderMove = false;
  // The end screen owns these UI resources only while it is visible.
  std::unique_ptr<EndOfBookOptions> endOfBookOptions;
  std::atomic<bool> endOfBookMenuActive{false};

  // Footnote support
  std::vector<FootnoteEntry> currentPageFootnotes;
  struct NavigationDocumentProbe {
    int spineIndex = -1;
    bool isContents = false;
  };
  std::array<NavigationDocumentProbe, 4> navigationDocumentProbes{};
#if CROSSINK_APP_CAP_TOUCH
  struct ImageTarget {
    int x, y;
    ImageBlock image;
  };
  std::vector<ImageTarget> imageTargets;

  ReaderPinchGesture pinchFontGesture;
  std::atomic<int> topStatusBarTapHeight{0};
  std::atomic<int> bottomStatusBarTapHeight{0};
  portMUX_TYPE footnoteBackTargetMux = portMUX_INITIALIZER_UNLOCKED;
  Rect footnoteBackTarget;
  int footnoteBackTargetDepth = 0;
  FootnoteLinkTargets currentPageFootnoteTouchTargets{};
  uint16_t footnoteTouchFrame = 0;
  struct DeferredFootnoteTap {
    int x;
    int y;
    uint16_t frame;
  };
  std::optional<DeferredFootnoteTap> deferredFootnoteTap;
#endif
  using SavedPosition = EpubLinkReturnState::Position;
  static constexpr int MAX_FOOTNOTE_DEPTH = EpubLinkReturnState::MAX_DEPTH;
  SavedPosition savedPositions[MAX_FOOTNOTE_DEPTH] = {};
  // Render can pop a failed preview. Only the depth is read without RenderLock.
  std::atomic<int> footnoteDepth{0};
  // Main-loop input only; the saved depth prevents a second pop after render recovery.
  int deferredFootnoteBackDepth = 0;

  // Viewport of the last render(), captured so loop()'s lazy partial-extension start
  // builds with identical layout parameters to the pages already rendered.
  uint16_t buildViewportWidth = 0;
  uint16_t buildViewportHeight = 0;
  // Set when the lazy extension start failed, so loop() does not retry every tick.
  bool partialRebuildStartFailed = false;
  // Set when a background extension build aborted for low heap. startBuild() still succeeds in
  // that state -- it is the layout inside buildSomeMore() that runs out of memory -- so without
  // this flag loop() would restart the same doomed build every tick, and skipLoopDelay() would
  // hold the loop at full speed while it did. The reader keeps the pages already laid out; a
  // build is only re-attempted from render() if the reader actually pages past the watermark.
  bool partialRebuildAbortedForLowMemory = false;
  // One-shot guard for the silent restart used before EPUB layout fallback modes. The restart token
  // restores this guard after boot so the resumed attempt can fall through to those modes.
  bool lowMemoryPartialRestartAttempted = false;
  bool hasIndexingPsram = false;
  std::unique_ptr<Section> nextChapterBuild;
  // Idle work first walks the remaining members of the explicit chapter group.
  // This cursor survives a page redraw, but never a section or layout change.
  int nextChapterSiblingSpine = -1;
  bool chapterSiblingCountChanged = false;
  bool nextChapterBuildAttempted = false;
  bool nextChapterBuildReplacesLayout = false;
  std::atomic<unsigned long> lastIdleIndexMs{0};
  enum class IdleChapterWork : uint8_t {
    None,
    BuildAhead,
    ContinueIndexing,
    PrepareNextChapter,
    PrepareHomeCover,
    PrerenderText,
    RefreshCount,
    Relayout
  };
  std::atomic<IdleChapterWork> idleChapterWork{IdleChapterWork::None};
  void requestIdleChapterWork(IdleChapterWork work);
  bool backgroundBuildPausedForLowMemory = false;
  BackgroundBuildMemoryGuard backgroundBuildMemoryGuard;
  // Input should win the next RenderLock race. Keep the incremental parser alive,
  // but do not start another background chunk until the requested render begins.
  std::atomic<bool> backgroundBuildYieldForInput{false};
  // A loan destroys page pixels. The loop normally recomposes under RenderLock;
  // failed storage recovery leaves this set until render() supplies a safe base.
  std::atomic<bool> pageBufferStale{false};
  void invalidatePageBufferAfterBuild(uint32_t loansBefore);
  bool backgroundBuildCanUsePageBuffer() const;
  bool renderQuickActionsPopup();
  void restoreStalePageBufferForInputLock();
  // Full-section next-chapter prefetch is speculative. A forward page turn may
  // stop it, but the visible build at the chapter boundary remains full-section.
  std::atomic<bool> silentPrefetchBuildActive{false};
  std::atomic<bool> silentPrefetchCancelRequested{false};
  std::atomic<bool> sectionBuildCancelRequested{false};
  std::atomic<bool> goHomeAfterBuildCancel{false};

  // Last position successfully persisted by saveProgress, used to skip redundant
  // writeAtomic calls on no-op re-renders.
  int lastSavedSpineIndex = -1;
  int lastSavedPage = -1;
  int lastSavedPageCount = -1;
  ReaderProgressSaveDebouncer progressSaveDebouncer;
  // Records this book on the sync pending-push list once per reading session.
  // saveProgress() can run on the render task (low-heap restart), so it only
  // flags the mark; the main loop and onExit() write it.
  SyncPending::SessionMarker pendingSync;
  std::atomic<bool> pendingSyncDue{false};
  void flushPendingSyncMark();
  bool progressSaveRequiredAfterRelayout = false;
  // Adapted from Sichroteph/YACP commit 3f3c5fc42e794c021edb9832856ef98c2d2065b9
  // (MIT): retain one render-only strip instead of reallocating it on every
  // grayscale page. Internal-heap storage is released before section/index work;
  // PSRAM storage remains reusable for the reader activity lifetime.
  HeapByteBuffer grayscaleStripScratch;
  size_t grayscaleStripScratchSize = 0;
  bool grayscaleStripScratchInPsram = false;
  // Trigger/memoization concept adapted from Sichroteph/YACP commit
  // 3f3c5fc42e794c021edb9832856ef98c2d2065b9 (MIT).
  int preparedNextSpineIndex = -1;
  uint16_t preparedNextViewportWidth = 0;
  uint16_t preparedNextViewportHeight = 0;

  bool renderContents(std::unique_ptr<Page> page, int fontId, int orientedMarginTop, int orientedMarginRight,
                      int orientedMarginBottom, int orientedMarginLeft, bool updatePanel);
  bool ensureGrayscaleStripScratch();
  void releaseGrayscaleStripScratch(bool force = false);
  void drawClippingHighlights(const Page& page, int fontId, int orientedMarginTop, int orientedMarginLeft) const;
  void drawSearchHighlight(const Page& page, int fontId, int orientedMarginTop, int orientedMarginLeft) const;
  void resolveSearchHighlightOnJump(Section& section);
  void jumpToSearchHit(const BookmarkResult& bm, bool resolveHighlight = true);
  void stepSearchResult(bool forward);
  void openSearchResultsList();
  void captureSearchOrigin();
  void returnToSearchOrigin();
  void renderStatusBar(bool onlyChapterCountBars = false) const;
  void refreshChapterCountStatusBars();
  int lastPresentedSpine = -1;
  int lastPresentedPage = -1;
  uint16_t lastPresentedFittedSpacing = 0;
  bool presentedPageUsesGrayscale = false;
  bool chapterCountRefreshPending = false;
  void renderIdle() override;
  void refreshChapterGroupEstimate(uint16_t viewportWidth, uint16_t viewportHeight);
  bool resolveChapterGroupPageProgress(int& currentPage, int& pageCount, float& chapterProgress,
                                       bool& pageCountEstimated) const;
  bool isNavigationLink(const std::string& href);
  std::optional<bool> probeNavigationDocument(int spineIndex);
  int resolvePageLinkSpine(const std::string& href) const;
  bool isTocChapterDestination(int targetSpineIndex, const std::string& anchor) const;
  std::string footnotePreviewCacheSuffix(EpubRenderMode renderMode, const std::string& anchor) const;
  void clearFootnotePreviewState();
  void silentIndexNextChapterIfNeeded(uint16_t viewportWidth, uint16_t viewportHeight);
  bool advanceNextChapterBuild();
  void suspendNextChapterBuild();
  void cancelSilentPrefetchForInput();
  bool restoreCurrentPageBufferAfterSilentIndex();
  // Larger batches are reserved for non-interactive work such as sleep-page preparation.
  static constexpr int BUILD_PAGES_PER_CHUNK = 8;
  // Interactive builds stop as soon as the requested page is ready and give the
  // main loop a chance to observe input between pages.
  static constexpr int INTERACTIVE_BUILD_PAGES_PER_CHUNK = 1;
  static constexpr int BACKGROUND_BUILD_PAGES_PER_TICK = 1;
  // PSRAM readers fill a small window promptly, then continue at idle priority.
  // C3 readers without idle completion keep a larger on-demand buffer.
  static constexpr int PSRAM_BUILD_WINDOW = 3;
  static constexpr int C3_BUILD_WINDOW = 5;
  // Begin replaying saved pages before the reader reaches the end of a partial cache.
  static constexpr int PARTIAL_REBUILD_START_MARGIN = 15;
  // Show the indexing popup when an initial build must lay out more than this many pages up front
  // (a deep resume/jump into a not-yet-built section), so it isn't a silent wait. Kept independent
  // of the small look-ahead window so ordinary landings stay popup-free.
  static constexpr int BUILD_POPUP_PAGE_THRESHOLD = 20;
  // Also show the popup when first building a spine larger than this (uncompressed bytes): its
  // whole HTML must be inflated before page 1 can lay out (the giant single-spine case), which is
  // a multi-second wait. Normal chapters are well under this and stay popup-free.
  static constexpr size_t BUILD_POPUP_BYTE_THRESHOLD = 96 * 1024;
  // If a build predicted to be fast still has not produced the requested page within this
  // window, show the popup while the blocking build continues.
  static constexpr unsigned long BUILD_POPUP_DEADLINE_MS = 1000;
  // Only true during the blocking build-to-target phase. The parser retains the callback during
  // background indexing, so this guard prevents it from drawing over an already-visible page.
  bool buildPopupPending = false;
  void showBuildPopup();
  // Remap the cached reading position once the saved paragraph and prior readable watermark are rebuilt
  // (used after a settings change re-paginates a chapter). Returns true if currentPage moved.
  bool isRelayoutCatchUpComplete() const;
  bool isRelayoutCatchUpComplete(const Section& candidate) const;
  void clearDeferredReposition();
  bool applyDeferredReposition(bool resumeUsingMatchingCache, std::optional<uint16_t> alignedPage = std::nullopt);
  // Saves are suppressed while a footnote preview is on screen so the preview's own
  // position cannot overwrite the reader's. Set allowDuringFootnotePreview for the
  // deliberate on-exit save of the pre-footnote origin, which is the position the
  // suppression exists to protect.
  bool saveProgress(int spineIndex, int currentPage, int pageCount, bool allowDuringFootnotePreview = false,
                    std::optional<uint32_t> visibleTextOffset = std::nullopt);
  bool queueProgressSave(int spineIndex, int currentPage, int pageCount, bool forceSave = false);
  // Caller holds RenderLock, including the render-task low-memory path.
  bool checkpointReadingStatsBeforeRestart();
  std::optional<StrId> checkpointBeforeRestart();
  bool saveProgressBeforeRestart() { return !checkpointBeforeRestart(); }
  bool saveReadingProgress();
  bool saveLinkStack() const;
  void loadLinkStack();
  void cacheCurrentSectionPosition(const SectionAnchor* anchor = nullptr);
  void pauseReadingPaceTimer(const char* reason = "unknown");
  void resumeReadingPaceTimer(const char* reason = "unknown");
  void armReadingPaceWarmup(const char* reason = "unknown");
  bool forwardPageReadElapsed(uint32_t& seconds, const char* source) const;
  bool currentPageReadingSecondsForStats(uint32_t& seconds, const char* source) const;
  void recordCurrentPageReadingTime(const char* source = "unknown", bool deferStorage = false);
  void flushDeferredReadingStats(bool allowCheckpoint = true);
  void checkpointReadingStatsWhenIdle();
  void recordForwardPagePaceSample(uint32_t seconds, const char* source);
  bool getTimeLeftPaceSeconds(float& avgSeconds, const char*& source, uint16_t& sampleCount) const;
  void refreshBookPageEstimate();
  bool estimateRemainingTimeLeftPages(bool bookEstimate, float& remainingPages) const;
  bool estimateTimeLeftSeconds(bool bookEstimate, uint32_t& seconds) const;
  ReaderTimeLeftLabels getSummaryTimeLeft() const;
  bool formatTimeLeftLabel(char* buf, size_t len, bool bookEstimate) const;
  void refreshCachedTimeLeftEstimate();
  void applyBookStatsEditsFromDisk();
  void handleBookStatsReturn(bool returnToReaderMenu);
  void resetCurrentBookStatsAfterDelete();
  void openFileTransfer();
  void openAutoPageTurnIntervalPicker(bool ignoreInitialConfirmRelease = false, bool returnToReaderMenu = false);
  void startClipSelection(const DictionaryClippingRequest* dictionaryRequest = nullptr,
                          bool ignoreInitialBackRelease = false);
  void resetReadingPaceData();
  void resetPageReadingPace();
  void syncPageReadingPaceLayout(uint16_t viewportWidth, uint16_t viewportHeight);
  void captureGlobalReaderSettings();
  void restoreGlobalReaderSettings();
  void loadBookReaderSettings();
  bool saveCurrentBookReaderSettings();
  bool promoteBookReaderSettingsToGlobal();
  void saveDictionaryFontForBook(const char* familyName, uint8_t pointSize);
  void persistReaderSdFontSettings();
  bool saveGlobalSettingsPreservingBookOverrides();
  bool beginGlobalSettingsEdit();
  void endGlobalSettingsEdit();
  bool pendingDrawerSave = false;
  void flushDrawerSave();
  static bool saveReaderOptionsForBook(void* ctx, bool closingLayout);
  static void saveDictionaryFontForBookReader(void* ctx, const char* familyName, uint8_t pointSize);
  static void persistReaderSdFontSettingsForBook(void* ctx);
  static void saveGlobalSettingsForBookReader(void* ctx);
  static void beginGlobalSettingsEditForBookReader(void* ctx);
  static void endGlobalSettingsEditForBookReader(void* ctx);
  // Jump to a percentage of the book (0.0-100.0, two decimals meaningful), mapping it to spine and page.
  void jumpToPercent(float percent);
  void jumpToStablePage(uint32_t page);
  std::atomic<bool> fontStepPending{false};
  void stepReaderFont(bool larger, bool clamp);
  void reindexCurrentSection();
  void prepareCurrentSectionForRelayout(bool preserveStatusBarAnchor = false, const SectionAnchor* anchor = nullptr);
  void executeReaderQuickAction(CrossPointSettings::LONG_PRESS_MENU_ACTION action,
                                bool dictionaryLookupFramebufferContainsPage = true,
                                QuickLockTrigger quickLockTrigger = QuickLockTrigger::LongMenu);
  void openQuickActionsPopup();
  void executeFootnoteQuickAction(bool suppressInitialPowerRelease = false);
  void openFootnoteSelect(bool returnToReaderMenu, bool suppressInitialPowerRelease = false);
#if CROSSINK_APP_CAP_TOUCH
  bool handlePinchFontResize();
  void resetPinchFontGesture();
  void buildFootnoteTouchTargets(const Page& page, int fontId, int orientedMarginTop, int orientedMarginLeft);
  void setFootnoteBackTarget(const Rect& target, int depth);
  bool handleFootnoteBackTap(int touchX, int touchY);
  bool handleTouchFootnoteLink(int touchX, int touchY);
  bool replayDeferredFootnoteTap();
  bool openFootnoteAt(int touchX, int touchY);
#endif
  void suppressPowerShortcutRelease();
  bool consumeLongPowerButtonRelease();
  bool consumeLongPowerButtonHold();
  bool executeShortPowerButtonAction();
  bool executeLongPowerButtonAction();
  void handleClippingJump(const ClippingJumpResult& clipping);
  bool handleReaderLongPress();
  bool openImageZoom(bool automatic = false, int x = -1, int y = -1);
#if !CROSSINK_APP_CAP_TOUCH
  std::unique_ptr<ImageBlock> largestImage;
#endif
  void openWordSelect(bool framebufferContainsPage, int initialTouchX = -1, int initialTouchY = -1,
                      bool autoLookupInitialWord = false);
  std::unique_ptr<Page> reloadDictionaryLookupPage(int pageOffset = 0);
  static std::unique_ptr<Page> reloadDictionaryLookupPageCallback(void* context, int pageOffset);
  void onReaderMenuConfirm(EpubReaderMenuAction action, bool returnToReaderMenu = false,
                           const PendingOverlayResume* replacementResume = nullptr);
  // Opens the reader menu for the current position (short-press Confirm)
  void openReaderMenu();
  void applyOrientation(uint8_t orientation);
  bool handleEndOfBookPageTurn(bool isForwardTurn);
  void requestManualPageTurn(bool isForwardTurn, const char* source);
  bool drainPendingManualPageTurn();
  void clearPendingManualPageTurns(bool requestRecoveryRedraw = true);
  void finishManualPageTurnBrakeIfReady();
  void cancelSilentNextChapterPrefetchForForwardTurn();
  bool isAtBookStart() const;
  void pageTurn(RenderLock& lock, bool isForwardTurn, const char* source);
  bool cachedFinalDisplayPage = false;
  bool isFinalDisplayPage() const;
  float getDisplayBookProgressPercent() const;
  float getCurrentBookProgressPercent(float unavailable = 0.0f) const;
  // Caller holds RenderLock. Matches the status bar's chapter-group title.
  std::string currentChapterTitle(std::string* parentTitle = nullptr) const;
  void updateRecentBookEntry() const;
  void initializeCompletionPromptTrigger();
  bool isAtOrPastCompletionTrigger() const;
  bool shouldQueueCompletionPromptOnChapterExit() const;
  void queueCompletionPromptIfNeeded();
  bool setBookCompleted(bool isCompleted);
  void showCompletedFeedback(bool isCompleted);
  void showTiltPageTurnFeedback(bool enabled);
  // Shared dismissal rule for the transient bookmark/completed/tilt confirmations.
  bool transientFeedbackDismissed(unsigned long showTimeMs) const;
  void toggleHomeButtonInReader();
  void showRenderModeToast(uint8_t renderMode);
  void showSafeModeToast();
  bool storeRenderModeToastRegion(const char* msg);
  void drawRenderModeToastBuffer(const char* msg);
  bool restoreRenderModeToastRegion();

  // Footnote navigation
  void navigateToHref(const std::string& href, bool savePosition = false, bool preferFootnotePreview = false);
  bool restoreSavedPosition(int deferredDepth = 0);

  BookLoadingFeedback openingFeedback;
  const bool fromBookSelection;

 public:
  explicit EpubReaderActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::unique_ptr<Epub> epub,
                              const BookReaderSettingsData& readerSettings, int initialRefreshCountdown,
                              bool cleanImageBaseOnEntry = false, bool skipRecentBookUpdateOnEntry = false,
                              BookLoadingFeedback openingFeedback = {}, bool fromBookSelection = false)
      : Activity("EpubReader", renderer, mappedInput),
        epub(std::move(epub)),
        initialBookReaderSettings(readerSettings),
        pagesUntilFullRefresh(initialRefreshCountdown),
        cleanImageBasePending(cleanImageBaseOnEntry),
        skipRecentBookUpdateOnEntry(skipRecentBookUpdateOnEntry),
        openingFeedback(openingFeedback),
        fromBookSelection(fromBookSelection) {}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override {
    flushDrawerSave();
    suspendNextChapterBuild();
    flushFirstOpenRecents();
    if (!saveReadingProgress()) LOG_ERR("PEVT", "Reader progress save failed before sleep");
    pluginEvents.poll(getCurrentBookPath());
    pluginEvents.flush(getCurrentBookPath());
  }
  void loop() override;
  void render(RenderLock&& lock) override;
  bool handleTwoFingerSwipeAction(CrossPointSettings::TWO_FINGER_SWIPE_ACTION action) override;
  bool handleTwoFingerRotation(bool clockwise) override;
#if CROSSINK_APP_CAP_TOUCH
  void cancelPendingReaderPinch() override { pinchFontGesture.cancel(); }
#endif
  bool prepareManualRefresh() override {
    pagesUntilFullRefresh = -1;
    cleanImageBasePending = true;
    return true;
  }
  bool preventAutoSleep() override { return automaticPageTurnActive; }
  // Caller holds RenderLock. Distant partial-cache replay on PSRAM is optional idle work.
  bool sectionBuildNeedsFastTick() const {
    return section && section->isBuilding() &&
           (static_cast<int>(section->pageCount) <
                section->currentPage + (hasIndexingPsram ? PSRAM_BUILD_WINDOW : C3_BUILD_WINDOW) ||
            (!section->activeBuildHasCaughtReadablePages() &&
             (!hasIndexingPsram || section->currentPage + PARTIAL_REBUILD_START_MARGIN >= section->pageCount)));
  }
  void advanceBackgroundSectionBuild();
  bool runBackgroundSectionBuildStep();
  bool backgroundSectionBuildHasHeap();
  void idlePrewarmNextPage();
  bool skipLoopDelay() override {
    return backgroundBuildCanUsePageBuffer() && sectionBuildNeedsFastTick() && !backgroundBuildPausedForLowMemory &&
           !backgroundBuildYieldForInput.load(std::memory_order_relaxed);
  }
  bool isReaderActivity() const override { return true; }
  bool isBookReaderActivity() const override { return true; }
  bool usesMenuButtonOrientation() const override;
  bool isEpubReaderActivity() const override { return true; }
  bool checkpointForUsbSync() { return saveProgressBeforeRestart(); }
  // ActivityManager holds RenderLock and immediately exits this activity.
  void captureSyncBookOnExit(SleepSyncBook& destination) { sleepSyncBook = &destination; }
  void onInputLockChanged(bool locked) override;
  void onUserInput() override;
  bool handleQuickLockUnlock(QuickLockTrigger trigger) override;
  bool canSnapshotForSleepOverlay() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return usesMenuButtonOrientation(); }
  bool blocksGlobalInput() const override { return quickActionsPopup.isActive(); }
  bool handleShortcutAction(CrossPointSettings::SHORT_PWRBTN action) override;
  bool openReaderSettingsMenu() override {
    if (!epub) {
      return false;
    }
    openReaderMenu();
    return true;
  }
  bool handleShortcutAction(uint8_t action, bool fromTouch = false) override;
  std::string getCurrentBookPath() const override { return epub ? epub->getPath() : std::string{}; }
  std::string getCurrentBookTitle() const override { return epub ? epub->getTitle() : std::string{}; }
  bool getFrontlightPanelBookDetails(FrontlightPanelBookDetails& details) override;
  std::unique_ptr<Activity> createFrontlightReadingStatsActivity() override;
  void onFrontlightPanelOpened() override;
  void onFrontlightPanelClosed() override;
  void onBackdropRenderedForOverlay() override { pageShownAtMs = 0UL; }
  void persistGlobalSettings() override { saveGlobalSettingsPreservingBookOverrides(); }
  bool onFrontlightGlobalSettingsOpened() override { return beginGlobalSettingsEdit(); }
  void onFrontlightGlobalSettingsClosed() override { endGlobalSettingsEdit(); }
  bool handleFrontlightPanelResult(const FrontlightPanelResult& result) override;
  bool handleExternalReaderMenuAction(uint8_t action) override;
  bool restorePendingOverlay(const PendingOverlayResume& resume) override;
  void setAutoPageTurnIntervalSeconds(uint16_t seconds);
  uint16_t getAutoPageTurnIntervalSeconds() const;

  static bool prepareBookWhileCharging(const std::string& path, GfxRenderer& renderer,
                                       const SectionBuildOptions& options, bool (*beginWork)(void*) = nullptr,
                                       void* workContext = nullptr);

  // Renders the last saved page to the frame buffer without flushing to display.
  // Used by SleepActivity to prepare the background for the overlay sleep mode.
  // Returns false if the page cannot be loaded (missing cache / file error).
  static bool drawCurrentPageToBuffer(const std::string& filePath, GfxRenderer& renderer);
  static bool needsBookCss(const BookReaderSettingsData& settings);
  static BookReaderSettingsData readBookReaderSettings(const Epub& epub);
  enum class BookSettingsReadStatus : uint8_t { Missing, Loaded, Invalid };
  // Read only this cache's settings record; no EPUB parsing, migration or history scan.
  static BookReaderSettingsData readBookReaderSettingsForSupport(const std::string& cachePath,
                                                                 BookSettingsReadStatus& status);
  static uint8_t loadBookRenderMode(const std::string& filePath);
  static uint8_t loadBookRenderMode(const Epub& epub);
  static bool saveBookRenderMode(const std::string& filePath, uint8_t renderMode);
  static bool resetBookReaderSettings(const std::string& filePath);
  ScreenshotInfo getScreenshotInfo() const override;
};
