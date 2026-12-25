#pragma once

#include <Epub/RuledLineLayout.h>
#include <Txt.h>

#include <atomic>
#include <optional>
#include <vector>

#include "BookLoadingFeedback.h"
#include "CrossPointSettings.h"
#include "DeferredGrayscale.h"
#include "HapticFeedback.h"
#include "PluginReaderEvents.h"
#include "ReaderButtonShortcuts.h"
#include "ReaderProgressSaveDebouncer.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"
#if CROSSINK_APP_CAP_TOUCH
#include "activities/reader/ReaderPinchGesture.h"
#endif

class TxtReaderActivity final : public Activity {
  PluginReaderEvents pluginEvents;
  ReaderUtils::DeferredGrayscalePlanes deferredGrayscalePlanes;
#ifdef SIMULATOR
  friend struct ReaderMenuOrientationSmokeTest;
  friend struct StatusBarFeatureSmokeTest;
  friend struct ScreenCalibrationSmokeTest;
#endif
  OptionPopup quickActionsPopup;
  uint16_t fittedSpacingTenths = 0;
  char fittedSpacingLabel[16] = {};        // Popup note borrows this value until dismissed.
  uint8_t autoFitLineSpacingOverride = 0;  // 0 inherit, 1 off, 2 on
  void showAutoFitLineSpacingOptions();
  std::unique_ptr<Txt> txt;

  int currentPage = 0;
  int totalPages = 1;
  int pagesUntilFullRefresh = 0;
  // Session-only display toggle; cached page layout remains unchanged.
  bool statusBarVisible = true;
  ReaderButtonShortcuts readerButtonShortcuts;
  bool longPowerButtonHandled = false;
  bool longPressBackHandled = false;
  bool longPressMenuHandled = false;
  bool skipRecentBookUpdateOnEntry = false;
  bool openingWorkPending = true;
  bool firstPageShown = false;  // guarded by RenderLock
  void finishOpeningWork();
  ReaderProgressSaveDebouncer progressSaveDebouncer;
#if CROSSINK_APP_CAP_TOUCH
  ReaderPinchGesture pinchFontGesture;
#endif

  // Streaming text reader - stores file offsets for each page
  std::vector<size_t> pageOffsets;  // File offset for start of each page
  struct PageLine {
    std::string text;
    RuledLineLayout row;
  };
  std::vector<PageLine> currentPageLines;
  int linesPerPage = 0;
  int viewportWidth = 0;
  bool initialized = false;

  // Cached settings for cache validation (different fonts/margins require re-indexing)
  int8_t cachedCharacterSpacing = 0;
  int cachedRuledViewport = -1;
  int cachedRowHeight = 0;
  int cachedFontId = 0;
  uint8_t cachedVerticalMargin = 0;
  uint8_t cachedHorizontalMargin = 0;
  uint8_t cachedParagraphAlignment = CrossPointSettings::LEFT_ALIGN;
  int cachedTopStatusBarHeight = 0;
  int cachedFooterReservedHeight = 0;
  ScreenInsets cachedViewableInsets;
  int cachedOrientedMarginTop = 0;
  int cachedOrientedMarginRight = 0;
  int cachedOrientedMarginBottom = 0;
  int cachedOrientedMarginLeft = 0;
  // Keep one content anchor through repeated bar edits until the reader turns a page.
  std::optional<size_t> statusBarRelayoutOffset;
  int statusBarRelayoutPage = -1;

  void renderPage();
  void renderStatusBar() const;
  void requestPageTurn(bool previous, bool next,
                       haptic_feedback::PageInput input = haptic_feedback::PageInput::Mechanical);

  void initializeReader();
  static size_t parseAndWrapLines(const uint8_t* buffer, size_t chunkSize, size_t fileOffset, size_t fileSize,
                                  int linesPerPage, const GfxRenderer& renderer, int fontId, int vw,
                                  std::vector<PageLine>* outLines, int8_t characterSpacing, int ruledViewportHeight,
                                  int requestedHeight, bool* fullPage = nullptr);
  static uint16_t fitPageLineSpacing(std::vector<PageLine>& lines, GfxRenderer& renderer, int fontId,
                                     int viewportHeight, int8_t spacing, bool ruled, bool fullPage);
  bool loadPageAtOffset(size_t offset, std::vector<PageLine>* outLines, size_t& nextOffset, uint8_t* scratch = nullptr);
  // The last offset is the next unmeasured page while indexing.
  std::atomic<bool> indexing{false};
  bool resumeFailed = false;
  bool pageReadFailed = false;
  bool idleIndexPaused = false;
  void appendBoundary(size_t next);
  void extendIndex(size_t budget);
  void indexThrough(size_t offset);
  void updatePageEstimate();
  bool loadPageIndexCache(const char* suffix);
  void savePageIndexCache() const;
  bool saveProgress(int page);
  bool queueProgressSave();
  bool flushQueuedProgress();
  void saveProgressBeforeRestart();
  void loadProgress();
  void toggleDarkMode();
  void toggleHomeButtonInReader();
  bool consumeLongPowerButtonRelease();
  bool consumeLongPowerButtonHold();
  static bool supportsQuickAction(CrossPointSettings::SHORT_PWRBTN action);
  bool executeReaderShortcutAction(CrossPointSettings::SHORT_PWRBTN action);
  bool executePowerButtonAction();
  bool executeLongPressBackAction();
  bool changeReaderFontSize(bool larger, FontSizeStepMode mode = FontSizeStepMode::Wrap);
  void cycleReaderFont();
  // Font changes and layout invalidation share the caller's RenderLock.
  void rebuildTextLayout();
  bool applyReaderOrientation(uint8_t orientation);
#if CROSSINK_APP_CAP_TOUCH
  bool handlePinchFontResize();
  void resetPinchFontGesture();
#endif

  BookLoadingFeedback openingFeedback;
  bool showOpeningFeedback() {
    if (!openingFeedback.showIfPending(renderer)) return false;
    pagesUntilFullRefresh = 0;
    return true;
  }

 public:
  explicit TxtReaderActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::unique_ptr<Txt> txt,
                             int initialRefreshCountdown, bool skipRecentBookUpdateOnEntry = false,
                             BookLoadingFeedback openingFeedback = {})
      : Activity("TxtReader", renderer, mappedInput),
        txt(std::move(txt)),
        pagesUntilFullRefresh(initialRefreshCountdown),
        skipRecentBookUpdateOnEntry(skipRecentBookUpdateOnEntry),
        openingFeedback(openingFeedback) {}
  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override {
    if (!flushQueuedProgress()) LOG_ERR("PEVT", "Reader progress save failed before sleep");
    pluginEvents.poll(getCurrentBookPath());
    pluginEvents.flush(getCurrentBookPath());
  }
  void loop() override;
  void render(RenderLock&&) override;
  void renderIdle() override;
  bool handleTwoFingerSwipeAction(CrossPointSettings::TWO_FINGER_SWIPE_ACTION action) override;
  bool handleTwoFingerRotation(bool clockwise) override;
#if CROSSINK_APP_CAP_TOUCH
  void cancelPendingReaderPinch() override { pinchFontGesture.cancel(); }
#endif
  bool prepareManualRefresh() override {
    pagesUntilFullRefresh = -1;
    return true;
  }
  bool isReaderActivity() const override { return true; }
  bool isBookReaderActivity() const override { return true; }
  bool usesMenuButtonOrientation() const override { return quickActionsPopup.isActive(); }
  bool usesFullScreenReaderVerticalSwipes() const override {
    return mappedInput.hasTouchHardware() && !mappedInput.hasHomeKey();
  }
  bool canSnapshotForSleepOverlay() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return quickActionsPopup.isActive(); }
  bool blocksGlobalInput() const override { return quickActionsPopup.isActive(); }
  bool handleShortcutAction(uint8_t action, bool fromTouch = false) override;
  bool handleShortcutAction(CrossPointSettings::SHORT_PWRBTN action) override;
  std::string getCurrentBookPath() const override { return txt ? txt->getPath() : std::string{}; }
  std::string getCurrentBookTitle() const override { return txt ? txt->getTitle() : std::string{}; }
  bool getFrontlightPanelBookDetails(FrontlightPanelBookDetails& details) override;
  void onFrontlightPanelOpened() override { saveProgressBeforeRestart(); }
  bool handleFrontlightPanelResult(const FrontlightPanelResult& result) override;

  // Renders the last saved page to the frame buffer without flushing to display.
  // Used by SleepActivity to prepare the background for the overlay sleep mode.
  // Returns false if the page cannot be loaded (missing cache / file error).
  static bool drawCurrentPageToBuffer(const std::string& filePath, GfxRenderer& renderer);
  ScreenshotInfo getScreenshotInfo() const override;
};
