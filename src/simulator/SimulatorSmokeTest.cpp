#ifdef SIMULATOR

#include "SimulatorSmokeTest.h"

#include <Epub.h>
#include <Epub/WordSpacing.h>
#include <Epub/parsers/ChapterHtmlSlimParser.h>
#include <HalScreenCalibration.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Logging.h>
#include <SDL.h>
#include <SdCardFont.h>
#include <Utf8.h>
#include <WiFi.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "AssetDownloadSmokeTest.h"
#include "BookFontSystem.h"
#include "BookmarkListSmokeTest.h"
#include "ClippingSelectionSmokeTest.h"
#include "OpdsCatalogSmokeTest.h"
#include "PluginSmokeTest.h"
#include "ReadingUploadSmokeTest.h"
#include "SilentRestart.h"
#include "StatsUploadSmokeTest.h"
#include "UpstreamFeatureSmokeTest.h"
#include "util/DictionaryRegistry.h"
#include "util/FolderBookIterator.h"
#include "util/ImageDisplayMode.h"
#include "util/SdDebugLog.h"
#include "util/WordSelectNavigator.h"
#if CROSSINK_SCALABLE_FONTS
#include <HalScalableFont.h>
#include <ScalableBuiltins.h>
#include <builtinFonts/bitter_12_regular.h>

#include "FontInstaller.h"
#include "TtfRenderProfileStore.h"
#include "activities/settings/TtfRenderOptionsActivity.h"
#endif
#include <AppVersion.h>
#include <ArduinoJson.h>
#include <Bitmap.h>
#include <Epub/hyphenation/Hyphenator.h>
#include <SupportInfo.h>

#include <memory>
#include <vector>

#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DeviceCapabilities.h"
#include "FilenameFontSystem.h"
#include "HyphenationPackStore.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "ReleaseNotes.h"
#include "SdCardFontSystem.h"
#include "SettingsList.h"
#include "SupportInfoExport.h"
#include "WifiCredentialStore.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#include "activities/boot_sleep/ChargingBookPreparation.h"
#include "activities/boot_sleep/SleepActivity.h"
#include "activities/boot_sleep/SleepCoverAssets.h"
#include "activities/home/AlertActivity.h"
#include "activities/home/BookActions.h"
#include "activities/home/FileBrowserActivity.h"
#include "activities/home/HomeActivity.h"
#include "activities/home/RecentBookProgress.h"
#include "activities/home/SavedItemsHomeActivity.h"
#include "activities/library/LibraryActivity.h"
#include "activities/network/CrossPointWebServerActivity.h"
#include "activities/network/NetworkModeSelectionActivity.h"
#include "activities/network/StatsUploadActivity.h"
#include "activities/network/UsbDriveActivity.h"
#include "activities/reader/BookLoadingFeedback.h"
#include "activities/reader/BookReadingStats.h"
#include "activities/reader/BookStatsActivity.h"
#include "activities/reader/BookStatsView.h"
#include "activities/reader/ButtonImageZoomActivity.h"
#include "activities/reader/ControlsOptionsActivity.h"
#include "activities/reader/DictionaryDefinitionActivity.h"
#include "activities/reader/DictionaryWordSelectActivity.h"
#include "activities/reader/EndOfBookOptions.h"
#include "activities/reader/EpubReaderActivity.h"
#include "activities/reader/EpubReaderBookmarkListActivity.h"
#include "activities/reader/EpubReaderChapterSelectionActivity.h"
#include "activities/reader/EpubReaderClippingListActivity.h"
#include "activities/reader/EpubReaderDrawerActivity.h"
#include "activities/reader/EpubReaderFootnotesActivity.h"
#include "activities/reader/EpubReaderPercentSelectionActivity.h"
#include "activities/reader/EpubReaderUtils.h"
#include "activities/reader/EpubRelayoutPreviewBudget.h"
#include "activities/reader/KOReaderSyncActivity.h"
#include "activities/reader/QrDisplayActivity.h"
#include "activities/reader/ReaderButtonShortcuts.h"
#include "activities/reader/ReaderFontLoading.h"
#include "activities/reader/ReaderRuling.h"
#include "activities/reader/ReaderUtils.h"
#include "activities/reader/TxtReaderActivity.h"
#include "activities/reader/XtcReaderActivity.h"
#include "activities/reader/XtcReaderMenuActivity.h"
#include "activities/settings/AboutActivity.h"
#include "activities/settings/AssetDownloadActivity.h"
#include "activities/settings/ButtonRemapActivity.h"
#include "activities/settings/DictionarySelectActivity.h"
#include "activities/settings/FontDownloadActivity.h"
#include "activities/settings/FontSelectionActivity.h"
#include "activities/settings/FrontlightTimePickerActivity.h"
#include "activities/settings/HyphenationManagerActivity.h"
#include "activities/settings/KOReaderSettingsActivity.h"
#include "activities/settings/KeyboardLayoutsActivity.h"
#include "activities/settings/OpdsServerListActivity.h"
#include "activities/settings/OtaUpdateActivity.h"
#include "activities/settings/QuickActionsActivity.h"
#include "activities/settings/ReleaseNotesActivity.h"
#include "activities/settings/ScreenCalibrationActivity.h"
#include "activities/settings/SettingsActivity.h"
#include "activities/settings/StatusBarSettingsActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/FrontlightPanelActivity.h"
#include "activities/util/IntervalSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "activities/util/OptionSelectionActivity.h"
#include "components/CompactHeader.h"
#include "components/CoverGridHomeUi.h"
#include "components/DeviceUiScale.h"
#include "components/HeaderDate.h"
#include "components/TouchHeaderBackButton.h"
#include "components/TouchRegistry.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/themes/dashboard/DashboardTheme.h"
#include "components/themes/minimal/CalibratedThemeLayout.h"
#include "components/themes/minimal/MinimalTheme.h"
#include "simulator/SimulatorHomeKeyInput.h"
#include "sync/BookSyncFile.h"
#include "sync/SyncIds.h"
#include "sync/SyncParked.h"
#include "sync/SyncPending.h"
#include "sync/SyncState.h"
#include "util/ButtonShortcutController.h"
#include "util/Dictionary.h"

extern ActivityManager activityManager;
extern GfxRenderer renderer;
extern MappedInputManager mappedInputManager;
extern bool dispatchButtonShortcut(const ButtonShortcutController::Result& result);
extern CrossPointSettings::SHORT_PWRBTN getPowerButtonAction();

// Use a detached reader so these boundary checks cannot race its render task.
struct EpubReaderCompletionSmokeTest {
  static std::optional<uint32_t> statusAnchor;

  static bool zoomPopupKeepsPage() {
    auto book = std::make_unique<Epub>("/map.epub", "/.crosspoint");
    EpubReaderActivity reader(renderer, mappedInputManager, std::move(book), {}, 1);
    reader.lastPresentedPage = 7;
    reader.pageBufferStale = false;
    ImageBlock image("/map.jpg", "", 320, 480);
#if CROSSINK_APP_CAP_TOUCH
    reader.imageTargets.push_back({0, 0, image});
#else
    reader.largestImage = std::make_unique<ImageBlock>(image);
#endif
    reader.openQuickActionsPopup();
    RenderLock lock;
    reader.render(std::move(lock));
    if (!reader.quickActionsPopup.isActive() || reader.lastPresentedPage != 7) return false;
#if CROSSINK_APP_CAP_TOUCH
    return reader.imageTargets.size() == 1;
#else
    return reader.largestImage != nullptr;
#endif
  }

  static bool deferredRecents(const char* path) {
    auto book = std::make_unique<Epub>(path, "/.crosspoint");
    if (!book->load()) return false;
    auto reader = std::make_unique<EpubReaderActivity>(renderer, mappedInputManager, std::move(book),
                                                       EpubReaderActivity::BookReaderSettingsData{}, 1);
    SETTINGS.removeReadBooksFromRecents = true;
    reader->statsTrackingActive = false;
    const auto listed = [&] {
      const auto& books = RECENT_BOOKS.getBooks();
      return std::any_of(books.begin(), books.end(), [path](const auto& entry) { return entry.path == path; });
    };
    // Reach the end before a new book was added. Paging back must still restore it.
    reader->recentBookUpdatePending = true;
    if (!reader->removeRecentBookEntry()) return false;
    reader->flushFirstOpenRecents();
    if (listed()) return false;
    reader->updateRecentBookEntry();
    if (!listed()) return false;

    // Finish a previously opened book before the deferred promotion runs.
    reader->recentBookUpdatePending = true;
    reader->setBookCompleted(true);
    reader->flushFirstOpenRecents();
    if (listed()) return false;
    reader->setBookCompleted(false);
    return listed();
  }

  static bool readingSpeed(uint32_t& expected, void (*capture)(const char*)) {
    static int step = 0;
    static int lastPage = -1;
    static int lastSpine = -1;
    static uint32_t words = 0;
    static uint32_t seconds = 0;
    if (expected > 0) {
      const auto* stats = dynamic_cast<BookStatsActivity*>(activityManager.simulatorCurrentActivity());
      if (!stats) return false;
      if (stats->estimatedReadingSpeed != expected) std::_Exit(1);
      return true;
    }
    auto* reader = dynamic_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock() || !reader || !reader->section || reader->lastPresentedPage < 0 ||
        (reader->lastPresentedPage == lastPage && reader->lastPresentedSpine == lastSpine))
      return false;
    lastPage = reader->lastPresentedPage;
    lastSpine = reader->lastPresentedSpine;
    if (!reader->statsTrackingActive || reader->readingSpeedPageWords.words < 20) std::_Exit(1);
    if (step == 0) capture("session-wpm-warming-up");
    if (words < BookReadingSpeed::minimumWords || step < 8) {
      if (reader->stats.readingSpeed.wordsPerMinute() != 0 || reader->sessionReadingSpeed.wordsPerMinute() != 0)
        std::_Exit(1);
      uint32_t elapsed = 16;
      const char* input = step == 1 ? "auto" : "button";
      if (step == 2) elapsed = 1;
      if (step == 3) elapsed = SETTINGS.getReadingIdleTimeThresholdSeconds() + 2;
      if (step == 4) {
        // Only the last two seconds of this page are timed after closing the menu.
        reader->pageShownAtMs = millis() - 28000UL;
        reader->pauseReadingPaceTimer("reader_menu");
        reader->resumeReadingPaceTimer("reader_menu_return");
        elapsed = 2;
      }
      if (step == 5 && (reader->stats.readingSpeed.words || reader->sessionReadingSpeed.words)) std::_Exit(1);
      if (step >= 5) {
        elapsed = step == 5 ? 40 : 20;
        words += reader->readingSpeedPageWords.words;
        seconds += elapsed;
      }
      reader->pageShownAtMs = millis() - elapsed * 1000UL;
      if (reader->pageShownAtMs == 0) --reader->pageShownAtMs;
      ++step;
      reader->pageTurn(lock, true, input);
      return false;
    }
    expected = (words * 60U + seconds / 2U) / seconds;
    if (!expected || reader->stats.readingSpeed.wordsPerMinute() != expected ||
        reader->sessionReadingSpeed.wordsPerMinute() != expected)
      std::_Exit(1);
    capture("session-wpm-current");
    lock.unlock();
    reader->onReaderMenuConfirm(EpubReaderMenuAction::READING_STATS);
    return false;
  }

  static bool readingSpeedAfterReopen(uint32_t& expected) {
    static int turns = 0;
    static int lastPage = -1;
    static int lastSpine = -1;
    static uint32_t words = 0;
    static uint32_t seconds = 0;
    auto* reader = dynamic_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock() || !reader || !reader->section || reader->lastPresentedPage < 0 ||
        (reader->lastPresentedPage == lastPage && reader->lastPresentedSpine == lastSpine))
      return false;
    lastPage = reader->lastPresentedPage;
    lastSpine = reader->lastPresentedSpine;
    const auto& speed = reader->stats.readingSpeed;
    if (reader->sessionReadingSpeed.wordsPerMinute() != 0) std::_Exit(1);
    if (turns == 0 && (speed.wordsPerMinute() != expected || reader->sessionReadingSpeed.samples != 0)) std::_Exit(1);
    if (turns == 2) {
      if (speed.words != words || speed.seconds != seconds || reader->sessionReadingSpeed.samples != 1) std::_Exit(1);
      expected = (words * 60U + seconds / 2U) / seconds;
      if (speed.wordsPerMinute() != expected) std::_Exit(1);
      if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RESET_READING_SPEED")) {
        const auto readingSeconds = reader->stats.totalReadingSeconds;
        const auto pagesTurned = reader->stats.totalPagesTurned;
        const auto currentPage = reader->section->currentPage;
        const auto currentSpine = reader->currentSpineIndex;
        reader->resetPageReadingPace();
        if (speed.wordsPerMinute() != expected) std::_Exit(1);
        lock.unlock();
        reader->onReaderMenuConfirm(EpubReaderMenuAction::RESET_READING_PACE);
        const auto saved = BookReadingStats::load(reader->epub->getCachePath());
        if (reader->sessionReadingSpeed.samples || speed.samples || speed.words || speed.seconds ||
            saved.readingSpeed.samples || saved.readingSpeed.words || saved.readingSpeed.seconds ||
            !reader->readingSpeedWarmupPending || reader->stats.totalReadingSeconds != readingSeconds ||
            saved.totalReadingSeconds != readingSeconds || reader->stats.totalPagesTurned != pagesTurned ||
            saved.totalPagesTurned != pagesTurned || reader->currentSpineIndex != currentSpine ||
            reader->section->currentPage != currentPage)
          std::_Exit(1);
        LOG_INF("SMOKE", "Reset Reading Pace cleared saved WPM without clearing book stats or progress");
        expected = 0;
      }
      return true;
    }

    constexpr uint32_t elapsed = 37;
    if (turns == 1 && reader->readingSpeedPageWords.words < 15) std::_Exit(1);
    words = speed.words + (turns == 1 ? reader->readingSpeedPageWords.words : 0U);
    seconds = speed.seconds + (turns == 1 ? elapsed : 0U);
    reader->pageShownAtMs = millis() - elapsed * 1000UL;
    if (reader->pageShownAtMs == 0) --reader->pageShownAtMs;
    ++turns;
    reader->pageTurn(lock, true, "button");
    return false;
  }

  static void openHomeReadingStats() {
    static_cast<HomeActivity*>(activityManager.simulatorCurrentActivity())->onReadingStatsOpen();
  }

  static bool homeReadingStatsMatches(const char* bookPath, uint32_t expected) {
    const auto* stats = static_cast<BookStatsActivity*>(activityManager.simulatorCurrentActivity());
    return bookPath && stats->syncBookPath == bookPath && stats->estimatedReadingSpeed == expected;
  }

  static constexpr bool reflowBudgetHandlesProgress() {
    EpubRelayoutPreviewBudget noProgress(0);
    if (noProgress.shouldCancel(1999) || !noProgress.shouldCancel(2000)) return false;
    noProgress.notePageWritten(1950);
    if (!noProgress.shouldCancel(2000)) return false;  // One page is not enough.

    EpubRelayoutPreviewBudget advancing(0);
    advancing.notePageWritten(800);
    advancing.notePageWritten(1750);
    if (advancing.shouldCancel(2023) || advancing.shouldCancel(2749) || !advancing.shouldCancel(2750)) return false;
    advancing.notePageWritten(2450);
    advancing.notePageWritten(3300);
    advancing.notePageWritten(3900);
    if (advancing.shouldCancel(3999) || !advancing.shouldCancel(4000)) return false;

    EpubRelayoutPreviewBudget fonts(0);
    fonts.noteFontLoad(3000);
    if (fonts.shouldCancel(4999) || !fonts.shouldCancel(5000)) return false;
    fonts.noteFontLoad(3000);
    if (fonts.shouldCancel(5999) || !fonts.shouldCancel(6000)) return false;
    EpubRelayoutPreviewBudget rollover(UINT32_MAX - 999);
    return !rollover.shouldCancel(999) && rollover.shouldCancel(1000);
  }

  static std::optional<bool> relayoutWindow(EpubReaderActivity& reader) {
    if (!reflowBudgetHandlesProgress()) return false;
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock() || !reader.section || reader.lastPresentedPage < 0) return std::nullopt;
    const char* styled = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_STYLED");
    const char* providedSpine = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_SPINE");
    const int spine = providedSpine ? std::atoi(providedSpine) : 0;
    if (spine < 0 || spine >= reader.epub->getSpineItemsCount()) return false;
    const char* publisher = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_PUBLISHER");
    const bool coldPublisher = publisher && std::strcmp(publisher, "cold") == 0;
    const bool baseline = styled && std::strcmp(styled, "baseline") == 0;
    const bool fallback = styled && std::strcmp(styled, "fallback") == 0;
    SETTINGS.embeddedStyle = (styled || providedSpine) ? 1 : 0;
    SETTINGS.publisherFonts = SETTINGS.embeddedStyle ? static_cast<uint8_t>(PublisherFonts::Accents) : 0;
#if CROSSINK_SCALABLE_FONTS
    if (publisher) {
      SETTINGS.publisherFonts = static_cast<uint8_t>(PublisherFonts::All);
      bookFontSystem.ensure(*reader.epub, renderer, true);
    }
#endif
    const char* captureDir = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_CAPTURE_DIR");
    const auto capture = [&](const char* name) {
      if (!captureDir) return true;
      std::filesystem::create_directories(captureDir);
      const auto path = std::filesystem::path(captureDir) / name;
      FILE* image = std::fopen(path.c_str(), "wb");
      if (!image) return false;
      const int width = renderer.getScreenWidth();
      const int height = renderer.getScreenHeight();
      std::fprintf(image, "P5\n%d %d\n255\n", width, height);
      for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) std::fputc(renderer.isPixelBlack(x, y) ? 0 : 255, image);
      }
      return std::fclose(image) == 0;
    };
    if (captureDir) {
      SETTINGS.topReaderStatusBar.hidden = false;
      SETTINGS.topReaderStatusBar.slots[ReaderStatusBarConfig::LEFT_FIRST] = ReaderStatusBarItem::TitleBook;
      SETTINGS.topReaderStatusBar.slots[ReaderStatusBarConfig::RIGHT_FIRST] = ReaderStatusBarItem::Battery;
    }
    const char* barFixture = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_BARS");
    const std::string_view bars = barFixture ? barFixture : "";
    if (!bars.empty()) {
      auto& top = SETTINGS.topReaderStatusBar;
      auto& bottom = SETTINGS.bottomReaderStatusBar;
      top.slots.fill(ReaderStatusBarItem::Empty);
      bottom.slots.fill(ReaderStatusBarItem::Empty);
      top.progressBar =
          bars == "progress-top" ? CrossPointSettings::CHAPTER_PROGRESS : CrossPointSettings::HIDE_PROGRESS;
      bottom.progressBar = CrossPointSettings::HIDE_PROGRESS;
      if (bars != "progress-top") top.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::ChapterPageCount;
      bottom.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::ChapterPageCount;
      top.hidden = bars == "bottom" || bars == "none";
      bottom.hidden = bars == "top" || bars == "none";
      if (bars == "mixed") {
        top.slots[ReaderStatusBarConfig::LEFT_FIRST] = ReaderStatusBarItem::Clock;
        top.slots[ReaderStatusBarConfig::RIGHT_FIRST] = ReaderStatusBarItem::BookProgressPercentage;
        bottom.slots[ReaderStatusBarConfig::LEFT_FIRST] = ReaderStatusBarItem::TimeLeftChapter;
        bottom.slots[ReaderStatusBarConfig::RIGHT_FIRST] = ReaderStatusBarItem::ChapterProgressPercentage;
      }
      SETTINGS.screenMarginVertical = 0;
    }
    SETTINGS.indexingMethod = CrossPointSettings::INDEXING_INCREMENTAL;
    reader.hasIndexingPsram = true;
    if (providedSpine) {
      SETTINGS.orientation = CrossPointSettings::LANDSCAPE_CCW;
      renderer.setOrientation(GfxRenderer::Orientation::LandscapeCounterClockwise);
      SETTINGS.screenMarginHorizontal = 13;
      SETTINGS.readerFontPointSize = 30;
      reader.currentSpineIndex = spine;
    }
    const bool drawer = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_DRAWER");
    if (drawer) {
      if (const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY")) {
        std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", family);
        SETTINGS.readerFontPointSize = 14;
        sdFontSystem.ensureLoaded(renderer);
        if (!renderer.isSdCardFont(SETTINGS.getReaderFontId())) return false;
      }
    }
    const auto width = providedSpine ? renderer.getScreenWidth() - 38 : reader.buildViewportWidth;
    const auto height = providedSpine ? renderer.getScreenHeight() - 33 : reader.buildViewportHeight;
    reader.section = makeUniqueNoThrow<Section>(reader.epub, spine, renderer);
    if (!reader.section) return false;
    const auto before = SETTINGS.readerRenderSpec(width, height, EpubRenderMode::CrossInkDefault);
    auto& old = *reader.section;
    if (drawer) {
      // Leave the old parser active. Its destruction releases shared SD kerning.
      if (!old.startBuild(before) || !old.buildSomeMore(208) || !old.isBuilding()) return false;
      old.releaseBuildFile();
    } else if (!old.loadSectionFile(before) || old.isPartial()) {
      if (!old.createSectionFile(before)) return false;
    }
    const char* early = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_EARLY");
    const bool beforeCutoff = early && std::string_view(early) == "before";
    const uint16_t oldPage = early ? (beforeCutoff ? 3 : 4) : providedSpine ? old.pageCount * 4 / 5 : 191;
    if ((!early && oldPage < 24) || old.pageCount < oldPage + (providedSpine ? 5 : 12)) return false;
    LOG_INF("SMOKE", "Relayout fixture spine=%d page=%u/%u viewport=%ux%u", spine, oldPage + 1, old.pageCount, width,
            height);
    const auto anchor = old.getVisibleTextOffsetForPage(oldPage);
    const auto paragraph = old.getParagraphIndexForPage(oldPage < 4 ? 0 : oldPage - 4);
    if (!anchor || (!beforeCutoff && (!paragraph || !*paragraph))) return false;
    if (!EpubReaderUtils::saveProgress(*reader.epub, spine, oldPage, old.pageCount, anchor)) return false;
    const auto loadedPublisherFaces = renderer.bookFontLoaded();
    const auto requestedPublisherFaces = renderer.bookFontUsage();
    if (publisher && !loadedPublisherFaces) {
      LOG_ERR("SMOKE", "Relayout fixture did not load its declared font");
      return false;
    }
#if CROSSINK_SCALABLE_FONTS
    if (coldPublisher) {
      bookFontSystem.close();
      bookFontSystem.ensure(*reader.epub, renderer, true);
      if (renderer.bookFontLoaded() || renderer.bookFontUsage()) return false;
    }
#endif
    old.currentPage = oldPage;
    if (!bars.empty()) reader.renderStatusBar();
    if (bars == "mixed") {
      // Stand in for a chapter spanning multiple spine items.
      reader.displayedProgress.chapterPage += 25;
      reader.displayedProgress.chapterTotal += 30;
      std::snprintf(reader.displayedProgress.timeLeft.chapter, sizeof(reader.displayedProgress.timeLeft.chapter),
                    "12m");
    }
    reader.lastRelayoutEmbeddedStyle = before.embeddedStyle;
    if (std::getenv("CROSSINK_SIMULATOR_RELAYOUT_FONT_CHANGE")) {
      SETTINGS.readerFontPointSize += 1;
      if (SETTINGS.getReaderFontId() == before.fontId) return false;
    } else {
      SETTINGS.characterSpacing =
          std::min<uint8_t>(SETTINGS.characterSpacing + 1, CrossPointSettings::MAX_CHARACTER_SPACING);
    }
    EpubReaderActivity::RelayoutWindow* prepared = nullptr;
    if (drawer) {
      const auto prepare = [&]() {
        if (!reader.stageDrawerLayout(SETTINGS.getReaderFontId())) return false;
        for (int i = 0; i < 200 && reader.advanceDrawerLayout(); ++i) {
        }
        return reader.drawerLayout && reader.drawerLayout->ready && reader.drawerLayout->anchor.offset == anchor &&
               reader.section.get() == &old && old.currentPage == oldPage;
      };
      // A second edit must replace the first layout at the same book position.
      ++SETTINGS.wordSpacing;
      if (!prepare()) return false;
      --SETTINGS.wordSpacing;
      if (!prepare() || reader.drawerLayout->spec.wordSpacing != SETTINGS.wordSpacing) return false;
      prepared = reader.drawerLayout->window.get();
    }
    reader.prepareCurrentSectionForRelayout(false, drawer ? &reader.drawerLayout->anchor : nullptr);
    if (static_cast<bool>(reader.relayoutWindowParagraph) == beforeCutoff || reader.cachedVisibleTextOffset != anchor)
      return false;
    const bool resume = std::getenv("CROSSINK_SIMULATOR_FAST_RESUME");
    if (baseline || resume) reader.relayoutWindowParagraph = 0;
    if (resume) {
      reader.firstOpenPagePresented.store(false);
      reader.pendingSavedPositionResume = true;
      reader.cachedPageParagraphIndex = UINT16_MAX;
    }
    reader.section.reset();
    if (resume && std::getenv("CROSSINK_SIMULATOR_RELAYOUT_CANCEL")) {
      // A font step arrives with the render lock held, before an uncovered
      // same-spec partial has ever been displayed.
      Section partial(reader.epub, spine, renderer);
      const auto spec = SETTINGS.readerRenderSpec(width, height, EpubRenderMode::CrossInkDefault);
      if (!partial.startBuild(spec) || !partial.buildSomeMore(2)) return false;
      partial.suspendBuild(true);
      if (!partial.isPartial() || partial.getPageForVisibleTextOffset(*anchor)) return false;
      reader.fontStepPending.store(true);
      reader.render(std::move(lock));
      if (reader.fontStepPending.load() || reader.section || reader.relayoutWindow) return false;
      reader.prepareCurrentSectionForRelayout();
      if (reader.cachedVisibleTextOffset != anchor) return false;
      ++SETTINGS.characterSpacing;
    }
    const auto started = millis();
    reader.render(std::move(lock));
    LOG_INF("SMOKE", "Deep relayout first page: mode=%s elapsed=%lu ms", styled ? styled : "plain", millis() - started);
    if (coldPublisher && !renderer.bookFontLoaded()) return false;
    if (baseline || fallback || beforeCutoff) {
      if (reader.relayoutWindow || !reader.section || reader.pendingRelayoutReposition) return false;
      const auto actual = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage);
      const auto following = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage + 1);
      return actual && *actual <= *anchor && (!following || *following > *anchor);
    }
    if (drawer && (reader.drawerLayout || reader.relayoutWindow.get() != prepared)) return false;
    if (!reader.relayoutWindow || reader.section) {
      LOG_ERR("SMOKE", "Relayout did not open preview: paragraph=%u anchor=%lu", *paragraph,
              static_cast<unsigned long>(*anchor));
      return false;
    }
    if (publisher &&
        (renderer.bookFontLoaded() != loadedPublisherFaces || renderer.bookFontUsage() != requestedPublisherFaces))
      return false;
    if (styled && !providedSpine) {
      const auto page = reader.relayoutWindow->preview->loadPage(reader.relayoutWindow->preview->currentPage);
      bool sawCssBold = false;
      bool sawPublisherFont = false;
      if (!page) return false;
      for (const auto& element : page->elements) {
        if (element->getTag() != TAG_PageLine) continue;
        const auto& text = *static_cast<const PageLine&>(*element).getBlock();
        for (uint16_t word = 0; word < text.wordCount(); ++word) {
          if (std::strcmp(text.wordText(word), "Passage") == 0) {
            sawCssBold |= (text.wordStyle(word) & EpdFontFamily::BOLD) != 0;
            const int base = reader.relayoutWindow->spec.fontId;
            sawPublisherFont |= text.wordFontId(renderer, base, word) !=
                                renderer.getFontIdForSize(text.resolvedFontId(renderer, base), text.wordFontSize(word));
          }
        }
      }
      if (!sawCssBold || (publisher && !sawPublisherFont)) return false;
    }
    if (!bars.empty()) {
      // Verify the actual estimate, progress strip and configured placement.
      // A stray badge or missing bar must also change the framebuffer.
      const auto& last = reader.displayedProgress;
      if (last.page != oldPage || last.total <= 0) return false;
      ReaderStatusBarContent expected;
      expected.chapterPage = last.chapterPage;
      expected.chapterPageCount = last.chapterTotal;
      expected.chapterProgress = static_cast<float>(last.chapterPage - 1) / last.chapterTotal * 100.0f;
      expected.pageCountEstimated = true;
      if (bars == "mixed") {
        expected.bookProgress = last.bookPercent;
        expected.timeLeftChapter = "12m";
        if (halClock.isAvailable()) {
          if (!reader.relayoutWindow->clock[0]) return false;
          expected.previewClock = reader.relayoutWindow->clock;
        }
      }
      const auto matches = [&]() {
        renderer.clearScreen();
        for (const auto position : {ReaderStatusBarPosition::Top, ReaderStatusBarPosition::Bottom}) {
          const auto bar = SETTINGS.readerStatusBar(position);
          if (!bar.hidden) GUI.drawReaderStatusBar(renderer, position, expected, &bar);
        }
        const auto* buffer = renderer.getFrameBuffer();
        const std::vector<uint8_t> reference(buffer, buffer + renderer.getBufferSize());
        renderer.clearScreen();
        reader.renderStatusBar();
        if (std::memcmp(reference.data(), renderer.getFrameBuffer(), reference.size()) != 0) {
          LOG_ERR("SMOKE", "Reflow changed the configured status bars: %s", barFixture);
          return false;
        }
        return true;
      };
      if (!matches()) return false;
      if (bars == "mixed") {
        auto& window = *reader.relayoutWindow;
        const int page = window.preview->currentPage;
        const auto original = window.visibleOffset;
        if (page < 1) return false;
        reader.selectRelayoutPreviewPage(page - 1);
        --expected.chapterPage;
        expected.chapterProgress = static_cast<float>(expected.chapterPage - 1) / last.chapterTotal * 100.0f;
        expected.bookProgress =
            reader.epub->calculateProgress(spine, static_cast<float>(oldPage) / last.total) * 100.0f;
        if (!matches()) return false;
        if (std::getenv("CROSSINK_SIMULATOR_RELAYOUT_REEDIT")) {
          if (!reader.renderRelayoutWindow()) return false;
          const auto spec = window.spec;
          reader.pauseRelayoutForReaderMenu();
          if (!reader.finishRelayoutReaderMenu(true, false) || !reader.tryRelayoutWindow(spec)) return false;
          if (!reader.renderRelayoutWindow()) return false;
          if (halClock.isAvailable()) expected.previewClock = reader.relayoutWindow->clock;
          return matches();
        }
        reader.selectRelayoutPreviewPage(page);
        window.visibleOffset = original;
      }
      if (!reader.renderRelayoutWindow()) return false;
    }
    if (!capture("reflow-in-progress.pgm")) return false;
    const int here = reader.relayoutWindow->preview->currentPage;
    const auto beforePace = reader.stats.readingSpeed;
    const auto beforePages = reader.stats.totalPagesTurned;
    const auto statsUnchanged = [&] {
      const auto& now = reader.stats.readingSpeed;
      return reader.stats.totalPagesTurned == beforePages && now.words == beforePace.words &&
             now.seconds == beforePace.seconds && now.samples == beforePace.samples;
    };
    // The first paint must not wait for the two forward pages. Feed one
    // next-page input (plus a duplicate while pending), then finish the
    // lookahead without starting the exact parser or changing persisted pace.
    // The controlled fixture publishes at least one page early. Arbitrary
    // chapters can emit several pages in one indivisible XHTML parse slice.
    if (!reader.relayoutWindow->presented || (!providedSpine && (!reader.relayoutWindow->preview->isBuilding() ||
                                                                 reader.relayoutWindow->preview->pageCount > here + 2)))
      return false;
    // Model the reader drawer callback while the temporary page is visible.
    // A scheduled slice must not advance either parser behind the drawer.
    auto* const pausedWindow = reader.relayoutWindow.get();
    const auto pausedAnchor = pausedWindow->visibleOffset;
    const auto pausedPageCount = pausedWindow->preview->pageCount;
    reader.pauseRelayoutForReaderMenu();
    reader.idleChapterWork.store(EpubReaderActivity::IdleChapterWork::Relayout, std::memory_order_relaxed);
    reader.renderIdle();
    if (reader.relayoutWindow.get() != pausedWindow || !pausedWindow->readerMenuPaused || pausedWindow->exact ||
        pausedWindow->preview->pageCount != pausedPageCount || pausedWindow->visibleOffset != pausedAnchor ||
        reader.finishIdleRelayoutWindow(millis() + 5000))
      return false;
    if (!reader.finishRelayoutReaderMenu(false, false) || reader.relayoutWindow.get() != pausedWindow ||
        pausedWindow->readerMenuPaused || pausedWindow->visibleOffset != pausedAnchor)
      return false;
    LOG_INF("SMOKE", "Reader drawer paused and resumed the same EPUB reflow window");
    const int alreadyReady = reader.relayoutWindow->preview->pageCount - (here + 1);
    if (alreadyReady == 1) reader.turnRelayoutWindow(true);
    const int beforeQueued = reader.relayoutWindow->preview->currentPage;
    const bool nextNeedsLayout = reader.relayoutWindow->preview->pageCount <= beforeQueued + 1;
    if (nextNeedsLayout) {
      reader.turnRelayoutWindow(true);
      reader.turnRelayoutWindow(true);
      if (reader.relayoutWindow->pendingPage != beforeQueued + 1 ||
          reader.relayoutWindow->preview->currentPage != beforeQueued)
        return false;
    }
    int previewSlices = 0;
    while (reader.relayoutWindow && reader.relayoutWindow->preview->isBuilding() && previewSlices++ < 200) {
      if (!reader.advanceRelayoutPreview()) return false;
    }
    if (!reader.relayoutWindow || reader.relayoutWindow->preview->isBuilding() ||
        reader.relayoutWindow->preview->pageCount <= here + 3 || reader.relayoutWindow->exact ||
        reader.relayoutWindow->pendingPage >= 0 || !statsUnchanged()) {
      LOG_ERR("SMOKE", "Relayout preview did not prepare neighboring pages before exact layout");
      return false;
    }
    if (nextNeedsLayout) {
      if (reader.relayoutWindow->preview->currentPage != beforeQueued + 1) return false;
      while (reader.relayoutWindow->preview->currentPage > here) reader.turnRelayoutWindow(false);
      // Reestablish the original anchor for the handoff/save checks below.
      reader.relayoutWindow->visibleOffset = *anchor;
    }
    LOG_INF("SMOKE", "Current page painted before neighbors; queued next=%d", nextNeedsLayout);
#if CROSSINK_APP_CAP_TOUCH
    if (std::getenv("CROSSINK_SIMULATOR_RELAYOUT_EDGE_SWIPE")) {
      // Exercise the actual reader input loop while the exact layout is still
      // building, not just the page-navigation helper. A left-edge swipe is
      // also recognized as Back, so it must remain a previous-page turn.
      if (!mappedInputManager.hasTouch() || renderer.getOrientation() != GfxRenderer::LandscapeClockwise) return false;
      SETTINGS.previousPageGesture = CrossPointSettings::TAP_AND_SWIPE;
      SETTINGS.pageTurnGesture = CrossPointSettings::TAP_AND_SWIPE;
      SETTINGS.disablePageTurnGestures = false;
      auto* const window = reader.relayoutWindow.get();
      lock.unlock();
      const auto swipe = [&](const int from, const int to, const int expected) {
        const int y = renderer.getScreenHeight() / 2;
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectTouchDown(from, y);
        mappedInputManager.simulatorInjectTouchMove(to, y);
        mappedInputManager.simulatorInjectTouchRelease(to, y);
        reader.loop();
        mappedInputManager.simulatorClearInputFrame();
        RenderLock check;
        return reader.relayoutWindow.get() == window && window->preview->currentPage == expected;
      };
      const int width = renderer.getScreenWidth();
      if (!swipe(width - 5, width / 2, here + 1) || !swipe(5, width / 2, here)) {
        LOG_ERR("SMOKE", "Landscape edge swipe did not page within the active reflow window");
        return false;
      }
      LOG_INF("SMOKE", "Landscape CW forward and left-edge previous-page swipes kept the active reflow window");
      return true;
    }
#endif
    if (std::getenv("CROSSINK_SIMULATOR_RELAYOUT_CHECKPOINT")) {
      const auto displayed = reader.relayoutWindow->preview->getVisibleTextOffsetForPage(here);
      const auto destination = reader.relayoutWindow->preview->getVisibleTextOffsetForPage(here + 1);
      if (!destination || *destination <= *anchor || reader.relayoutWindow->exact) return false;
      reader.turnRelayoutWindow(true);
      if (!reader.relayoutWindow || reader.relayoutWindow->visibleOffset != *destination) return false;
      reader.onInputLockChanged(true);
      if (reader.pageShownAtMs) return false;
      reader.onInputLockChanged(false);
      if (!reader.pageShownAtMs) return false;
      // A queued turn must not be saved until the new passage is painted.
      reader.prepareForSleep();
      EpubReaderUtils::Progress after;
      if (!reader.relayoutWindow || reader.relayoutWindow->exact || reader.section ||
          !EpubReaderUtils::loadProgress(*reader.epub, after) || !after.hasVisibleTextOffset ||
          after.visibleTextOffset != *anchor || !reader.firstOpenPagePresented.load())
        return false;
      const auto spec = reader.relayoutWindow->spec;
      const auto origin = reader.relayoutWindow->preview->reflowBreak();
      const auto reopen = [&](const int page, const std::optional<uint32_t> start, const bool covered) {
        reader.discardRelayoutWindow(false);
        reader.firstOpenPagePresented.store(false);
        reader.pendingSavedPositionResume = true;
        reader.cachedVisibleTextOffset = after.visibleTextOffset;
        reader.relayoutWindowParagraph = 0;
        if (!reader.tryRelayoutWindow(spec, covered)) return false;
        const auto& preview = *reader.relayoutWindow->preview;
        return start && preview.currentPage == page && preview.reflowBreak() == origin &&
               preview.getVisibleTextOffsetForPage(page) == start;
      };
      if (!reopen(here, displayed, false)) return false;
      while (reader.relayoutWindow->preview->pageCount <= here + 1) {
        if (!reader.relayoutWindow->preview->isBuilding() || !reader.advanceRelayoutPreview()) return false;
      }
      reader.selectRelayoutPreviewPage(here + 1);
      if (!reader.renderRelayoutWindow()) return false;
      // Sleep again after the background chapter has caught up, but before
      // the quiet handoff. The preview still owns the displayed page.
      int slices = 0;
      while (!reader.relayoutWindow->exact || !reader.relayoutWindow->exact->builtPagesCover(*destination)) {
        if (++slices > 800) return false;
        if (reader.relayoutWindow->preview->isBuilding() ? !reader.advanceRelayoutPreview()
                                                         : !reader.advanceExactRelayout())
          return false;
      }
      reader.prepareForSleep();
      if (!reader.relayoutWindow || reader.section || !statsUnchanged() ||
          !EpubReaderUtils::loadProgress(*reader.epub, after) || !after.hasVisibleTextOffset ||
          after.visibleTextOffset != *destination || after.pageNumber != oldPage || !after.hasPageCount ||
          !reopen(here + 1, destination, true) || !reader.relayoutWindow->restoredOverCache)
        return false;
      // A later normal save can have identical fields. It must still end preview replay.
      reader.discardRelayoutWindow(false);
      return reader.saveProgress(after.spineIndex, after.pageNumber, after.pageCount, false, after.visibleTextOffset) &&
             !reader.tryRelayoutWindow(spec, true);
    }
    if (std::getenv("CROSSINK_SIMULATOR_RELAYOUT_IDLE")) {
      const auto now = reader.relayoutWindow->lastInteractionAt;
      if (!reader.relayoutWindow->presented || reader.finishIdleRelayoutWindow(now + 1200)) return false;
      int slices = 0;
      while (slices++ < 800 &&
             (!reader.relayoutWindow->exact ||
              !reader.relayoutWindow->exact->builtPagesCover(
                  reader.relayoutWindow->preview->getVisibleTextOffsetForPage(here + 1).value_or(*anchor)))) {
        if (!reader.advanceExactRelayout()) return false;
      }
      if (slices >= 800 || !reader.relayoutWindow->exact->isBuilding() || reader.finishIdleRelayoutWindow(now + 1199) ||
          !reader.finishIdleRelayoutWindow(now + 1200) || reader.relayoutWindow || !reader.section)
        return false;
      if (reader.lastPresentedPage != reader.section->currentPage) return false;
      if (!capture("reflow-complete.pgm")) return false;
      const auto actual = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage);
      const auto following = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage + 1);
      return actual && *actual <= *anchor && (!following || *following > *anchor) &&
             !reader.pendingRelayoutReposition && statsUnchanged();
    }
    reader.turnRelayoutWindow(false);
    reader.turnRelayoutWindow(false);
    if (!reader.relayoutWindow || reader.relayoutWindow->preview->currentPage != here - 2) return false;
    for (int i = 0; i < 4; ++i) reader.turnRelayoutWindow(true);
    if (!reader.relayoutWindow || reader.relayoutWindow->preview->currentPage != here + 2) return false;
    EpubReaderUtils::Progress saved;
    if (!EpubReaderUtils::loadProgress(*reader.epub, saved) || saved.pageNumber != oldPage ||
        !saved.hasVisibleTextOffset || saved.visibleTextOffset != *anchor)
      return false;
    // Stand in for the platform idle renderer: one parse chunk at a time, checking
    // that the visible preview and the canonical section stay independent.
    int slices = 0;
    const auto next = reader.relayoutWindow->preview->getVisibleTextOffsetForPage(here + 3);
    if (!next) return false;
    while (slices < 800 && (!reader.relayoutWindow->exact ||
                            !reader.relayoutWindow->exact->getPageForVisibleTextOffset(*next).has_value())) {
      if (!reader.advanceExactRelayout()) return false;
      ++slices;
    }
    if (slices == 0 || slices == 800 || reader.section) return false;
    reader.turnRelayoutWindow(true);
    if (!reader.relayoutWindow || reader.relayoutWindow->visibleOffset != *next || !reader.renderRelayoutWindow())
      return false;
    while (slices++ < 800 && !reader.finishIdleRelayoutWindow(reader.relayoutWindow->lastInteractionAt + 1200)) {
      if (!reader.advanceExactRelayout()) return false;
    }
    if (reader.relayoutWindow || !reader.section) return false;
    const auto actual = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage);
    const auto following = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage + 1);
    return actual && *actual == *next && (!following || *following > *next) && !reader.pendingRelayoutReposition &&
           statsUnchanged();
  }

  static std::optional<bool> nextChapterPrefetch(EpubReaderActivity& reader) {
    static bool interrupted = false;
    static bool turned = false;
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock() || !reader.section || reader.lastPresentedPage < 0) return std::nullopt;
    if (turned) {
      if (reader.lastPresentedSpine != 1) return std::nullopt;
      return reader.lastPresentedPage == 0 && reader.section->isPartial() && reader.section->pageCount >= 3;
    }
    if (reader.section->isBuilding() || reader.section->isPartial()) return std::nullopt;
    if (!reader.hasIndexingPsram) {
      if (reader.nextChapterBuildAttempted || reader.nextChapterBuild ||
          SETTINGS.indexingMethod != CrossPointSettings::INDEXING_INCREMENTAL || reader.epub->getSpineItemsCount() < 2)
        return false;

      // Cancel during cold XHTML extraction and verify that the partial stream is not published.
      Section next(reader.epub, 1, renderer);
      auto spec = SETTINGS.readerRenderSpec(reader.buildViewportWidth, reader.buildViewportHeight,
                                            EpubRenderMode::CrossInkDefault);
      int checks = 0;
      bool cancelled = false;
      SectionBuildOptions options{};
      options.shouldCancel = [](void* context) { return ++*static_cast<int*>(context) >= 3; };
      options.cancelContext = &checks;
      options.cancellationObserved = &cancelled;
      if (next.hasHtmlCache() || next.startBuild(spec, options) || !cancelled || next.isBuilding() ||
          next.hasHtmlCache())
        return false;

      // Seed a different layout and verify that prefetch can prepare a replacement.
      --spec.viewportWidth;
      if (!next.createSectionFile(spec)) return false;

      // Exercise the reader's PSRAM policy while keeping the simulator's host allocator.
      reader.hasIndexingPsram = true;
    }
    if (reader.nextChapterBuild && !interrupted) {
      lock.unlock();
      reader.onUserInput();
      RenderLock inputLock;
      if (reader.nextChapterBuild || reader.nextChapterBuildAttempted) return false;
      Section next(reader.epub, 1, renderer);
      const auto oldSpec = SETTINGS.readerRenderSpec(reader.buildViewportWidth - 1, reader.buildViewportHeight,
                                                     EpubRenderMode::CrossInkDefault);
      if (!next.loadSectionFile(oldSpec) || next.isPartial() || next.pageCount < 3) return false;
      interrupted = true;
      return std::nullopt;
    }
    if (!reader.nextChapterBuildAttempted || reader.nextChapterBuild) return std::nullopt;
    if (!interrupted || reader.currentSpineIndex != 0) return false;

    reader.section->currentPage = reader.section->pageCount - 1;
    turned = true;
    reader.pageTurn(lock, true, "prefetch smoke");
    return std::nullopt;
  }

  static bool fontBrowserReturn(EpubReaderActivity& reader, const char* family) {
    RenderLock lock;
    const int fontId = sdFontSystem.resolveFontId(family, SETTINGS.readerFontPointSize);
    return fontId && SETTINGS.getReaderFontId() == fontId && reader.section && !reader.section->isBuilding() &&
           reader.activeSectionFontId == fontId;
  }
#if !CROSSINK_SCALABLE_FONTS
  static bool fontReload(EpubReaderActivity& reader) {
    RenderLock lock;
    if (!reader.section || reader.section->isBuilding()) return false;
    const int spine = reader.currentSpineIndex;
    const auto anchor = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage);
    // Model a font registration removed by a dictionary/reload handoff. The
    // reader must reconcile its live section before attempting any prewarm.
    reader.activeSectionFontId = std::numeric_limits<int>::min();
    reader.render(std::move(lock));
    if (!reader.section || reader.currentSpineIndex != spine ||
        reader.activeSectionFontId != SETTINGS.getReaderFontId())
      return false;
    const auto page = reader.section->currentPage;
    const auto start = reader.section->getVisibleTextOffsetForPage(page);
    const auto next =
        page + 1 < reader.section->pageCount ? reader.section->getVisibleTextOffsetForPage(page + 1) : std::nullopt;
    return !anchor || (start && *start <= *anchor && (!next || *next > *anchor));
  }
#endif
  static bool openStatusSettings(EpubReaderActivity& reader) {
    Section* original = nullptr;
    const bool firstEdit = !statusAnchor;
    {
      RenderLock lock;
      if (!reader.section || reader.section->isBuilding()) return false;
      original = reader.section.get();
      if (!statusAnchor && reader.section->pageCount > 1) reader.section->currentPage = 1;
      if (!statusAnchor) statusAnchor = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage);
      if (!statusAnchor) return false;
      SETTINGS.displayStatusBarTextSize = 2;
    }
    reader.endGlobalSettingsEdit();
    if (reader.section.get() != original) return false;  // Global font cannot repaginate the book.
    if (firstEdit) {
      // Two settings changes before the chapter can rebuild must retain the
      // first content anchor even while there is no current Section.
      const bool originallyHidden = SETTINGS.bottomReaderStatusBar.hidden;
      for (const bool hidden : {!originallyHidden, originallyHidden}) {
        {
          RenderLock lock;
          SETTINGS.bottomReaderStatusBar.hidden = hidden;
        }
        reader.endGlobalSettingsEdit();
        if (reader.cachedVisibleTextOffset != statusAnchor || reader.statusBarRelayoutOffset != statusAnchor)
          return false;
      }
    }
    reader.onReaderMenuConfirm(EpubReaderMenuAction::STATUS_BAR_SETTINGS, false);
    return true;
  }
  static bool statusSettingsReturned(EpubReaderActivity& reader) {
    RenderLock lock;
    if (!reader.section || reader.pendingRelayoutReposition) return false;
    const auto page = reader.section->currentPage;
    const auto start = reader.section->getVisibleTextOffsetForPage(page);
    const auto next =
        page + 1 < reader.section->pageCount ? reader.section->getVisibleTextOffsetForPage(page + 1) : std::nullopt;
    return !statusAnchor || (start && *start <= *statusAnchor && (!next || *next > *statusAnchor));
  }

  static bool turnDuringRelayout(EpubReaderActivity& reader, const bool touch) {
    {
      RenderLock lock;
      if (!reader.section || reader.section->pageCount == 0) return false;
      reader.section->currentPage = 0;
      reader.prepareCurrentSectionForRelayout();
      reader.section.reset();
      reader.lastPageTurnTime = millis() - 250;
    }
    using Button = MappedInputManager::Button;
    if (touch) {
#if CROSSINK_APP_CAP_TOUCH
      const int x = renderer.getScreenWidth() * 3 / 4;
      const int y = renderer.getScreenHeight() / 2;
      mappedInputManager.simulatorInjectTouchDown(x, y);
      mappedInputManager.simulatorInjectTouchRelease(x, y);
#else
      return false;
#endif
    } else {
      mappedInputManager.simulatorInjectPress(Button::Down);
    }
    reader.loop();
    mappedInputManager.simulatorClearInputFrame();
    if (!touch) {
      mappedInputManager.simulatorInjectRelease(Button::Down);
      reader.loop();
      mappedInputManager.simulatorClearInputFrame();
    }
    if (reader.pendingManualPageTurns.size() != 1) return false;
    int restoredSpine = -1;
    bool chapterEnd = false;
    {
      RenderLock lock;
      reader.render(std::move(lock));
      if (!reader.section || reader.section->currentPage != 0) return false;
      restoredSpine = reader.currentSpineIndex;
      chapterEnd = reader.section->pageCount == 1 && !reader.section->isBuilding() && !reader.section->isPartial();
    }
    reader.loop();
    RenderLock lock;
    if (reader.pendingManualPageTurns.hasPending()) return false;
    if (!chapterEnd) return reader.section && reader.section->currentPage == 1;
    if (reader.section || reader.currentSpineIndex != restoredSpine + 1) return false;
    reader.currentSpineIndex = restoredSpine;
    reader.render(std::move(lock));
    return reader.section && reader.section->currentPage == 0;
  }

#if CROSSINK_APP_CAP_TOUCH
  static bool deferFootnoteWhileBusy(EpubReaderActivity& reader) {
    const int x = renderer.getScreenWidth() / 2;
    const int y = renderer.getScreenHeight() / 2;
    {
      RenderLock lock;
      auto& registry = TouchRegistry::getInstance();
      registry.beginFrame();
      registry.add(Rect(x - 8, y - 8, 16, 16), reader.footnoteTouchFrame, TouchRegistry::Kind::Footnote);
      registry.publish();
      mappedInputManager.simulatorInjectTouchDown(x, y);
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      reader.loop();
      mappedInputManager.simulatorClearInputFrame();
      if (!reader.deferredFootnoteTap || reader.pendingManualPageTurns.hasPending()) return false;

      // A new page invalidates a link from the old published frame.
      ++reader.footnoteTouchFrame;
    }
    return !reader.replayDeferredFootnoteTap() && !reader.deferredFootnoteTap;
  }
#endif
  static bool readingPace(EpubReaderActivity& reader) {
    for (const uint32_t sample : {20U, 40U}) {
      reader.stats.setAverageForwardPageMillis(30000);
      reader.stats.paceSampleCount = 100;
      reader.sessionStartPaceMillis = 30000;
      reader.sessionStartPaceSampleCount = 100;
      reader.sessionPaceSampleSeconds = 0;
      reader.sessionPaceSampleCount = 0;
      reader.paceSampleWarmupPending = true;
      reader.recordForwardPagePaceSample(sample, "pace_smoke_warmup");
      reader.recordForwardPagePaceSample(1, "pace_smoke_fast");
      reader.recordForwardPagePaceSample(SETTINGS.getReadingIdleTimeThresholdSeconds() + 1, "pace_smoke_idle");
      if (reader.sessionPaceSampleCount != 0 || reader.stats.paceSampleCount != 100) return false;
      for (uint16_t count = 1; count <= 12; ++count) {
        reader.recordForwardPagePaceSample(sample, "pace_smoke");
        const uint32_t expected = count < 10 ? 30000 + (static_cast<int>(sample) - 30) * 100 * count : sample * 1000;
        float seconds = 0;
        const char* source = nullptr;
        uint16_t samples = 0;
        if (!reader.getTimeLeftPaceSeconds(seconds, source, samples) || samples != count ||
            static_cast<uint32_t>(seconds * 1000.0f + 0.5f) != expected ||
            reader.stats.averageForwardPageMillis() != expected)
          return false;
      }
    }
    reader.resetReadingPaceData();
    float seconds = 0;
    const char* source = nullptr;
    uint16_t samples = 0;
    if (reader.stats.averageForwardPageMillis() != 0 || reader.getTimeLeftPaceSeconds(seconds, source, samples))
      return false;
    reader.recordForwardPagePaceSample(30, "pace_smoke_reset_warmup");
    for (int i = 0; i < 3; ++i) reader.recordForwardPagePaceSample(30, "pace_smoke_reset_sample");
    if (!reader.getTimeLeftPaceSeconds(seconds, source, samples) || seconds != 30.0f) return false;
    reader.recordForwardPagePaceSample(28, "pace_smoke_fraction");
    if (!reader.getTimeLeftPaceSeconds(seconds, source, samples) || seconds != 29.5f ||
        reader.stats.averageForwardPageMillis() != 29500)
      return false;
    LOG_INF("SMOKE", "EPUB reading pace: filters, gradual handover, persisted pace and reset passed");
    return true;
  }
  static bool run(EpubReaderActivity& active, void (*capture)(const char*)) {
    auto reader = std::make_unique<EpubReaderActivity>(renderer, mappedInputManager, nullptr,
                                                       EpubReaderActivity::BookReaderSettingsData{}, 1);
    if (!readingPace(*reader)) return false;
    reader->epub = active.epub;
    const int spineCount = reader->epub->getSpineItemsCount();
    if (spineCount <= 0) return false;

    const auto captureEstimate = [&](const char* name) {
      RenderLock lock;
      const auto originalBar = SETTINGS.bottomReaderStatusBar;
      const int originalHeight = UITheme::getStatusBarHeight(renderer);
      SETTINGS.bottomReaderStatusBar.hidden = false;
      SETTINGS.bottomReaderStatusBar.slots = {};
      SETTINGS.bottomReaderStatusBar.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::TimeLeftBook;
      const int height = std::max(originalHeight, UITheme::getStatusBarHeight(renderer));
      int top, right, bottom, left;
      renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
      renderer.fillRect(left, renderer.getScreenHeight() - bottom - height, renderer.getScreenWidth() - left - right,
                        height, ReaderUtils::readerDarkModeEnabled());
      reader->renderStatusBar();
      capture(name);
      SETTINGS.bottomReaderStatusBar = originalBar;
    };

    if (reader->epub->hasStablePageNumbers()) {
      const auto previousImageRendering = SETTINGS.imageRendering;
      SETTINGS.imageRendering = CrossPointSettings::IMAGES_SUPPRESS;
      reader->syncPageReadingPaceLayout(160, 200);
      reader->section = std::make_unique<Section>(reader->epub, 0, renderer, "_eta_smoke");
      const auto spec = SETTINGS.readerRenderSpec(160, 200, EpubRenderMode::CrossInkDefault);
      if (!reader->section->startBuild(spec)) return false;
      while (reader->section->pageCount < 5 && !reader->section->isBuildComplete()) {
        if (!reader->section->buildSomeMore(1)) return false;
      }
      if (!reader->section->isBuilding() || reader->section->pageCount < 5) return false;
      reader->section->currentPage = 0;
      reader->statsTrackingActive = false;
      reader->refreshStableTextProgress();
      if (!reader->hasStableTextPosition) return false;
      // An established book estimate survives a new session's text-pace warmup,
      // even before this incremental chapter supplies a usable page density.
      reader->lastBookTimeLeftSeconds = 1800;
      uint32_t retained = 0;
      if (!reader->estimateTimeLeftSeconds(true, retained) || retained != 1800) return false;
      char retainedLabel[24] = {};
      char expectedLabel[24] = {};
      formatCompactReadingDuration(1800, expectedLabel, sizeof(expectedLabel));
      if (!reader->formatTimeLeftLabel(retainedLabel, sizeof(retainedLabel), true) ||
          std::strcmp(retainedLabel, expectedLabel))
        return false;
      reader->refreshCachedTimeLeftEstimate();
      if (reader->stats.estimatedTimeLeftSeconds != 1800) return false;
      captureEstimate("book-time-left-warmup");
      const double start = reader->stableTextPosition;
      reader->paceSampleWarmupPending = false;
      for (int page = 1; page <= 3; ++page) {
        RenderLock lock;
        reader->pageShownAtMs = millis() - 10000UL;
        reader->pageTurn(lock, true, "stable_eta_smoke");
        if (reader->pendingStableReadSeconds != 10 || reader->section->currentPage != page) return false;
        reader->refreshStableTextProgress();
        if (page < 3 && (!reader->estimateTimeLeftSeconds(true, retained) || retained != 1800)) return false;
      }
      uint32_t actual = 0;
      const double distance = reader->stableTextPosition - start;
      if (distance <= 0) return false;
      const uint32_t expected =
          static_cast<uint32_t>((reader->stableTextTotal - reader->stableTextPosition) * 30.0 / distance + 0.5);
      if (!reader->estimateTimeLeftSeconds(true, actual) || actual != expected) return false;
      captureEstimate("book-time-left-learned");
      reader->section->suspendBuild();
      reader->refreshStableTextProgress();
      uint32_t suspended = 0;
      if (!reader->hasStableTextPosition || !reader->estimateTimeLeftSeconds(true, suspended) || suspended != actual)
        return false;
      reader->section.reset();
      reader->hasStableTextPosition = false;
      if (!reader->estimateTimeLeftSeconds(true, retained) || retained != actual) return false;
      reader->refreshCachedTimeLeftEstimate();
      if (reader->stats.estimatedTimeLeftSeconds != actual) return false;
      if (reader->estimateTimeLeftSeconds(false, retained)) return false;  // Never use book ETA as chapter ETA.

      SETTINGS.imageRendering = CrossPointSettings::IMAGES_PLACEHOLDER;
      reader->syncPageReadingPaceLayout(160, 200);
      reader->section = std::make_unique<Section>(reader->epub, 0, renderer, "_eta_placeholder_smoke");
      const auto placeholderSpec = SETTINGS.readerRenderSpec(160, 200, EpubRenderMode::CrossInkDefault);
      if (!reader->section->createSectionFile(placeholderSpec) || reader->section->pageCount < 5) return false;
      reader->section->currentPage = 3;
      reader->refreshStableTextProgress();
      reader->refreshBookPageEstimate();
      if (reader->hasStableTextPosition || reader->stableReadingPace.estimate(1000, retained) ||
          !reader->estimateTimeLeftSeconds(true, retained) || retained != actual)
        return false;
      captureEstimate("book-time-left-placeholder-retained");
      // The first turn warms up the timer. Three fresh turns establish the new page pace.
      for (int turn = 0; turn < 4; ++turn) reader->recordForwardPagePaceSample(24, "placeholder_eta_smoke");
      float remainingPages = 0;
      if (!reader->estimateRemainingTimeLeftPages(true, remainingPages) ||
          !reader->estimateTimeLeftSeconds(true, retained) ||
          retained != static_cast<uint32_t>(remainingPages * 24 + 0.5f) || retained == actual)
        return false;
      captureEstimate("book-time-left-placeholder-learned");
      LOG_INF("SMOKE", "Suppress to Placeholder: retained ETA replaced using fresh page pace");

      reader->section.reset();
      SETTINGS.imageRendering = previousImageRendering;
      reader->syncPageReadingPaceLayout(160, 200);
      reader->resetReadingPaceData();
      if (reader->formatTimeLeftLabel(retainedLabel, sizeof(retainedLabel), true) || retainedLabel[0]) return false;
      reader->stableReadingPace = {};
      reader->statsTrackingActive = true;
      if (!readingPace(*reader)) return false;
      LOG_INF("SMOKE",
              "Stable book ETA: retained warmup, fresh handover, missing chapter, saved fallback and reset passed");
    }

    // Exercise the real ETA path with a chapter count that changes 40 -> 100
    // between its first two pages. Established book density must survive both
    // the chapter switch and refresh; historical time cannot override measured pace.
    if (spineCount > 1) {
      reader->section = std::make_unique<Section>(reader->epub, 0, renderer);
      const uint32_t bytes = reader->epub->getCumulativeSpineItemSize(0);
      if (bytes == 0) return false;
      reader->bookPageEstimate.observe(spineCount, bytes, 100, 100, 32, true);
      reader->section->pageCount = 40;
      reader->section->currentPage = 0;
      reader->refreshBookPageEstimate();
      uint32_t first = 0;
      if (!reader->estimateTimeLeftSeconds(true, first)) return false;
      // Without a retained value, usable page pace bridges text-pace warmup.
      reader->lastBookTimeLeftSeconds = 0;
      reader->hasStableTextPosition = true;
      reader->stableTextSpine = reader->currentSpineIndex;
      reader->stableTextPage = reader->section->currentPage;
      reader->stableTextTotal = 200000;
      reader->stableTextPosition = 100000;
      uint32_t provisional = 0;
      if (!reader->estimateTimeLeftSeconds(true, provisional) || provisional != first) return false;
      reader->hasStableTextPosition = false;
      reader->section->pageCount = 100;
      reader->section->currentPage = 1;
      reader->refreshBookPageEstimate();
      uint32_t second = 0;
      if (!reader->estimateTimeLeftSeconds(true, second) || second > first || first - second > 31) return false;
      char label[24] = {};
      if (!reader->formatTimeLeftLabel(label, sizeof(label), true) || !label[0]) return false;
      // Stable distance and pace must override both chapter estimates and
      // accumulated historical time (which may include rereading).
      reader->hasStableTextPosition = true;
      reader->stableTextSpine = reader->currentSpineIndex;
      reader->stableTextPage = reader->section->currentPage;
      reader->stableTextTotal = 200000;
      reader->stableTextPosition = 100000;
      reader->stableReadingPace.record(30, 1000);
      reader->stableReadingPace.record(30, 1000);
      reader->stableReadingPace.record(30, 1000);
      reader->stats.totalReadingSeconds = 100000;
      uint32_t stableSeconds = 0;
      if (!reader->estimateTimeLeftSeconds(true, stableSeconds) || stableSeconds != 3000) return false;
      reader->section->pageCount = 400;
      reader->refreshBookPageEstimate();
      uint32_t revisedSeconds = 0;
      if (!reader->estimateTimeLeftSeconds(true, revisedSeconds) || revisedSeconds != stableSeconds) return false;
      reader->stableTextPosition += 1000;
      reader->stableReadingPace.record(30, 1000);
      if (!reader->estimateTimeLeftSeconds(true, revisedSeconds) || revisedSeconds != 2970) return false;
      reader->hasStableTextPosition = false;
      // Once the final section is indexed, its known remaining pages take
      // precedence even when there is no session density to extrapolate from.
      reader->statsTrackingActive = false;
      reader->currentSpineIndex = spineCount - 1;
      reader->bookPageEstimate = {};
      reader->section->pageCount = 3;
      reader->section->currentPage = 2;
      uint32_t finalSeconds = 0;
      if (!reader->estimateTimeLeftSeconds(true, finalSeconds) || finalSeconds != 30) return false;
      // Reflow invalidates the old screen-based pace even with history tracking off.
      reader->bookStatsEnabled = false;
      reader->paceDirty = false;
      reader->refreshCachedTimeLeftEstimate();
      reader->currentSpineIndex = 0;
      reader->section->pageCount = 20;
      uint32_t previousChapterSeconds = 0;
      if (!reader->estimateTimeLeftSeconds(false, previousChapterSeconds)) return false;
      reader->prepareCurrentSectionForRelayout();
      if (reader->bookPageEstimate.pagesPerByte() != 0 || reader->stats.averageForwardPageMillis() != 0 ||
          reader->stats.paceSampleCount != 0 || reader->stats.estimatedTimeLeftSeconds != finalSeconds ||
          !reader->paceDirty || reader->stats.totalReadingSeconds != 100000)
        return false;
      if (!reader->stableReadingPace.estimate(1000, revisedSeconds) || revisedSeconds != 30) return false;
      reader->finalizeReadingStatsOnExit();
      const auto saved = BookReadingStats::load(reader->epub->getCachePath());
      if (saved.averageForwardPageMillis() != 0 || saved.paceSampleCount != 0 ||
          saved.estimatedTimeLeftSeconds != finalSeconds || saved.totalReadingSeconds != 100000)
        return false;

      reader->section->pageCount = 25;
      reader->refreshBookPageEstimate();
      captureEstimate("book-time-left-relearning");
      reader->currentSpineIndex = 1;
      if (reader->estimateTimeLeftSeconds(false, revisedSeconds)) return false;
      reader->currentSpineIndex = 0;
      // Skip the first turn after reflow, then require three fresh samples.
      for (int turn = 0; turn < 3; ++turn) {
        reader->recordForwardPagePaceSample(24, "pace_smoke_reflow");
        if (!reader->estimateTimeLeftSeconds(true, revisedSeconds) || revisedSeconds != finalSeconds ||
            !reader->estimateTimeLeftSeconds(false, revisedSeconds) || revisedSeconds != previousChapterSeconds)
          return false;
      }
      reader->recordForwardPagePaceSample(24, "pace_smoke_reflow");
      if (!reader->estimateTimeLeftSeconds(true, revisedSeconds) || revisedSeconds == finalSeconds ||
          !reader->estimateTimeLeftSeconds(false, revisedSeconds) || revisedSeconds == previousChapterSeconds ||
          reader->stats.averageForwardPageMillis() != 24000)
        return false;
      captureEstimate("book-time-left-recalculated");

      // Closing and reopening with inherited global settings must validate saved pace
      // even when no live section is available to signal that it needs to reflow.
      reader->section.reset();
      const auto previousImageRendering = SETTINGS.imageRendering;
      SETTINGS.imageRendering = CrossPointSettings::IMAGES_DISPLAY;
      reader->syncPageReadingPaceLayout(160, 200);
      reader->stats.setAverageForwardPageMillis(24000);
      reader->stats.paceSampleCount = 10;
      reader->stats.estimatedTimeLeftSeconds = 1200;
      const bool savedForReopen = reader->stats.save(reader->epub->getCachePath());
      if (savedForReopen) reader->stats = BookReadingStats::load(reader->epub->getCachePath());
      reader->lastBookTimeLeftSeconds = reader->stats.estimatedTimeLeftSeconds;
      reader->syncPageReadingPaceLayout(160, 200);
      const bool sameLayout = reader->stats.averageForwardPageMillis() == 24000 && reader->stats.paceSampleCount == 10;
      SETTINGS.imageRendering = CrossPointSettings::IMAGES_SUPPRESS;
      reader->syncPageReadingPaceLayout(160, 200);
      SETTINGS.imageRendering = previousImageRendering;
      if (!savedForReopen || !sameLayout || reader->stats.averageForwardPageMillis() != 0 ||
          reader->stats.paceSampleCount != 0 || reader->stats.estimatedTimeLeftSeconds != 1200 ||
          reader->stats.totalReadingSeconds != 100000)
        return false;

      reader->statsTrackingActive = true;
      reader->bookStatsEnabled = true;
      // Deleting book stats must clear both display fallback and text pace.
      if (!BookReadingStats::remove(reader->epub->getCachePath())) return false;
      reader->resetCurrentBookStatsAfterDelete();
      uint32_t deletedSeconds = 0;
      if (reader->estimateTimeLeftSeconds(true, deletedSeconds) ||
          reader->stableReadingPace.estimate(1000, deletedSeconds))
        return false;
      if (reader->formatTimeLeftLabel(label, sizeof(label), true) || label[0]) return false;

      // With pages to read and no saved pace, both slots should show the first-estimate placeholder.
      reader->section = std::make_unique<Section>(reader->epub, 0, renderer);
      reader->section->pageCount = 4;
      reader->section->currentPage = 0;
      const char* calculating = tr(STR_TIME_LEFT_CALCULATING);
      for (const bool bookEstimate : {true, false}) {
        if (!reader->formatTimeLeftLabel(label, sizeof(label), bookEstimate) || std::strcmp(label, calculating) != 0)
          return false;
      }
      captureEstimate("book-time-left-calculating");
      reader->section->currentPage = reader->section->pageCount - 1;
      if (reader->formatTimeLeftLabel(label, sizeof(label), false) || label[0]) return false;
      reader->section.reset();
      reader->pendingRelayoutReposition = false;
      reader->nextPageNumber = 0;
      LOG_INF("SMOKE",
              "Book time-left: chapter opening, stable pace, final page, relearning and first estimate passed");
    }

    // Both shortcut entry points must tolerate a chapter that has not loaded yet.
    for (const auto action :
         {CrossPointSettings::SHORT_PWRBTN::PAGE_TURN, CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE}) {
      reader->handleShortcutAction(action);
      reader->handleShortcutAction(static_cast<uint8_t>(action));
      if (reader->section || reader->currentSpineIndex != 0) return false;
    }
    // Previous-page shortcuts on the plain end screen return to the final page.
    for (const bool homeButton : {false, true}) {
      reader->currentSpineIndex = spineCount;
      reader->pendingPageJump = 0;
      if (homeButton) {
        reader->handleShortcutAction(static_cast<uint8_t>(CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE));
      } else {
        reader->handleShortcutAction(CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE);
      }
      if (reader->currentSpineIndex != spineCount - 1 || reader->nextPageNumber != 0 ||
          reader->pendingPageJump != std::numeric_limits<uint16_t>::max())
        return false;
    }
    reader->currentSpineIndex = spineCount;
    reader->handleShortcutAction(CrossPointSettings::SHORT_PWRBTN::PAGE_TURN);
    LOG_INF("SMOKE", "EPUB completion shortcuts: missing chapter and end-screen return passed");
    return true;
  }
};
std::optional<uint32_t> EpubReaderCompletionSmokeTest::statusAnchor;

// Inspect values after dispatching physical key edges through each real slider loop.
struct SliderOrientationSmokeTest {
#if CROSSINK_APP_CAP_TOUCH
  template <typename Picker>
  static void tap(Picker& picker, int x, int y) {
    auto& input = picker.mappedInput;
    input.simulatorInjectTouchDown(x, y);
    picker.loop();
    input.simulatorClearInputFrame();
    input.simulatorInjectTouchRelease(x, y);
    picker.loop();
    input.simulatorClearInputFrame();
  }

  // Check the published rectangles after FreeInkUI minimum-size expansion.
  template <typename App>
  static bool checkStepRow(const App& app, int action, int trackAction, int& top, int bottom, int labelEnd = 0) {
    freeink::ui::Interaction plus, minus, track;
    const int x = app.device().safeRect().right() - 32;
    for (int y = top; y < bottom; ++y) {
      if (!app.hitPublished(x, y, action, plus)) continue;
      const int center = plus.rect.y + plus.rect.height / 2;
      if (!app.hitPublished(plus.rect.x - 1, center, trackAction, track) ||
          !app.hitPublished(track.rect.x - 1, center, action, minus))
        return false;
      const int minimum = device_ui::pixels(44);
      if (minus.rect.x < labelEnd || minus.value != -1 || plus.value != 1 || minus.rect.width < minimum ||
          plus.rect.width < minimum || plus.rect.height < minimum || minus.rect.y != plus.rect.y ||
          minus.rect.height != plus.rect.height || minus.rect.right() != track.rect.x ||
          track.rect.right() != plus.rect.x || plus.rect.y < top || plus.rect.bottom() > bottom || track.rect.y < top ||
          track.rect.bottom() > bottom)
        return false;
      top = std::max(plus.rect.bottom(), track.rect.bottom());
      return true;
    }
    return false;
  }

  static bool checkPicker(IntervalSelectionActivity& picker) {
    int top = picker.pickerHeaderRect().y + picker.pickerHeaderRect().height;
    if (!checkStepRow(picker.app, picker.ACTION_STEP, picker.ACTION_SLIDER, top, renderer.getScreenHeight()))
      return false;
    freeink::ui::Interaction plus;
    const int x = picker.app.device().safeRect().right() - 32;
    if (!picker.app.hitPublished(x, top - 1, picker.ACTION_STEP, plus)) return false;
    const int before = picker.value;
    tap(picker, plus.rect.x, top - 1);
    if (picker.value != before + picker.smallStep) return false;
    tap(picker, picker.app.device().safeRect().x + 1, plus.rect.y);
    return picker.value == before;
  }

  static bool checkDrawer(EpubReaderDrawerActivity& drawer) {
    const auto back = drawer.simulatorActionRect(-1);
    freeink::ui::Interaction tab;
    if (back.width < device_ui::pixels(80) ||
        !drawer.app.hitPublished(renderer.getScreenWidth() / 2, drawer.app.device().safeRect().bottom() - 32,
                                 drawer.ACTION_TAB, tab))
      return false;
    int top = back.bottom();
    int bottom = tab.rect.y;
    if (drawer.state.pane == ReaderDrawerPane::AutoPageTurn) {
      freeink::ui::Interaction confirm;
      if (!drawer.app.hitPublished(renderer.getScreenWidth() / 2, bottom - 1, drawer.ACTION_CONFIRM, confirm) ||
          confirm.rect.bottom() > bottom)
        return false;
      bottom = confirm.rect.y;
    }
    const auto pane = drawer.state.pane;
    const bool dual = pane == ReaderDrawerPane::Spacing || pane == ReaderDrawerPane::Margins;
    int labelEnd = 0;
    if (dual) {
      const auto& text = drawer.app.theme().bodyText;
      const auto width = [&](const char* label) { return drawer.uiTarget.measureText(text.font, label, text).width; };
      const int widest = pane == ReaderDrawerPane::Spacing
                             ? std::max(width(tr(STR_LINE_SPACING)), width(tr(STR_WORD_SPACING)))
                             : std::max(width(tr(STR_TOP_BOTTOM)), width(tr(STR_LEFT_RIGHT)));
      labelEnd = drawer.app.device().safeRect().x + 16 + widest;
    }
    if (!checkStepRow(drawer.app, drawer.ACTION_STEP, drawer.ACTION_SLIDER, top, bottom, labelEnd)) return false;
    if (dual && !checkStepRow(drawer.app, drawer.ACTION_STEP + 3, drawer.ACTION_SLIDER + 3, top, bottom, labelEnd))
      return false;
    tap(drawer, back.right() - 1, back.bottom() - 1);
    return drawer.state.pane ==
           (pane == ReaderDrawerPane::CharacterSpacing ? ReaderDrawerPane::ReaderFont : ReaderDrawerPane::Root);
  }
#endif
  static int value(const IntervalSelectionActivity& slider) { return slider.value; }
  static bool clearsHeader(const IntervalSelectionActivity& slider) {
    const auto header = slider.pickerHeaderRect();
    const auto layout = slider.legacyLayout();
    const auto bar = slider.legacyBarRect();
    return layout.visible && layout.showSteps && layout.valueY > header.y + header.height &&
           bar.y - IntervalSelectionLayout::knobOverhang >=
               layout.valueY + slider.renderer.getLineHeight(UI_12_FONT_ID);
  }
  static bool routesTouches(IntervalSelectionActivity& slider) {
#if CROSSINK_APP_CAP_TOUCH
    const auto bar = slider.legacyBarRect();
    const auto layout = slider.legacyLayout();
    const int original = slider.value;
    tap(slider, bar.x + bar.width * 3 / 4, bar.y + bar.height / 2);
    const int raised = slider.value;
    const auto safe = UITheme::getInstance().getScreenSafeArea(slider.renderer, false, false);
    tap(slider, safe.x + safe.width / 8, layout.stepsY + 28);
    const bool ok = raised > original && slider.value == raised - slider.largeStep;
    slider.value = original;
    return ok;
#else
    (void)slider;
    return true;
#endif
  }
  static int value(const EpubReaderPercentSelectionActivity& slider) { return slider.value; }
  static void enterKeypad(EpubReaderPercentSelectionActivity& slider) { slider.enterKeypad(); }
  static void open(EpubReaderDrawerActivity& drawer, const ReaderDrawerPane pane, const uint8_t focus) {
    drawer.openPane(pane);
    drawer.buttonSliderState.focus = focus;
    drawer.draft.lineHeightPercent = 100;
    drawer.draft.wordSpacing = WordSpacing::fromLevel(0);
    drawer.draft.characterSpacing = 5;
    drawer.draft.screenMarginVertical = 20;
    drawer.draft.screenMarginHorizontal = 20;
    drawer.percent = 5000;
    drawer.autoPageTurnIntervalSeconds = 30;
  }
  static int focus(const EpubReaderDrawerActivity& drawer) { return drawer.buttonSliderState.focus; }
  static int value(const EpubReaderDrawerActivity& drawer) {
    switch (drawer.state.pane) {
      case ReaderDrawerPane::Spacing:
        return drawer.buttonSliderState.focus == 0 ? drawer.draft.lineHeightPercent
                                                   : WordSpacing::level(drawer.draft.wordSpacing);
      case ReaderDrawerPane::Margins:
        return drawer.buttonSliderState.focus == 0 ? drawer.draft.screenMarginVertical
                                                   : drawer.draft.screenMarginHorizontal;
      case ReaderDrawerPane::CharacterSpacing:
        return drawer.draft.characterSpacing;
      case ReaderDrawerPane::AutoPageTurn:
        return drawer.autoPageTurnIntervalSeconds;
      case ReaderDrawerPane::Percent:
        return drawer.percent;
      default:
        return -1;
    }
  }
};

struct ReaderDrawerLayoutSmokeTest {
#if CROSSINK_SCALABLE_FONTS
  template <typename Capture>
  static bool verifyTextDarkness(const Capture& capture) {
    RenderLock lock;
    JsonDocument original;
    SETTINGS.toJson(original);
    bool valid = true;
    const auto settings = buildReaderFontSettingsList(getBaseSettingsList());
    valid &= std::any_of(settings.begin(), settings.end(), [](const SettingInfo& info) {
      return settingKeyIs(info, "textDarkness") && info.enumValues.size() == 3;
    });
    for (uint8_t level = 0; level <= 2; ++level) {
      SETTINGS.textDarkness = level;
      valid &= SETTINGS.saveToFile();
      SETTINGS.textDarkness = 255;
      SETTINGS.loadFromFile();
      valid &= SETTINGS.textDarkness == level;
    }
    EpubReaderDrawerActivity drawer(renderer, mappedInputManager, {}, nullptr, 0.0f, 0, 0, false, false, false, false,
                                    false, false, false, false, true, true, 0, 0, 5, false);
    drawer.onEnter();
    drawer.state.tab = ReaderDrawerTab::Font;
    for (uint8_t level = 0; level <= 2; ++level) {
      drawer.showEnumOptions(ReaderDrawerCatalogItem::TextDarkness);
      valid &= drawer.enumOptionValues.size() == 3;
      drawer.selectEnumOption(level);
      valid &= drawer.draft.textDarkness == level;
    }
    drawer.showEnumOptions(ReaderDrawerCatalogItem::TextDarkness);
    drawer.render(std::move(lock));
    capture("text-darkness-menu");
    drawer.onExit();

    // Test real bitmap and TTF glyphs through the same renderer. Host-only
    // vectors reconstruct the display's three passes for visual comparison.
    EpdFont bitmapFont(&bitter_12_regular);
    constexpr int bitmapId = 29000;
    renderer.insertFont(bitmapId, EpdFontFamily(&bitmapFont));
    const int ttfId = sdFontSystem.ensureBuiltInReaderFont(renderer);
    const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
    const size_t count = static_cast<size_t>(width) * height;
    const char* output = std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES");
    for (const int fontId : {bitmapId, ttfId}) {
      std::vector<uint8_t> previous;
      for (uint8_t level = 0; level <= 2; ++level) {
        std::vector<uint8_t> pixels(count, 255), msb(count);
        {
          const GfxRenderer::TextDarknessScope darkness(renderer, level);
          for (const auto plane : {GfxRenderer::BW, GfxRenderer::GRAYSCALE_MSB, GfxRenderer::GRAYSCALE_LSB}) {
            renderer.setRenderMode(plane);
            renderer.clearScreen(plane == GfxRenderer::BW ? 0xff : 0x00);
            renderer.drawText(fontId, 24, 70, "The quick brown fox jumps.");
            renderer.drawText(fontId, 24, 115, "Smooth curves: a e g o s 012345");
            for (int y = 0; y < height; ++y) {
              for (int x = 0; x < width; ++x) {
                const size_t i = static_cast<size_t>(y) * width + x;
                const bool black = renderer.isPixelBlack(x, y);
                if (plane == GfxRenderer::BW)
                  pixels[i] = black ? 0 : 255;
                else if (plane == GfxRenderer::GRAYSCALE_MSB)
                  msb[i] = !black;
                else if (pixels[i] == 0 && msb[i])
                  pixels[i] = black ? 170 : 85;
              }
            }
          }
        }
        valid &= renderer.getTextDarkness() == 0;
        valid &= std::find(pixels.begin(), pixels.end(), 85) != pixels.end();
        if (!previous.empty()) {
          bool darker = false;
          for (size_t i = 0; i < count; ++i) {
            valid &= pixels[i] <= previous[i];
            darker |= pixels[i] < previous[i];
          }
          valid &= darker;
        }
        previous = pixels;
        if (output) {
          const auto path = std::filesystem::path(output) /
                            (std::string(fontId == bitmapId ? "bitmap-" : "ttf-") + std::to_string(level) + ".pgm");
          FILE* file = std::fopen(path.c_str(), "wb");
          if (!file) {
            valid = false;
            continue;
          }
          std::fprintf(file, "P5\n%d %d\n255\n", width, height);
          valid &= std::fwrite(pixels.data(), 1, pixels.size(), file) == pixels.size();
          std::fclose(file);
        }
      }
    }
    renderer.setRenderMode(GfxRenderer::BW);
    renderer.removeFont(bitmapId);
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    valid &= SETTINGS.saveToFile();
    return valid;
  }
#endif
#if CROSSINK_APP_CAP_TOUCH
  template <typename Capture>
  static bool verifyFrontlightChapterWrap(RenderLock& lock, const Capture& capture) {
    const auto savedOrientation = renderer.getOrientation();
    const auto savedTheme = SETTINGS.uiTheme;
    const auto savedScale = SETTINGS.uiScale;
    unsigned cases = 0;
    unsigned wrapped = 0;
    for (uint8_t theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (uint8_t scale = 0; scale < CrossPointSettings::UI_SCALE_COUNT; ++scale) {
        SETTINGS.uiScale = scale;
        for (unsigned rotation = 0; rotation < 4; ++rotation) {
          for (bool details : {false, true}) {
            for (int kind = 0; kind < 6; ++kind) {
              renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
              const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
              const int font = renderer.filenameFontId(details ? uiScaleSpec().bodyFontId : UI_10_FONT_ID);
              const auto target = makeUiTarget(renderer);
              const int padding =
                  details ? uiThemeTokens(target).spaceLg * 2 : UITheme::getInstance().getMetrics().contentSidePadding;
              const int width = safe.width - padding * 2;
              std::string chapter;
              if (kind == 1) chapter = "Chapter 1";
              std::string chapterParent;
              if (kind == 2 || kind == 3 || kind == 5) {
                chapter = kind == 3 ? "MMMM" : "Chapter Three";
                while (renderer.getTextWidth(font, chapter.c_str()) <= (kind == 5 ? width * 3 : width)) {
                  chapter += kind == 3 ? "MMMM" : " another word";
                }
              }
              if (kind == 4) {
                chapter = "Chapter One";
                chapterParent = "Part One";
                while (renderer.getTextWidth(font, (chapterParent + " → " + chapter).c_str()) <= width) {
                  chapterParent += " another word";
                }
              }
              FrontlightPanelContext context;
              context.activeReaderBook = true;
              context.showReaderDetails = details;
              context.bookTitle = "Layout fixture";
              context.bookDetails.title = context.bookTitle;
              context.bookDetails.author = "Fixture Author";
              context.bookDetails.chapter = chapter;
              context.bookDetails.chapterParent = chapterParent;
              context.bookDetails.chapterPage = 1;
              context.bookDetails.chapterPageCount = 10;
              std::strcpy(context.bookDetails.timeLeft.book, "12h 30m");
              std::strcpy(context.bookDetails.timeLeft.chapter, "30m");
              FrontlightPanelActivity panel(renderer, mappedInputManager, std::move(context));
              if (panel.wantsNativeGrayFrame()) {
                LOG_ERR("SMOKE", "Reader-backed frontlight drawer requested the native UI waveform");
                return false;
              }
              FrontlightPanelActivity homePanel(renderer, mappedInputManager);
              if (!homePanel.wantsNativeGrayFrame()) {
                LOG_ERR("SMOKE", "Home frontlight drawer lost the native UI waveform");
                return false;
              }
              panel.onEnter();
              panel.render(std::move(lock));
              const auto& lines = panel.simulatorChapterLines();
              const auto handle = panel.simulatorHandleRect();
              const bool portrait = rotation % 2 == 0;
              const bool valid = lines.size() <= 2 && (kind != 0 || lines.empty()) &&
                                 (kind != 1 || !portrait || (lines.size() == 1 && lines.front() == chapter)) &&
                                 (kind < 2 || !portrait || lines.size() == 2) &&
                                 std::all_of(lines.begin(), lines.end(),
                                             [&](const std::string& line) {
                                               return renderer.getTextWidth(font, line.c_str()) <= width;
                                             }) &&
                                 panel.simulatorContentBottom <= panel.simulatorActionBarTop && handle.height > 0 &&
                                 handle.bottom() <= safe.y + safe.height;
              const bool complete =
                  lines.size() != 2 || (kind == 2   ? lines[0] + " " + lines[1] == chapter
                                        : kind == 3 ? lines[0] + lines[1] == chapter
                                        : kind == 4 ? lines[0] + " " + lines[1] == chapterParent + " → " + chapter
                                        : kind == 5 ? !lines[0].ends_with("…") && lines[1].ends_with("…")
                                                    : true);
              if (!valid || !complete) {
                LOG_ERR("SMOKE",
                        "Chapter wrap failure theme=%u scale=%u rotation=%u details=%d kind=%d lines=%u "
                        "content=%d actions=%d handle=%d safe=%d",
                        theme, scale, rotation, details, kind, static_cast<unsigned>(lines.size()),
                        panel.simulatorContentBottom, panel.simulatorActionBarTop, handle.bottom(),
                        safe.y + safe.height);
                panel.onExit();
                return false;
              }
              if (lines.size() == 2) ++wrapped;
              if (theme == CrossPointSettings::LYRA && scale == CrossPointSettings::UI_SCALE_LARGE && rotation == 0 &&
                  !details && kind == 2)
                capture("frontlight-wrapped-chapter");
              panel.onExit();
              ++cases;
            }
          }
        }
      }
    }
    renderer.setOrientation(savedOrientation);
    SETTINGS.uiTheme = savedTheme;
    SETTINGS.uiScale = savedScale;
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Frontlight chapter wrap: %u cases, %u two-line titles", cases, wrapped);
    return true;
  }

  static bool verifySettingsTabSwipes(RenderLock& lock) {
    const auto savedOrientation = renderer.getOrientation();
    const auto savedTheme = SETTINGS.uiTheme;
    const auto savedScale = SETTINGS.uiScale;
    bool valid = true;
    unsigned cases = 0;
    for (uint8_t theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (uint8_t scale = 0; scale < CrossPointSettings::UI_SCALE_COUNT; ++scale) {
        SETTINGS.uiScale = scale;
        for (unsigned rotation = 0; rotation < 4; ++rotation) {
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
          SettingsActivity editor(renderer, mappedInputManager);
          editor.onEnter();
          editor.render(std::move(lock));
          const int w = renderer.getScreenWidth();
          const int h = renderer.getScreenHeight();
          const auto gesture = [&](SettingsActivity& menu, int x1, int y1, int x2, int y2) {
            mappedInputManager.simulatorInjectTouchDown(x1, y1);
            menu.loop();
            mappedInputManager.simulatorClearInputFrame();
            mappedInputManager.simulatorInjectTouchRelease(x2, y2);
            menu.loop();
            mappedInputManager.simulatorClearInputFrame();
            menu.render(std::move(lock));
          };
          const auto swipe = [&](bool left) {
            gesture(editor, left ? w * 3 / 4 : w / 3, h / 2, w * (left ? 1 : 3) / 4, h / 2);
          };
          swipe(false);
          valid &= editor.selectedCategoryIndex == 0;
          for (int expected = 1; expected < SettingsActivity::categoryCount; ++expected) {
            editor.selectedSettingIndex = 1;
            editor.topIndex = 1;
            swipe(true);
            valid &= editor.selectedCategoryIndex == expected && editor.selectedSettingIndex == 0 &&
                     editor.topIndex == 0 && editor.activeSubmenu == SettingAction::None;
          }
          swipe(true);
          valid &= editor.selectedCategoryIndex == SettingsActivity::categoryCount - 1;
          for (int expected = SettingsActivity::categoryCount - 2; expected >= 0; --expected) {
            swipe(false);
            valid &= editor.selectedCategoryIndex == expected;
          }

          // A vertical swipe still scrolls (when needed), not switches tabs.
          editor.enterCategory(2);
          editor.render(std::move(lock));
          const int expectedTop = scrollListBy(0, editor.visibleRows, editor.visibleRows, editor.settingsCount);
          gesture(editor, w / 2, h * 3 / 4, w / 2, h / 4);
          valid &= editor.selectedCategoryIndex == 2 && editor.topIndex == expectedTop;
          // A left-edge Back gesture remains Back, even though it moves right.
          editor.openSubmenu(SettingAction::ControlsTapsGestures);
          editor.render(std::move(lock));
          gesture(editor, w / 16, h / 2, w * 3 / 4, h / 2);
          valid &= editor.selectedCategoryIndex == 2 && editor.activeSubmenu == SettingAction::None;
          editor.openSubmenu(SettingAction::ControlsTapsGestures);
          editor.render(std::move(lock));
          swipe(true);
          valid &= editor.selectedCategoryIndex == 3 && editor.activeSubmenu == SettingAction::None;
          bool popupSelected = false;
          const char* const options[] = {"One", "Two"};
          editor.optionPopup.show("Test options", options, 2, 0, [&](int) { popupSelected = true; });
          editor.render(std::move(lock));
          swipe(false);
          valid &= editor.selectedCategoryIndex == 3 && editor.optionPopup.isActive() && !popupSelected;
          editor.optionPopup.clear();
          editor.onExit();

          renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
          SettingsActivity files(renderer, mappedInputManager, false, true, SettingsActivity::View::FileBrowser);
          files.onEnter();
          files.render(std::move(lock));
          gesture(files, w * 3 / 4, h / 2, w / 4, h / 2);
          valid &= files.selectedCategoryIndex == 3 && files.isFileBrowserView();
          files.onExit();
          if (!valid) {
            LOG_ERR("SMOKE", "Settings swipe failed: theme=%u scale=%u rotation=%u", theme, scale, rotation);
            return false;
          }
          ++cases;
        }
      }
    }
    renderer.setOrientation(savedOrientation);
    SETTINGS.uiTheme = savedTheme;
    SETTINGS.uiScale = savedScale;
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Settings category swipe matrix: %u cases passed", cases);
    return valid;
  }

  template <typename Capture>
  static bool verifySettingsBackZones(RenderLock& lock, const Capture& capture) {
    const auto savedOrientation = renderer.getOrientation();
    const auto savedInsets = renderer.getViewableInsets();
    const auto savedTheme = SETTINGS.uiTheme;
    const auto savedScale = SETTINGS.uiScale;
    const auto savedStatusSize = SETTINGS.displayStatusBarTextSize;
    const auto savedStatusBar = SETTINGS.displayStatusBar;
    const auto savedClockSync = SETTINGS.clockDateHasBeenSynced;
    SETTINGS.displayStatusBar.slots = {ReaderStatusBarItem::Date, ReaderStatusBarItem::Clock,
                                       ReaderStatusBarItem::Battery};
    SETTINGS.clockDateHasBeenSynced = true;
    bool valid = true;
    unsigned cases = 0;
    for (uint8_t theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (unsigned orientation = 0; orientation < 4; ++orientation) {
        for (uint8_t scale = 0; scale < CrossPointSettings::UI_SCALE_COUNT; ++scale) {
          SETTINGS.uiScale = scale;
          for (uint8_t statusSize = 0; statusSize < 3; ++statusSize) {
            SETTINGS.displayStatusBarTextSize = statusSize;
            renderer.setViewableInsets(orientation % 2 ? ScreenInsets{{{24, 16, 32, 24}}} : ScreenInsets{});
            renderer.setOrientation(static_cast<GfxRenderer::Orientation>(orientation));
            SettingsActivity editor(renderer, mappedInputManager);
            editor.onEnter();
            editor.enterCategory(2);
            editor.openSubmenu(SettingAction::ControlsTapsGestures);
            editor.render(std::move(lock));
            const auto header = TouchHeaderBackButton::compactHeaderRect(renderer);
            const auto back = TouchHeaderBackButton::layout(header).touchRect;
            const auto standardBackHeader = TouchHeaderBackButton::headerRect(renderer, mappedInputManager);
            valid &= header.y == standardBackHeader.y && header.height == standardBackHeader.height;
            const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, false, false);
            const bool usesExpandedHeader = device_ui::scaled && std::min(safe.width, safe.height) >= 608;
            if (usesExpandedHeader) {
              valid &= header.height > CompactHeader::height(UITheme::getInstance().getMetrics());
            } else if (!device_ui::scaled) {
              valid &= header.height == CompactHeader::height(UITheme::getInstance().getMetrics());
            }
            valid &= back.height >= 80 && back.y + back.height < header.y + header.height;
            valid &= TouchHeaderBackButton::contentTop(renderer, mappedInputManager) == header.y + header.height;
            const auto arrowBand = [&]() {
              uint32_t hash = 2166136261u;
              // Exclude the last rule pixel shared with the Settings tabs.
              for (int y = header.y; y < header.y + header.height - 1; ++y) {
                for (int x = header.x; x < header.x + 52; ++x) {
                  hash = (hash ^ static_cast<uint32_t>(renderer.isPixelBlack(x, y))) * 16777619u;
                }
              }
              return hash;
            };
            const uint32_t expectedArrowBand = arrowBand();
            freeink::ui::Interaction tab;
            bool found = false;
            for (int y = header.y; y < renderer.getScreenHeight(); ++y) {
              if (editor.app.hitPublished(back.x + 10, y, 2 /* Settings category tab */, tab)) {
                found = true;
                break;
              }
            }
            // The larger back target lives inside the taller header, above the tabs.
            const bool geometry = found && tab.value == 0 && tab.rect.y >= header.y + 80;
            if (!geometry)
              LOG_ERR("SMOKE", "Settings geometry: found=%d tab=%d,%d back=%d", found, tab.value, tab.rect.y, back.y);
            valid &= geometry;
            if (found) {
              // At the quiet right edge, header and tab rules must form one
              // continuous divider band, not two rules with blank rows between.
              const int x = header.x + header.width - 10;
              unsigned dividerBands = 0;
              bool inDivider = false;
              for (int y = header.y + header.height / 2; y <= tab.rect.y; ++y) {
                const bool black = renderer.isPixelBlack(x, y);
                if (black && !inDivider) ++dividerBands;
                inDivider = black;
              }
              if (dividerBands > 1)
                LOG_ERR("SMOKE", "Settings divider bands=%u x=%d y=%d..%d", dividerBands, x,
                        header.y + header.height / 2, tab.rect.y);
              // Classic and RoundedRaff intentionally omit the header rule.
              valid &= dividerBands <= 1;
            }
            const auto tap = [&](int x, int y) {
              mappedInputManager.simulatorInjectTouchDown(x, y);
              editor.loop();
              mappedInputManager.simulatorClearInputFrame();
              mappedInputManager.simulatorInjectTouchRelease(x, y);
              editor.loop();
              mappedInputManager.simulatorClearInputFrame();
            };
            if (found) {
              // The lower-right header edge must go Back rather than select Display.
              tap(back.x + 79, tab.rect.y - 2);
              if (editor.selectedCategoryIndex != 2 || editor.activeSubmenu != SettingAction::None)
                LOG_ERR("SMOKE", "Settings back result: category=%d submenu=%d tap=%d,%d", editor.selectedCategoryIndex,
                        static_cast<int>(editor.activeSubmenu), back.x + 79, tab.rect.y - 2);
              valid &= editor.selectedCategoryIndex == 2 && editor.activeSubmenu == SettingAction::None;
              editor.openSubmenu(SettingAction::ControlsTapsGestures);
              editor.render(std::move(lock));
              // The end of the visible heading is also part of the Back target.
              const int titleEnd =
                  TouchHeaderBackButton::layout(header).titleX +
                  renderer.getTextWidth(uiScaleSpec().titleFontId, tr(STR_SETTINGS_TITLE), EpdFontFamily::BOLD) - 1;
              tap(titleEnd, tab.rect.y - 32);
              valid &= editor.selectedCategoryIndex == 2 && editor.activeSubmenu == SettingAction::None;
              editor.render(std::move(lock));
              if (scale == 0 && statusSize == 0) {
                capture("settings-back-theme-" + std::to_string(theme) + "-orientation-" + std::to_string(orientation));
              }
              tap(tab.rect.x + tab.rect.width / 2, tab.rect.y + tab.rect.height / 2);
              valid &= editor.selectedCategoryIndex == 0;
            }
            editor.onExit();
            const auto verifyScreen = [&](Activity& screen, const char* name) {
              renderer.setOrientation(static_cast<GfxRenderer::Orientation>(orientation));
              screen.onEnter();
              screen.render(std::move(lock));
              if (arrowBand() != expectedArrowBand) {
                LOG_ERR("SMOKE", "Back header shifted on %s: theme=%u orientation=%u scale=%u status=%u", name, theme,
                        orientation, scale, statusSize);
                valid = false;
              }
              if (scale == 0 && statusSize == 0 && theme == CrossPointSettings::DASHBOARD) {
                capture(std::string("back-header-") + name + "-orientation-" + std::to_string(orientation));
              }
              screen.onExit();
              renderer.setOrientation(static_cast<GfxRenderer::Orientation>(orientation));
            };
            {
              AboutActivity screen(renderer, mappedInputManager);
              verifyScreen(screen, "about");
            }
            renderer.clearScreen();
            renderGlobalStatsPage(renderer, &mappedInputManager, tr(STR_READING_STATS), GlobalReadingStats{}, true,
                                  false);
            if (arrowBand() != expectedArrowBand) {
              LOG_ERR("SMOKE", "Reading Stats header shifted: theme=%u orientation=%u scale=%u status=%u", theme,
                      orientation, scale, statusSize);
              valid = false;
            }
            if (scale == 0 && statusSize == 0 && theme == CrossPointSettings::DASHBOARD) {
              capture("back-header-reading-stats-orientation-" + std::to_string(orientation));
            }
            {
              KeyboardLayoutsActivity screen(renderer, mappedInputManager);
              verifyScreen(screen, "keyboard-layouts");
            }
            {
              NetworkModeSelectionActivity screen(renderer, mappedInputManager);
              verifyScreen(screen, "file-transfer");
            }
            {
              DictionarySelectActivity screen(renderer, mappedInputManager);
              verifyScreen(screen, "dictionary");
            }
            {
              OpdsServerListActivity screen(renderer, mappedInputManager);
              verifyScreen(screen, "opds-servers");
            }
            {
              OptionSelectionActivity screen(renderer, mappedInputManager, "HeaderOptions", StrId::STR_LANGUAGE,
                                             {"First", "Second"}, 0, false, true);
              verifyScreen(screen, "options");
            }
            {
              SavedItemsHomeActivity screen(renderer, mappedInputManager);
              verifyScreen(screen, "saved-items");
            }
            {
              XtcReaderMenuActivity screen(renderer, mappedInputManager, "Short XTC title", true, false, true, true, 0,
                                           {});
              verifyScreen(screen, "xtc-menu");
            }
            {
              XtcReaderMenuActivity screen(
                  renderer, mappedInputManager,
                  "A very long XTC book title that needs to wrap across multiple lines without "
                  "making its Back header taller than Settings or other reader screens",
                  true, false, true, true, 0, {});
              verifyScreen(screen, "xtc-menu-long-title");
            }
            ++cases;
            if (!valid) {
              LOG_ERR("SMOKE", "Settings back zone failed: theme=%u orientation=%u scale=%u status=%u", theme,
                      orientation, scale, statusSize);
              break;
            }
          }
        }
      }
    }
    SETTINGS.uiTheme = savedTheme;
    SETTINGS.uiScale = savedScale;
    SETTINGS.displayStatusBarTextSize = savedStatusSize;
    SETTINGS.displayStatusBar = savedStatusBar;
    SETTINGS.clockDateHasBeenSynced = savedClockSync;
    UITheme::getInstance().reload();
    renderer.setViewableInsets(savedInsets);
    renderer.setOrientation(savedOrientation);
    LOG_INF("SMOKE", "Back header consistency checked: %u configurations across 11 screens", cases);
    return valid;
  }
#endif

#if CROSSINK_SCALABLE_FONTS
  template <typename Capture>
  static bool verifyPublisherBodyFont(RenderLock& lock, Epub& book, Section& section, const uint8_t mode,
                                      const Capture& capture) {
    const auto family = section.publisherBodyFontFamily();
    if (family != CssParser::hashFontFamily("Publisher Body")) return false;
    auto borrowedBook = std::shared_ptr<Epub>(&book, [](Epub*) {});
    EpubReaderDrawerActivity editor(renderer, mappedInputManager, borrowedBook, nullptr, 0.0f, 0, 0, false, false,
                                    false, false, false, false, false, false, true, true, 0, 0, 5, false);
    struct Probe {
      uint32_t family;
      unsigned calls = 0;
    } probe{family};
    editor.setPublisherBodyFontProbe(
        [](void* context) {
          auto& probe = *static_cast<Probe*>(context);
          ++probe.calls;
          return probe.family;
        },
        &probe);
    const auto requestedBeforeMenu = bookFontSystem.requestedFaces();
    const auto loadedBeforeMenu = bookFontSystem.loadedFaces();
    editor.onEnter();
    editor.render(std::move(lock));
    if (probe.calls) return false;
    editor.openPane(ReaderDrawerPane::ReaderFont);
    editor.render(std::move(lock));
    char buffer[64];
    bool valid = editor.publisherBodyFontActive() == (mode == 2) && probe.calls == (mode == 2 ? 1U : 0U) &&
                 bookFontSystem.requestedFaces() == requestedBeforeMenu &&
                 bookFontSystem.loadedFaces() == loadedBeforeMenu;
    if (mode == 2) {
      valid &= std::strcmp(editor.rowValue(ReaderDrawerCatalogItem::FontFamily, buffer, sizeof(buffer)), "Bitter") == 0;
      // A disabled row publishes no touch target, and direct/button activation is inert.
      freeink::ui::Interaction hit;
      for (int y = 0; y < renderer.getScreenHeight(); y += 2) {
        if (editor.app.hitPublished(renderer.getScreenWidth() / 2, y, EpubReaderDrawerActivity::ACTION_ROW, hit) &&
            hit.value == 0)
          valid = false;
      }
      editor.activateRow(ReaderDrawerCatalogItem::FontFamily);
      valid &= editor.state.pane == ReaderDrawerPane::ReaderFont;
      capture("publisher-body-font-" + std::to_string(renderer.getOrientation()));
      editor.draft.publisherFonts = 0;
      valid &= !editor.publisherBodyFontActive();
      editor.draft.publisherFonts = 2;
      editor.draft.embeddedStyle = false;
      valid &= !editor.publisherBodyFontActive();
      editor.draft.embeddedStyle = true;
      editor.draft.epubRenderMode = static_cast<uint8_t>(EpubRenderMode::Light);
      valid &= !editor.publisherBodyFontActive();
      editor.draft.epubRenderMode = 0;
    }
    editor.draft.publisherFonts = 0;
    editor.render(std::move(lock));
    freeink::ui::Interaction fallbackHit;
    bool fallbackTouchable = false;
    for (int y = 0; y < renderer.getScreenHeight(); y += 2) {
      if (editor.app.hitPublished(renderer.getScreenWidth() / 2, y, EpubReaderDrawerActivity::ACTION_ROW,
                                  fallbackHit) &&
          fallbackHit.value == 0)
        fallbackTouchable = true;
    }
    valid &= fallbackTouchable;
    editor.publisherBodyFontName[0] = '\0';
    editor.publisherBodyFontNameResolved = false;
    probe.family = CssParser::hashFontFamily("Missing Body");
    editor.draft.publisherFonts = 2;
    editor.resolvePublisherBodyFontName();
    valid &= !editor.publisherBodyFontActive();
    editor.onExit();
    return valid;
  }
#endif
  template <typename Capture>
  static bool verifyImageDisplay(const Capture& capture) {
    JsonDocument original;
    SETTINGS.toJson(original);
    bool valid = true;
    const SettingInfo* images = nullptr;
    const auto settings = getBaseSettingsList();
    for (const auto& setting : settings) {
      if (settingKeyIs(setting, "imageGrayscale")) return false;
      if (settingKeyIs(setting, "imageRendering")) images = &setting;
    }
    if (!images || images->enumValues.size() != ImageDisplayMode::Count || !images->valueGetter || !images->valueSetter)
      return false;

    // Released global settings, including hidden/placeholder with grayscale off.
    for (uint8_t rendering = 0; rendering < 3; ++rendering) {
      for (uint8_t grayscale = 0; grayscale < 2; ++grayscale) {
        JsonDocument legacy;
        legacy["imageRendering"] = rendering;
        legacy["imageGrayscale"] = grayscale;
        SETTINGS.fromJson(legacy.as<JsonVariantConst>());
        valid &= images->valueGetter() == ImageDisplayMode::selected(rendering, grayscale);
        JsonDocument saved;
        SETTINGS.toJson(saved);
        valid &= saved["imageRendering"].as<int>() == rendering && saved["imageGrayscale"].as<int>() == grayscale;
        valid &= SETTINGS.saveToFile();
        SETTINGS.imageRendering = 0;
        SETTINGS.imageGrayscale = 1;
        SETTINGS.loadFromFile();
        valid &= SETTINGS.imageRendering == rendering && SETTINGS.imageGrayscale == grayscale;
      }
    }
    for (uint8_t mode = 0; mode < ImageDisplayMode::Count; ++mode) {
      images->valueSetter(mode);
      valid &= images->valueGetter() == mode;
      const uint8_t rendering = mode == ImageDisplayMode::Placeholder ? 1 : mode == ImageDisplayMode::Hidden ? 2 : 0;
      valid &= SETTINGS.imageRendering == rendering;
      if (rendering == 0) valid &= SETTINGS.imageGrayscale == (mode == ImageDisplayMode::Grayscale);
    }
    images->valueSetter(ImageDisplayMode::BlackAndWhite);
    {
      RenderLock lock;
      SettingsActivity menu(renderer, mappedInputManager);
      menu.onEnter();
      menu.selectedCategoryIndex = 1;
      menu.setCurrentSettingsForCategory();
      const auto it = std::find_if(menu.currentSettings->begin(), menu.currentSettings->end(),
                                   [](const SettingInfo& setting) { return settingKeyIs(setting, "imageRendering"); });
      valid &= it != menu.currentSettings->end();
      if (it != menu.currentSettings->end()) {
        menu.selectedSettingIndex = 1 + static_cast<int>(std::distance(menu.currentSettings->begin(), it));
        menu.render(std::move(lock));
        menu.toggleCurrentSetting();
        valid &= menu.optionPopup.isActive() && menu.optionPopup.simulatorSelectedIndex() == 1 &&
                 std::strcmp(menu.optionPopup.simulatorOptionLabel(1), tr(STR_IMAGES_DISPLAY_BW)) == 0;
        menu.render(std::move(lock));
        capture("image-display-settings");
      }
      menu.onExit();

      EpubReaderDrawerActivity drawer(renderer, mappedInputManager, {}, nullptr, 0.0f, 0, 0, false, false, false, false,
                                      false, false, false, false, true, true, 0, 0, 5, false);
      drawer.onEnter();
      drawer.state.tab = ReaderDrawerTab::Layout;
      drawer.showEnumOptions(ReaderDrawerCatalogItem::Images);
      drawer.selectEnumOption(ImageDisplayMode::Grayscale);
      for (const auto mode : {ImageDisplayMode::Grayscale, ImageDisplayMode::BlackAndWhite,
                              ImageDisplayMode::Placeholder, ImageDisplayMode::Hidden, ImageDisplayMode::Placeholder}) {
        const auto previousRendering = drawer.draft.imageRendering;
        drawer.changeMask = ReaderSettingsChangeMask::None;
        drawer.showEnumOptions(ReaderDrawerCatalogItem::Images);
        valid &= drawer.enumOptionValues.size() == ImageDisplayMode::Count;
        drawer.selectEnumOption(mode);
        valid &= ImageDisplayMode::selected(drawer.draft.imageRendering, drawer.draft.imageGrayscale) == mode;
        valid &= hasReaderSettingsChange(drawer.changeMask, ReaderSettingsChangeMask::Relayout) ==
                 (drawer.draft.imageRendering != previousRendering);
      }
      drawer.showEnumOptions(ReaderDrawerCatalogItem::Images);
      drawer.selectEnumOption(ImageDisplayMode::BlackAndWhite);
      drawer.showEnumOptions(ReaderDrawerCatalogItem::Images);
      valid &= drawer.enumOptionSelectedIndex == 1;
      char label[32];
      valid &= std::strcmp(drawer.rowValue(ReaderDrawerCatalogItem::Images, label, sizeof(label)),
                           tr(STR_IMAGES_DISPLAY_BW)) == 0;
      drawer.render(std::move(lock));
      capture("image-display-reader");
      drawer.onExit();
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    valid &= SETTINGS.saveToFile();
    return valid;
  }

  template <typename Capture>
  static bool verifyPreview(const Capture& capture) {
#if CROSSINK_APP_READER_SAMPLE_PREVIEW
    return true;
#else
    const auto savedInsets = renderer.getViewableInsets();
    const auto savedOrientation = renderer.getOrientation();
    const auto savedMargin = SETTINGS.screenMarginHorizontal;
    const auto savedAlignment = SETTINGS.paragraphAlignment;
    renderer.setViewableInsets(ScreenInsets{{{21, 7, 32, 13}}});
    bool valid = true;
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::PortraitInverted,
                                   GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      for (const uint8_t margin : {12, 48}) {
        SETTINGS.screenMarginHorizontal = margin;
        sdFontSystem.ensureLoaded(renderer);
        const int fontId = SETTINGS.getReaderFontId();
        int top, right, bottom, left;
        renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
        const int clockReservation = ReaderUtils::getTopStatusBarReservedHeight(renderer);
        const int y =
            top + std::max(static_cast<int>(SETTINGS.screenMarginVertical),
                           clockReservation > 0 ? clockReservation + ReaderUtils::TOP_STATUS_BAR_TEXT_PADDING : 0);
        const int width = renderer.getScreenWidth() - left - right - margin * 2;
        for (const auto alignment : {CssTextAlign::Left, CssTextAlign::Right}) {
          SETTINGS.paragraphAlignment = static_cast<uint8_t>(alignment);
          BlockStyle style;
          style.alignment = alignment;
          const int wordX = alignment == CssTextAlign::Left
                                ? 0
                                : width - renderer.getTextAdvanceX(fontId, "Preview", EpdFontFamily::REGULAR);
          auto block = std::make_shared<TextBlock>(
              std::vector<std::string>{"Preview"}, std::vector<int16_t>{static_cast<int16_t>(wordX)},
              std::vector<EpdFontFamily::Style>{EpdFontFamily::REGULAR}, std::vector<uint8_t>{},
              std::vector<uint16_t>{}, std::vector<uint16_t>{}, std::vector<uint8_t>{}, std::vector<bool>{false},
              style);
          Page page;
          page.elements.push_back(std::make_unique<PageLine>(block, 0, 0));
          auto model = std::make_unique<TouchReaderPreviewModel>();
          valid &= model->capture(page, renderer, fontId, SETTINGS.lineHeightPercent, left + margin, y);
          EpubReaderDrawerActivity editor(renderer, mappedInputManager, {}, model.get(), 0.0f, 0, 0, false, false,
                                          false, false, false, false, false, false, true, true, 0, 0, 5, false);
          editor.onEnter();
          const auto bounds = [&]() {
            const auto area = editor.previewBounds();
            std::array<int, 4> result{renderer.getScreenWidth(), renderer.getScreenHeight(), -1, -1};
            for (int py = 0; py < area.bottom(); ++py) {
              for (int px = 0; px < renderer.getScreenWidth(); ++px) {
                if (!renderer.isPixelBlack(px, py)) continue;
                result[0] = std::min(result[0], px);
                result[1] = std::min(result[1], py);
                result[2] = std::max(result[2], px);
                result[3] = std::max(result[3], py);
              }
            }
            return result;
          };
          const auto draw = [&]() {
            renderer.clearScreen();
            editor.previewDirty = true;
            std::optional<FontCacheManager::PrewarmScope> prewarm;
            int previewFontId;
            return editor.renderPreview(previewFontId, prewarm);
          };
          const std::string stem = "reader-preview-o-" + std::to_string(orientation) + "-margin-" +
                                   std::to_string(margin) + "-align-" + std::to_string(static_cast<int>(alignment));
          valid &= draw();
          const auto source = bounds();
          capture(stem + "-source");
          // A rebuilt font uses the reflow path even at the original point size.
          // Its page edges must still match the captured reader layout.
          editor.previewFontMetricsChanged = true;
          valid &= draw();
          const auto reflow = bounds();
          const bool sameBounds = source[2] >= source[0] && source == reflow;
          if (!sameBounds) {
            LOG_ERR("SMOKE", "%s moved from x=%d..%d to x=%d..%d after preview reflow", stem.c_str(), source[0],
                    source[2], reflow[0], reflow[2]);
          }
          valid &= sameBounds;
          capture(stem + "-reflow");
          editor.draft.readerFontPointSize += 2;
          valid &= draw();
          valid &= bounds()[2] >= bounds()[0];
          capture(stem + "-larger-font");
          editor.onExit();
        }
      }
    }
    SETTINGS.screenMarginHorizontal = savedMargin;
    SETTINGS.paragraphAlignment = savedAlignment;
    renderer.setViewableInsets(savedInsets);
    renderer.setOrientation(savedOrientation);
    return valid;
#endif
  }

  template <typename Capture>
  static bool verify(RenderLock& lock, const Capture& capture) {
    namespace fui = freeink::ui;
    const auto savedScale = SETTINGS.uiScale;
    const auto savedOrientation = renderer.getOrientation();
    bool valid = verifyPreview(capture);
    for (const auto orientation :
         {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      for (uint8_t scale = 0; scale < CrossPointSettings::UI_SCALE_COUNT; ++scale) {
        SETTINGS.uiScale = scale;
        EpubReaderDrawerActivity editor(renderer, mappedInputManager, {}, nullptr, 0.0f, 0, 0, false, false, false,
                                        false, false, false, false, false, true, true, 0, 0, 5, false);
        editor.onEnter();
        editor.openPane(ReaderDrawerPane::ReaderFont);
        valid &= editor.paneRows.size() == 4;  // This regression needs an installed TTF family.
        const auto stem = "reader-font-o-" + std::to_string(orientation) + "-scale-" + std::to_string(scale);
        const auto checkRows = [&]() {
          fui::Interaction tab;
          if (!editor.app.hitPublished(renderer.getScreenWidth() / 10, renderer.getScreenHeight() - 28,
                                       editor.ACTION_TAB, tab))
            return false;
          bool found = false;
          for (int y = 0; y < renderer.getScreenHeight(); ++y) {
            fui::Interaction row;
            if (!editor.app.hitPublished(renderer.getScreenWidth() / 2, y, editor.ACTION_ROW, row)) continue;
            found = true;
            if (row.rect.bottom() > tab.rect.y) {
              LOG_ERR("SMOKE", "Reader row %d ends at %d, past navigation at %d", row.value, row.rect.bottom(),
                      tab.rect.y);
              return false;
            }
          }
          return found;
        };
        renderer.clearScreen();
        editor.render(std::move(lock));
        valid &= checkRows();
        capture(stem + "-top");
#if CROSSINK_APP_CAP_TOUCH
        if (editor.visibleRows < static_cast<int>(editor.paneRows.size())) {
          const int x = renderer.getScreenWidth() / 2;
          const int y = renderer.getScreenHeight() - 100;
          mappedInputManager.simulatorInjectTouchDown(x, y);
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
          mappedInputManager.simulatorInjectTouchRelease(x, y - 100);
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
          editor.render(std::move(lock));
          valid &= checkRows() && editor.state.paneTopIndex > 0;
          capture(stem + "-swipe");
          editor.scrollBy(-100);
          editor.render(std::move(lock));
        }
#endif
        // Traverse the production button path to bring the final row into view.
        for (int i = 0; i < 3; ++i) {
          mappedInputManager.simulatorInjectRelease(mappedInputManager.menuButton(MappedInputManager::Button::Down));
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
          editor.render(std::move(lock));
          valid &= checkRows() && editor.simulatorFocusedRowVisible();
        }
        capture(stem + "-last");
        // Find the published TTF target and activate it through touch routing.
        fui::Interaction ttf;
        bool foundTtf = false;
        for (int y = 0; y < renderer.getScreenHeight(); ++y) {
          if (editor.app.hitPublished(renderer.getScreenWidth() / 2, y, editor.ACTION_ROW, ttf) && ttf.value == 3) {
            foundTtf = true;
            break;
          }
        }
        valid &= foundTtf;
#if CROSSINK_APP_CAP_TOUCH
        if (foundTtf) {
          const int x = ttf.rect.x + ttf.rect.width / 2;
          const int y = ttf.rect.y + ttf.rect.height / 2;
          mappedInputManager.simulatorInjectTouchDown(x, y);
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
          mappedInputManager.simulatorInjectTouchRelease(x, y);
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
          valid &= editor.state.pane == ReaderDrawerPane::TtfRendering;
          editor.render(std::move(lock));
          valid &= checkRows();
          capture(stem + "-ttf");
          editor.scrollBy(100);
          editor.render(std::move(lock));
          valid &= checkRows() && editor.state.paneTopIndex ==
                                      std::max(0, static_cast<int>(editor.paneRows.size()) - editor.visibleRows);
          capture(stem + "-ttf-last");
        }
#endif
        editor.onExit();
      }
    }
    SETTINGS.uiScale = savedScale;
    renderer.setOrientation(savedOrientation);
    return valid;
  }
};

// Detached activities exercise real popup callbacks and fixed/flowing readers
// while the smoke runner holds the render mutex.
struct StatusBarFeatureSmokeTest {
  using Capture = std::function<void(const std::string&)>;
  // Taps or confirms the selected row; false only when a touch row could not be found.
  static bool press(StatusBarSettingsActivity& editor) {
#if CROSSINK_APP_CAP_TOUCH
    if (mappedInputManager.hasTouchHardware()) {
      freeink::ui::Interaction hit;
      const int x = renderer.getScreenWidth() / 2;
      for (int y = 0; y < renderer.getScreenHeight(); y += 4) {
        if (!editor.app.hitPublished(x, y, StatusBarSettingsActivity::ACTION_ROW, hit) ||
            hit.value != editor.selectedIndex)
          continue;
        const int tapY = hit.rect.y + hit.rect.height / 2;
        mappedInputManager.simulatorInjectTouchDown(x, tapY);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectTouchRelease(x, tapY);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        return true;
      }
      return false;
    }
#endif
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
    editor.loop();
    mappedInputManager.simulatorClearInputFrame();
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Confirm);
    editor.loop();
    mappedInputManager.simulatorClearInputFrame();
    return true;
  }
  static bool open(StatusBarSettingsActivity& editor) { return press(editor) && editor.optionPopup.isActive(); }
  // Toggle rows flip in place without opening a popup.
  static bool flip(StatusBarSettingsActivity& editor) { return press(editor) && !editor.optionPopup.isActive(); }
  static bool choose(StatusBarSettingsActivity& editor, int index, RenderLock& lock, int steps = -1) {
    editor.render(std::move(lock));
#if CROSSINK_APP_CAP_TOUCH
    if (mappedInputManager.hasTouchHardware()) {
      const auto hit = editor.optionPopup.simulatorOptionRect(index);
      if (hit.width <= 0 || hit.height <= 0) return false;
      mappedInputManager.simulatorInjectTouchDown(hit.x + hit.width / 2, hit.y + hit.height / 2);
      editor.loop();
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectTouchRelease(hit.x + hit.width / 2, hit.y + hit.height / 2);
      editor.loop();
      mappedInputManager.simulatorClearInputFrame();
      return !editor.optionPopup.isActive();
    }
#endif
    // Start from the current option, and move through the real menu mapping.
    for (int i = 0; i < (steps < 0 ? index : steps); ++i) {
      mappedInputManager.simulatorInjectRelease(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      editor.loop();
      mappedInputManager.simulatorClearInputFrame();
    }
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
    editor.loop();
    mappedInputManager.simulatorClearInputFrame();
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Confirm);
    editor.loop();
    mappedInputManager.simulatorClearInputFrame();
    return !editor.optionPopup.isActive();
  }
  static bool listFocus(RenderLock& lock, const Capture& capture, const bool variableNotes) {
    for (const auto orientation :
         {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      mappedInputManager.setMenuMode(true);
      for (const auto theme : {CrossPointSettings::CLASSIC, CrossPointSettings::LYRA, CrossPointSettings::DASHBOARD}) {
        SETTINGS.uiTheme = theme;
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
        UITheme::getInstance().reload();
        auto config = ReaderStatusBarConfig{};
        config.slots[0] = ReaderStatusBarItem::TitleChapter;
        SETTINGS.setReaderStatusBar(ReaderStatusBarPosition::Bottom, config);
        StatusBarSettingsActivity editor(renderer, mappedInputManager, true);
        editor.onEnter();
        editor.selectedIndex = 1;
        editor.handleSelection();
        editor.handleSelection();  // Bottom Status Bar, first slot choice list.
        if (!editor.optionPopup.isActive()) return false;
        const int count = halClock.isAvailable() ? 14 : 12;
        if (variableNotes) {
          std::vector<OptionPopup::Note> notes(count);
          const int index = halClock.isAvailable() ? 9 : 7;
          notes[index] = OptionPopup::Note("Info:", "A longer option note uses part of the visible list.");
          notes[count - 1] = OptionPopup::Note("Info:", "A longer option note uses part of the visible list.");
          editor.optionPopup.setOptionNotes(std::move(notes));
        }
        const auto focused = [&] {
          renderer.clearScreen();
          editor.render(std::move(lock));
          const int index = editor.optionPopup.simulatorSelectedIndex();
          const Rect rect = editor.optionPopup.simulatorOptionRect(index);
          int ink = 0;
          if (rect.width > 15 && rect.height > 6) {
            for (int x = rect.x + 7; x < rect.x + 15; ++x)
              for (int y = rect.y + 3; y < rect.y + rect.height - 3; ++y) ink += renderer.isPixelBlack(x, y);
          }
          if (ink == 0) {
            LOG_ERR("SMOKE", "Missing option highlight: theme=%u orientation=%u index=%d label=%s rect=%dx%d", theme,
                    orientation, index, editor.optionPopup.simulatorOptionLabel(index), rect.width, rect.height);
            capture("status-bar-list-focus-failure");
            return false;
          }
          return true;
        };
        if (!focused()) return false;
        for (const auto direction : {MappedInputManager::Button::Up, MappedInputManager::Button::Down}) {
          for (int step = 0; step < count + 2; ++step) {
            const int before = editor.optionPopup.simulatorSelectedIndex();
            mappedInputManager.simulatorInjectRelease(mappedInputManager.menuButton(direction));
            editor.loop();
            mappedInputManager.simulatorClearInputFrame();
            const int expected = (before + (direction == MappedInputManager::Button::Up ? count - 1 : 1)) % count;
            if (editor.optionPopup.simulatorSelectedIndex() != expected || !focused()) return false;
          }
        }
        editor.onExit();
      }
    }
    return true;
  }
  static bool chapterPercentage(RenderLock& lock, const Capture& capture) {
    const auto framebufferHash = [] {
      uint64_t hash = 14695981039346656037ull;
      const auto* pixels = renderer.getFrameBuffer();
      for (size_t i = 0; i < renderer.getBufferSize(); ++i) hash = (hash ^ pixels[i]) * 1099511628211ull;
      return hash;
    };
    const int chapterIndex = halClock.isAvailable() ? 8 : 6;
    const int sessionWpmIndex = chapterIndex + 3;
    const int bookWpmIndex = sessionWpmIndex + 1;
    const int emptyIndex = bookWpmIndex + 1;
    for (const auto position : {ReaderStatusBarPosition::Top, ReaderStatusBarPosition::Bottom}) {
      auto config = ReaderStatusBarConfig{};
      config.slots[0] = ReaderStatusBarItem::BookProgressPercentage;
      SETTINGS.setReaderStatusBar(position, config);
      StatusBarSettingsActivity editor(renderer, mappedInputManager, true);
      editor.onEnter();
      editor.selectedIndex = position == ReaderStatusBarPosition::Top ? 0 : 1;
      editor.handleSelection();
      editor.render(std::move(lock));
      if (!open(editor)) return false;
      editor.render(std::move(lock));
      const auto stem =
          position == ReaderStatusBarPosition::Top ? "chapter-percentage-top" : "chapter-percentage-bottom";
      capture(std::string(stem) + "-picker");
      if (std::strcmp(editor.optionPopup.simulatorOptionLabel(chapterIndex), tr(STR_CHAPTER_PROGRESS_PERCENTAGE)))
        return false;
      if (!choose(editor, mappedInputManager.hasTouchHardware() ? chapterIndex : 1, lock)) return false;
      editor.render(std::move(lock));
      editor.render(std::move(lock));
      capture(stem);
      if (SETTINGS.readerStatusBar(position).slots[0] != ReaderStatusBarItem::ChapterProgressPercentage) return false;
      if (!open(editor) || !choose(editor, mappedInputManager.hasTouchHardware() ? emptyIndex : 5, lock)) return false;
      if (SETTINGS.readerStatusBar(position).slots[0] != ReaderStatusBarItem::Empty) return false;
      editor.render(std::move(lock));
      editor.render(std::move(lock));
      if (!open(editor) ||
          !choose(editor, mappedInputManager.hasTouchHardware() ? chapterIndex : chapterIndex + 1, lock))
        return false;
      if (!open(editor) ||
          std::strcmp(editor.optionPopup.simulatorOptionLabel(sessionWpmIndex), tr(STR_STATUS_BAR_SESSION_WPM)) ||
          !choose(editor, mappedInputManager.hasTouchHardware() ? sessionWpmIndex : 3, lock))
        return false;
      editor.render(std::move(lock));
      capture(std::string(stem) + "-session-wpm");
      editor.onExit();
      if (!SETTINGS.loadFromFile() || SETTINGS.readerStatusBar(position).slots[0] != ReaderStatusBarItem::SessionWpm)
        return false;
      // A tracked session starts with a placeholder and then draws the numeric pace.
      // Readers without a session must still leave the item blank.
      ReaderStatusBarContent pace;
      auto titleReference = SETTINGS.readerStatusBar(position);
      titleReference.slots[0] = ReaderStatusBarItem::TitleBook;
      const auto drawPace = [&](const ReaderStatusBarConfig* overrideConfig = nullptr) {
        renderer.clearScreen();
        GUI.drawReaderStatusBar(renderer, position, pace, overrideConfig);
        return framebufferHash();
      };
      const auto noSessionHash = drawPace();
      if (noSessionHash != drawPace(&titleReference)) return false;
      pace.sessionWpm = 0;
      const auto pendingHash = drawPace();
      pace.bookTitle = tr(STR_STATUS_BAR_WPM_PENDING);
      if (pendingHash == noSessionHash || pendingHash != drawPace(&titleReference)) return false;
      pace.sessionWpm = 245;
      const auto numericHash = drawPace();
      char numericPace[24];
      snprintf(numericPace, sizeof(numericPace), tr(STR_STATUS_BAR_WPM_FORMAT), 245UL);
      pace.bookTitle = numericPace;
      if (numericHash == pendingHash || numericHash != drawPace(&titleReference)) return false;
      editor.onEnter();
      editor.selectedIndex = position == ReaderStatusBarPosition::Top ? 0 : 1;
      editor.handleSelection();
      editor.render(std::move(lock));
      if (!open(editor) ||
          std::strcmp(editor.optionPopup.simulatorOptionLabel(bookWpmIndex), tr(STR_STATUS_BAR_BOOK_WPM)) ||
          !choose(editor, mappedInputManager.hasTouchHardware() ? bookWpmIndex : 1, lock))
        return false;
      editor.render(std::move(lock));
      capture(std::string(stem) + "-book-wpm");
      editor.onExit();
      if (!SETTINGS.loadFromFile() || SETTINGS.readerStatusBar(position).slots[0] != ReaderStatusBarItem::BookWpm)
        return false;
      // Book WPM must read its own value even when session WPM is available.
      pace.bookTitle = nullptr;
      if (drawPace() != drawPace(&titleReference)) return false;
      pace.bookWpm = 0;
      pace.bookTitle = tr(STR_STATUS_BAR_WPM_PENDING);
      if (drawPace() != drawPace(&titleReference)) return false;
      pace.bookWpm = 220;
      snprintf(numericPace, sizeof(numericPace), tr(STR_STATUS_BAR_WPM_FORMAT), 220UL);
      pace.bookTitle = numericPace;
      if (drawPace() != drawPace(&titleReference)) return false;
      // Compare actual glyph pixels against the existing book-percentage formatter.
      // Different book/chapter values catch accidentally rendering the book value.
      config = SETTINGS.readerStatusBar(position);
      config.slots[0] = ReaderStatusBarItem::ChapterProgressPercentage;
      ReaderStatusBarContent content;
      content.bookProgress = 75.12f;
      content.chapterProgress = 35.25f;
      for (uint8_t format = 0; format < 3; ++format) {
        config.percentageFormat = format;
        SETTINGS.setReaderStatusBar(position, config);
        renderer.clearScreen();
        GUI.drawReaderStatusBar(renderer, position, content);
        capture(std::string(stem) + "-format-" + std::to_string(format));
        const auto chapterHash = framebufferHash();
        auto reference = config;
        reference.slots[0] = ReaderStatusBarItem::BookProgressPercentage;
        content.bookProgress = content.chapterProgress;
        renderer.clearScreen();
        GUI.drawReaderStatusBar(renderer, position, content, &reference);
        if (chapterHash != framebufferHash()) return false;
        content.bookProgress = 75.12f;
      }
      content.chapterProgress = -1;
      content.chapterPage = 1;
      content.chapterPageCount = 4;
      renderer.clearScreen();
      GUI.drawReaderStatusBar(renderer, position, content);
      const auto fallbackHash = framebufferHash();
      content.chapterProgress = 25;
      renderer.clearScreen();
      GUI.drawReaderStatusBar(renderer, position, content);
      if (fallbackHash != framebufferHash()) return false;
    }
    return true;
  }
  // Rows after the seven slots and five option rows: Center Status Bar, then Separator.
  static bool centeredBar(RenderLock& lock, const Capture& capture) {
    constexpr int centerRow = 12;
    constexpr int separatorRow = 13;
    const auto original = SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom);
    auto config = ReaderStatusBarConfig{};
    config.slots = {ReaderStatusBarItem::TimeLeftChapter,
                    ReaderStatusBarItem::Empty,
                    ReaderStatusBarItem::Empty,
                    ReaderStatusBarItem::TitleChapter,
                    ReaderStatusBarItem::ChapterPageCount,
                    ReaderStatusBarItem::BookProgressPercentage,
                    ReaderStatusBarItem::Empty};
    SETTINGS.setReaderStatusBar(ReaderStatusBarPosition::Bottom, config);
    StatusBarSettingsActivity editor(renderer, mappedInputManager, true);
    editor.onEnter();
    editor.selectedIndex = 1;
    editor.handleSelection();
    if (editor.visibleItemCount != separatorRow + 1) return false;
    editor.selectedIndex = separatorRow;
    editor.render(std::move(lock));
    capture("aligned-settings-off");
    if (!open(editor) || std::strcmp(editor.optionPopup.simulatorOptionLabel(4), tr(STR_OFF)) != 0) return false;
    // The physical picker wraps from Off through Bullet and Dash to Pipe.
    if (!choose(editor, 2, lock, 3)) return false;
    if (SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom).alignedSeparator != ReaderStatusBarSeparator::Pipe)
      return false;
    editor.selectedIndex = centerRow;
    editor.render(std::move(lock));
    editor.render(std::move(lock));
    capture("centered-settings-off");
    if (!flip(editor) || !SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom).centered) return false;
    if (editor.visibleItemCount != separatorRow + 1) return false;
    editor.selectedIndex = separatorRow;
    editor.render(std::move(lock));
    editor.render(std::move(lock));
    capture("centered-settings-on");
    if (!open(editor)) return false;
    editor.render(std::move(lock));
    capture("centered-separator-picker");
    if (std::strcmp(editor.optionPopup.simulatorOptionLabel(1), "\xE2\x80\x93") != 0) return false;
    if (std::strcmp(editor.optionPopup.simulatorOptionLabel(3), "\xC2\xB7") != 0) return false;
    if (!choose(editor, 3, lock)) return false;
    editor.render(std::move(lock));
    editor.render(std::move(lock));
    capture("centered-settings-middle-dot");
    editor.onExit();
    if (!SETTINGS.loadFromFile()) return false;
    const auto saved = SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom);
    SETTINGS.setReaderStatusBar(ReaderStatusBarPosition::Bottom, original);
    SETTINGS.saveToFile();
    return saved.centered && saved.separator == ReaderStatusBarSeparator::MiddleDot &&
           saved.alignedSeparator == ReaderStatusBarSeparator::Pipe;
  }
  static bool settings(RenderLock& lock, const Capture& capture) {
    SETTINGS.legacyXtcTopUsesBottom = 1;
    const auto top = SETTINGS.topReaderStatusBar.slots;
    const auto bottom = SETTINGS.bottomReaderStatusBar.slots;
    const auto language = I18N.getLanguage();
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                   GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      for (int bar = 0; bar < 2; ++bar) {
        StatusBarSettingsActivity editor(renderer, mappedInputManager, true);
        editor.onEnter();
        editor.selectedIndex = bar;
        editor.handleSelection();
        editor.render(std::move(lock));
        // Reach the final Hide row through actual button navigation, including
        // the variable-height list's scrolling and section boundaries.
        for (int i = 0; i < 11; ++i) {
          mappedInputManager.simulatorInjectRelease(mappedInputManager.menuButton(MappedInputManager::Button::Down));
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
          editor.render(std::move(lock));
        }
        if (editor.selectedIndex != 11 || !editor.simulatorSelectedRowVisible) return false;
        for (int repeat = 0; repeat < 4; ++repeat) {
          const auto position = bar ? ReaderStatusBarPosition::Bottom : ReaderStatusBarPosition::Top;
          const bool before = SETTINGS.readerStatusBar(position).hidden;
          if (!flip(editor)) return false;
          if (SETTINGS.readerStatusBar(position).hidden == before || SETTINGS.topReaderStatusBar.slots != top ||
              SETTINGS.bottomReaderStatusBar.slots != bottom || SETTINGS.legacyXtcTopUsesBottom != 1)
            return false;
          editor.render(std::move(lock));
          if (!editor.simulatorSelectedRowVisible) return false;
          if (repeat == 0)
            capture("hide-row-lang-" + std::to_string(static_cast<int>(language)) + "-o-" +
                    std::to_string(orientation) + "-bar-" + std::to_string(bar));
        }
        editor.onExit();
      }
    }

    for (uint8_t size = 0; size < 3; ++size) {
      SETTINGS.displayStatusBarTextSize = 0;
      const auto readerSize = SETTINGS.statusBarTextSize;
      StatusBarSettingsActivity editor(renderer, mappedInputManager, false, false, true);
      editor.onEnter();
      editor.render(std::move(lock));
      for (int i = 0; i < 4; ++i) {
        mappedInputManager.simulatorInjectRelease(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        editor.render(std::move(lock));
      }
      if (editor.selectedIndex != 4 || !editor.simulatorSelectedRowVisible) return false;
      if (!open(editor)) return false;
      if (!choose(editor, size, lock) || SETTINGS.displayStatusBarTextSize != size ||
          SETTINGS.statusBarTextSize != readerSize)
        return false;
      editor.render(std::move(lock));
      editor.render(std::move(lock));
      capture("global-size-editor-" + std::to_string(size));
      editor.onExit();
    }
    // Battery styles are per bar: changing one must leave the others untouched.
    const auto displayBattery = SETTINGS.displayStatusBar.batteryStyle;
    const auto readerTopBattery = SETTINGS.topReaderStatusBar.batteryStyle;
    const auto readerBottomBattery = SETTINGS.bottomReaderStatusBar.batteryStyle;
    for (int style = 2; style >= 0; --style) {
      SETTINGS.displayStatusBar.batteryStyle = ReaderStatusBarBatteryStyle::IconAndPercent;
      StatusBarSettingsActivity editor(renderer, mappedInputManager, false, false, true);
      editor.onEnter();
      editor.selectedIndex = 3;
      editor.render(std::move(lock));
      if (!open(editor) || !choose(editor, style, lock) ||
          SETTINGS.displayStatusBar.batteryStyle != static_cast<ReaderStatusBarBatteryStyle>(style) ||
          SETTINGS.topReaderStatusBar.batteryStyle != readerTopBattery ||
          SETTINGS.bottomReaderStatusBar.batteryStyle != readerBottomBattery)
        return false;
      editor.render(std::move(lock));
      editor.render(std::move(lock));
      capture("global-battery-editor-" + std::to_string(style));
      editor.onExit();
    }
    for (int style = 2; style >= 0; --style) {
      SETTINGS.bottomReaderStatusBar.batteryStyle = ReaderStatusBarBatteryStyle::IconAndPercent;
      StatusBarSettingsActivity editor(renderer, mappedInputManager, true);
      editor.onEnter();
      editor.selectedIndex = 1;
      editor.handleSelection();
      editor.selectedIndex = 7;
      editor.render(std::move(lock));
      if (!open(editor) || !choose(editor, style, lock) ||
          SETTINGS.bottomReaderStatusBar.batteryStyle != static_cast<ReaderStatusBarBatteryStyle>(style) ||
          SETTINGS.topReaderStatusBar.batteryStyle != readerTopBattery)
        return false;
      editor.render(std::move(lock));
      editor.render(std::move(lock));
      capture("bottom-battery-editor-" + std::to_string(style));
      editor.onExit();
    }
    SETTINGS.displayStatusBar.batteryStyle = displayBattery;
    SETTINGS.bottomReaderStatusBar.batteryStyle = readerBottomBattery;
    return true;
  }
  static bool tapRouting() {
#if CROSSINK_APP_CAP_TOUCH
    if (!mappedInputManager.hasTouchHardware()) return true;
    SETTINGS.disableReaderTouchscreen = 0;
    SETTINGS.disablePageTurnGestures = 0;
    SETTINGS.pageTurnGesture = CrossPointSettings::TAP_ONLY;
    SETTINGS.previousPageGesture = CrossPointSettings::TAP_ONLY;
    SETTINGS.topReaderStatusBar.hidden = false;
    SETTINGS.bottomReaderStatusBar.hidden = false;
    SETTINGS.topReaderStatusBar.slots.fill(ReaderStatusBarItem::Battery);
    SETTINGS.bottomReaderStatusBar.slots.fill(ReaderStatusBarItem::Battery);
    mappedInputManager.setReaderMode(true);
    for (int orientation = 0; orientation < 4; ++orientation) {
      renderer.setOrientation(static_cast<GfxRenderer::Orientation>(orientation));
      // A known page count isolates input routing from TXT pagination and SD caches.
      TxtReaderActivity reader(renderer, mappedInputManager,
                               std::make_unique<Txt>("/books/tap-routing.txt", "/.crosspoint"), 1);
      reader.totalPages = 20;
      reader.initialized = true;
      reader.pageOffsets.resize(reader.totalPages);
      int top, right, bottom, left;
      renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
      const int topY = UITheme::getTopStatusBarY(renderer);
      const int bottomY = renderer.getScreenHeight() - bottom - 1;
      // Include near misses beyond the old 32 px targets, both bezel margins,
      // and the first page-turn pixel just outside each expanded target.
      const int topEnd = topY + std::max(64, UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Top, renderer));
      const int bottomStart = renderer.getScreenHeight() - bottom - std::max(64, UITheme::getStatusBarHeight(renderer));
      for (const bool hideOnTap : {false, true}) {
        SETTINGS.tapToHideStatusBar = hideOnTap;
        for (const int y : {0, topY, topY + 48, topEnd - 1, topEnd, renderer.getScreenHeight() / 2, bottomStart - 1,
                            bottomStart, bottomY - 48, bottomY, renderer.getScreenHeight() - 1}) {
          const bool toggleBars = hideOnTap && (y < topEnd || y >= bottomStart);
          for (const bool previous : {false, true}) {
            reader.currentPage = 5;
            reader.statusBarVisible = true;
            const int x = renderer.getScreenWidth() * (previous ? 1 : 5) / 6;
            // Tapping again must also restore bars hidden by the first tap.
            for (int tap = 0; tap < 2; ++tap) {
              mappedInputManager.simulatorInjectTouchDown(x, y);
              mappedInputManager.simulatorInjectTouchRelease(x, y);
              reader.loop();
              mappedInputManager.simulatorClearInputFrame();
              const int expectedPage = toggleBars ? 5 : 5 + (tap + 1) * (previous ? -1 : 1);
              if (reader.currentPage != expectedPage || reader.statusBarVisible != (!toggleBars || tap == 1))
                return false;
            }
          }
        }
      }
    }
    mappedInputManager.setReaderMode(false);
    LOG_INF("SMOKE", "Reader status-bar tap setting and page routing passed in all orientations");
#endif
    return true;
  }
  static bool txt(RenderLock& lock, const Capture& capture) {
    const char* path = "/books/status-feature.txt";
    auto file = Storage.open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) return false;
    for (int i = 0; i < 1200; ++i) {
      const auto line =
          "Paragraph " + std::to_string(i) + " preserves the reading position through status bar edits.\n";
      if (file.write(reinterpret_cast<const uint8_t*>(line.data()), line.size()) != line.size()) return false;
    }
    file.close();
    auto book = std::make_unique<Txt>(path, "/.crosspoint");
    if (!book->load()) return false;
    book->setupCacheDir();
    TxtReaderActivity reader(renderer, mappedInputManager, std::move(book), 1);
    SETTINGS.topReaderStatusBar.hidden = false;
    SETTINGS.bottomReaderStatusBar.hidden = false;
    reader.render(std::move(lock));
    reader.currentPage = std::min(4, reader.totalPages - 1);
    const auto originalOffset = reader.pageOffsets[reader.currentPage];
    for (const unsigned mask : {0, 1, 3, 2, 0, 3, 0}) {
      const auto offset = originalOffset;
      SETTINGS.topReaderStatusBar.hidden = mask & 1;
      SETTINGS.bottomReaderStatusBar.hidden = mask & 2;
      reader.render(std::move(lock));
      const auto next = reader.currentPage + 1;
      if (reader.pageOffsets[reader.currentPage] > offset ||
          (next < reader.totalPages && reader.pageOffsets[next] <= offset))
        return false;
      if ((mask & 1) && reader.cachedTopStatusBarHeight != 0) return false;
      if ((mask & 2) && reader.cachedFooterReservedHeight != SETTINGS.screenMarginVertical) return false;
      capture("txt-hidden-" + std::to_string(mask));
    }
    if (!reader.saveProgress(reader.currentPage)) return false;
    auto reopened = std::make_unique<Txt>(path, "/.crosspoint");
    if (!reopened->load()) return false;
    TxtReaderActivity second(renderer, mappedInputManager, std::move(reopened), 1);
    second.render(std::move(lock));
    if (second.currentPage != reader.currentPage || second.pageOffsets != reader.pageOffsets) return false;

    // A page turn starts a new anchor; changing bars while the book is closed
    // restores the saved content offset rather than a now-obsolete page number.
    second.currentPage = std::min(second.currentPage + 2, second.totalPages - 1);
    second.render(std::move(lock));
    const auto turnedOffset = second.pageOffsets[second.currentPage];
    if (!second.saveProgress(second.currentPage)) return false;
    SETTINGS.topReaderStatusBar.hidden = true;
    SETTINGS.bottomReaderStatusBar.hidden = true;
    auto closedBook = std::make_unique<Txt>(path, "/.crosspoint");
    if (!closedBook->load()) return false;
    TxtReaderActivity third(renderer, mappedInputManager, std::move(closedBook), 1);
    third.render(std::move(lock));
    const auto contains = [](const TxtReaderActivity& activity, size_t offset) {
      return activity.pageOffsets[activity.currentPage] <= offset &&
             (activity.currentPage + 1 == activity.totalPages ||
              activity.pageOffsets[activity.currentPage + 1] > offset);
    };
    if (!contains(third, turnedOffset)) return false;
    SETTINGS.topReaderStatusBar.hidden = false;
    SETTINGS.bottomReaderStatusBar.hidden = false;
    second.render(std::move(lock));
    if (!contains(second, turnedOffset)) return false;

    // Preserve legacy page-only progress and tolerate an invalid modern offset.
    const auto progressPath = third.txt->getCachePath() + "/progress.bin";
    for (const size_t bytes : {2, 4, 6}) {
      const uint8_t record[6] = {2, 0, 255, 255, 255, 255};
      auto progress = Storage.open(progressPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
      if (!progress || progress.write(record, bytes) != bytes) return false;
      progress.close();
      third.loadProgress();
      if (third.currentPage != 2) return false;
    }
    const uint8_t invalidZero[6] = {2, 0, 0, 0, 0, 0};
    auto zeroProgress = Storage.open(progressPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!zeroProgress || zeroProgress.write(invalidZero, sizeof(invalidZero)) != sizeof(invalidZero)) return false;
    zeroProgress.close();
    third.loadProgress();
    if (third.currentPage != 2) return false;
    // Exiting during a font rebuild must not publish a made-up byte offset.
    const int pendingPage = third.currentPage;
    third.pageOffsets.clear();
    if (!third.saveProgress(pendingPage)) return false;
    auto progress = Storage.open(progressPath.c_str(), O_RDONLY);
    uint8_t pendingRecord[6]{};
    if (!progress || progress.size() != sizeof(pendingRecord) ||
        progress.read(pendingRecord, sizeof(pendingRecord)) != sizeof(pendingRecord))
      return false;
    progress.close();
    if (pendingRecord[0] != pendingPage || pendingRecord[1] != 0 || pendingRecord[2] != 255 ||
        pendingRecord[3] != 255 || pendingRecord[4] != 255 || pendingRecord[5] != 255)
      return false;
    return true;
  }
  static bool xtc(RenderLock& lock, const Capture& capture) {
    // A real fixed-layout bitmap with black baked-in strips and a central line.
    const uint16_t width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
    const uint32_t bytes = ((width + 7) / 8) * height;
    xtc::XtcHeader header{};
    header.magic = xtc::XTC_MAGIC;
    header.versionMajor = 1;
    header.pageCount = 1;
    header.pageTableOffset = sizeof(header);
    header.dataOffset = sizeof(header) + sizeof(xtc::PageTableEntry);
    const xtc::PageTableEntry entry{header.dataOffset, static_cast<uint32_t>(sizeof(xtc::XtgPageHeader)) + bytes, width,
                                    height};
    const xtc::XtgPageHeader page{xtc::XTG_MAGIC, width, height, 0, 0, bytes, 0};
    auto file = Storage.open("/books/status-feature.xtc", O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) return false;
    file.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header));
    file.write(reinterpret_cast<const uint8_t*>(&entry), sizeof(entry));
    file.write(reinterpret_cast<const uint8_t*>(&page), sizeof(page));
    std::vector<uint8_t> pixels(bytes, 0xff);
    const size_t stride = (width + 7) / 8;
    for (int y = 0; y < height; ++y) {
      if (y < 18 || y >= height - 18 || y == height / 2) std::fill_n(pixels.data() + y * stride, stride, 0);
    }
    if (file.write(pixels.data(), pixels.size()) != pixels.size()) return false;
    file.close();
    auto book = std::make_unique<Xtc>("/books/status-feature.xtc", "/.crosspoint");
    if (!book->load()) return false;
    XtcReaderActivity reader(renderer, mappedInputManager, std::move(book), 1);
    SETTINGS.xtcStatusBarMode = CrossPointSettings::XTC_STATUS_BAR_BOTH;
    SETTINGS.legacyXtcTopUsesBottom = 1;
    for (const unsigned mask : {0, 1, 3, 2, 0}) {
      SETTINGS.topReaderStatusBar.hidden = mask & 1;
      SETTINGS.bottomReaderStatusBar.hidden = mask & 2;
      reader.renderPage(0);
      if (reader.currentPage != 0 || !renderer.isPixelBlack(width / 2, height / 2)) return false;
      int marginTop, marginRight, marginBottom, marginLeft;
      renderer.getOrientedViewableTRBL(&marginTop, &marginRight, &marginBottom, &marginLeft);
      // Sample the visible strips, beyond the existing physical panel gutter.
      if (mask == 3 && (renderer.isPixelBlack(width / 2, marginTop + 1) ||
                        renderer.isPixelBlack(width / 2, height - marginBottom - 1)))
        return false;
      capture("xtc-legacy-hidden-" + std::to_string(mask));
    }
    return true;
  }
};

struct DictionaryPagingSmokeTest {
  static bool run(RenderLock& lock, const StatusBarFeatureSmokeTest::Capture& capture) {
    using B = MappedInputManager::Button;
    using C = CrossPointSettings;
    std::string definition;
    for (int i = 0; i < 60; ++i) definition += "Dictionary power button paging keeps this definition readable.\n";
    if (!Storage.writeFile("/.crosspoint/paging-dictionary.dict", definition.c_str()) ||
        !Storage.writeFile("/.crosspoint/paging-dictionary.ifo",
                           "StarDict's dict ifo file\nbookname=Paging\nsametypesequence=m\n"))
      return false;
    DictLocation location;
    location.folderPath = "/.crosspoint/paging-dictionary";
    location.size = static_cast<uint32_t>(definition.size());
    location.found = true;
    const bool compressed = getenv("CROSSINK_SIMULATOR_SMOKE_DICTZIP") != nullptr;
    if (compressed) {
      location.folderPath = "/.dictionaries/Dictzip/dict";
      DictionaryRegistry registry;
      if (!registry.discover() || registry.indexOf(location.folderPath) < 0) return false;
    }
    SETTINGS.sideButtonUpShort = C::PREVIOUS_PAGE;
    SETTINGS.sideButtonDownShort = C::QUICK_LOCK;
    mappedInputManager.setReaderMode(false);
    bool valid = true;
    for (const bool modal : {false, true}) {
      auto dictionary =
          std::make_unique<DictionaryDefinitionActivity>(renderer, mappedInputManager, "Paging", location, true);
      if (modal) {
        dictionary->backgroundContext_ = &valid;
        dictionary->backgroundRender_ = [](void*) { renderer.clearScreen(); };
      }
      if (dictionary->wantsNativeGrayFrame() == modal) {
        LOG_ERR("SMOKE", "Dictionary definition selected the wrong refresh path (modal=%d)", modal);
        return false;
      }
      dictionary->wrapText();
      if (dictionary->definitionReadFailed_ || dictionary->totalPages < 3) return false;
      const std::string sourcePath = dictionary->definitionSource_.path();
      if (compressed && (sourcePath == location.folderPath + ".dict" || !Storage.exists(sourcePath.c_str())))
        return false;
      const auto checkPage = [&](const int expected) {
        if (dictionary->currentPage == expected && !dictionary->isWordSelectMode) return true;
        LOG_ERR("SMOKE", "Dictionary page expected=%d actual=%d word-select=%d", expected, dictionary->currentPage,
                dictionary->isWordSelectMode);
        return false;
      };
      const auto releasePower = [&] {
        mappedInputManager.simulatorInjectRelease(B::Power);
        // Model the non-reader Power-to-Confirm fallback as well as the page edge.
        mappedInputManager.injectRelease(B::Confirm);
        dictionary->loop();
        mappedInputManager.clearInjectedReleases();
        mappedInputManager.simulatorClearInputFrame();
      };
      SETTINGS.shortPwrBtn = C::PAGE_TURN;
      SETTINGS.longPwrBtn = C::SLEEP;
      dictionary->render(std::move(lock));
#if CROSSINK_APP_CAP_TOUCH
      if (mappedInputManager.hasTouchHardware() && modal) {
        const Rect header = dictionary->definitionHeaderRect();
        const Rect close = dictionary->closeButtonRect();
        const int inset = UITheme::getInstance().getMetrics().optionPopupInnerPadding;
        const auto& icon = uiLucideIcon(icon_close_32, std::min(close.width, close.height));
        if (close.x + close.width != dictionary->modalX_ + dictionary->modalWidth_ - inset ||
            close.y < dictionary->modalY_ + inset || close.y + close.height > header.y + header.height ||
            close.width != device_ui::pixels(48) || icon.w != device_ui::pixels(32) ||
            !renderer.isPixelBlack(close.x + close.width / 2, close.y + close.height / 2)) {
          LOG_ERR("SMOKE", "Dictionary close control is not padded and scaled: x=%d y=%d size=%d icon=%d", close.x,
                  close.y, close.width, icon.w);
          return false;
        }
      }
#endif
      capture(modal ? "dictionary-modal-page-1" : "dictionary-page-1");
      releasePower();
      if (!checkPage(1)) return false;
      dictionary->render(std::move(lock));
      capture(modal ? "dictionary-modal-page-2" : "dictionary-page-2");
      releasePower();
      if (!checkPage(2)) return false;
      SETTINGS.shortPwrBtn = C::PREVIOUS_PAGE;
      releasePower();
      if (!checkPage(1)) return false;
      releasePower();
      if (!checkPage(0)) return false;
      releasePower();
      if (!checkPage(0)) return false;
      SETTINGS.shortPwrBtn = C::PAGE_TURN;
      dictionary->currentPage = dictionary->totalPages - 1;
      dictionary->loadPage(dictionary->currentPage);
      releasePower();
      if (!checkPage(dictionary->totalPages - 1)) return false;
      // A long release must use the long assignment, not the short one.
      SETTINGS.longPwrBtn = C::PREVIOUS_PAGE;
      mappedInputManager.simulatorInjectPress(B::Power);
      delay(SETTINGS.getPowerButtonLongPressDuration() + 1);
      dictionary->loop();
      if (!checkPage(dictionary->totalPages - 1)) return false;
      releasePower();
      if (!checkPage(dictionary->totalPages - 2)) return false;
      // Existing side navigation and word-selection Confirm remain available.
      mappedInputManager.simulatorInjectRelease(B::PageBack);
      dictionary->loop();
      mappedInputManager.simulatorClearInputFrame();
      if (!checkPage(dictionary->totalPages - 3)) return false;
      mappedInputManager.simulatorInjectRelease(B::Confirm);
      dictionary->loop();
      mappedInputManager.simulatorClearInputFrame();
      valid &= dictionary->isWordSelectMode;
      if (compressed) {
        valid &= dictionary->definitionSource_.path() == sourcePath;
        dictionary.reset();
        valid &= !Storage.exists(sourcePath.c_str());
      }
    }
    return valid;
  }
};

struct ScreenCalibrationSmokeTest {
  static bool coverFixture(const std::string& path, const int width, const int height,
                           const bool pixelPattern = false) {
    const int stride = ((width + 31) / 32) * 4;
    BmpHeader header{};
    header.fileHeader.bfType = 0x4d42;
    header.fileHeader.bfSize = sizeof(header) + stride * height;
    header.fileHeader.bfOffBits = sizeof(header);
    header.infoHeader.biSize = 40;
    header.infoHeader.biWidth = width;
    header.infoHeader.biHeight = height;
    header.infoHeader.biPlanes = 1;
    header.infoHeader.biBitCount = 1;
    header.infoHeader.biSizeImage = stride * height;
    header.infoHeader.biClrUsed = 2;
    header.colors[1] = {255, 255, 255, 0};
    auto file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) return false;
    bool ok = file.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header)) == sizeof(header);
    std::vector<uint8_t> row(stride, 0xff);
    std::fill_n(row.begin(), stride / 2, 0);
    for (int y = 0; y < height; ++y) {
      if (pixelPattern) {
        std::fill(row.begin(), row.end(), 0xff);
        for (int x = 0; x < width; ++x) {
          if (((x / 2 + (height - 1 - y) / 2) % 2) == 0) row[x / 8] &= ~(0x80 >> (x % 8));
        }
      }
      ok &= file.write(row.data(), row.size()) == row.size();
    }
    file.close();
    return ok;
  }
  static bool themeCoverFixture(const Epub& epub, const int width, const int height, const bool pixelPattern = false) {
    return coverFixture(epub.getAdaptiveThumbBmpPath(width, height), width, height, pixelPattern);
  }
  static bool coverPixels(const Rect& rect) {
    // Check every interior pixel: scaling an already dithered thumbnail merges
    // dots and must fail even when the artwork remains inside the safe area.
    if (rect.width <= 20 || rect.height <= 20) return false;
    for (int y = 10; y < rect.height - 10; ++y) {
      for (int x = 10; x < rect.width - 10; ++x) {
        const bool black = ((x / 2 + y / 2) % 2) == 0;
        if (renderer.isPixelBlack(rect.x + x, rect.y + y) != black) {
          LOG_ERR("SMOKE", "Theme thumbnail was rescaled at %d,%d (%dx%d)", x, y, rect.width, rect.height);
          return false;
        }
      }
    }
    return true;
  }
  static bool legacyIconPixels() {
    // Three columns stored right to left, with two bytes per nine-pixel column.
    constexpr uint8_t icon[] = {0x7f, 0x7f, 0xf7, 0xff, 0xfe, 0xff};
    for (int rotation = 0; rotation < 4; ++rotation) {
      renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
      for (bool black : {true, false}) {
        renderer.clearScreen(black ? 0xff : 0);
        if (black) {
          renderer.drawIcon(icon, 13, 17, 3, 9);
        } else {
          renderer.drawIconInverted(icon, 13, 17, 3, 9);
        }
        for (int y = -1; y <= 9; ++y) {
          for (int x = -1; x <= 3; ++x) {
            const bool marked = (x == 2 && (y == 0 || y == 8)) || (x == 1 && y == 4) || (x == 0 && y == 7);
            if (renderer.isPixelBlack(13 + x, 17 + y) != (marked == black)) {
              LOG_ERR("SMOKE", "Legacy icon pixel mismatch: rotation=%d at %d,%d", rotation, x, y);
              return false;
            }
          }
        }
      }
    }
    return true;
  }
  // Realistic short and long books on the panel's own insets, for Home and Sleep.
  static bool tallDashboard(const StatusBarFeatureSmokeTest::Capture& capture, const ScreenInsets& insets) {
    SETTINGS.uiTheme = CrossPointSettings::DASHBOARD;
    UITheme::getInstance().reload();
    renderer.setOrientation(GfxRenderer::Portrait);
    renderer.setViewableInsets(insets);
    BookReadingStats stats{};
    stats.sessionCount = 14;
    stats.totalReadingSeconds = 24120;
    stats.totalPagesTurned = 412;
    stats.estimatedTimeLeftSeconds = 31980;
    GlobalReadingStats global{};
    global.timeOfDaySeconds[static_cast<size_t>(ReadingTimeBucket::Evening)] = 3600;
    DashboardTheme dashboard;
    const auto cover = DashboardTheme::getHomeCoverRect(renderer);
    bool valid = true;
    for (const bool longText : {false, true}) {
      RecentBook book;
      book.path = "/books/tall-dashboard.epub";
      book.title = longText ? "The Salt Road and Other Journeys Along the Coast" : "The Salt Road";
      book.author = "M. Hale";
      const char* chapter =
          longText ? "Chapter 12: The Lower Harbor at the End of Winter" : "Chapter 12: The Lower Harbor";
      const std::string suffix = longText ? "-long" : "-short";
      for (const bool tracking : {true, false}) {
        SETTINGS.trackReadingStats = tracking;
        renderer.clearScreen();
        bool rendered = false, stored = false, restored = false;
        GUI.drawRecentBookCover(
            renderer, CalibratedThemeLayout::homeTile(renderer), {book}, 0, rendered, stored, restored,
            [] { return false; }, &stats, 43.0f, &global, chapter);
        // Find the filled part of the bar inside its round end, then check that the rest is the unfilled dither.
        const int filledX = cover.x + device_ui::pixels(8);
        int barY = -1;
        for (int y = cover.y + cover.height + 4; barY < 0 && y < cover.y + cover.height + device_ui::pixels(80); ++y) {
          int filled = 0;
          for (int x = filledX; x < filledX + 100; ++x) filled += renderer.isPixelBlack(x, y);
          if (filled == 100) barY = y;
        }
        int unfilled = 0;
        const int unfilledX = cover.x + device_ui::pixels(240);
        for (int y = barY; barY >= 0 && y < barY + 4; ++y) {
          for (int x = unfilledX; x < unfilledX + 60; ++x) unfilled += renderer.isPixelBlack(x, y);
        }
        valid &= barY >= 0 && unfilled > 0 && unfilled < 4 * 60;
        capture("tall-dashboard-home" + suffix + (tracking ? "" : "-untracked"));
      }
      SETTINGS.trackReadingStats = true;
      for (const bool inverted : {false, true}) {
        dashboard.drawSleepScreen(renderer, book, &stats, &global, 43.0f, chapter, inverted);
        capture("tall-dashboard-sleep" + suffix + (inverted ? "-inverted" : ""));
      }
    }
    if (!valid) LOG_ERR("SMOKE", "Tall Dashboard progress bar is missing or misplaced");
    return valid;
  }

  static bool themeArtwork(const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto originalInsets = renderer.getViewableInsets();
    const auto originalOrientation = renderer.getOrientation();
    const auto originalTheme = SETTINGS.uiTheme;
    const auto originalTracking = SETTINGS.trackReadingStats;
    bool valid = legacyIconPixels();
    // A narrow Dashboard also exercises a wrapped reader-type footer.
    const ScreenInsets cases[] = {ScreenInsets{}, ScreenInsets{{{32, 32, 32, 32}}}, ScreenInsets{{{32, 0, 32, 32}}},
                                  ScreenInsets{{{0, 32, 0, 0}}}, ScreenInsets{{{0, 100, 0, 100}}}};
    RecentBook book;
    book.path = "/books/calibration.epub";
    book.title = "A long book title that wraps onto two lines inside the calibrated screen";
    book.author = "An author with a long name";
    Epub epub(book.path, "/.crosspoint");
    Storage.mkdir(epub.getCachePath().c_str());
    if (!themeCoverFixture(epub, MinimalMetrics::homeCoverImageWidth, MinimalMetrics::homeCoverImageHeight) ||
        !themeCoverFixture(epub, DashboardMetrics::homeCoverImageWidth, DashboardMetrics::homeCoverImageHeight))
      return false;
    BookReadingStats stats{};
    stats.totalReadingSeconds = 123456789;
    stats.totalPagesTurned = 12345;
    stats.sessionCount = 42;
    GlobalReadingStats global{};
    global.totalReadingSeconds = 123456789;
    global.completedBooks = 12345;
    global.timeOfDaySeconds[static_cast<size_t>(ReadingTimeBucket::Afternoon)] = 3600;
    MinimalTheme minimal;
    DashboardTheme dashboard;
    for (const auto theme : {CrossPointSettings::MINIMAL, CrossPointSettings::DASHBOARD}) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (unsigned index = 0; index < (theme == CrossPointSettings::DASHBOARD ? 5U : 4U); ++index) {
        renderer.setViewableInsets(cases[index]);
        for (unsigned rotation = 0; rotation < 4; ++rotation) {
          if (index == 4 && rotation != 0) continue;
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
          const auto check = [&](const char* screen, const bool backgroundBlack, const bool hints) {
            const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, hints, false);
            int ink = 0;
            for (int y = 0; y < renderer.getScreenHeight(); ++y) {
              for (int x = 0; x < renderer.getScreenWidth(); ++x) {
                if (renderer.isPixelBlack(x, y) == backgroundBlack) continue;
                ++ink;
                if (x < safe.x || y < safe.y || x >= safe.x + safe.width || y >= safe.y + safe.height) {
                  LOG_ERR("SMOKE", "Theme calibration: %s theme=%d case=%u rotation=%u pixel=%d,%d", screen, theme,
                          index, rotation, x, y);
                  return false;
                }
              }
            }
            return ink > 100;
          };
          const auto homeCover = theme == CrossPointSettings::DASHBOARD ? DashboardTheme::getHomeCoverRect(renderer)
                                                                        : MinimalTheme::getHomeCoverRect(renderer);
          const auto sleepCover = theme == CrossPointSettings::DASHBOARD ? DashboardTheme::getSleepCoverRect(renderer)
                                                                         : MinimalTheme::getSleepCoverRect(renderer);
          const auto statsCover = MinimalTheme::getSleepCoverRect(renderer, true);
          if (!themeCoverFixture(epub, homeCover.width, homeCover.height, true) ||
              !themeCoverFixture(epub, sleepCover.width, sleepCover.height, true) ||
              (theme == CrossPointSettings::MINIMAL &&
               !themeCoverFixture(epub, statsCover.width, statsCover.height, true)))
            return false;
          for (const bool tracking : {false, true}) {
            SETTINGS.trackReadingStats = tracking;
            uint64_t missingCoverHash = 0;
            for (const int coverMode : {0, 1, 2}) {
              const bool empty = coverMode == 2;
              book.coverBmpPath = coverMode == 1 ? "/calibration-cover.bmp" : "";
              renderer.clearScreen();
              const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
              const auto& metrics = UITheme::getInstance().getMetrics();
              const int top = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
              bool rendered = false, stored = false, restored = false;
              GUI.drawRecentBookCover(
                  renderer, Rect{safe.x, top, safe.width, metrics.homeCoverTileHeight},
                  empty ? std::vector<RecentBook>{} : std::vector<RecentBook>{book}, 0, rendered, stored, restored,
                  [] { return false; }, &stats, 42.0f, &global, "A long chapter title that must stay above the footer");
              // Touch devices leave the hint strip empty, so the tall Dashboard uses it.
              const bool usesHintStrip = gpio.hasTouch() && theme == CrossPointSettings::DASHBOARD;
              valid &= check(empty ? "empty-home" : "home", false, !usesHintStrip);
              if (coverMode == 1) valid &= coverPixels(homeCover);
              uint64_t hash = 1469598103934665603ull;
              for (size_t i = 0; i < renderer.getBufferSize(); ++i)
                hash = (hash ^ renderer.getFrameBuffer()[i]) * 1099511628211ull;
              if (coverMode == 0) missingCoverHash = hash;
              if (coverMode == 1 && hash == missingCoverHash) {
                LOG_ERR("SMOKE", "Calibrated cover was replaced by its placeholder");
                valid = false;
              }
              if (coverMode == 1 && tracking && rotation == 0 && index == 2)
                capture("calibrated-home-" + std::to_string(theme));
              if (coverMode == 1 && tracking && rotation == 0 && index == 4)
                capture("dashboard-reader-type-wrapped-home");
            }
            book.coverBmpPath = "/calibration-cover.bmp";
            for (const bool inverted : {false, true}) {
              if (theme == CrossPointSettings::MINIMAL) {
                minimal.drawSleepScreen(renderer, book, &stats, 42.0f, inverted);
                valid &= check("minimal-sleep", !inverted, false);
                valid &= coverPixels(sleepCover);
                minimal.drawStatsSleepScreen(renderer, book, &stats, &global, 42.0f, inverted);
                valid &= check("minimal-stats-sleep", !inverted, false);
                valid &= coverPixels(statsCover);
              } else {
                dashboard.drawSleepScreen(renderer, book, &stats, &global, 42.0f, "Chapter title", inverted);
                valid &= check("dashboard-sleep", !inverted, false);
                valid &= coverPixels(sleepCover);
              }
              if (tracking && rotation == 0 && index == 2)
                capture("calibrated-sleep-" + std::to_string(theme) + (inverted ? "-inverted" : ""));
              if (tracking && rotation == 0 && index == 4)
                capture(std::string("dashboard-reader-type-wrapped-sleep") + (inverted ? "-inverted" : ""));
              if (tracking && !inverted && index == 2 &&
                  ((theme == CrossPointSettings::MINIMAL && gpio.deviceIsX3() && rotation == 3) ||
                   (theme == CrossPointSettings::DASHBOARD && rotation == 2)))
                capture("calibrated-sleep-rotated-" + std::to_string(theme));
            }
          }
        }
      }
      // Home can remain alive while its drawer opens Settings. Restoring its
      // retained cover after a stats toggle must equal a completely fresh draw.
      renderer.setOrientation(GfxRenderer::Portrait);
      renderer.setViewableInsets(cases[2]);
      const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
      const auto& metrics = UITheme::getInstance().getMetrics();
      const int top = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
      const Rect content{safe.x, top, safe.width, metrics.homeCoverTileHeight};
      const auto cover = theme == CrossPointSettings::DASHBOARD ? DashboardTheme::getHomeCoverRect(renderer)
                                                                : MinimalTheme::getHomeCoverRect(renderer);
      if (!themeCoverFixture(epub, cover.width, cover.height, true)) return false;
      std::vector<uint8_t> coverBuffer(renderer.getBufferSize());
      bool rendered = false, stored = false, restored = false;
      SETTINGS.trackReadingStats = false;
      renderer.clearScreen();
      GUI.drawRecentBookCover(
          renderer, content, {book}, 0, rendered, stored, restored,
          [&] {
            std::copy_n(renderer.getFrameBuffer(), coverBuffer.size(), coverBuffer.data());
            return true;
          },
          &stats, 42.0f, &global, "Chapter title");
      SETTINGS.trackReadingStats = true;
      std::copy(coverBuffer.begin(), coverBuffer.end(), renderer.getFrameBuffer());
      restored = true;
      GUI.drawRecentBookCover(
          renderer, content, {book}, 0, rendered, stored, restored, [] { return false; }, &stats, 42.0f, &global,
          "Chapter title");
      const std::vector<uint8_t> cached(renderer.getFrameBuffer(),
                                        renderer.getFrameBuffer() + renderer.getBufferSize());
      renderer.clearScreen();
      rendered = stored = restored = false;
      GUI.drawRecentBookCover(
          renderer, content, {book}, 0, rendered, stored, restored, [] { return false; }, &stats, 42.0f, &global,
          "Chapter title");
      if (!std::equal(cached.begin(), cached.end(), renderer.getFrameBuffer())) {
        LOG_ERR("SMOKE", "Stats toggle retained stale Home artwork for theme %d", theme);
        valid = false;
      }
    }
    if (gpio.hasTouch()) valid &= tallDashboard(capture, originalInsets);
    SETTINGS.uiTheme = originalTheme;
    SETTINGS.trackReadingStats = originalTracking;
    UITheme::getInstance().reload();
    renderer.setViewableInsets(originalInsets);
    renderer.setOrientation(originalOrientation);
    return valid;
  }

  static bool thumbnailFits(const std::string& path, const Rect& cover) {
    FsFile file;
    if (!Storage.openFileForRead("SMOKE", path, file)) return false;
    Bitmap bitmap(file);
    const bool valid = bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.is1Bit() &&
                       bitmap.getWidth() <= cover.width && bitmap.getHeight() <= cover.height &&
                       (bitmap.getWidth() == cover.width || bitmap.getHeight() == cover.height);
    file.close();
    return valid;
  }

  static bool dashboardChapterOnEntry() {
    const char* path = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
    const auto originalTheme = SETTINGS.uiTheme;
    bool valid = true;
    // Use the real book metadata and progress files, and let each Home entry
    // read them independently. No drawer interaction is needed to show a title.
    for (int spine : {0, 1}) {
      std::string expected;
      {
        Epub epub(path, "/.crosspoint");
        if (!epub.load(true, true, Epub::XLocationLoadMode::Skip) || epub.getSpineItemsCount() <= spine) return false;
        const int toc = epub.getTocIndexForSpineIndex(spine);
        if (toc < 0 || toc >= epub.getTocItemsCount()) return false;
        expected = epub.getTocItem(toc).title;
        if (expected.empty() || !EpubReaderUtils::saveProgress(epub, spine, 0, 4)) return false;
        RECENT_BOOKS.addOrUpdateBook(path, epub.getTitle(), epub.getAuthor(), epub.getThumbBmpPath());
      }
      for (const auto theme : {CrossPointSettings::DASHBOARD, CrossPointSettings::MINIMAL}) {
        SETTINGS.uiTheme = theme;
        UITheme::getInstance().reload();
        HomeActivity home(renderer, mappedInputManager, HomeMenuItem::NONE, HalDisplay::FAST_REFRESH, path);
        home.onEnter();
        valid &= home.getCurrentBookPath() == path &&
                 (theme == CrossPointSettings::DASHBOARD ? home.currentBookChapterTitle == expected
                                                         : home.currentBookChapterTitle.empty());
        home.onExit();
      }
    }
    SETTINGS.uiTheme = originalTheme;
    UITheme::getInstance().reload();
    if (!valid) LOG_ERR("SMOKE", "Dashboard Home entry failed to show the saved chapter");
    return valid;
  }

  static bool themeCoverGeneration(const StatusBarFeatureSmokeTest::Capture& capture) {
    RecentBook book;
    book.path = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
    Epub epub(book.path, "/.crosspoint");
    if (!epub.load(true, true, Epub::XLocationLoadMode::Skip) || !epub.hasCoverImage()) return false;
    book.coverBmpPath = epub.getThumbBmpPath();
    HomeActivity home(renderer, mappedInputManager);
    home.recentBooks = {book};
    for (const auto theme : {CrossPointSettings::MINIMAL, CrossPointSettings::DASHBOARD}) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      const bool dashboard = theme == CrossPointSettings::DASHBOARD;
      for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise}) {
        renderer.setOrientation(orientation);
        renderer.setViewableInsets(ScreenInsets{{{32, 0, 32, 32}}});
        const auto cover =
            dashboard ? DashboardTheme::getHomeCoverRect(renderer) : MinimalTheme::getHomeCoverRect(renderer);
        const auto path = epub.getAdaptiveThumbBmpPath(cover.width, cover.height);
        Storage.remove(path.c_str());
        const auto& metrics = UITheme::getInstance().getMetrics();
        home.loadRecentCovers(metrics.homeCoverHeight);
        if (!thumbnailFits(path, cover)) return false;
        bool rendered = false, stored = false, restored = false;
        const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
        const int top = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
        renderer.clearScreen();
        GUI.drawRecentBookCover(renderer, Rect{safe.x, top, safe.width, metrics.homeCoverTileHeight}, {book}, 0,
                                rendered, stored, restored, [] { return false; });
        capture(std::string(dashboard ? "dashboard" : "minimal") + "-generated-" +
                (orientation == GfxRenderer::Portrait ? "portrait" : "landscape"));
        // Sleep and Stats Sleep can reserve different amounts of space.
        if (dashboard) {
          const auto sleep = DashboardTheme::getSleepCoverRect(renderer);
          if (!SleepCoverAssets::prepareDashboardCoverForPath(book.path, renderer) ||
              SleepCoverAssets::cachedDashboardCoverPathFor(book.path, renderer).empty() ||
              !thumbnailFits(epub.getAdaptiveThumbBmpPath(sleep.width, sleep.height), sleep))
            return false;
        } else {
          for (const bool statsSleep : {false, true}) {
            const auto sleep = MinimalTheme::getSleepCoverRect(renderer, statsSleep);
            if (!SleepCoverAssets::prepareMinimalCoverForPath(book.path, renderer, statsSleep) ||
                SleepCoverAssets::cachedMinimalCoverPathFor(book.path, renderer, statsSleep).empty() ||
                !thumbnailFits(epub.getAdaptiveThumbBmpPath(sleep.width, sleep.height), sleep))
              return false;
          }
        }
      }
    }
    return true;
  }

  static bool legacyXtcThumbnails() {
    constexpr uint16_t width = 16, height = 24;
    constexpr uint32_t bytes = width / 8 * height;
    xtc::XtcHeader header{};
    header.magic = xtc::XTC_MAGIC;
    header.versionMajor = 1;
    header.pageCount = 1;
    header.pageTableOffset = sizeof(header);
    header.dataOffset = sizeof(header) + sizeof(xtc::PageTableEntry);
    const xtc::PageTableEntry entry{header.dataOffset, static_cast<uint32_t>(sizeof(xtc::XtgPageHeader)) + bytes, width,
                                    height};
    const xtc::XtgPageHeader page{xtc::XTG_MAGIC, width, height, 0, 0, bytes, 0};
    uint8_t pixels[bytes];
    std::fill_n(pixels, bytes, 0xff);
    const std::string bookPath = "/books/theme-cover.xtc";
    auto file = Storage.open(bookPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) return false;
    bool written = file.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header)) == sizeof(header);
    written &= file.write(reinterpret_cast<const uint8_t*>(&entry), sizeof(entry)) == sizeof(entry);
    written &= file.write(reinterpret_cast<const uint8_t*>(&page), sizeof(page)) == sizeof(page);
    written &= file.write(pixels, bytes) == bytes;
    file.close();
    Xtc xtc(bookPath, "/.crosspoint");
    if (!written || !xtc.load()) return false;
    RecentBook book;
    book.path = bookPath;
    book.title = "Legacy thumbnail";
    book.coverBmpPath = xtc.getThumbBmpPath();
    Storage.mkdir(book.coverBmpPath.substr(0, book.coverBmpPath.find_last_of('/')).c_str());
    renderer.setOrientation(GfxRenderer::LandscapeClockwise);
    renderer.setViewableInsets(ScreenInsets{{{32, 0, 32, 32}}});
    for (const auto theme : {CrossPointSettings::MINIMAL, CrossPointSettings::DASHBOARD}) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      const bool dashboard = theme == CrossPointSettings::DASHBOARD;
      const auto& metrics = UITheme::getInstance().getMetrics();
      const auto cover =
          dashboard ? DashboardTheme::getHomeCoverRect(renderer) : MinimalTheme::getHomeCoverRect(renderer);
      const auto exact = xtc.getThumbBmpPath(cover.width, cover.height);
      std::string legacy = xtc.getThumbBmpPath();
      legacy.replace(legacy.find("[HEIGHT]"), 8, std::to_string(cover.height));
      Storage.remove(exact.c_str());
      if (!coverFixture(legacy, cover.width + 32, cover.height, true)) return false;
      // Without a correctly sized cache, legacy artwork must not replace the
      // normal placeholder. Compare complete renders with/without a cache path.
      const auto drawHome = [&](const bool withPath) {
        RecentBook recent = book;
        if (!withPath) recent.coverBmpPath.clear();
        bool rendered = false, stored = false, restored = false;
        const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
        const int top = metrics.homeTopPadding + UITheme::getHeaderRect(renderer, 0).y - metrics.topPadding;
        renderer.clearScreen();
        GUI.drawRecentBookCover(renderer, Rect{safe.x, top, safe.width, metrics.homeCoverTileHeight}, {recent}, 0,
                                rendered, stored, restored, [] { return false; });
      };
      drawHome(false);
      const std::vector<uint8_t> missing(renderer.getFrameBuffer(),
                                         renderer.getFrameBuffer() + renderer.getBufferSize());
      drawHome(true);
      if (!std::equal(missing.begin(), missing.end(), renderer.getFrameBuffer())) return false;
      HomeActivity home(renderer, mappedInputManager);
      home.recentBooks = {book};
      home.loadRecentCovers(metrics.homeCoverHeight);
      if (!thumbnailFits(exact, cover)) return false;
      for (const bool statsSleep : {false, true}) {
        if (dashboard && statsSleep) continue;
        const auto sleep = dashboard ? DashboardTheme::getSleepCoverRect(renderer)
                                     : MinimalTheme::getSleepCoverRect(renderer, statsSleep);
        const auto sleepExact = xtc.getThumbBmpPath(sleep.width, sleep.height);
        legacy = xtc.getThumbBmpPath();
        legacy.replace(legacy.find("[HEIGHT]"), 8, std::to_string(sleep.height));
        Storage.remove(sleepExact.c_str());
        if (!coverFixture(legacy, sleep.width + 32, sleep.height, true)) return false;
        const auto cached = dashboard ? SleepCoverAssets::cachedDashboardCoverPathFor(bookPath, renderer)
                                      : SleepCoverAssets::cachedMinimalCoverPathFor(bookPath, renderer, statsSleep);
        if (!cached.empty()) return false;
        const bool prepared = dashboard ? SleepCoverAssets::prepareDashboardCoverForPath(bookPath, renderer)
                                        : SleepCoverAssets::prepareMinimalCoverForPath(bookPath, renderer, statsSleep);
        if (!prepared || !thumbnailFits(sleepExact, sleep)) return false;
      }
    }
    LOG_INF("SMOKE", "Minimal/Dashboard XTC legacy cache regeneration passed");
    return true;
  }

  static bool dictionaryHints(RenderLock& lock, const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto orientation = renderer.getOrientation();
    const auto insets = renderer.getViewableInsets();
    const auto theme = SETTINGS.uiTheme;
    bool valid = true;
    renderer.setViewableInsets(ScreenInsets{});
    for (const auto variant : {CrossPointSettings::CLASSIC, CrossPointSettings::LYRA, CrossPointSettings::MINIMAL}) {
      SETTINGS.uiTheme = variant;
      UITheme::getInstance().reload();
      for (unsigned rotation = 0; rotation < 4; ++rotation) {
        renderer.setOrientation(GfxRenderer::Portrait);
        const int x = variant == CrossPointSettings::CLASSIC ? (renderer.getScreenWidth() >= 528 ? 43 : 30)
                                                             : (renderer.getScreenWidth() >= 528 ? 70 : 63);
        const int y = renderer.getScreenHeight() - UITheme::getButtonHintsBottomInset(renderer) - 30;
        renderer.clearScreen();
        renderer.fillRect(x, y, 2, 2);
        renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
        GUI.drawButtonHints(renderer, "", nullptr, nullptr, nullptr);
        valid &= renderer.getOrientation() == static_cast<GfxRenderer::Orientation>(rotation);
        renderer.setOrientation(GfxRenderer::Portrait);
        valid &= renderer.isPixelBlack(x, y);  // Above the inactive marker, inside the old full-size clear.
      }

      // Exercise both entry paths with a real selectable word and ink between the hints.
      for (const bool prepared : {false, true}) {
        auto page = std::make_unique<Page>();
        auto block = std::make_shared<TextBlock>(
            std::vector<std::string>{"Reader", "text"}, std::vector<int16_t>{0, 120},
            std::vector<EpdFontFamily::Style>{EpdFontFamily::REGULAR, EpdFontFamily::REGULAR}, std::vector<uint8_t>{},
            std::vector<uint16_t>{}, std::vector<uint16_t>{}, std::vector<uint8_t>{}, std::vector<bool>{false, true});
        for (int y = 40; y < renderer.getScreenHeight() - 20; y += 36)
          page->elements.push_back(std::make_unique<PageLine>(block, 20, y));
        const int sentinelY = renderer.getScreenHeight() - 30;
        page->elements.push_back(std::make_unique<PageHorizontalRule>(20, 1, 0, sentinelY));
        auto selection = std::make_unique<DictionaryWordSelectActivity>(renderer, mappedInputManager, std::move(page),
                                                                        0, 0, "", "", false, prepared);
        if (!selection->buildWorkingSet(false) || selection->navigator.isEmpty()) return false;
        if (selection->wantsNativeGrayFrame()) {
          LOG_ERR("SMOKE", "Reader word selection must not request native UI grayscale");
          return false;
        }
        if (prepared) selection->renderDefinitionBackground();
        selection->render(std::move(lock));
        valid &= renderer.isPixelBlack(5, sentinelY);
        capture("dictionary-selection-theme-" + std::to_string(variant) + (prepared ? "-prepared" : "-full"));
        selection->onExit();
      }

      // Returning from selection must restore old full-size labels from the book,
      // rather than letting an inactive marker erase an oversized white rectangle.
      const char* path = "/.crosspoint/hints-dictionary";
      constexpr char definitionText[] = "Reader text remains visible around the hints.";
      if (!Storage.writeFile("/.crosspoint/hints-dictionary.dict", definitionText) ||
          !Storage.writeFile("/.crosspoint/hints-dictionary.ifo",
                             "StarDict's dict ifo file\nbookname=Hints\nsametypesequence=m\n"))
        return false;
      DictLocation location;
      location.folderPath = path;
      location.size = sizeof(definitionText) - 1;
      location.found = true;
      int redraws = 0;
      const auto background = [](void* context) {
        ++*static_cast<int*>(context);
        renderer.clearScreen();
        for (int y = 0; y < renderer.getScreenHeight(); y += 32)
          renderer.drawText(UI_10_FONT_ID, 4, y, "Reader text visible around dictionary hints");
      };
      auto definition = std::make_unique<DictionaryDefinitionActivity>(
          renderer, mappedInputManager, "Reader", location, false, "", false, "", LookupHistory::Status::NotFound,
          &redraws, background);
      definition->onEnter();
      definition->render(std::move(lock));
      const std::vector<uint8_t> initial(renderer.getFrameBuffer(),
                                         renderer.getFrameBuffer() + renderer.getBufferSize());
      if (!definition->enterWordSelectMode()) return false;
      definition->render(std::move(lock));
      definition->isWordSelectMode = false;
      definition->render(std::move(lock));
      valid &= redraws == 2 && std::equal(initial.begin(), initial.end(), renderer.getFrameBuffer());
      capture("dictionary-inactive-hints-theme-" + std::to_string(variant));
      definition->onExit();
    }
    SETTINGS.uiTheme = theme;
    UITheme::getInstance().reload();
    renderer.setViewableInsets(insets);
    renderer.setOrientation(orientation);
    return valid;
  }
  // Check actual ink, not just layout metadata, across the default/custom boundary.
  static bool safeAreaContract(RenderLock& lock, const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto original = renderer.getViewableInsets();
    const auto orientation = renderer.getOrientation();
    const auto theme = SETTINGS.uiTheme;
    const ScreenInsets cases[] = {ScreenInsets{}, ScreenInsets{{{9, 3, 3, 3}}}, ScreenInsets{{{32, 32, 32, 32}}},
                                  ScreenInsets{{{21, 7, 32, 13}}}, ScreenInsets{{{16, 8, 16, 8}}}};
    std::string definition;
    for (int i = 0; i < 60; ++i) {
      definition +=
          "Calibration keeps long dictionary definitions readable inside the visible screen, "
          "including the final line on each page.\n";
    }
    const char* dictionaryPath = "/.crosspoint/calibration-dictionary";
    if (!Storage.writeFile("/.crosspoint/calibration-dictionary.dict", definition.c_str()) ||
        !Storage.writeFile("/.crosspoint/calibration-dictionary.ifo",
                           "StarDict's dict ifo file\nbookname=Calibration\nsametypesequence=m\n"))
      return false;
    DictLocation dictionaryLocation;
    dictionaryLocation.folderPath = dictionaryPath;
    dictionaryLocation.size = static_cast<uint32_t>(definition.size());
    dictionaryLocation.found = true;
    std::vector<FootnoteEntry> entries(40);
    for (auto& entry : entries) std::strcpy(entry.number, "Calibration boundary row");
    bool valid = true;
    for (int variant = 0; variant < CrossPointSettings::UI_THEME_COUNT; ++variant) {
      SETTINGS.uiTheme = variant;
      UITheme::getInstance().reload();
      for (unsigned index = 0; index < std::size(cases); ++index) {
        renderer.setViewableInsets(cases[index]);
        for (unsigned rotation = 0; rotation < 4; ++rotation) {
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
          const auto edges = cases[index].rotated(rotation).edges;
          const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
          valid &= safe.x >= edges[3] && safe.y >= edges[0] &&
                   safe.x + safe.width <= renderer.getScreenWidth() - edges[1] &&
                   safe.y + safe.height <= renderer.getScreenHeight() - edges[2];
          const auto& metrics = UITheme::getInstance().getMetrics();
          const auto headerBand =
              UITheme::getHeaderRect(renderer, std::max(metrics.headerHeight, CompactHeader::height(metrics)));
          const auto solidRow = [&](int y, int left, int right) {
            for (int x = left; x < right; ++x) {
              if (!renderer.isPixelBlack(x, y)) return false;
            }
            return true;
          };
          const auto checkInkInHeader = [&](const char* screen, const Rect& screenHeaderBand, bool frontHints) {
            // Landscape button hints paint over the separator at one end. Its
            // entire uncovered span must still be solid to qualify as header bleed.
            const int reserve =
                frontHints && !mappedInputManager.hasTouchHardware() ? UITheme::getButtonHintsReserve(renderer) : 0;
            const int left = rotation == GfxRenderer::LandscapeClockwise ? reserve : 0;
            const int right =
                renderer.getScreenWidth() - (rotation == GfxRenderer::LandscapeCounterClockwise ? reserve : 0);
            for (int y = 0; y < renderer.getScreenHeight(); ++y) {
              // Only solid header separators may cross the horizontal safe
              // margins. Text, controls and the remaining UI stay inset.
              if (y >= screenHeaderBand.y && y < screenHeaderBand.y + screenHeaderBand.height &&
                  solidRow(y, left, right))
                continue;
              for (int x = 0; x < renderer.getScreenWidth(); ++x) {
                if (renderer.isPixelBlack(x, y) &&
                    (x < edges[3] || y < edges[0] || x >= renderer.getScreenWidth() - edges[1] ||
                     y >= renderer.getScreenHeight() - edges[2])) {
                  LOG_ERR("SMOKE", "Unsafe ink screen=%s theme=%d case=%u rotation=%u pixel=%d,%d", screen, variant,
                          index, rotation, x, y);
                  return false;
                }
              }
            }
            return true;
          };
          const auto checkInk = [&](const char* screen) { return checkInkInHeader(screen, headerBand, false); };
          renderer.clearScreen();
          const auto titleHeader = UITheme::getHeaderRect(renderer, metrics.headerHeight);
          GUI.drawHeader(renderer, titleHeader, "Calibration header", nullptr, false, false);
          bool separatorSpansScreen = false;
          for (int y = titleHeader.y + titleHeader.height - 4; y < titleHeader.y + titleHeader.height; ++y) {
            separatorSpansScreen |= solidRow(y, 0, renderer.getScreenWidth());
          }
          const bool hasSeparator = metrics.headerUnderlineSize > 0 || variant == CrossPointSettings::MINIMAL ||
                                    variant == CrossPointSettings::DASHBOARD;
          valid &= (!hasSeparator || separatorSpansScreen) && checkInk("Header content");
          if (index == std::size(cases) - 1) {
            capture("header-a4-theme-" + std::to_string(variant) + "-rotation-" + std::to_string(rotation));
          }
          auto list = std::make_unique<EpubReaderFootnotesActivity>(renderer, mappedInputManager, entries);
          list->onEnter();
          list->render(std::move(lock));
          valid &= checkInkInHeader("Footnotes", TouchHeaderBackButton::headerRect(renderer, mappedInputManager, safe),
                                    true);
          const auto deviceSafe = list->app.device().safeRect();
          valid &= deviceSafe.x == edges[3] && deviceSafe.y == edges[0];
          list->onExit();
          renderer.clearScreen();
          const char* options[] = {"One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight"};
          GUI.drawOptionPopup(
              renderer, "Calibration options",
              OptionLabels(options, 8,
                           [](const void* context, size_t i) { return static_cast<const char* const*>(context)[i]; }),
              7, true);
          valid &= checkInk("Options");
          renderer.clearScreen();
          const auto header = TouchHeaderBackButton::headerRect(renderer, mappedInputManager, safe);
          const int menuTop = header.y + header.height;
          GUI.drawButtonMenu(
              renderer, Rect{safe.x, menuTop, safe.width, std::max(0, safe.y + safe.height - menuTop)}, 8, 7,
              [](int) { return "Menu action"; }, nullptr);
          valid &= checkInk("Home menu");
          bool labelsValid = true;
          GUI.drawButtonMenu(
              renderer, Rect{safe.x, menuTop, safe.width, GUI.getMenuRowHeight(renderer) + 4}, 8, -3,
              [&](int i) {
                labelsValid &= i >= 0 && i < 8;
                return "Menu action";
              },
              nullptr);
          valid &= labelsValid;
          // Exercise direct activity renderers that bypass the SDK's normal list layout.
          if ((variant == CrossPointSettings::CLASSIC || variant == CrossPointSettings::ROUNDEDRAFF) && index >= 2) {
            auto ota = std::make_unique<OtaUpdateActivity>(renderer, mappedInputManager);
            ota->state = OtaUpdateActivity::WAITING_CONFIRMATION;
            ota->render(std::move(lock));
            valid &= checkInk("OTA confirmation");
            ota->state = OtaUpdateActivity::FINISHED;
            ota->render(std::move(lock));
            valid &= checkInk("OTA finished");
            auto download = std::make_unique<FontDownloadActivity>(renderer, mappedInputManager);
            download->state_ = FontDownloadActivity::DOWNLOADING;
            download->activeDownloadFamilyName_ = "Long font family name for download feedback";
            download->render(std::move(lock));
            valid &= checkInk("Font download");
            auto qr = std::make_unique<QrDisplayActivity>(renderer, mappedInputManager, std::string(100, 'A'));
            qr->render(std::move(lock));
            valid &= checkInk("QR display");
            auto settings = std::make_unique<SettingsActivity>(renderer, mappedInputManager, false, true);
            settings->onEnter();
            settings->selectedCategoryIndex = 3;
            settings->setCurrentSettingsForCategory();
            settings->render(std::move(lock));
            valid &= checkInk("Settings System footer");
            settings->onExit();
            for (const bool modal : {false, true}) {
              auto dictionary = std::make_unique<DictionaryDefinitionActivity>(renderer, mappedInputManager,
                                                                               "Calibration", dictionaryLocation);
              if (modal) {
                dictionary->backgroundContext_ = &valid;
                dictionary->backgroundRender_ = [](void*) { renderer.clearScreen(); };
              }
              dictionary->wrapText();
              valid &=
                  !dictionary->definitionReadFailed_ && !dictionary->layoutLines.empty() && dictionary->totalPages > 1;
              dictionary->render(std::move(lock));
              valid &= checkInk(modal ? "Dictionary modal" : "Dictionary fullscreen");
              valid &= dictionary->leftPadding >= safe.x &&
                       renderer.getScreenWidth() - dictionary->rightPadding <= safe.x + safe.width;
              dictionary->currentPage = dictionary->totalPages - 1;
              dictionary->loadPage(dictionary->currentPage);
              dictionary->render(std::move(lock));
              valid &= !dictionary->layoutLines.empty() &&
                       checkInk(modal ? "Dictionary modal last page" : "Dictionary fullscreen last page");
            }
            renderer.clearScreen();
            auto panel = std::make_unique<FrontlightPanelActivity>(renderer, mappedInputManager);
            panel->onEnter();
            panel->render(std::move(lock));
            valid &= checkInk("Frontlight panel");
            const auto handle = panel->simulatorHandleRect();
            valid &= handle.x >= safe.x && handle.right() <= safe.x + safe.width && handle.y >= safe.y &&
                     handle.bottom() <= safe.y + safe.height &&
                     panel->simulatorContentBottom <= panel->simulatorActionBarTop;
            panel->onExit();
          }
          if (rotation == 0) {
            capture("calibration-bounds-theme-" + std::to_string(variant) + "-case-" + std::to_string(index));
          }
        }
      }
    }
    renderer.setViewableInsets(original);
    renderer.setOrientation(orientation);
    SETTINGS.uiTheme = theme;
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Calibration default/legacy/maximum/asymmetric/A4 UI matrix: %s", valid ? "passed" : "failed");
    return valid;
  }
  static bool geometry(RenderLock& lock, const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto original = renderer.getViewableInsets();
    const auto orientation = renderer.getOrientation();
    const auto theme = SETTINGS.uiTheme;
    const auto topStatus = SETTINGS.topReaderStatusBar;
    SETTINGS.topReaderStatusBar = ReaderStatusBarConfig{};
    SETTINGS.topReaderStatusBar.progressBar = CrossPointSettings::BOOK_PROGRESS;
    renderer.setViewableInsets(ScreenInsets{{{32, 32, 32, 32}}});
    // Heap-owned fixture/activity are simulator-only; never add their large
    // activity state to a firmware task stack.
    std::vector<FootnoteEntry> entries(2);
    std::strcpy(entries[0].number, "1. Calibration first footnote");
    std::strcpy(entries[1].number, "2. Calibration second footnote");
    bool valid = true;
    for (const auto variant :
         {CrossPointSettings::CLASSIC, CrossPointSettings::LYRA, CrossPointSettings::ROUNDEDRAFF}) {
      SETTINGS.uiTheme = variant;
      UITheme::getInstance().reload();
      for (unsigned rotation = 0; rotation < 4; ++rotation) {
        renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
        auto list = std::make_unique<EpubReaderFootnotesActivity>(renderer, mappedInputManager, entries);
        list->onEnter();
        list->render(std::move(lock));
        const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
        const auto header = TouchHeaderBackButton::headerRect(renderer, mappedInputManager, safe);
        const auto back = TouchHeaderBackButton::layout(header);
        const int statusY = UITheme::getTopStatusBarY(renderer);
        const auto& metrics = UITheme::getInstance().getMetrics();
        valid &= header.x >= 32 && header.x + header.width <= renderer.getScreenWidth() - 32 && header.y >= 32;
        const int displayY = std::max(32, header.y + UITheme::getTopStatusBarInset(renderer));
        const int iconTop = back.iconRect.y + (back.iconRect.height - TouchHeaderBackButton::ICON_SIZE) / 2 +
                            TouchHeaderBackButton::TITLE_VERTICAL_OFFSET;
        valid &= statusY >= 32 &&
                 displayY + UITheme::getDisplayStatusBarTextHeight(renderer) + ReaderStatusBarConfig::TOP_TEXT_INSET <=
                     iconTop;
        valid &= back.touchRect.x >= 32 && back.touchRect.y >= 32;
        valid &= ReaderUtils::getTopStatusBarReservedHeight(renderer) ==
                 std::max(0, statusY + UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Top, renderer) - 32);
        const int rowHeight = uiListRowHeight(list->app.theme(), UiListRowType::SingleLine);
        const int expectedHitY = TouchHeaderBackButton::contentTop(renderer, mappedInputManager, safe.y) +
                                 metrics.verticalSpacing - std::max(0, list->app.device().minTouchSize - rowHeight) / 2;
        freeink::ui::Interaction hit;
        bool found = false;
        for (int y = header.y + header.height; y < renderer.getScreenHeight() - 32; ++y) {
          if (!list->app.hitPublished(renderer.getScreenWidth() / 2, y, 1, hit) || hit.value != 0) continue;
          found = true;
          valid &= hit.rect.x == safe.x + list->app.theme().listInset;
          valid &= hit.rect.y == expectedHitY;
          break;
        }
        valid &= found;
        LOG_INF("SMOKE",
                "Geometry theme=%d rotation=%u header=%d,%d,%d,%d status=%d+%d iconY=%d back=%d,%d first=%d,%d "
                "expected=%d,%d found=%d",
                static_cast<int>(variant), rotation, header.x, header.y, header.width, header.height, statusY,
                metrics.batteryBarHeight,
                back.iconRect.y + (back.iconRect.height - TouchHeaderBackButton::ICON_SIZE) / 2, back.touchRect.x,
                back.touchRect.y, hit.rect.x, hit.rect.y, safe.x + list->app.theme().listInset, expectedHitY, found);
#if CROSSINK_APP_CAP_TOUCH
        if (mappedInputManager.hasTouchHardware()) {
          const int x = back.touchRect.x + back.touchRect.width / 2;
          const int y = back.touchRect.y + back.touchRect.height / 2;
          mappedInputManager.simulatorInjectTouchDown(x, y);
          mappedInputManager.simulatorClearInputFrame();
          mappedInputManager.simulatorInjectTouchRelease(x, y);
          const bool tapped = TouchHeaderBackButton::wasTapped(mappedInputManager, header);
          LOG_INF("SMOKE", "Geometry tap=%d statusBottom=%d iconTop=%d reservation=%d", tapped,
                  displayY + UITheme::getDisplayStatusBarTextHeight(renderer) + ReaderStatusBarConfig::TOP_TEXT_INSET,
                  iconTop, ReaderUtils::getTopStatusBarReservedHeight(renderer));
          valid &= tapped;
          mappedInputManager.simulatorClearInputFrame();
        }
#endif
        capture("calibration-max32-theme-" + std::to_string(static_cast<int>(variant)) + "-rotation-" +
                std::to_string(rotation));
        renderer.clearScreen();
        ReaderStatusBarContent progress;
        progress.bookProgress = 50;
        progress.showProgress = true;
        GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, progress);
        valid &= renderer.isPixelBlack(renderer.getScreenWidth() / 4, statusY);
        valid &= !renderer.isPixelBlack(renderer.getScreenWidth() / 4, 31);
        capture("calibration-reader-progress-theme-" + std::to_string(static_cast<int>(variant)) + "-rotation-" +
                std::to_string(rotation));
        if (rotation == 0) {
          renderer.setViewableInsets(ScreenInsets{});
          list->render(std::move(lock));
          const auto restored = list->app.device().safeRect();
          valid &= restored.x == ScreenInsets{}.edges[3] && restored.y == ScreenInsets{}.edges[0];
          capture("calibration-suspended-menu-reset-theme-" + std::to_string(static_cast<int>(variant)));
          renderer.setViewableInsets(ScreenInsets{{{32, 32, 32, 32}}});
        }
        list->onExit();
      }
    }
    renderer.setViewableInsets(original);
    renderer.setOrientation(orientation);
    SETTINGS.uiTheme = theme;
    SETTINGS.topReaderStatusBar = topStatus;
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Calibration max32 headers/back targets/list geometry: %s", valid ? "passed" : "failed");
    return valid;
  }
  // Every screen must draw the clock/battery bar on the reader's calibrated row, whichever header rect it passes.
  static bool calibrationEditor(RenderLock& lock, const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto saved = renderer.getViewableInsets();
    auto editor = makeUniqueNoThrow<ScreenCalibrationActivity>(renderer, mappedInputManager);
    if (!editor) return false;
    editor->onEnter();
    bool valid = true;
    const auto device = editor->uiTarget.deviceContext();
    for (int height : {768, 800, 960}) {
      auto sized = device;
      sized.height = height;
      sized.safeArea = freeink::ui::Insets{48, 48, 48, 48};
      editor->app.setDevice(sized);
      editor->selected = 4;
      editor->draft = ScreenInsets{{{16, 8, 16, 8}}};
      editor->render(std::move(lock));
      std::array<freeink::ui::Rect, 21> hits{};
      std::array<bool, 21> seen{};
      for (int y = 0; y < height; y += 2)
        for (int x = 0; x < renderer.getScreenWidth(); x += 2) {
          freeink::ui::Interaction hit;
          if (!editor->simulatorHit(x, y, hit)) continue;
          if (hit.value < 0 || hit.value >= 21) {
            valid = false;
            continue;
          }
          seen[hit.value] = true;
          hits[hit.value] = hit.rect;
        }
      for (int i = 0; i < 21; ++i) {
        valid &= seen[i] && hits[i].y >= 48 && hits[i].bottom() <= height - 48;
        if (mappedInputManager.hasTouch()) valid &= hits[i].height >= 48;
      }
      for (int row = 0; row < 5; ++row) {
        valid &= hits[9 + row].bottom() + 10 <= hits[10 + row].y;
        freeink::ui::Interaction hit;
        valid &= !editor->simulatorHit(hits[9 + row].x + 4, hits[9 + row].bottom() + 4, hit);
      }
      valid &= renderer.getViewableInsets() == saved;
    }
    auto restored = device;
    restored.safeArea = freeink::ui::Insets{48, 48, 48, 48};
    editor->app.setDevice(restored);
    for (int selected : {0, 4, 5}) {
      editor->selected = selected;
      editor->editing = true;
      editor->draft.cornerInsets = {{64, 64}};
      editor->render(std::move(lock));
      valid &= renderer.getViewableInsets() == saved;
      capture("calibration-redesign-row-" + std::to_string(selected));
    }
    editor->onExit();
    LOG_INF("SMOKE", "Calibration responsive controls, row gaps and draft preview isolation: %s",
            valid ? "passed" : "failed");
    return valid;
  }
  static bool coverGridCorners(const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto original = renderer.getViewableInsets();
    const auto orientation = renderer.getOrientation();
    const auto originalTheme = SETTINGS.uiTheme;
    SETTINGS.uiTheme = CrossPointSettings::COVER_GRID;
    UITheme::getInstance().reload();
    bool valid = true;
    for (const bool empty : {false, true}) {
      std::vector<RecentBook> books(empty ? 0 : CoverGridHomeUi::MAX_BOOKS);
      for (auto& book : books) {
        book.title = "Corner calibration";
        book.author = "Book rows keep their width";
      }
      auto ui = makeUniqueNoThrow<CoverGridHomeUi>(renderer);
      if (!ui) return false;
      ui->begin(books, true, !empty, 35);
      for (unsigned rotation = 0; rotation < 4; ++rotation) {
        renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
        std::array<freeink::ui::Rect, CoverGridHomeUi::MAX_BOOKS + 5> baseline{};
        for (const auto& corners : {std::array<uint8_t, 2>{{0, 0}}, std::array<uint8_t, 2>{{96, 0}},
                                    std::array<uint8_t, 2>{{0, 96}}, std::array<uint8_t, 2>{{96, 96}}}) {
          ScreenInsets insets{{{16, 8, 16, 8}}};
          insets.cornerInsets = corners;
          renderer.setViewableInsets(insets);
          renderer.clearScreen();
          ui->render();
          std::array<bool, CoverGridHomeUi::MAX_BOOKS + 5> seen{};
          const bool initial = corners[0] == 0 && corners[1] == 0;
          const auto rotated = insets.corners(rotation);
          for (int y = 0; y < renderer.getScreenHeight(); y += 4) {
            for (int x = 0; x < renderer.getScreenWidth(); x += 4) {
              freeink::ui::Interaction hit;
              if (!ui->app.hitPublished(x, y, 1, hit)) continue;
              if (hit.value < 0 || hit.value >= static_cast<int>(books.size() + 5)) {
                valid = false;
                continue;
              }
              if (seen[hit.value]) continue;
              seen[hit.value] = true;
              if (initial) baseline[hit.value] = hit.rect;
              const auto& before = baseline[hit.value];
              if (hit.value < static_cast<int>(books.size())) {
                valid &= hit.rect.x == before.x && hit.rect.y == before.y && hit.rect.width == before.width &&
                         hit.rect.height == before.height;
              } else {
                valid &= hit.rect.x >= rotated[3] && hit.rect.right() <= renderer.getScreenWidth() - rotated[2];
                valid &= hit.rect.y == before.y && hit.rect.height == before.height;
              }
            }
          }
          for (size_t i = 0; i < books.size() + 5; ++i) valid &= seen[i];
          capture(std::string("cover-grid-corners-") + (empty ? "empty-" : "books-") + std::to_string(rotation) + "-" +
                  std::to_string(corners[0]) + "-" + std::to_string(corners[1]));
        }
      }
    }
    renderer.setViewableInsets(original);
    renderer.setOrientation(orientation);
    SETTINGS.uiTheme = originalTheme;
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Cover Grid corner clearance preserves book bounds and protects tab targets: %s",
            valid ? "passed" : "failed");
    return valid;
  }
  static bool cornerClearance(const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto original = renderer.getViewableInsets();
    const auto orientation = renderer.getOrientation();
    bool valid = true;
    ReaderStatusBarConfig config;
    config.slots[ReaderStatusBarConfig::LEFT_FIRST] = ReaderStatusBarItem::Clock;
    config.slots[ReaderStatusBarConfig::RIGHT_FIRST] = ReaderStatusBarItem::Battery;
    ReaderStatusBarContent content;
    content.previewClock = "12:34";
    content.batteryPercentage = 75;
    ScreenInsets insets{{{16, 8, 16, 8}}};
    for (unsigned rotation = 0; rotation < 4; ++rotation) {
      renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
      for (const auto position : {ReaderStatusBarPosition::Top, ReaderStatusBarPosition::Bottom}) {
        std::array<int, 4> before{};
        for (const bool custom : {false, true}) {
          insets.cornerInsets = custom ? std::array<uint8_t, 2>{{80, 56}} : std::array<uint8_t, 2>{{24, 40}};
          renderer.setViewableInsets(insets);
          renderer.clearScreen();
          GUI.drawReaderStatusBar(renderer, position, content, &config);
          std::array<int, 4> bounds{{renderer.getScreenWidth(), renderer.getScreenHeight(), -1, -1}};
          for (int y = 0; y < renderer.getScreenHeight(); ++y)
            for (int x = 0; x < renderer.getScreenWidth(); ++x)
              if (renderer.isPixelBlack(x, y)) {
                bounds[0] = std::min(bounds[0], x);
                bounds[1] = std::min(bounds[1], y);
                bounds[2] = std::max(bounds[2], x);
                bounds[3] = std::max(bounds[3], y);
              }
          if (!custom)
            before = bounds;
          else
            valid &= bounds[0] > before[0] && bounds[2] < before[2] && bounds[1] == before[1] && bounds[3] == before[3];
          capture(std::string("calibration-corners-") +
                  (position == ReaderStatusBarPosition::Top ? "top-" : "bottom-") + (custom ? "custom-" : "default-") +
                  std::to_string(rotation));
        }
      }
    }
    renderer.setViewableInsets(original);
    renderer.setOrientation(orientation);
    LOG_INF("SMOKE", "Corner clearance moves bar items horizontally only: %s", valid ? "passed" : "failed");
    return valid;
  }
  static bool statusBarOrigin(RenderLock& lock) {
    const auto original = renderer.getViewableInsets();
    const auto orientation = renderer.getOrientation();
    const auto theme = SETTINGS.uiTheme;
    bool valid = true;
    for (const auto& insets :
         {ScreenInsets{}, ScreenInsets{{{0, 0, 0, 0}}}, ScreenInsets{{{15, 6, 3, 3}}}, ScreenInsets{{{4, 3, 3, 3}}}}) {
      renderer.setViewableInsets(insets);
      for (const auto variant :
           {CrossPointSettings::CLASSIC, CrossPointSettings::LYRA, CrossPointSettings::ROUNDEDRAFF}) {
        SETTINGS.uiTheme = variant;
        UITheme::getInstance().reload();
        for (const auto rotation :
             {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise, GfxRenderer::PortraitInverted}) {
          renderer.setOrientation(rotation);
          const int expected = UITheme::getTopStatusBarY(renderer);
          const auto check = [&](const char* screen, Activity& activity) {
            renderer.setOrientation(rotation);  // activity exits restore the saved orientation
            BaseTheme::takeLastDisplayStatusBarOriginY();
            activity.onEnter();
            activity.render(std::move(lock));
            const int actual = BaseTheme::takeLastDisplayStatusBarOriginY();
            activity.onExit();
            LOG_INF("SMOKE", "Status bar origin screen=%s theme=%d rotation=%d top=%d actual=%d expected=%d", screen,
                    static_cast<int>(variant), static_cast<int>(rotation), insets.edges[0], actual, expected);
            if (actual != expected) {
              LOG_ERR("SMOKE", "Status bar origin mismatch on %s: %d, reader row is %d", screen, actual, expected);
              valid = false;
            }
          };
          HomeActivity home(renderer, mappedInputManager);
          check("Home", home);
          SettingsActivity settings(renderer, mappedInputManager);
          check("Settings", settings);
          FileBrowserActivity files(renderer, mappedInputManager, "/books");
          check("FileBrowser", files);
          AlertActivity alert(renderer, mappedInputManager);
          check("Alert", alert);
          OptionSelectionActivity options(renderer, mappedInputManager, "Options", StrId::STR_SCREEN_CALIBRATION,
                                          {"A", "B"}, 0);
          check("OptionSelection", options);
          if (rotation == GfxRenderer::PortraitInverted) {
            // Headers pushed below the top hint gutter keep the bar on their own row.
            renderer.setOrientation(rotation);
            const Rect header = TouchHeaderBackButton::headerRect(
                renderer, mappedInputManager, UITheme::getInstance().getScreenSafeArea(renderer, true, false));
            BaseTheme::takeLastDisplayStatusBarOriginY();
            GUI.drawHeader(renderer, header, "");
            const int actual = BaseTheme::takeLastDisplayStatusBarOriginY();
            const int gutterExpected = header.y + expected - UITheme::getHeaderRect(renderer, 0).y;
            if (actual != gutterExpected || (UITheme::getTopStatusBarInset(renderer) >= 0 && actual < header.y)) {
              LOG_ERR("SMOKE", "Status bar origin below hint gutter: %d, expected %d (header %d)", actual,
                      gutterExpected, header.y);
              valid = false;
            }
          }
        }
      }
    }
    renderer.setViewableInsets(original);
    renderer.setOrientation(orientation);
    SETTINGS.uiTheme = theme;
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Calibration status bar origin consistency: %s", valid ? "passed" : "failed");
    return valid;
  }
  static bool lyraButtonHints(const StatusBarFeatureSmokeTest::Capture& capture) {
    if (mappedInputManager.hasTouchHardware()) return true;
    const auto theme = SETTINGS.uiTheme;
    const auto scale = SETTINGS.uiScale;
    const auto orientation = renderer.getOrientation();
    const auto insets = renderer.getViewableInsets();
    bool valid = true;
    constexpr int hintWidth = 92;
    const char* const labels[] = {"Download", "Seleziona", "Selectează", "Back"};
    for (const auto variant :
         {CrossPointSettings::LYRA, CrossPointSettings::LYRA_3_COVERS, CrossPointSettings::LYRA_CAROUSEL}) {
      SETTINGS.uiTheme = variant;
      for (const auto uiScale : {CrossPointSettings::UI_SCALE_SMALL, CrossPointSettings::UI_SCALE_LARGE}) {
        SETTINGS.uiScale = uiScale;
        UITheme::getInstance().reload();
        for (const bool calibrated : {false, true}) {
          renderer.setViewableInsets(calibrated ? ScreenInsets{{{32, 32, 32, 32}}} : ScreenInsets{});
          for (unsigned rotation = 0; rotation < 4; ++rotation) {
            renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
            renderer.clearScreen();
            GUI.drawButtonHints(renderer, labels[0], labels[1], labels[2], labels[3], true);
            valid &= renderer.getOrientation() == static_cast<GfxRenderer::Orientation>(rotation);
            renderer.setOrientation(GfxRenderer::Portrait);
            const bool wide = renderer.getScreenWidth() >= 528;
            constexpr int narrowPositions[] = {40, 136, 252, 348};
            constexpr int widePositions[] = {57, 153, 283, 379};
            const int* positions = wide ? widePositions : narrowPositions;
            const int hintHeight = 40;
            const int top = renderer.getScreenHeight() - UITheme::getButtonHintsBottomInset(renderer) - hintHeight;
            const int mid = top + hintHeight / 2;
            for (const char* label : labels) {
              const int width = renderer.getTextWidth(SMALL_FONT_ID, label);
              valid &= width > 0 && width <= hintWidth - 2;  // Leave at least the two border pixels.
            }
            for (int i = 0; i < 4; ++i) {
              // Both border edges are visible, and the glyphs remain inside them.
              const int left = positions[i];
              const int right = left + hintWidth - 1;
              valid &= renderer.isPixelBlack(left, mid) && renderer.isPixelBlack(right, mid);
              bool hasLabelInk = false;
              for (int y = top + 7; y < top + hintHeight - 7; ++y)
                for (int x = left + 5; x <= right - 5; ++x) hasLabelInk |= renderer.isPixelBlack(x, y);
              valid &= hasLabelInk;
              if (i != 3) {
                for (int y = top; y < top + hintHeight; ++y)
                  for (int x = right + 1; x < positions[i + 1]; ++x) valid &= !renderer.isPixelBlack(x, y);
              }
            }
            if (variant == CrossPointSettings::LYRA && uiScale == CrossPointSettings::UI_SCALE_LARGE && !calibrated &&
                (rotation == 0 || rotation == 2)) {
              renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
              capture("lyra-wide-button-hints-rotation-" + std::to_string(rotation));
            }
          }
        }
      }
    }
    SETTINGS.uiTheme = theme;
    SETTINGS.uiScale = scale;
    UITheme::getInstance().reload();
    renderer.setOrientation(orientation);
    renderer.setViewableInsets(insets);
    LOG_INF("SMOKE", "Lyra widened button hints and translated labels: %s", valid ? "passed" : "failed");
    return valid;
  }

  static bool keyboardAndHints(RenderLock& lock, const StatusBarFeatureSmokeTest::Capture& capture) {
    const auto original = renderer.getViewableInsets();
    const auto orientation = renderer.getOrientation();
    const auto theme = SETTINGS.uiTheme;
    bool valid = true;
    for (const auto variant : {CrossPointSettings::CLASSIC, CrossPointSettings::LYRA, CrossPointSettings::ROUNDEDRAFF,
                               CrossPointSettings::MINIMAL}) {
      SETTINGS.uiTheme = variant;
      UITheme::getInstance().reload();
      for (const bool custom : {false, true}) {
        renderer.setViewableInsets(custom ? ScreenInsets{{{32, 32, 32, 32}}} : ScreenInsets{});
        const int reserve = UITheme::getButtonHintsReserve(renderer);
        valid &= reserve == (mappedInputManager.hasTouchHardware() ? 0 : custom ? 72 : 43);
        for (unsigned rotation = 0; rotation < 4; ++rotation) {
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
          renderer.clearScreen();
          GUI.drawButtonHints(renderer, "Back", "OK", "Up", "Down", true);
          const auto* pixels = renderer.getFrameBuffer();
          const std::vector<uint8_t> frontOnly(pixels, pixels + renderer.getBufferSize());
          GUI.drawSideButtonHints(renderer, ">", "<");
          const bool drewSideHints = std::memcmp(frontOnly.data(), pixels, frontOnly.size()) != 0;
          const bool portrait = rotation == 0 || rotation == 2;
          valid &= drewSideHints == (portrait && !mappedInputManager.hasTouchHardware());
          if (custom) {
            const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
            // Outline endpoints use renderer's inclusive rectangle convention.
            // Every glyph and outline must be within these physical boundaries.
            for (int y = 0; y < height; ++y)
              for (int x = 0; x < width; ++x)
                if (renderer.isPixelBlack(x, y) && (x < 32 || x > width - 32 || y < 32 || y > height - 32))
                  valid = false;
            const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
            if (!mappedInputManager.hasTouchHardware()) {
              if (rotation == 0) valid &= safe.y + safe.height == height - reserve;
              if (rotation == 1) valid &= safe.x == reserve;
              if (rotation == 2) valid &= safe.y == reserve;
              if (rotation == 3) valid &= safe.x + safe.width == width - reserve;
            }
          }
          capture("calibration-hints-theme-" + std::to_string(static_cast<int>(variant)) +
                  (custom ? "-max32-rotation-" : "-default-rotation-") + std::to_string(rotation));
        }
      }
    }
    SETTINGS.uiTheme = theme;
    UITheme::getInstance().reload();
    renderer.setOrientation(GfxRenderer::Portrait);
    renderer.setViewableInsets(ScreenInsets{{{32, 32, 32, 32}}});
    {
      auto download = makeUniqueNoThrow<FontDownloadActivity>(renderer, mappedInputManager);
      if (!download) return false;
      download->manifestFamilies_ = makeUniqueNoThrow<FontDownloadActivity::ManifestFamily[]>(1);
      if (!download->manifestFamilies_) return false;
      download->manifestFamilyCount_ = 1;
      download->manifestFamilies_[0].name = "Installed font";
      download->manifestFamilies_[0].installed = true;
      download->state_ = FontDownloadActivity::FAMILY_LIST;
      applySharedUiTheme(download->app_, download->uiTarget_);
      download->app_.setScreen(&FontDownloadActivity::listScreen, download.get());
      valid &= download->rebuildListItems();
      if (download->listItemCount_ != 1) return false;
      valid &= !(download->listItems_[0].state & freeink::ui::StateDisabled);
      download->render(std::move(lock));
      capture("upstream-installed-font-selection");
    }
    auto keyboard =
        std::make_unique<KeyboardEntryActivity>(renderer, mappedInputManager, "Password", "", 64, InputType::Password);
    keyboard->onEnter();
    keyboard->text = "café";
    keyboard->cursorPos = keyboard->text.size();
    keyboard->passwordVisible = false;
    keyboard->cursorMode = false;
    valid &= keyboard->displayTextForCurrentState() == "***é";
    keyboard->render(std::move(lock));
    capture("upstream-password-utf8");
    keyboard->text.clear();
    keyboard->cursorPos = 0;
    keyboard->render(std::move(lock));
    const auto keys = keyboard->keyboardRect();
    const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    valid &= keys.x >= 32 && keys.right() <= renderer.getScreenWidth() - 32 && keys.bottom() <= safe.y + safe.height;
    valid &= keyboard->textFieldMargin() >= 32;
    const auto& metrics = UITheme::getInstance().getMetrics();
    const int fieldBottom = TouchHeaderBackButton::contentTop(renderer, mappedInputManager) +
                            metrics.verticalSpacing * 5 + metrics.keyboardVerticalOffset + keyboard->inputLineHeight;
    for (int y = fieldBottom; y < keys.y; ++y)
      for (int x = 0; x < renderer.getScreenWidth(); ++x)
        if ((x < 32 || x > renderer.getScreenWidth() - 32) && renderer.isPixelBlack(x, y)) valid = false;
    bool firstLetter = false, lastLetter = false, mode = false, ok = false;
    for (unsigned i = 0; i < keyboard->interactions.publishedCount(); ++i) {
      const auto& hit = keyboard->interactions.publishedData()[i];
      valid &= hit.rect.x >= 32 && hit.rect.right() <= renderer.getScreenWidth() - 32;
      valid &= hit.rect.bottom() <= safe.y + safe.height;
      const int16_t value = hit.value;
      firstLetter |= value == 'q';
      lastLetter |= value == 'p';
      mode |= value == freeink::ui::QWERTY_KEY_MODE;
      ok |= value == freeink::ui::QWERTY_KEY_ENTER;
#if CROSSINK_APP_CAP_TOUCH
      if (mappedInputManager.hasTouchHardware() && (value == 'q' || value == 'p')) {
        mappedInputManager.simulatorInjectTouchDown(hit.rect.x + hit.rect.width / 2, hit.rect.y + hit.rect.height / 2);
        keyboard->loop();
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectTouchRelease(hit.rect.x + hit.rect.width / 2,
                                                       hit.rect.y + hit.rect.height / 2);
        keyboard->loop();
        mappedInputManager.simulatorClearInputFrame();
      }
#endif
    }
    valid &= firstLetter && lastLetter && mode && ok;
    if (mappedInputManager.hasTouchHardware())
      valid &= keyboard->text.find('q') != std::string::npos && keyboard->text.find('p') != std::string::npos;
    capture("calibration-password-keyboard-max32");
    for (const auto landscape : {GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(landscape);
      keyboard->render(std::move(lock));
      capture("calibration-keyboard-landscape-" + std::to_string(landscape));
    }
    renderer.setOrientation(GfxRenderer::Portrait);
    keyboard->onExit();
    auto fonts = std::make_unique<FontSelectionActivity>(renderer, mappedInputManager, nullptr);
    fonts->updateLayoutMetrics();
    const int customTop = fonts->afterHeader;
    const int customHeight = fonts->usableHeight;
    renderer.setViewableInsets(ScreenInsets{});
    fonts->updateLayoutMetrics();
    valid &= fonts->afterHeader < customTop && fonts->usableHeight > customHeight;
    renderer.setViewableInsets(original);
    renderer.setOrientation(orientation);
    LOG_INF("SMOKE", "Calibration front/side hints, keyboard edge keys, font picker resume: %s",
            valid ? "passed" : "failed");
    return valid;
  }
  static bool timePickerHit(const FrontlightTimePickerActivity& picker, const int16_t value,
                            freeink::ui::Interaction& hit) {
    bool found = false;
    for (unsigned i = 0; i < picker.keyboardInteractions.publishedCount(); ++i) {
      const auto& key = picker.keyboardInteractions.publishedData()[i];
      if (key.rect.x < 32 || key.rect.y < 32 || key.rect.right() > renderer.getScreenWidth() - 32 ||
          key.rect.bottom() > renderer.getScreenHeight() - 32)
        return false;
      if (key.value == value) {
        hit = key;
        found = true;
      }
    }
    // Include the fixed time fields and backspace artwork, which do not all
    // publish active touch targets until a numeric entry is pending.
    for (int y = 0; y < renderer.getScreenHeight(); ++y)
      for (int x = 0; x < renderer.getScreenWidth(); ++x)
        if (renderer.isPixelBlack(x, y) &&
            (x < 32 || y < 32 || x > renderer.getScreenWidth() - 32 || y > renderer.getScreenHeight() - 32))
          return false;
    return found;
  }
  static bool timePickerHourIsTwelve(const FrontlightTimePickerActivity& picker) { return picker.hour12 == 12; }
  static bool txt(RenderLock& lock) {
    const char* path = "/books/calibration.txt";
    auto file = Storage.open(path, O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) return false;
    constexpr char line[] = "Screen calibration keeps this paragraph visible and preserves its reading position.\n";
    for (int i = 0; i < 600; ++i)
      if (file.write(reinterpret_cast<const uint8_t*>(line), sizeof(line) - 1) != sizeof(line) - 1) return false;
    file.close();
    auto book = std::make_unique<Txt>(path, "/.crosspoint");
    if (!book->load()) return false;
    book->setupCacheDir();
    TxtReaderActivity reader(renderer, mappedInputManager, std::move(book), 1);
    reader.render(std::move(lock));
    if (reader.totalPages < 3) return false;
    reader.currentPage = 2;
    const auto offset = reader.pageOffsets[reader.currentPage];
    const auto original = renderer.getViewableInsets();
    auto changed = original;
    changed.adjust(1, 1);
    changed.adjust(3, 1);
    const int width = reader.viewportWidth;
    renderer.setViewableInsets(changed);
    reader.render(std::move(lock));
    if (reader.cachedViewableInsets != changed || reader.viewportWidth != width - 2) return false;
    const int left = reader.cachedOrientedMarginLeft;
    changed.adjust(3, 1);
    changed.adjust(1, -1);
    renderer.setViewableInsets(changed);
    reader.render(std::move(lock));
    if (reader.viewportWidth != width - 2 || reader.cachedOrientedMarginLeft != left + 1 ||
        reader.pageOffsets[reader.currentPage] > offset ||
        (reader.currentPage + 1 < reader.totalPages && reader.pageOffsets[reader.currentPage + 1] <= offset))
      return false;
    renderer.setViewableInsets(original);
    return true;
  }
  static std::optional<uint32_t> epubOffset;
  static int epubWidth;
  static bool epubReady(const EpubReaderActivity& reader) {
    return reader.section && !reader.section->isBuilding() && !reader.pendingRelayoutReposition;
  }
  static bool reflowEpub(EpubReaderActivity& reader) {
    {
      RenderLock lock;
      reader.section->currentPage = std::min(1, reader.section->pageCount - 1);
      epubOffset = reader.section->getVisibleTextOffsetForPage(reader.section->currentPage);
      epubWidth = reader.buildViewportWidth;
      auto changed = renderer.getViewableInsets();
      changed.adjust(1, 1);
      changed.adjust(3, 1);
      renderer.setViewableInsets(changed);
    }
    reader.endGlobalSettingsEdit();
    RenderLock lock;
    return !reader.section && reader.cachedVisibleTextOffset == epubOffset;
  }
  static bool reflowedEpub(const EpubReaderActivity& reader) {
    const int page = reader.section->currentPage;
    const auto start = reader.section->getVisibleTextOffsetForPage(page);
    const auto next =
        page + 1 < reader.section->pageCount ? reader.section->getVisibleTextOffsetForPage(page + 1) : std::nullopt;
    return reader.buildViewportWidth == epubWidth - 2 && epubOffset && start && *start <= *epubOffset &&
           (!next || *next > *epubOffset);
  }
};
std::optional<uint32_t> ScreenCalibrationSmokeTest::epubOffset;
int ScreenCalibrationSmokeTest::epubWidth = 0;

struct ReaderMenuOrientationSmokeTest {
  template <typename Reader>
  static bool resetCounter(Reader& reader, const std::string& cache) {
    if (!Storage.ensureDirectoryExists(cache.c_str())) return false;
    reader.stats = BookReadingStats::load(cache);
    reader.stats.totalReadingSeconds = 3600;
    if (!reader.stats.save(cache) || !BookReadingStats::remove(cache)) return false;
    const auto reset = BookReadingStats::load(cache);
    if (reset.counterId.bytes == StatsCounterId{}.bytes) return false;
    reader.resetCurrentBookStatsAfterDelete();
    if (reader.stats.totalReadingSeconds != 0 || reader.stats.counterId.bytes != reset.counterId.bytes) return false;
    reader.stats.totalReadingSeconds = 60;
    if (!reader.stats.save(cache)) return false;
    const auto saved = BookReadingStats::load(cache);
    return saved.totalReadingSeconds == 60 && saved.counterId.bytes == reset.counterId.bytes;
  }
  static bool resetCounters() {
    auto epub = std::make_unique<Epub>("/books/counter.epub", "/.crosspoint");
    const auto epubCache = epub->getCachePath();
    EpubReaderActivity epubReader(renderer, mappedInputManager, std::move(epub),
                                  EpubReaderActivity::BookReaderSettingsData{}, 1);
    if (!resetCounter(epubReader, epubCache)) return false;
    auto xtc = std::make_unique<Xtc>("/books/counter.xtc", "/.crosspoint");
    const auto xtcCache = xtc->getCachePath();
    XtcReaderActivity xtcReader(renderer, mappedInputManager, std::move(xtc), 1);
    return resetCounter(xtcReader, xtcCache);
  }
  template <typename Reader>
  static OptionPopup& popup(Reader& reader) {
    return reader.quickActionsPopup;
  }
};

namespace {

enum class SmokeStep : uint8_t {
  Start,
  HomeReaderReader,
  HomeReaderNested,
  HomeReaderConfirmation,
  HomeReaderTrigger,
  HomeReaderUnwound,
  HomeReaderReturnedHome,
  HomeReaderNonReaderParent,
  HomeReaderNonReaderNested,
  HomeReaderNonReaderHome,
  BackHomeReader,
  BackHomeNested,
  BackHomeReturnedReader,
  BackHomeReturnedHome,
  NavigationLongReader,
  NavigationLongHeld,
  NavigationLongReleased,
  NavigationPicker,
  Home,
  FileBrowser,
  FileBrowserSettings,
  Library,
  StatsUploadEntry,
  SyncServerCaptureBottom,
  SyncServerCaptureUnsupported,
  SyncServerCaptureStats,
  SyncServerCaptureFileTransfer,
  StatsUploadReturn,
  StatsUploadEmptyDone,
  KeptPositionDone,
  MatchingChangeDone,
  RecentLibrary,
  Settings,
  SideButtons,
  ReaderMenu,
  Sleep,
  Reader,
  ReaderInput,
  CompletionReturnedHome,
  CompletionReaderRestored,
  StatusBarReaderSettings,
  StatusBarReaderReturned,
  CarouselHome,
  FrontlightLayout,
  FrontlightLayoutRendered,
  ThemeHome,
  ThemeSettings,
  ThemeReturned,
  ThemeFresh,
  StatusBarEditor,
  StatusBarPicker,
  Done,
};

class HomeReaderSmokeActivity final : public Activity {
 public:
  HomeReaderSmokeActivity(const char* activityName, const bool reader, GfxRenderer& renderer,
                          MappedInputManager& mappedInput, const bool bookReader = false)
      : Activity(activityName, renderer, mappedInput), reader(reader), bookReader(bookReader) {}

  bool isReaderActivity() const override { return reader; }
  bool isBookReaderActivity() const override { return bookReader; }

 private:
  bool reader;
  bool bookReader;
};

// Stands in for a reader hosting Reading Stats: its result handler must run
// before the sync replaces the stack, even when it pushes another screen.
bool statsParentHandlerRan = false;
bool secondSyncStarted = false;

class StatsParentSmokeActivity final : public Activity {
 public:
  StatsParentSmokeActivity(GfxRenderer& renderer, MappedInputManager& input)
      : Activity("StatsParent", renderer, input) {}

  void onEnter() override {
    Activity::onEnter();
    startActivityForResult(
        std::make_unique<BookStatsActivity>(renderer, mappedInput, "Fixture", std::string{}, BookReadingStats{}, -1.0f,
                                            false, 0, GlobalReadingStats{}),
        [this](const ActivityResult&) {
          // Same as EpubReaderActivity importing edits, then reopening its menu.
          statsParentHandlerRan = activityManager.hasDeferredReplace();
          startActivityForResult(
              std::make_unique<ConfirmationActivity>(renderer, mappedInput, "Pushed by parent", "Pushed by parent"),
              [](const ActivityResult&) {});
        });
  }
  void loop() override {}
  void render(RenderLock&&) override {
    renderer.clearScreen();
    renderer.displayBuffer();
  }
};

class EntryRenderSmokeActivity final : public Activity {
  std::atomic<bool> ready{false};
  std::atomic<unsigned> renders{0};

  static void check(bool passed, const char* message) {
    if (passed) return;
    LOG_ERR("SMOKE", "%s", message);
    std::_Exit(1);
  }

 public:
  EntryRenderSmokeActivity(GfxRenderer& renderer, MappedInputManager& input)
      : Activity("EntryRenderSmoke", renderer, input) {}

  void onEnter() override {
    Activity::onEnter();
    requestUpdate(true);
    delay(80);
    check(renders == 0, "Activity rendered before entry state was ready");
    ready = true;
    check(requestUpdateAndWait() == RequestUpdateResult::Rendered, "Entry loading render was rejected");
    check(renders > 0, "Entry loading screen was not rendered");
    ready = false;
    const unsigned previous = renders;
    requestUpdate(true);
    delay(80);
    check(renders == previous, "Asynchronous render ran while entry resumed initialization");
    ready = true;
    requestUpdate();
    LOG_INF("SMOKE", "Entry render isolation and synchronous short-note popup passed");
  }

  void render(RenderLock&&) override {
    check(ready, "Render observed incomplete entry state");
    renderer.clearScreen();
    static const char* const options[] = {"Cancel", "Save"};
    const OptionLabels labels(options, 2,
                              [](const void* owner, size_t i) { return static_cast<const char* const*>(owner)[i]; });
    GUI.drawOptionPopup(renderer, "Popup regression", labels, 0, false, nullptr, nullptr, false, -1,
                        "Note:", "Short note.");
    ++renders;
    renderer.displayBuffer();
  }
};

class NavigationPickerSmokeActivity final : public Activity {
  OptionPopup popup;

 public:
  NavigationPickerSmokeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("NavigationPicker", renderer, mappedInput) {}
  void onEnter() override {
    Activity::onEnter();
    const auto setting = buildShortcutSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::shortPwrBtn, "shortPwrBtn",
                                              ShortcutOptionCatalog::PowerButton);
    std::vector<std::string> labels;
    labels.reserve(setting.enumValues.size());
    for (const auto label : setting.enumValues) labels.emplace_back(I18N.get(label));
    popup.show(StrId::STR_SHORT_PWR_BTN, labels, labels.size() - 2, [](int) {});
    requestUpdate();
  }
  void render(RenderLock&&) override {
    renderer.clearScreen();
    popup.processRender(renderer, mappedInput);
  }
};

// While armed, network reboot requests are recorded here instead of relaunching the simulator,
// so a scenario can check the boot target and keep driving the same process.
struct CapturedNetworkRestart {
  bool armed = false;
  int count = 0;
  uint32_t target = 0;
  uint32_t payload = 0;
} capturedNetworkRestart;

class SimulatorSmokeTest {
 public:
  void tick() {
    if (!enabled()) return;

    try {
      if (std::getenv("CROSSINK_SIMULATOR_SMOKE_TOUCH_AVAILABILITY")) {
        tickTouchAvailability();
        return;
      }
      static bool checkedSpaces = false;
      if (!checkedSpaces && std::getenv("CROSSINK_SIMULATOR_SMOKE_UNICODE_SPACES")) {
        checkedSpaces = true;
        verifyUnicodeSpaces();
      }
      tickImpl();
    } catch (const std::exception& e) {
      fail("Unhandled exception: %s", e.what());
    } catch (...) {
      fail("Unhandled non-standard exception");
    }
  }

 private:
  void tickTouchAvailability() {
#if CROSSINK_APP_CAP_TOUCH
    // Change the simulated hardware readiness without navigation or input.
    // Exercise the real Home render and activity loop, as with EEGO's async init.
    struct TouchAvailabilityHome : Activity {
      HomeActivity home{::renderer, mappedInputManager};
      unsigned renders = 0;
      bool renderedTouch = false;
      TouchAvailabilityHome() : Activity("Home", ::renderer, mappedInputManager) {}
      bool isHomeActivity() const override { return true; }
      void onEnter() override { home.onEnter(); }
      void onExit() override { home.onExit(); }
      void render(RenderLock&& lock) override {
        ++renders;
        renderedTouch = mappedInputManager.hasTouchHardware();
        home.render(std::move(lock));
      }
    };
    static TouchAvailabilityHome* home = nullptr;
    static unsigned phase = 0;
    static unsigned priorRenders = 0;
    static unsigned stableTicks = 0;
    static unsigned long started = millis();
    if (millis() - started > 15000) fail("Touch availability did not refresh Home");
    if (phase == 0) {
      {
        RenderLock lock;
        SETTINGS.uiTheme = CrossPointSettings::UI_THEME::DASHBOARD;
        UITheme::getInstance().reload();
        BoardConfig::selectDevice(BoardConfig::Board::XteinkX4);
      }
      auto activity = std::make_unique<TouchAvailabilityHome>();
      home = activity.get();
      activityManager.replaceActivity(std::move(activity));
      ++phase;
      return;
    }
    RenderLock lock;
    if (phase == 1) {
      if (!home->renders || home->renderedTouch) return;
      if (UITheme::getInstance().getMetrics().buttonHintsHeight <= 0) fail("Missing button fallback");
      captureStatusBarScreen("dashboard-touch-starting");
      priorRenders = home->renders;
      BoardConfig::selectDevice(BoardConfig::Board::Sticky);
      ++phase;
    } else if (phase == 2) {
      if (home->renders == priorRenders || !home->renderedTouch) return;
      if (UITheme::getInstance().getMetrics().buttonHintsHeight != 0) fail("Touch retained hint space");
      captureStatusBarScreen("dashboard-touch-ready");
      priorRenders = home->renders;
      ++phase;
    } else if (phase == 3) {
      if (home->renders != priorRenders) fail("Unchanged touch readiness repeated a render");
      if (++stableTicks < 5) return;
      BoardConfig::selectDevice(BoardConfig::Board::XteinkX4);
      ++phase;
    } else {
      if (home->renders == priorRenders || home->renderedTouch) return;
      captureStatusBarScreen("dashboard-touch-unavailable");
      LOG_INF("SMOKE", "Simulator smoke test passed: touch availability refresh and button fallback");
      std::_Exit(0);
    }
#else
    fail("Touch availability regression requires a touch simulator");
#endif
  }

  static void verifyFrontlightTouchRecovery() {
#if CROSSINK_APP_CAP_TOUCH
    if (!deviceUsesGlobalTouchscreenLock()) fail("Touch recovery regression requires the Picco touch-lock policy");
    for (const bool reader : {false, true}) {
      for (const bool inheritedRecovery : {false, true}) {
        SETTINGS.disableReaderTouchscreen = 0;
        mappedInputManager.setReaderMode(reader);
        mappedInputManager.setTouchscreenRecoveryOverride(inheritedRecovery);
        auto panel = std::make_unique<FrontlightPanelActivity>(renderer, mappedInputManager);
        panel->onEnter();
        if (!reader && !inheritedRecovery) {
          activityManager.requestUpdateAndWait();
          RenderLock lock;
          panel->render(std::move(lock));
        }
        panel->simulatorActivateQuickAction(4);
        if (!reader && !inheritedRecovery) {
          RenderLock lock;
          captureStatusBarScreen("picco-touch-disabled-recovery-hint");
        }
        if (!SETTINGS.disableReaderTouchscreen || !mappedInputManager.hasTouch())
          fail("Frontlight panel lost touch after disabling it");
        mappedInputManager.simulatorInjectTouchDown(100, 100);
        mappedInputManager.simulatorInjectTouchRelease(100, 100);
        int x = 0, y = 0;
        if (!mappedInputManager.wasScreenTapped(x, y)) fail("Frontlight recovery blocked a real touch event");
        mappedInputManager.simulatorClearInputFrame();
        panel->simulatorActivateQuickAction(4);
        if (SETTINGS.disableReaderTouchscreen) fail("Frontlight panel could not re-enable touch");
        panel->simulatorActivateQuickAction(4);
        panel->onExit();
        if (!SETTINGS.disableReaderTouchscreen || mappedInputManager.hasTouch() != inheritedRecovery ||
            mappedInputManager.isTouchscreenRecoveryOverrideEnabled() != inheritedRecovery)
          fail("Frontlight panel did not restore the outer touch-lock state");
      }
    }
    mappedInputManager.setReaderMode(false);
    mappedInputManager.setTouchscreenRecoveryOverride(false);
    using Action = ButtonShortcutController::ChordAction;
    using Event = ButtonShortcutController::Event;
    for (const auto action : {Action::Disabled, Action::RotateFlip, Action::ToggleTouchscreen}) {
      for (const bool releaseUpFirst : {false, true}) {
        SETTINGS.disableReaderTouchscreen = 1;
        ButtonShortcutController controller;
        const auto result = controller.updateUpDown(1, true, true, action, true);
        if (result.event != Event::TouchscreenEscapeHatch || !dispatchButtonShortcut(result) ||
            SETTINGS.disableReaderTouchscreen || !mappedInputManager.hasTouch())
          fail("Up + Down did not restore touch outside the reader");
        if (controller.updateUpDown(2, true, true, action, false).event != Event::None ||
            controller.updateUpDown(3, !releaseUpFirst, releaseUpFirst, action, false).event != Event::None ||
            !controller.updateUpDown(4, false, false, action, false).consumeInput)
          fail("Recovery chord repeated or leaked a button release");
        SETTINGS.disableReaderTouchscreen = 1;
        if (!SETTINGS.loadFromFile() || SETTINGS.disableReaderTouchscreen)
          fail("Recovered touch setting did not survive a reload");
      }
    }
    // A reader without its own menu still opens recovery Settings instead of
    // silently changing the user's touch preference (the TXT/Markdown path).
    activityManager.replaceActivity(
        std::make_unique<HomeReaderSmokeActivity>("TouchRecoveryReader", true, renderer, mappedInputManager));
    activityManager.loop();
    SETTINGS.disableReaderTouchscreen = 1;
    if (!dispatchButtonShortcut({Event::TouchscreenEscapeHatch, true}) || !SETTINGS.disableReaderTouchscreen)
      fail("Reader recovery changed the touchscreen preference");
    activityManager.loop();
    if (!activityManager.isCurrentActivityNamed("Settings") || !mappedInputManager.hasTouch())
      fail("Reader recovery Settings is not usable");
    LOG_INF("SMOKE", "Simulator smoke test passed: frontlight touch recovery and outside-reader Up + Down");
    std::_Exit(0);
#else
    fail("Touch recovery regression requires touch hardware");
#endif
  }

  static void verifyUnicodeSpaces() {
    RenderLock lock;
    // Deliberately omit every special space while providing a visible replacement.
    static const EpdUnicodeInterval intervals[] = {{0x20, 0x20, 0}, {'M', 'M', 1}, {0xFFFD, 0xFFFD, 2}};
    static const EpdGlyph glyphs[] = {{0, 0, 80, 0, 0, 0, 0}, {8, 8, 320, 0, 8, 8, 0}, {8, 8, 160, 0, 8, 8, 0}};
    static const uint8_t bitmap[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    static const EpdFontData data = [] {
      EpdFontData value{};
      value.bitmap = bitmap;
      value.glyph = glyphs;
      value.intervals = intervals;
      value.intervalCount = 3;
      value.ascender = 8;
      return value;
    }();
    static const EpdFont face(&data);
    constexpr int fontId = -2009;
    const EpdFontFamily family(&face);
    renderer.insertFont(fontId, family);
    const auto blank = [&] {
      const auto* buffer = renderer.getFrameBuffer();
      return std::all_of(buffer, buffer + renderer.getBufferSize(), [](uint8_t byte) { return byte == 0xFF; });
    };
    for (const uint32_t cp :
         {0x00A0u, 0x1680u, 0x2000u, 0x2001u, 0x2002u, 0x2003u, 0x2004u, 0x2005u, 0x2006u, 0x2007u, 0x2008u,
          0x2009u, 0x200Au, 0x200Bu, 0x2028u, 0x2029u, 0x202Fu, 0x205Fu, 0x2060u, 0x2063u, 0x3000u, 0xFEFFu}) {
      char text[5]{};
      *utf8AppendCodepoint(text, cp) = 0;
      int32_t advance = 0;
      int top = -1;
      const int expected = fp4::toPixel(family.getSpaceAdvanceX(cp));
      if (!renderer.getCodepointMetrics(fontId, cp, EpdFontFamily::REGULAR, advance, top) ||
          advance != family.getSpaceAdvanceX(cp) || top != 0 ||
          renderer.getTextAdvanceX(fontId, text, EpdFontFamily::REGULAR) != expected)
        fail("Unicode space metrics mismatch U+%04X", cp);
      renderer.clearScreen();
      renderer.drawText(fontId, 40, 40, text);
      renderer.drawTextRotated90CW(fontId, 40, 200, text);
      const int scaled = renderer.drawScaledCodepoint(fontId, cp, EpdFontFamily::REGULAR, 40, 80, 512);
      if (scaled != fp4::toPixel(advance * 2) || !blank()) fail("Unicode space painted ink U+%04X", cp);
      // A following glyph must land exactly after the measured blank advance.
      char followed[8]{};
      char* end = utf8AppendCodepoint(followed, cp);
      *end++ = 'M';
      *end = 0;
      renderer.drawText(fontId, 40, 40, followed);
      if (!renderer.isPixelBlack(40 + expected, 40)) fail("Unicode space cursor mismatch U+%04X", cp);
    }
    renderer.clearScreen();
    renderer.drawScaledCodepoint(fontId, 0x2603, EpdFontFamily::REGULAR, 40, 80, 256);
    if (blank()) fail("Unicode spaces suppressed an unrelated missing-glyph box");
    static const EpdUnicodeInterval oghamInterval[] = {{0x1680, 0x1680, 1}};
    static const EpdFontData oghamData = [] {
      auto value = data;
      value.intervals = oghamInterval;
      value.intervalCount = 1;
      return value;
    }();
    static const EpdFont oghamFace(&oghamData);
    renderer.removeFont(fontId);
    renderer.insertFont(fontId, EpdFontFamily(&oghamFace));
    renderer.clearScreen();
    renderer.drawText(fontId, 40, 40, "\xE1\x9A\x80");
    if (blank() || renderer.getTextAdvanceX(fontId, "\xE1\x9A\x80", EpdFontFamily::REGULAR) != 20)
      fail("Native Ogham stemline or advance was lost");
    renderer.clearScreen();
    renderer.drawScaledCodepoint(fontId, 0x1680, EpdFontFamily::REGULAR, 40, 80, 512);
    if (blank()) fail("Scaled native Ogham stemline was lost");
    renderer.removeFont(fontId);
    renderer.clearScreen();
    LOG_INF("SMOKE", "Unicode space metrics, blank rendering, rotation and scaling passed");
  }

  enum class ScriptActionType : uint8_t {
    Press,
    Release,
    HomeTap,
    HomeLongPress,
    ConfigureSearchShortcut,
    ConfigureChapterShortcuts,
    RestoreChapterShortcuts,
    ConfigureChapterHomeDoubleTap,
    WaitForChapterSelection,
    WaitForMenuLongPress,
    ConfigureHomeButtonPowerLock,
    WaitForPowerLongPress,
    AssertHomeButtonDisabled,
    AssertHomeButtonEnabled,
    AssertTouchscreenDisabled,
    AssertTouchscreenEnabled,
    AssertTtfProfileNative,
    OpenSmokeBook,
    OpenHomeSwipeScreen,
    OpenBackSwipeBrowser,
    AssertBackSwipeBrowser,
    OpenFrontlightSettings,
    ClearFrontlightSyncBook,
    PrepareFrontlightSync,
    OpenFrontlightSync,
    CheckFrontlightSync,
    DisableReadingStats,
    EnableReadingStats,
    DisableReaderTouch,
    EnableReaderTouch,
    TouchDown,
    TouchDrawerHandle,
    TouchReaderDrawerAction,
    TouchFrontlightQuickAction,
    TouchReaderTopDrawerHome,
    TouchMove,
    TouchRelease,
    AssertReaderMenu,
    AssertSettingsNavigation,
    AssertMenuNavigation,
    WaitForSettingsCategory,
    CaptureMenuNavigation,
    AssertAboutTopIndex,
    WaitForNavigationHold,
    AssertActivity,
    Render
  };

  struct ScriptAction {
    ScriptActionType type;
    MappedInputManager::Button button;
    const char* label;
    int settleFrames;
    int x;
    int y;
  };

  uint8_t savedChapterShortcuts[7]{};
  uint32_t lastInjectedHomeAt = 0;
  bool reopenedRuledLayout = false;
  SmokeStep step = SmokeStep::Start;
  int settleFrames = 0;
  const char* activeStepName = nullptr;
  std::vector<ScriptAction> inputScript;
  size_t scriptIndex = 0;
  unsigned libraryRefreshPass = 0;
  uint16_t libraryBaselineBooks = 0;
  SmokeStep inputCompletionStep = SmokeStep::Done;
  unsigned carouselCachePass = 0;
  std::filesystem::file_time_type carouselCacheWrittenAt;
  std::filesystem::file_time_type carouselSecondWrittenAt;
  uint64_t carouselCacheHash = 0;
  uint64_t carouselScreenHash = 0;
  unsigned frontlightLayoutPass = 0;
  unsigned supportPhase = 0;
  std::string priorSupportExport;
  unsigned filenameFontPhase = 0;
  unsigned filenameFontErrorPhase = 0;
  unsigned hyphenationPhase = 0;
  unsigned aboutPhase = 0;
  unsigned aboutPass = 0;
  unsigned releaseNotesPhase = 0;
  unsigned releaseNotesWait = 0;
  unsigned releaseNotesPass = 0;
  int releaseNotesPortraitPages = 0;
  int releaseNotesPortraitWidth = 0;
  std::vector<uint8_t> releaseNotesHintStrip;
  uint32_t aboutSnapshotUptime = 0;
  unsigned homeThemePass = 0;
  unsigned calibrationPhase = 0;
  unsigned receiveFolderPhase = 0;
  unsigned receiveFolderPass = 0;
  bool receiveFolderReturned = false;
  bool receiveFolderCancelled = false;
  std::string receiveFolderResult;
  unsigned calibrationPickerPass = 0;
  int calibrationPickerResult = -1;
  ScreenInsets calibrationExpected;
  Activity* calibrationResumedHome = nullptr;
  std::string calibrationStoragePath;
  uint64_t homeThemeScreenHash = 0;
  std::string homeThemeBookPath;

  uint8_t homeReaderReaderKind = 0;
  uint8_t homeReaderCancelledMask = 0;
  Activity* homeReaderSmokeReader = nullptr;
  bool homeReaderConfirmationAccepted = false;
  bool backHomeChildCancelled = false;
  uint8_t navigationLongPass = 0;
  uint8_t savedNavigationMenu = 0;
  uint8_t savedNavigationBack = 0;
  unsigned long navigationPressAt = 0;
  Activity* navigationExpected = nullptr;

  void prepareRecentLibrary() {
    SETTINGS.librarySortMethod = 4;
    SETTINGS.librarySortDescending = 1;
    SETTINGS.libraryUseMetadata = 1;
    SETTINGS.libraryShowTxt = 1;
    SETTINGS.libraryHideFinishedBooks = 0;
    for (int i = 0; i < 20; ++i) {
      const std::string path = "/books/recent-smoke-" + std::to_string(i) + ".txt";
      if (!Storage.writeFile(path.c_str(), "Recent Library smoke fixture")) fail("Cannot create recent fixture");
      RECENT_BOOKS.addOrUpdateBook(path, "Title " + std::to_string(i), "Author " + std::to_string(i), "");
    }
    Storage.remove(library::libraryIndexPath());
    library::invalidateLibraryIndex();
  }

  static const char* homeReaderSmokeReaderName(const uint8_t kind) {
    switch (kind) {
      case 0:
        return "EpubReader";
      case 1:
        return "TxtReader";
      default:
        return "XtcReader";
    }
  }

  static void verifyDictionaryElisions() {
    Dictionary::setLookupDictPathOverride("/dictionary-smoke/dict");
    static constexpr const char* cases[][2] = {
        {"l'histoire", "histoire"}, {"l’inspecteur", "inspecteur"},
        {"d'histoire", "histoire"}, {"qu'après", "après"},
        {"QU’Après", "après"},      {"Lʼécole", "école"},
        {"l’école", "école"},       {"j'aime", "aime"},
        {"n’aime", "aime"},         {"m'aime", "aime"},
        {"s’aime", "aime"},         {"t'aime", "aime"},
        {"c’est", "est"},
    };
    for (const auto& entry : cases) {
      bool matchedStem = false;
      const auto result = Dictionary::locateWithStemVariants(Dictionary::cleanWord(entry[0]), &matchedStem);
      if (!result.found || result.readError || result.headword != entry[1] || !matchedStem)
        fail("French dictionary lookup failed: %s -> %s", entry[0], entry[1]);
    }
    bool matchedStem = true;
    const auto exact = Dictionary::locateWithStemVariants("d'accord", &matchedStem);
    if (!exact.found || exact.headword != "d'accord" || matchedStem)
      fail("Exact dictionary headword must take priority over elision");
    for (const char* word : {"don't", "aujourd’hui", "l'", "qu’", "élèves"}) {
      const auto variants = Dictionary::getStemVariants(word);
      if (!variants.empty()) fail("Unexpected dictionary variant for %s", word);
    }
    const auto nameVariants = Dictionary::getStemVariants("O'Brien");
    if (std::find(nameVariants.begin(), nameVariants.end(), "brien") != nameVariants.end() ||
        std::find(nameVariants.begin(), nameVariants.end(), "Brien") != nameVariants.end())
      fail("Unrecognized apostrophe prefix was stripped");
    const auto stems = Dictionary::getStemVariants("running");
    if (std::find(stems.begin(), stems.end(), "run") == stems.end()) fail("English stemming regressed");
    const DictLookupCallbacks cancelled{nullptr, nullptr, [](void*) { return true; }};
    if (Dictionary::locateWithStemVariants("l'histoire", &matchedStem, cancelled).found)
      fail("Cancelled dictionary lookup returned a match");
    Dictionary::clearLookupDictPathOverride();
    LOG_INF("SMOKE", "Simulator smoke test passed: French dictionary elisions and exact-match priority");
    std::_Exit(0);
  }

  static void tickHomeKeyNavigation() {
#if CROSSINK_SCALABLE_FONTS
    static unsigned step = 0;
    static unsigned long nextAt = 0;
    static Activity* reader = nullptr;
    static bool returnedFontResult = false;
    constexpr unsigned long settle = 1200;  // Includes Home double-tap window and the next activity loop.
    if (millis() < nextAt) return;
    auto tapHome = [] {
      if constexpr (deviceUsesMetalioFrontButtons()) {
        for (const auto type : {SDL_KEYDOWN, SDL_KEYUP}) {
          SDL_Event event{};
          event.type = type;
          event.key.keysym.scancode = SDL_SCANCODE_H;
          if (SDL_PushEvent(&event) != 1) fail("Cannot inject the Metalio Home key");
        }
      } else {
        simulatorHomeKeyInput.injectTap();
      }
    };
    switch (step++) {
      case 0:
        if (!mappedInputManager.hasHomeKey()) fail("Home-key navigation fixture requires a Home key");
        SETTINGS.homeButtonInReaderEnabled = true;
        SETTINGS.homeButtonTapAction = CrossPointSettings::HOME_BUTTON_BACK_HOME;
        activityManager.goToSettings();
        break;
      case 1:
        if (!activityManager.isCurrentActivityNamed("Settings")) fail("Global Settings did not open");
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<TtfRenderOptionsActivity>(renderer, mappedInputManager, "", false),
            [](const ActivityResult& result) {
              returnedFontResult = std::holds_alternative<TtfRenderOptionsResult>(result.data);
            });
        break;
      case 2:
        if (!activityManager.isCurrentActivityNamed("TtfRenderOptions")) fail("Font rendering settings did not open");
        tapHome();
        break;
      case 3:
        if (!activityManager.isCurrentActivityNamed("Settings") || !returnedFontResult)
          fail("Back/Home did not back out of font rendering with its result");
        tapHome();
        break;
      case 4: {
        if (!activityManager.isHomeActivity()) fail("Back/Home from Global Settings did not return Home");
        const char* path = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
        if (!path || !Storage.exists(path)) fail("Home-key reader fixture is missing");
        activityManager.goToReader(path, true);
        break;
      }
      case 5:
        reader = activityManager.simulatorCurrentActivity();
        if (!reader || !reader->isBookReaderActivity() || !activityManager.openReaderMenuFromShortcut())
          fail("Cannot open the reader drawer");
        break;
      case 6:
        if (!activityManager.isCurrentActivityNamed("EpubReaderDrawer")) fail("The EPUB drawer did not open");
        tapHome();
        break;
      case 7:
        if (activityManager.simulatorCurrentActivity() != reader)
          fail("Back/Home from the drawer did not return to the open book");
        SETTINGS.homeButtonTapAction = CrossPointSettings::HOME_READER;
        if (!activityManager.openReaderMenuFromShortcut()) fail("Cannot reopen the reader drawer");
        break;
      case 8:
        if (!activityManager.isCurrentActivityNamed("EpubReaderDrawer")) fail("The EPUB drawer did not reopen");
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<TtfRenderOptionsActivity>(renderer, mappedInputManager, "", true),
            [](const ActivityResult& result) {
              returnedFontResult = result.isCancelled && std::holds_alternative<TtfRenderOptionsResult>(result.data);
            });
        returnedFontResult = false;
        break;
      case 9:
        if (!activityManager.isCurrentActivityNamed("TtfRenderOptions")) fail("Nested font settings did not open");
        tapHome();
        break;
      case 10:
        if (activityManager.simulatorCurrentActivity() != reader || !returnedFontResult)
          fail("Home/Reader did not unwind nested settings to the existing book");
        tapHome();
        break;
      case 11:
        if (!activityManager.isHomeActivity()) fail("Home/Reader from the open book did not return Home");
        LOG_INF("SMOKE", "Physical Back/Home and Home/Reader passed: settings, font options, drawer and reader");
        std::_Exit(0);
      default:
        fail("Unexpected Home-key navigation smoke step");
    }
    nextAt = millis() + settle;
#else
    fail("Home-key navigation fixture requires scalable fonts");
#endif
  }

  static bool enabled() { return std::getenv("CROSSINK_SIMULATOR_SMOKE_TEST") != nullptr; }

  static int pageTurnCount() {
    const char* raw = std::getenv("CROSSINK_SIMULATOR_SMOKE_PAGE_TURNS");
    if (raw == nullptr || raw[0] == '\0') {
      return 2;
    }
    return std::max(0, std::atoi(raw));
  }

  static bool landscapeReaderRequested() {
    const char* raw = std::getenv("CROSSINK_SIMULATOR_SMOKE_LANDSCAPE_READER");
    return raw != nullptr && raw[0] != '\0' && raw[0] != '0';
  }

  static void applyRequestedTheme() {
    const char* raw = std::getenv("CROSSINK_SIMULATOR_SMOKE_THEME");
    if (raw == nullptr || raw[0] == '\0') {
      return;
    }

    const int theme = std::atoi(raw);
    if (theme < 0 || theme >= CrossPointSettings::UI_THEME_COUNT) {
      fail("Invalid smoke test theme index: %d", theme);
    }

    SETTINGS.uiTheme = static_cast<uint8_t>(theme);
    UITheme::getInstance().reload();
    LOG_INF("SMOKE", "Using theme index %d", theme);
  }

  static void verifyGestureShortcutChanges() {
    JsonDocument original;
    SETTINGS.toJson(original);
    using C = CrossPointSettings;
    const auto all = getSettingsList();
    for (const auto& setting : getBaseSettingsList()) {
      if (settingKeyIs(setting, "touchReaderControls") || settingKeyIs(setting, "longPressButtonBehavior"))
        fail("Retired setting still in shared device/web catalog");
    }
    for (const uint8_t legacyMode :
         {C::OFF, C::CHAPTER_SKIP, C::FONT_SIZE_CHANGE, C::ORIENTATION_CHANGE, C::ORIENTATION_FLIP}) {
      JsonDocument old;
      old["touchReaderControls"] = 0;
      old["longPressButtonBehavior"] = legacyMode;
      old["pageTurnGesture"] = C::SWIPE_ONLY;
      old["previousPageGesture"] = C::INVERTED_TAP;
      SETTINGS.fromJson(old.as<JsonVariantConst>());
      const uint8_t left = legacyMode == C::CHAPTER_SKIP         ? C::SIDE_PREVIOUS_CHAPTER
                           : legacyMode == C::FONT_SIZE_CHANGE   ? C::SIDE_DECREASE_FONT
                           : legacyMode == C::ORIENTATION_FLIP   ? C::SIDE_ROTATE_FLIP
                           : legacyMode == C::ORIENTATION_CHANGE ? C::SIDE_ROTATE_CLOCKWISE
                                                                 : uint8_t{C::IGNORE};
      const uint8_t right = legacyMode == C::CHAPTER_SKIP         ? C::SIDE_NEXT_CHAPTER
                            : legacyMode == C::FONT_SIZE_CHANGE   ? C::SIDE_INCREASE_FONT
                            : legacyMode == C::ORIENTATION_FLIP   ? C::SIDE_ROTATE_FLIP
                            : legacyMode == C::ORIENTATION_CHANGE ? C::SIDE_ROTATE_COUNTERCLOCKWISE
                                                                  : uint8_t{C::IGNORE};
      if (SETTINGS.frontButtonLeftLong != left || SETTINGS.frontButtonRightLong != right ||
          SETTINGS.disablePageTurnGestures || SETTINGS.pageTurnGesture != C::SWIPE_ONLY ||
          SETTINGS.previousPageGesture != C::INVERTED_TAP)
        fail("Legacy front/touch migration failed");
      old["frontButtonLeftLong"] = C::LIBRARY;
      SETTINGS.fromJson(old.as<JsonVariantConst>());
      if (SETTINGS.frontButtonLeftLong != C::LIBRARY || SETTINGS.frontButtonRightLong != right)
        fail("Partial front migration replaced explicit choice");
      JsonDocument saved;
      SETTINGS.toJson(saved);
      if (!saved["touchReaderControls"].isNull() || !saved["longPressButtonBehavior"].isNull())
        fail("Retired settings exported again");
      SETTINGS.fromJson(saved.as<JsonVariantConst>());
      if (SETTINGS.frontButtonLeftLong != C::LIBRARY || SETTINGS.frontButtonRightLong != right)
        fail("Front assignments did not survive round trip");
    }
    for (const auto catalog :
         {ShortcutOptionCatalog::PowerButton, ShortcutOptionCatalog::ButtonChord, ShortcutOptionCatalog::LongPress,
          ShortcutOptionCatalog::HomeButton, ShortcutOptionCatalog::SideButton}) {
      const auto setting = buildShortcutSetting(StrId::STR_LONG_PRESS_ACTION, &C::shortPwrBtn, "test", catalog);
      const auto raw = shortcutRawValue(catalog, C::TOGGLE_PAGE_TURN_GESTURES);
      if (gpio.hasTouch() &&
          (raw == SHORTCUT_OPTION_UNAVAILABLE ||
           std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw) == setting.enumRawValues.end()))
        fail("Page gesture shortcut missing from catalog");
    }
    std::filesystem::create_directories("fs_/page-button-end");
    for (const char* name : {"a.epub", "b.epub"}) {
      const auto path = std::filesystem::path("fs_/page-button-end") / name;
      FILE* file = std::fopen(path.c_str(), "wb");
      if (!file) fail("Cannot create page-button end-menu fixture");
      std::fclose(file);
    }
    // Page-only buttons should respond before release, exactly once per press.
    SETTINGS.frontButtonLeftLong = SETTINGS.frontButtonRightLong = C::IGNORE;
    SETTINGS.sideButtonUpLong = SETTINGS.sideButtonDownLong = C::IGNORE;
    SETTINGS.sideButtonUpShort = C::PREVIOUS_PAGE;
    SETTINGS.sideButtonDownShort = C::PAGE_TURN;
    mappedInputManager.setReaderMode(true);
    for (const auto button : {MappedInputManager::Button::Left, MappedInputManager::Button::Right,
                              MappedInputManager::Button::Up, MappedInputManager::Button::Down}) {
      ReaderButtonShortcuts tracker;
      const auto action = (button == MappedInputManager::Button::Left || button == MappedInputManager::Button::Up)
                              ? C::PREVIOUS_PAGE
                              : C::PAGE_TURN;
      for (const unsigned long start : {100UL, 2000UL}) {
        mappedInputManager.simulatorInjectPress(button);
        const auto result = tracker.update(mappedInputManager, start);
        if (!result.consumed || !result.triggered || result.longPress || result.action != action)
          fail("Page-only button did not fire on press");
        mappedInputManager.simulatorClearInputFrame();
        if (tracker.update(mappedInputManager, start + 1000).triggered) fail("Page-only hold repeated");
        mappedInputManager.simulatorInjectRelease(button);
        // End-of-book menus run before the reader tracker: they must not see
        // the release from the page turn that opened them.
        EndOfBookOptions suggestions(renderer);
        suggestions.loadOnce("/page-button-end/a.epub");
        if (!suggestions.menuActive()) fail("Page-button end-menu fixture has no suggestions");
        mappedInputManager.setMenuMode(true);
        if (suggestions.handleMenuInput(mappedInputManager,
                                        mappedInputManager.wasReleased(MappedInputManager::Button::Confirm),
                                        nullptr) != EndOfBookOptions::Action::None)
          fail("Page-button release moved the end-of-book menu");
        mappedInputManager.setMenuMode(false);
        if (mappedInputManager.wasReleased(button) || tracker.update(mappedInputManager, start + 1100).triggered)
          fail("Page-only release was not swallowed");
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.update();
        if (tracker.update(mappedInputManager, start + 1200).triggered) fail("Page-only release repeated");
      }
      mappedInputManager.simulatorInjectPress(button);
      mappedInputManager.simulatorClearInputFrame();
      ReaderButtonShortcuts freshTracker;
      if (freshTracker.update(mappedInputManager, 4000).triggered) fail("Already-held button fired on reader entry");
      mappedInputManager.simulatorInjectRelease(button);
      if (freshTracker.update(mappedInputManager, 4100).triggered) fail("Untracked release fired a shortcut");
      mappedInputManager.simulatorClearInputFrame();
    }
    // Non-page shortcuts still wait for release even without a long action.
    SETTINGS.sideButtonUpShort = C::LIBRARY;
    ReaderButtonShortcuts nonPageTracker;
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Up);
    if (nonPageTracker.update(mappedInputManager, 100).triggered) fail("Non-page shortcut fired on press");
    mappedInputManager.simulatorClearInputFrame();
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Up);
    const auto nonPage = nonPageTracker.update(mappedInputManager, 200);
    if (!nonPage.triggered || nonPage.longPress || nonPage.action != C::LIBRARY)
      fail("Non-page shortcut did not fire on release");
    mappedInputManager.simulatorClearInputFrame();
    static_assert(ReaderUtils::SKIP_HOLD_MS == 600);
    SETTINGS.frontButtonLeftLong = C::LIBRARY;
    SETTINGS.frontButtonRightLong = C::FORCE_REFRESH;
    mappedInputManager.setReaderMode(true);
    for (const auto button : {MappedInputManager::Button::Left, MappedInputManager::Button::Right}) {
      ReaderButtonShortcuts tracker;
      mappedInputManager.simulatorInjectPress(button);
      auto result = tracker.update(mappedInputManager, 100);
      if (result.triggered || !result.consumed) fail("Front shortcut fired on press");
      mappedInputManager.simulatorClearInputFrame();
      if (tracker.update(mappedInputManager, 699).triggered) fail("Front hold fired before 600 ms");
      result = tracker.update(mappedInputManager, 700);
      if (!result.triggered || !result.longPress || !result.front ||
          result.action != (button == MappedInputManager::Button::Left ? C::LIBRARY : C::FORCE_REFRESH))
        fail("Independent front long action failed");
      if (tracker.update(mappedInputManager, 2000).triggered) fail("Front hold repeated");
      mappedInputManager.suppressNextFrontRelease(button);
      if (mappedInputManager.isPressed(button)) fail("Front hold leaked into shortcut destination");
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectRelease(button);
      if (mappedInputManager.wasReleased(button) || tracker.update(mappedInputManager, 2100).triggered)
        fail("Front hold leaked a release/page turn");
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectPress(button);
      tracker.update(mappedInputManager, 2200);
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectRelease(button);
      result = tracker.update(mappedInputManager, 2300);
      if (!result.triggered || result.longPress ||
          result.action != (button == MappedInputManager::Button::Left ? C::PREVIOUS_PAGE : C::PAGE_TURN))
        fail("Short page turn lost after front long action");
      mappedInputManager.simulatorClearInputFrame();
    }
    for (const auto trigger : {QuickLockTrigger::FrontLeftLong, QuickLockTrigger::FrontRightLong}) {
      ButtonShortcutController lock;
      lock.toggleQuickLock(100, trigger);
      const bool left = trigger == QuickLockTrigger::FrontLeftLong;
      if (lock.tryUnlockFront(200, left, left, false, !left, !left, false, 700)) fail("Front unlocked on press");
      if (!lock.tryUnlockFront(900, left, false, false, !left, false, false, 700) || lock.isQuickLocked())
        fail("Front Quick Lock could not unlock");
    }
    QuickActions::applyTrigger(SETTINGS, QuickActions::Trigger::FrontLeftLong);
    QuickActions::synchronize(SETTINGS);
    if (SETTINGS.frontButtonLeftLong != C::QUICK_ACTIONS) fail("Front Quick Actions trigger lost");
    QuickActions::applyTrigger(SETTINGS, QuickActions::Trigger::FrontRightLong);
    if (SETTINGS.frontButtonLeftLong != C::IGNORE || SETTINGS.frontButtonRightLong != C::QUICK_ACTIONS)
      fail("Front Quick Actions exclusivity failed");
#if CROSSINK_APP_CAP_TOUCH
    SETTINGS.pageTurnGesture = SETTINGS.previousPageGesture = C::TAP_AND_SWIPE;
    SETTINGS.disablePageTurnGestures = 0;
    const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
    for (const bool paused : {false, true}) {
      if (paused && !dispatchShortcutAction(C::TOGGLE_PAGE_TURN_GESTURES)) fail("Cannot pause page gestures");
      for (const bool locked : {false, true}) {
        SETTINGS.disableReaderTouchscreen = locked;
        mappedInputManager.simulatorInjectTouchDown(w / 2, h * 3 / 4);
        mappedInputManager.simulatorInjectTouchRelease(w / 2, h / 4);
        if (ReaderUtils::isTouchMenuGesture(mappedInputManager) != !locked) fail("Reader menu gate regression");
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectTouchDown(w / 2, 1);
        mappedInputManager.simulatorInjectTouchRelease(w / 2, h / 2);
        if (mappedInputManager.wasReaderLightPanelGesture() != !locked) fail("Frontlight gate regression");
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectTouchDown(w * 3 / 4, h / 2);
        mappedInputManager.simulatorInjectTouchRelease(w * 3 / 4, h / 2);
        const auto tap = ReaderUtils::detectTouchPageTurn(renderer, mappedInputManager);
        if (tap.tapped != !locked || tap.next != (!locked && !paused)) fail("Page pause blocked other taps");
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectTouchDown(w * 3 / 4, h / 2);
        mappedInputManager.simulatorInjectTouchRelease(w / 4, h / 2);
        const auto swipe = ReaderUtils::detectTouchPageTurn(renderer, mappedInputManager);
        if (swipe.next != (!locked && !paused)) fail("Page swipe pause regression");
        mappedInputManager.simulatorClearInputFrame();
      }
    }
    if (!dispatchShortcutAction(C::TOGGLE_PAGE_TURN_GESTURES) || SETTINGS.disablePageTurnGestures ||
        SETTINGS.pageTurnGesture != C::TAP_AND_SWIPE)
      fail("Cannot restore page gestures");
#endif
    mappedInputManager.setReaderMode(false);
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    LOG_INF("SMOKE", "Gesture shortcut migration, catalogs, gates, front releases and lock checks passed");
  }

  static void verifyMixedPageGestures() {
#if CROSSINK_APP_CAP_TOUCH
    if (!gpio.hasTouch()) return;
    const uint8_t savedNext = SETTINGS.pageTurnGesture;
    const uint8_t savedPrevious = SETTINGS.previousPageGesture;
    const int width = renderer.getScreenWidth();
    const int height = renderer.getScreenHeight();
    const int y = height / 2;
    mappedInputManager.setReaderMode(true);
    for (uint8_t next = 0; next < CrossPointSettings::PAGE_TURN_GESTURE_COUNT; ++next) {
      for (uint8_t previous = 0; previous < CrossPointSettings::PAGE_TURN_GESTURE_COUNT; ++previous) {
        SETTINGS.pageTurnGesture = next;
        SETTINGS.previousPageGesture = previous;
        const bool inverted = next == CrossPointSettings::INVERTED_TAP || previous == CrossPointSettings::INVERTED_TAP;
        const bool nextTap = next == CrossPointSettings::TAP_AND_SWIPE || next == CrossPointSettings::TAP_ONLY ||
                             next == CrossPointSettings::INVERTED_TAP;
        const bool previousTap = previous == CrossPointSettings::TAP_AND_SWIPE ||
                                 previous == CrossPointSettings::TAP_ONLY ||
                                 previous == CrossPointSettings::INVERTED_TAP;
        for (const int tapY : {0, height / 10, y, height * 9 / 10, height - 1}) {
          for (const int x : {0, width / 3 - 1, width / 3, width * 2 / 3 - 1, width * 2 / 3, width - 1}) {
            mappedInputManager.simulatorInjectTouchDown(x, tapY);
            mappedInputManager.simulatorInjectTouchRelease(x, tapY);
            const auto result = ReaderUtils::detectTouchPageTurn(renderer, mappedInputManager);
            const bool nextZone = inverted ? x < width * 2 / 3 : x >= width / 3;
            const bool expectedNext = nextTap && (!previousTap || nextZone);
            const bool expectedPrevious = previousTap && (!nextTap || !nextZone);
            if (!result.tapped || result.next != expectedNext || result.prev != expectedPrevious) {
              fail("Mixed page tap mismatch: next=%u previous=%u x=%d", next, previous, x);
            }
            mappedInputManager.simulatorClearInputFrame();
          }
        }
        for (const bool right : {false, true}) {
          const int startX = right ? 1 : width - 2;
          const int endX = right ? width - 2 : 1;
          mappedInputManager.simulatorInjectTouchDown(startX, y);
          mappedInputManager.simulatorInjectTouchMove(endX, y);
          mappedInputManager.simulatorInjectTouchRelease(endX, y);
          const auto result = ReaderUtils::detectTouchPageTurn(renderer, mappedInputManager);
          const uint8_t mode = right ? previous : next;
          const bool expected = (mode == CrossPointSettings::TAP_AND_SWIPE || mode == CrossPointSettings::SWIPE_ONLY);
          if (result.next != (!right && expected) || result.prev != (right && expected) ||
              (right && !expected && mappedInputManager.wasReleased(MappedInputManager::Button::Back))) {
            fail("Mixed page swipe mismatch: next=%u previous=%u right=%d", next, previous, right);
          }
          mappedInputManager.simulatorClearInputFrame();
        }
      }
    }
    // Real vertical swipes must never also produce a page tap.
    for (const bool fromTop : {false, true}) {
      const int startY = fromTop ? 1 : height - 2;
      const int endY = fromTop ? height / 2 : height / 4;
      mappedInputManager.simulatorInjectTouchDown(width / 2, startY);
      mappedInputManager.simulatorInjectTouchRelease(width / 2, endY);
      const auto swipe = ReaderUtils::detectTouchPageTurn(renderer, mappedInputManager);
      if (swipe.tapped || swipe.prev || swipe.next ||
          !(fromTop ? (mappedInputManager.wasLightPanelGesture() || mappedInputManager.wasMenuGesture())
                    : mappedInputManager.wasBottomEdgeUpSwipe()))
        fail("Vertical edge swipe leaked into a page turn or lost its gesture");
      mappedInputManager.simulatorClearInputFrame();
    }
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto orientation = renderer.getOrientation();
    if (!StatusBarFeatureSmokeTest::tapRouting()) fail("Reader status-bar tap routing failed");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    renderer.setOrientation(orientation);
    SETTINGS.pageTurnGesture = savedNext;
    SETTINGS.previousPageGesture = savedPrevious;
    mappedInputManager.setReaderMode(false);
    LOG_INF("SMOKE", "All 25 mixed page gesture combinations passed, including edge taps and vertical swipes");
#endif
  }

  static void verifyStatusBarSettings() {
    JsonDocument original;
    SETTINGS.toJson(original);
    const HalClock originalClock = halClock;
    halClock = HalClock{};  // Simulate a failed RTC probe during settings loading.
    for (const int clock : {0, 1}) {
      JsonDocument legacy;
      legacy.set(original);
      legacy.remove("displayStatusBar");
      legacy["showClockOutsideReader"] = clock;
      SETTINGS.fromJson(legacy.as<JsonVariantConst>());
      if (SETTINGS.displayStatusBar.slots[1] != (clock ? ReaderStatusBarItem::Clock : ReaderStatusBarItem::Empty) ||
          SETTINGS.displayStatusBar.slots[2] != ReaderStatusBarItem::Battery)
        fail("Display clock migration failed");
    }
    // Hide Battery % (Never / In Reader / Always) migrates into per-bar battery styles once.
    using Style = ReaderStatusBarBatteryStyle;
    constexpr Style expectedReader[] = {Style::IconAndPercent, Style::IconOnly, Style::IconOnly};
    constexpr Style expectedDisplay[] = {Style::IconAndPercent, Style::IconAndPercent, Style::IconOnly};
    for (const uint8_t hide : {0, 1, 2}) {
      JsonDocument legacy;
      legacy.set(original);
      legacy.remove("displayBatteryStyle");
      legacy["readerStatusBars"]["top"].remove("battery");
      legacy["readerStatusBars"]["bottom"].remove("battery");
      legacy["hideBatteryPercentage"] = hide;
      SETTINGS.fromJson(legacy.as<JsonVariantConst>());
      if (SETTINGS.topReaderStatusBar.batteryStyle != expectedReader[hide] ||
          SETTINGS.bottomReaderStatusBar.batteryStyle != expectedReader[hide] ||
          SETTINGS.displayStatusBar.batteryStyle != expectedDisplay[hide])
        fail("Battery style migration failed for hideBatteryPercentage=%u", hide);
      JsonDocument migrated;
      SETTINGS.toJson(migrated);
      migrated["hideBatteryPercentage"] = 0;  // A stale legacy key must not override saved styles.
      SETTINGS.fromJson(migrated.as<JsonVariantConst>());
      if (SETTINGS.bottomReaderStatusBar.batteryStyle != expectedReader[hide] ||
          SETTINGS.displayStatusBar.batteryStyle != expectedDisplay[hide])
        fail("Battery style did not survive a save round trip for hideBatteryPercentage=%u", hide);
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    SETTINGS.displayStatusBar.slots = {ReaderStatusBarItem::Date, ReaderStatusBarItem::Clock,
                                       ReaderStatusBarItem::Empty};
    SETTINGS.topReaderStatusBar.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::Clock;
    SETTINGS.bottomReaderStatusBar.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::Date;
    JsonDocument saved;
    SETTINGS.toJson(saved);
    if (!saved["showClockOutsideReader"].isNull()) fail("Obsolete clock setting was saved");
    SETTINGS.displayStatusBar = DisplayStatusBarConfig{};
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.displayStatusBar.slots[0] != ReaderStatusBarItem::Date ||
        SETTINGS.displayStatusBar.slots[1] != ReaderStatusBarItem::Clock ||
        SETTINGS.displayStatusBar.slots[2] != ReaderStatusBarItem::Empty)
      fail("Display slots did not survive reload");
    if (SETTINGS.topReaderStatusBar.slots[ReaderStatusBarConfig::CENTER] != ReaderStatusBarItem::Clock ||
        SETTINGS.bottomReaderStatusBar.slots[ReaderStatusBarConfig::CENTER] != ReaderStatusBarItem::Date)
      fail("Reader clock/date slots did not survive an unavailable RTC");
    halClock = originalClock;
    const auto display = buildGroupedDisplaySettingsList(getSettingsList());
    if (std::none_of(display.begin(), display.end(),
                     [](const auto& item) { return item.action == SettingAction::DisplayStatusBar; }))
      fail("Display status bar setting is missing");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    LOG_INF("SMOKE", "Display status bar migration and persistence passed");
  }

  static void captureStatusBarScreen(const char* name) {
    const char* output = std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES");
    if (!output) return;
    std::filesystem::create_directories(output);
    const auto path = std::filesystem::path(output) / (std::string(name) + ".pgm");
    FILE* image = std::fopen(path.c_str(), "wb");
    if (!image) fail("Cannot create status bar capture");
    const int width = renderer.getScreenWidth();
    const int height = renderer.getScreenHeight();
    std::fprintf(image, "P5\n%d %d\n255\n", width, height);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) std::fputc(renderer.isPixelBlack(x, y) ? 0 : 255, image);
    }
    std::fclose(image);
  }

#if CROSSINK_APP_DEVICE_METALIO_PLUS
  static void verifyMetalioSettingsTabs() {
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto orientation = renderer.getOrientation();
    const auto code = std::string(I18N.getCode());
    int taps = 0;
    for (uint8_t theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (uint8_t scale = 0; scale < CrossPointSettings::UI_SCALE_COUNT; ++scale) {
        SETTINGS.uiScale = scale;
        for (const auto rotation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                    GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
          renderer.setOrientation(rotation);
          SETTINGS.orientation = static_cast<uint8_t>(rotation);
          RenderLock lock;
          SettingsActivity settings(renderer, mappedInputManager);
          settings.onEnter();
          settings.render(std::move(lock));
          const int font = settings.simulatorSettingsTabFontId();
          if (scale == CrossPointSettings::UI_SCALE_SMALL && font != UI_10_FONT_ID)
            fail("Metalio Small Settings category font changed");
          if (scale == CrossPointSettings::UI_SCALE_LARGE && !settings.simulatorSettingsTabLabelsFit())
            fail("Metalio Settings categories do not fit: lang=%s theme=%u rotation=%u", code.c_str(), theme,
                 unsigned(rotation));
          if (scale == CrossPointSettings::UI_SCALE_LARGE && code == "EN" && font != UI_12_FONT_ID)
            fail("Metalio Large English categories did not use native 18 pt face: theme=%u rotation=%u font=%d", theme,
                 unsigned(rotation), font);
          LOG_INF("SMOKE", "Metalio Settings tabs lang=%s scale=%u theme=%u rotation=%u font=%d", code.c_str(), scale,
                  theme, unsigned(rotation), font);
          captureStatusBarScreen(("metalio-settings-tabs-" + code + "-theme-" + std::to_string(theme) + "-scale-" +
                                  std::to_string(scale) + "-rotation-" + std::to_string(rotation))
                                     .c_str());
          // Exercise all corners of each published region, not just the label.
          // Walk the four tabs at each point so every tap after the initial
          // one must actually change category (even when System resizes rail).
          for (int point = 0; point < 5; ++point) {
            for (int category = 0; category < 4; ++category) {
              const auto rect = settings.simulatorSettingsTabRect(category);
              if (rect.width <= 0 || rect.height <= 0) fail("Metalio Settings category has no touch target");
              if (scale == CrossPointSettings::UI_SCALE_LARGE &&
                  (rotation == GfxRenderer::Portrait || rotation == GfxRenderer::PortraitInverted) && rect.height < 77)
                fail("Metalio Large category band lacks vertical breathing room");
              const int x = point == 0 ? rect.x + rect.width / 2 : point == 1 || point == 3 ? rect.x : rect.right() - 1;
              const int y = point == 0 ? rect.y + rect.height / 2 : point <= 2 ? rect.y : rect.bottom() - 1;
              if (!settings.simulatorSettingsTabPointSafe(x, y, category))
                fail("Metalio tab target overlaps Back/row: tab=%d point=%d theme=%u scale=%u rotation=%u xy=%d,%d",
                     category, point, theme, scale, unsigned(rotation), x, y);
              mappedInputManager.simulatorInjectTouchDown(x, y);
              settings.loop();
              mappedInputManager.simulatorClearInputFrame();
              mappedInputManager.simulatorInjectTouchRelease(x, y);
              settings.loop();
              mappedInputManager.simulatorClearInputFrame();
              settings.render(std::move(lock));
              if (settings.simulatorCategoryIndex() != category)
                fail("Edge tap opened wrong Metalio category: tab=%d point=%d theme=%u scale=%u rotation=%u", category,
                     point, theme, scale, unsigned(rotation));
              ++taps;
            }
          }
          settings.onExit();
        }
      }
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    UITheme::getInstance().reload();
    renderer.setOrientation(orientation);
    LOG_INF("SMOKE", "Metalio Settings categories: %d real touch targets verified", taps);
  }
#endif

#if CROSSINK_APP_CAP_TOUCH
  static std::pair<int, int> homeCoverTouchPoint(const int coverIndex) {
    RenderLock lock;
    for (int y = 32; y < renderer.getScreenHeight() - 32; y += 4) {
      for (int x = 32; x < renderer.getScreenWidth() - 32; x += 4) {
        int index = -1;
        if (TouchRegistry::getInstance().hitTest(x, y, TouchRegistry::Cover, index) && index == coverIndex)
          return {x, y};
      }
    }
    fail("Home cover target %d is unavailable in theme %u", coverIndex, SETTINGS.uiTheme);
  }
#endif

  static void verifyHomeCoverMenus() {
#if CROSSINK_APP_CAP_TOUCH
    constexpr const char* firstPath = "/books/first-cover.txt";
    constexpr const char* secondPath = "/books/second-cover.txt";
    for (const char* path : {secondPath, firstPath}) {
      if (!Storage.writeFile(path, "Home cover fixture")) fail("Cannot write Home cover fixture");
      RECENT_BOOKS.addOrUpdateBook(path, path == firstPath ? "First book" : "Second book", {}, {},
                                   RecentBook::CoverState::Missing);
    }

    const auto frame = [] {
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
    };
    for (int theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      // The preceding theme may have opened a book. Re-establish MRU order so
      // the same first/second cover fixtures are exercised in every theme.
      for (const char* path : {secondPath, firstPath}) {
        RECENT_BOOKS.addOrUpdateBook(path, path == firstPath ? "First book" : "Second book", {}, {},
                                     RecentBook::CoverState::Missing);
      }
      SETTINGS.uiTheme = static_cast<uint8_t>(theme);
      UITheme::getInstance().reload();
      activityManager.replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInputManager, HomeMenuItem::NONE,
                                                                     HalDisplay::FAST_REFRESH, firstPath));
      frame();
      activityManager.requestUpdateAndWait();

      const bool multipleCovers = theme == CrossPointSettings::LYRA_3_COVERS ||
                                  theme == CrossPointSettings::LYRA_CAROUSEL || theme == CrossPointSettings::COVER_GRID;
      const auto [x, y] = homeCoverTouchPoint(multipleCovers ? 1 : 0);
      uint64_t coverGridBefore = 0;
      if (theme == CrossPointSettings::COVER_GRID) {
        RenderLock lock;
        coverGridBefore = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
      }

      if (theme == CrossPointSettings::LYRA_CAROUSEL) {
        mappedInputManager.simulatorInjectTouchDown(x, y);
        frame();
        mappedInputManager.simulatorInjectTouchMove(x, y + 70);
        frame();
        delay(525);
        frame();
        if (!activityManager.isCurrentActivityNamed("Home")) fail("Cover drag opened the book menu");
        mappedInputManager.simulatorInjectTouchRelease(x, y + 70);
        frame();
        // The carousel may have moved the side cover on the drag's touch-down.
        activityManager.replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInputManager, HomeMenuItem::NONE,
                                                                       HalDisplay::FAST_REFRESH, firstPath));
        frame();
        activityManager.requestUpdateAndWait();
      }

      mappedInputManager.simulatorInjectTouchDown(x, y);
      frame();
      delay(525);
      frame();
      const auto* menu = dynamic_cast<FileBrowserActionActivity*>(activityManager.simulatorCurrentActivity());
      if (!menu || menu->simulatorTitle() != (multipleCovers ? "Second book" : "First book"))
        fail("Hold opened the wrong book menu in theme %d", theme);

      mappedInputManager.simulatorInjectTouchRelease(x, y);
      frame();
      if (!activityManager.isCurrentActivityNamed("FileBrowserAction"))
        fail("Opening release activated or dismissed the book menu in theme %d", theme);

      activityManager.requestUpdateAndWait();
      {
        RenderLock lock;
        captureStatusBarScreen(("home-cover-menu-" + std::to_string(theme)).c_str());
      }

      if (theme == CrossPointSettings::CLASSIC) {
        Rect deleteRect;
        {
          RenderLock lock;
          deleteRect = menu->simulatorOptionRect(1);  // Rename, then Delete.
        }
        if (deleteRect.width <= 0 || deleteRect.height <= 0) fail("Delete is missing from the Home book menu");
        const int deleteX = deleteRect.x + deleteRect.width / 2;
        const int deleteY = deleteRect.y + deleteRect.height / 2;
        mappedInputManager.simulatorInjectTouchDown(deleteX, deleteY);
        frame();
        mappedInputManager.simulatorInjectTouchRelease(deleteX, deleteY);
        frame();
        if (!activityManager.isCurrentActivityNamed("Confirmation") || !Storage.exists(firstPath))
          fail("Home Delete did not ask for confirmation");
        mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Back);
        frame();
        mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
        frame();
        frame();
        if (!Storage.exists(firstPath)) fail("Cancelling Home Delete removed the book");
      } else {
        mappedInputManager.simulatorInjectTouchDown(0, 0);
        frame();
        mappedInputManager.simulatorInjectTouchRelease(0, 0);
        frame();
      }
      if (!activityManager.isCurrentActivityNamed("Home")) fail("Book menu did not return to Home in theme %d", theme);

      if (theme == CrossPointSettings::COVER_GRID) {
        activityManager.requestUpdateAndWait();
        {
          RenderLock lock;
          if (hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize()) != coverGridBefore)
            fail("Cover Grid retained the long-press highlight after dismissal");
        }
        mappedInputManager.simulatorInjectTouchDown(x, y);
        frame();
        mappedInputManager.simulatorInjectTouchRelease(x, y);
        frame();
        if (!activityManager.isReaderActivity() || activityManager.getCurrentBookPath() != secondPath)
          fail("Short tap stopped opening the selected Cover Grid book");
      }
#if CROSSINK_APP_METALIO_TOUCH_ROUTING
      // A fresh tap after both a modal dismissal and a Reader -> Home
      // transition must navigate on its first release, never on touch-down.
      if (!activityManager.isReaderActivity()) {
        activityManager.requestUpdateAndWait();
        const auto [coverX, coverY] = homeCoverTouchPoint(0);
        mappedInputManager.simulatorInjectTouchDown(coverX, coverY);
        frame();
        if (!activityManager.isCurrentActivityNamed("Home"))
          fail("Home opened a book before release in theme %d", theme);
        mappedInputManager.simulatorInjectTouchRelease(coverX, coverY);
        frame();
        if (!activityManager.isReaderActivity())
          fail("First tap after Home menu dismissal was lost in theme %d", theme);
      }
      activityManager.goHome();
      frame();
      activityManager.requestUpdateAndWait();
      const auto [coverX, coverY] = homeCoverTouchPoint(0);
      mappedInputManager.simulatorInjectTouchDown(coverX, coverY);
      frame();
      if (!activityManager.isCurrentActivityNamed("Home")) fail("Home opened a book before release in theme %d", theme);
      mappedInputManager.simulatorInjectTouchRelease(coverX, coverY);
      frame();
      if (!activityManager.isReaderActivity()) fail("First tap after exiting the reader was lost in theme %d", theme);
      // Flush reader exit / MRU metadata before the next theme restores its
      // original fixture titles.
      activityManager.goHome();
      frame();
      activityManager.requestUpdateAndWait();
#endif
    }
    LOG_INF("SMOKE", "Simulator smoke test passed: Home cover menus in all eight themes");
    std::_Exit(0);
#else
    fail("Home cover menus require a touch simulator");
#endif
  }

  static void verifyIntervalLayout() {
    RenderLock lock;
    applyRequestedTheme();
    const auto savedInsets = renderer.getViewableInsets();
    const auto savedOrientation = renderer.getOrientation();
    const auto savedScale = SETTINGS.uiScale;
    MappedInputManager input(gpio, renderer);
    input.setMenuMode(true);
    ButtonNavigator::setMappedInputManager(input);
    // Calibration moves the header. Absolute content coordinates must not
    // creep back in when device geometry or UI scale changes.
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                   GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      for (const uint8_t scale : {CrossPointSettings::UI_SCALE_SMALL, CrossPointSettings::UI_SCALE_LARGE}) {
        SETTINGS.uiScale = scale;
        for (const bool calibrated : {false, true}) {
          renderer.setViewableInsets(calibrated ? ScreenInsets{{{32, 16, 24, 12}}} : ScreenInsets{});
          IntervalSelectionActivity autoTurn(renderer, input, "AutoTurnLayout", StrId::STR_AUTO_TURN_INTERVAL_SECONDS,
                                             30, 5, 120, 1, 5, StrId::STR_NONE_OPT, true);
          autoTurn.onEnter();
          if (!SliderOrientationSmokeTest::clearsHeader(autoTurn))
            fail("Auto page turn overlaps header (orientation=%d scale=%d calibrated=%d)", orientation, scale,
                 calibrated);
          if (input.hasTouchHardware() && !SliderOrientationSmokeTest::routesTouches(autoTurn))
            fail("Auto page turn touch targets do not follow the controls (orientation=%d)", orientation);
          autoTurn.render(std::move(lock));
          captureStatusBarScreen(("auto-turn-" + std::to_string(orientation) + "-scale-" + std::to_string(scale) +
                                  (calibrated ? "-calibrated" : ""))
                                     .c_str());
          autoTurn.onExit();
#if CROSSINK_APP_CAP_TOUCH
          if (input.hasTouchHardware()) {
            IntervalSelectionActivity picker(renderer, input, "MarginLayout", StrId::STR_TOP_BOTTOM, 20, 5, 150, 1, 5,
                                             StrId::STR_NONE_OPT, false, false, false, false, StrId::STR_NONE_OPT,
                                             false, true, nullptr, 5, true);
            picker.onEnter();
            picker.render(std::move(lock));
            if (!SliderOrientationSmokeTest::checkPicker(picker)) fail("Reader settings step corner missed");
            picker.onExit();
            EpubReaderDrawerActivity drawer(renderer, input, {}, nullptr, 0.0f, 0, 0, false, false, false, false, false,
                                            false, false, false, true, true, 0, 0, 5, false);
            drawer.onEnter();
            for (const auto pane : {ReaderDrawerPane::Spacing, ReaderDrawerPane::Margins,
                                    ReaderDrawerPane::CharacterSpacing, ReaderDrawerPane::AutoPageTurn}) {
              SliderOrientationSmokeTest::open(drawer, pane, 0);
              drawer.render(std::move(lock));
              if (!SliderOrientationSmokeTest::checkDrawer(drawer))
                fail("Reader touch targets overlap or are missing (pane=%d orientation=%d scale=%d calibrated=%d)",
                     static_cast<int>(pane), orientation, scale, calibrated);
              if (!calibrated && orientation == GfxRenderer::Portrait)
                captureStatusBarScreen(
                    ("reader-slider-" + std::to_string(static_cast<int>(pane)) + "-scale-" + std::to_string(scale))
                        .c_str());
            }
            drawer.onExit();
          }
#endif
        }
      }
    }
    renderer.setViewableInsets(savedInsets);
    renderer.setOrientation(savedOrientation);
    SETTINGS.uiScale = savedScale;
    ButtonNavigator::setMappedInputManager(mappedInputManager);
  }

  static void verifyPageTurnHelpLayout() {
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto orientation = renderer.getOrientation();
    const auto theme = SETTINGS.uiTheme;
    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    SETTINGS.sideButtonOrientationAware = 1;
    SETTINGS.frontButtonOrientationAware = CrossPointSettings::FRONT_ORIENTATION_AWARE_NAV_BUTTONS;
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
    int continuationTaps = 0;
#endif
    for (uint8_t t = 0; t < CrossPointSettings::UI_THEME_COUNT; ++t) {
      SETTINGS.uiTheme = t;
      UITheme::getInstance().reload();
      for (uint8_t scale = 0; scale < CrossPointSettings::UI_SCALE_COUNT; ++scale) {
        SETTINGS.uiScale = scale;
        for (const auto rotation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                    GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
          renderer.setOrientation(rotation);
          SETTINGS.orientation = static_cast<uint8_t>(rotation);
          const auto advanceRows = [&](Activity& menu) {
            for (int i = 0; i < 3; ++i) {
              mappedInputManager.simulatorInjectRelease(
                  mappedInputManager.menuButton(MappedInputManager::Button::Down));
              menu.loop();
              mappedInputManager.simulatorClearInputFrame();
            }
          };
          RenderLock lock;
          SettingsActivity global(renderer, mappedInputManager);
          global.onEnter();
          global.simulatorOpenPageTurnDirections();
          global.render(std::move(lock));
          if (!global.simulatorPageTurnHelpFits())
            fail("Global Page Turn Directions help clipped: theme=%u scale=%u rotation=%u", t, scale,
                 unsigned(rotation));
          if (t == theme && scale == CrossPointSettings::UI_SCALE_LARGE)
            captureStatusBarScreen(("page-turn-help-global-" + std::to_string(rotation)).c_str());
          advanceRows(global);
          global.render(std::move(lock));
          if (!global.simulatorLastPageTurnRowVisible() || !global.simulatorPageTurnHelpFits())
            fail("Global Page Turn Directions last row not visible after scrolling");
          global.onExit();
          renderer.setOrientation(rotation);
          ControlsOptionsActivity reader(renderer, mappedInputManager);
          reader.onEnter();
          reader.simulatorOpenPageTurnDirections();
          reader.render(std::move(lock));
          if (!reader.simulatorPageTurnHelpFits())
            fail("Reader Page Turn Directions help clipped: theme=%u scale=%u rotation=%u", t, scale,
                 unsigned(rotation));
          if (t == theme && scale == CrossPointSettings::UI_SCALE_LARGE)
            captureStatusBarScreen(("page-turn-help-reader-" + std::to_string(rotation)).c_str());
          advanceRows(reader);
          reader.render(std::move(lock));
          if (!reader.simulatorLastPageTurnRowVisible() || !reader.simulatorPageTurnHelpFits())
            fail("Reader Page Turn Directions last row not visible after scrolling");
          reader.onExit();
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
          {
            for (const auto action : {SettingAction::ControlsTapsGestures, SettingAction::ControlsTwoFingerSwipe}) {
              const std::string suffix = action == SettingAction::ControlsTapsGestures ? "taps" : "swipe";
              const auto swipe = [&](Activity& menu, const bool up) {
                const int x = renderer.getScreenWidth() * 3 / 4;
                const int startY = renderer.getScreenHeight() * (up ? 3 : 1) / 4;
                const int endY = renderer.getScreenHeight() * (up ? 1 : 3) / 4;
                mappedInputManager.simulatorInjectTouchDown(x, startY);
                menu.loop();
                mappedInputManager.simulatorClearInputFrame();
                mappedInputManager.simulatorInjectTouchRelease(x, endY);
                menu.loop();
                mappedInputManager.simulatorClearInputFrame();
                menu.render(std::move(lock));
              };
              // Test the real touch hit target rather than calling the guide
              // action directly; the continuation can be a clipped preview.
              const auto tapContinuation = [&](auto& menu, const std::string& name) {
                const auto rect = menu.simulatorMetalioGestureContinuationRect();
                if (rect.width <= 0 || rect.height <= 0) return;
                if (t == theme) captureStatusBarScreen(name.c_str());
                const int x = rect.x + rect.width / 2;
                const int y = rect.y + rect.height / 2;
                mappedInputManager.simulatorInjectTouchDown(x, y);
                menu.loop();
                mappedInputManager.simulatorClearInputFrame();
                mappedInputManager.simulatorInjectTouchRelease(x, y);
                menu.loop();
                mappedInputManager.simulatorClearInputFrame();
                menu.render(std::move(lock));
                if (!menu.simulatorMetalioGestureFooterPage() || !menu.simulatorMetalioGestureGuideFits())
                  fail("Metalio gesture guide continuation tap did not open the full guide");
                ++continuationTaps;
                swipe(menu, false);
                if (menu.simulatorMetalioGestureFooterPage()) fail("Cannot return from the guide continuation");
              };
              renderer.setOrientation(rotation);
              SettingsActivity guideGlobal(renderer, mappedInputManager);
              guideGlobal.onEnter();
              guideGlobal.simulatorOpenMetalioGestureGuide(action);
              guideGlobal.render(std::move(lock));
              if (t == theme)
                captureStatusBarScreen(("metalio-guide-initial-global-" + suffix + "-" + std::to_string(rotation) +
                                        "-scale-" + std::to_string(scale))
                                           .c_str());
              tapContinuation(guideGlobal, "metalio-guide-more-global-" + suffix + "-" + std::to_string(rotation) +
                                               "-scale-" + std::to_string(scale));
              for (int i = 0; i < 16 && !guideGlobal.simulatorMetalioGestureGuideFits(); ++i) {
                mappedInputManager.simulatorInjectRelease(
                    mappedInputManager.menuButton(MappedInputManager::Button::Down));
                guideGlobal.loop();
                mappedInputManager.simulatorClearInputFrame();
                guideGlobal.render(std::move(lock));
              }
              if (!guideGlobal.simulatorMetalioGestureGuideFits()) fail("Metalio global gesture guide clipped");
              if (guideGlobal.simulatorMetalioGestureFooterPage()) {
                swipe(guideGlobal, false);
                if (guideGlobal.simulatorMetalioGestureFooterPage())
                  fail("Cannot swipe back from Metalio gesture guide");
                tapContinuation(guideGlobal, "metalio-guide-more-global-" + suffix + "-" + std::to_string(rotation) +
                                                 "-scale-" + std::to_string(scale));
                for (int i = 0; i < 16 && !guideGlobal.simulatorMetalioGestureGuideFits(); ++i)
                  swipe(guideGlobal, true);
                if (!guideGlobal.simulatorMetalioGestureGuideFits()) fail("Cannot swipe to Metalio gesture guide");
              }
              if (t == theme && scale == CrossPointSettings::UI_SCALE_LARGE)
                captureStatusBarScreen(("metalio-guide-global-" + suffix + "-" + std::to_string(rotation)).c_str());
              guideGlobal.onExit();
              renderer.setOrientation(rotation);
              ControlsOptionsActivity guideReader(renderer, mappedInputManager);
              guideReader.onEnter();
              guideReader.simulatorOpenMetalioGestureGuide(action);
              guideReader.render(std::move(lock));
              if (t == theme)
                captureStatusBarScreen(("metalio-guide-initial-reader-" + suffix + "-" + std::to_string(rotation) +
                                        "-scale-" + std::to_string(scale))
                                           .c_str());
              tapContinuation(guideReader, "metalio-guide-more-reader-" + suffix + "-" + std::to_string(rotation) +
                                               "-scale-" + std::to_string(scale));
              for (int i = 0; i < 16 && !guideReader.simulatorMetalioGestureGuideFits(); ++i) {
                mappedInputManager.simulatorInjectRelease(
                    mappedInputManager.menuButton(MappedInputManager::Button::Down));
                guideReader.loop();
                mappedInputManager.simulatorClearInputFrame();
                guideReader.render(std::move(lock));
              }
              if (!guideReader.simulatorMetalioGestureGuideFits()) fail("Metalio reader gesture guide clipped");
              if (guideReader.simulatorMetalioGestureFooterPage()) {
                swipe(guideReader, false);
                if (guideReader.simulatorMetalioGestureFooterPage())
                  fail("Cannot swipe back from Metalio gesture guide");
                tapContinuation(guideReader, "metalio-guide-more-reader-" + suffix + "-" + std::to_string(rotation) +
                                                 "-scale-" + std::to_string(scale));
                for (int i = 0; i < 16 && !guideReader.simulatorMetalioGestureGuideFits(); ++i)
                  swipe(guideReader, true);
                if (!guideReader.simulatorMetalioGestureGuideFits()) fail("Cannot swipe to Metalio gesture guide");
              }
              if (t == theme && scale == CrossPointSettings::UI_SCALE_LARGE)
                captureStatusBarScreen(("metalio-guide-reader-" + suffix + "-" + std::to_string(rotation)).c_str());
              guideReader.onExit();
            }
          }
#endif
        }
      }
    }
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
    if (!continuationTaps) fail("Metalio gesture guide continuation never appeared");
    LOG_INF("SMOKE", "Metalio gesture guide continuation: %d real touch targets opened full guide", continuationTaps);
#endif
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    UITheme::getInstance().reload();
    renderer.setOrientation(orientation);
    LOG_INF("SMOKE", "Page Turn Directions full help and list layout: all themes, scales and rotations passed");
  }

  static void verifyPageTurnDirections() {
    RenderLock lock;
    applyRequestedTheme();
    using B = MappedInputManager::Button;
    using C = CrossPointSettings;
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto savedOrientation = renderer.getOrientation();
    MappedInputManager input(gpio, renderer);
    const auto edge = [&](const uint8_t physical, const bool pressed) {
      constexpr SDL_Scancode keys[] = {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_RETURN, SDL_SCANCODE_LEFT,
                                       SDL_SCANCODE_RIGHT,  SDL_SCANCODE_UP,     SDL_SCANCODE_DOWN};
      gpio.beginFrame();
      SDL_Event event{};
      event.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
      event.key.keysym.scancode = keys[physical];
      if (SDL_PushEvent(&event) != 1) fail("Cannot inject physical menu button");
      input.update();
    };
    {
      const auto settings = getSettingsList();
      const auto directions = buildPageTurnDirectionsSettingsList(settings);
      if (deviceHasFrontButtons()) {
        const auto front = buildControlsFrontButtonSettingsList(settings);
        const auto option = std::find_if(front.begin(), front.end(), [](const SettingInfo& row) {
          return settingKeyIs(row, "frontButtonOrientationAware");
        });
        const auto expectedChoices = deviceUsesMetalioFrontButtons()
                                         ? std::vector{StrId::STR_OFF, StrId::STR_ON}
                                         : std::vector{StrId::STR_NO, StrId::STR_NAV_BUTTONS, StrId::STR_ALL_BUTTONS};
        if (option == front.end() || option->enumValues != expectedChoices)
          fail("Unexpected Front Buttons Orientation Aware choices");
        for (const uint8_t mode : {C::FRONT_ORIENTATION_AWARE_OFF, C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS,
                                   C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS}) {
          JsonDocument saved;
          SETTINGS.toJson(saved);
          saved["frontButtonOrientationAware"] = mode;
          SETTINGS.fromJson(saved.as<JsonVariantConst>());
          const uint8_t expected = deviceUsesMetalioFrontButtons() && mode == C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS
                                       ? static_cast<uint8_t>(C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS)
                                       : mode;
          JsonDocument roundTrip;
          SETTINGS.toJson(roundTrip);
          if (SETTINGS.frontButtonOrientationAware != expected ||
              roundTrip["frontButtonOrientationAware"].as<uint8_t>() != expected)
            fail("Front Buttons Orientation Aware did not preserve its saved preference");
        }
      }
      const auto findDirections = [](const std::vector<SettingInfo>& rows) {
        return std::find_if(rows.begin(), rows.end(), [](const SettingInfo& row) {
          return row.action == SettingAction::ControlsPageTurnDirections;
        });
      };
      const auto root = buildControlsSettingsParentList(settings);
      if (findDirections(root) != root.end()) fail("Directions should not be a top-level Controls row");
      const auto checkLink = [&](const std::vector<SettingInfo>& rows, const char* toggle, const bool enabled) {
        const auto link = findDirections(rows);
        if ((link != rows.end()) != enabled) fail("Directions link did not follow its own Orientation Aware toggle");
        if (enabled && (link == rows.begin() || !settingKeyIs(*(link - 1), toggle)))
          fail("Directions link was not directly below Orientation Aware");
      };
      for (const bool frontEnabled : {false, true}) {
        for (const bool sideEnabled : {false, true}) {
          SETTINGS.frontButtonOrientationAware =
              frontEnabled ? C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS : C::FRONT_ORIENTATION_AWARE_OFF;
          SETTINGS.sideButtonOrientationAware = sideEnabled ? 1 : 0;
          if (deviceHasFrontButtons())
            checkLink(buildControlsFrontButtonSettingsList(settings), "frontButtonOrientationAware", frontEnabled);
          checkLink(buildControlsSideButtonSettingsList(settings), "sideButtonOrientationAware", sideEnabled);
        }
      }
      constexpr StrId labels[] = {StrId::STR_DIR_LEFT, StrId::STR_DIR_RIGHT, StrId::STR_DIR_UP, StrId::STR_DIR_DOWN};
      if (directions.size() != 4) fail("Page Turn Directions menu is missing rows");
      for (size_t i = 0; i < directions.size(); ++i) {
        if (directions[i].nameId != labels[i] || directions[i].enumValues.size() != 2)
          fail("Page Turn Directions menu choices are incorrect");
      }

      SETTINGS.readerFrontButtonsEnabled = 0;
      SETTINGS.frontButtonBack = HalGPIO::BTN_BACK;
      SETTINGS.frontButtonConfirm = HalGPIO::BTN_CONFIRM;
      SETTINGS.frontButtonLeft = HalGPIO::BTN_LEFT;
      SETTINGS.frontButtonRight = HalGPIO::BTN_RIGHT;
      SETTINGS.frontButtonLeftLong = SETTINGS.frontButtonRightLong = C::IGNORE;
      SETTINGS.sideButtonUpLong = SETTINGS.sideButtonDownLong = C::IGNORE;
      SETTINGS.sideButtonUpShort = C::PREVIOUS_PAGE;
      SETTINGS.sideButtonDownShort = C::PAGE_TURN;
      SETTINGS.frontButtonOrientationAware = C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS;
      SETTINGS.sideButtonOrientationAware = 1;
      input.setReaderMode(true);
      const auto turn = [&](const uint8_t key, const uint8_t action) {
        ReaderButtonShortcuts shortcuts;
        edge(key, true);
        const auto press = shortcuts.update(input, 100);
        if (!press.triggered || press.longPress || press.action != action) fail("Physical page direction is incorrect");
        edge(key, false);
        if (shortcuts.update(input, 200).triggered) fail("Physical button turned twice");
        gpio.beginFrame();
        input.update();
      };

      JsonDocument olderSettings;
      olderSettings["frontButtonOrientationAware"] = C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS;
      olderSettings["sideButtonOrientationAware"] = 1;
      olderSettings["pageTurnRight"] = 0;  // The first prototype stored Keep Button Assignment as zero.
      SETTINGS.pageTurnLeft = SETTINGS.pageTurnRight = SETTINGS.pageTurnUp = SETTINGS.pageTurnDown = 0;
      SETTINGS.fromJson(olderSettings.as<JsonVariantConst>());
      if (SETTINGS.pageTurnLeft != C::PAGE_DIRECTION_PREVIOUS || SETTINGS.pageTurnRight != C::PAGE_DIRECTION_NEXT ||
          SETTINGS.pageTurnUp != C::PAGE_DIRECTION_PREVIOUS || SETTINGS.pageTurnDown != C::PAGE_DIRECTION_NEXT)
        fail("Older settings did not get the default direction preferences");
      SETTINGS.sideButtonUpShort = C::PREVIOUS_PAGE;
      SETTINGS.sideButtonDownShort = C::PAGE_TURN;
      SETTINGS.sideButtonUpLong = SETTINGS.sideButtonDownLong = C::IGNORE;
      SETTINGS.frontButtonLeftLong = SETTINGS.frontButtonRightLong = C::IGNORE;

      SETTINGS.pageTurnLeft = 2;
      SETTINGS.pageTurnRight = 1;
      SETTINGS.pageTurnUp = 1;
      SETTINGS.pageTurnDown = 2;
      JsonDocument exported;
      SETTINGS.toJson(exported);
      SETTINGS.pageTurnLeft = SETTINGS.pageTurnRight = SETTINGS.pageTurnUp = SETTINGS.pageTurnDown = 0;
      SETTINGS.fromJson(exported.as<JsonVariantConst>());
      if (SETTINGS.pageTurnLeft != 2 || SETTINGS.pageTurnRight != 1 || SETTINGS.pageTurnUp != 1 ||
          SETTINGS.pageTurnDown != 2)
        fail("Page Turn Directions did not round-trip through settings JSON");

      for (const uint8_t rotation : {C::PORTRAIT, C::LANDSCAPE_CW, C::INVERTED, C::LANDSCAPE_CCW}) {
        renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
        SETTINGS.orientation = rotation;
        input.setMenuMode(false);
        // Only the horizontal mental model is reversed, so CW and CCW still have Up = Previous.
        if (deviceHasFrontButtons()) {
          constexpr uint8_t expectedLeft[] = {C::PREVIOUS_PAGE, C::PREVIOUS_PAGE, C::PREVIOUS_PAGE, C::PAGE_TURN};
          turn(HalGPIO::BTN_LEFT, expectedLeft[rotation]);
          turn(HalGPIO::BTN_RIGHT, expectedLeft[rotation] == C::PAGE_TURN ? C::PREVIOUS_PAGE : C::PAGE_TURN);
        }
        const bool horizontal = deviceUsesHorizontalSideButtonsForMenus(gpio);
        constexpr uint8_t oppositeEdgesFirst[] = {C::PREVIOUS_PAGE, C::PREVIOUS_PAGE, C::PREVIOUS_PAGE, C::PAGE_TURN};
        constexpr uint8_t sameEdgeFirst[] = {C::PREVIOUS_PAGE, C::PREVIOUS_PAGE, C::PAGE_TURN, C::PAGE_TURN};
        const auto expectUp = (horizontal ? oppositeEdgesFirst : sameEdgeFirst)[rotation];
        turn(HalGPIO::BTN_UP, expectUp);
        turn(HalGPIO::BTN_DOWN, expectUp == C::PAGE_TURN ? C::PREVIOUS_PAGE : C::PAGE_TURN);
      }

      SETTINGS.pageTurnLeft = SETTINGS.pageTurnRight = SETTINGS.pageTurnUp = SETTINGS.pageTurnDown =
          C::PAGE_DIRECTION_NEXT;
      // Duplicate preferences cannot create a second Next assignment.
      turn(HalGPIO::BTN_UP, C::PREVIOUS_PAGE);
      turn(HalGPIO::BTN_DOWN, C::PAGE_TURN);
      SETTINGS.sideButtonUpShort = C::PAGE_TURN;
      SETTINGS.pageTurnUp = C::PAGE_DIRECTION_PREVIOUS;
      SETTINGS.pageTurnLeft = C::PAGE_DIRECTION_PREVIOUS;
      // A real Next/Next pair stays Next/Next, even with opposing preferences.
      turn(HalGPIO::BTN_UP, C::PAGE_TURN);
      turn(HalGPIO::BTN_DOWN, C::PAGE_TURN);
      SETTINGS.sideButtonUpShort = C::PREVIOUS_PAGE;
      SETTINGS.sideButtonOrientationAware = 0;
      turn(HalGPIO::BTN_UP, C::PREVIOUS_PAGE);
      SETTINGS.frontButtonOrientationAware = C::FRONT_ORIENTATION_AWARE_OFF;
      if (deviceHasFrontButtons()) turn(HalGPIO::BTN_LEFT, C::PREVIOUS_PAGE);

      SETTINGS.sideButtonOrientationAware = 1;
      SETTINGS.sideButtonUpShort = C::LIBRARY;
      SETTINGS.sideButtonDownShort = C::PREVIOUS_PAGE;
      if (input.readerPageTurnAction(B::Up, C::LIBRARY) != C::LIBRARY ||
          input.readerPageTurnAction(B::Down, C::PREVIOUS_PAGE) != C::PREVIOUS_PAGE ||
          input.readerPageTurnAction(B::Up, C::IGNORE) != C::IGNORE ||
          input.readerPageTurnAction(B::Back, C::PREVIOUS_PAGE) != C::PREVIOUS_PAGE)
        fail("Page direction preferences changed a custom, disabled or Back action");

      SETTINGS.sideButtonUpShort = C::PREVIOUS_PAGE;
      SETTINGS.sideButtonDownShort = C::PAGE_TURN;
      SETTINGS.frontButtonOrientationAware = C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS;
      SETTINGS.pageTurnLeft = SETTINGS.pageTurnRight = SETTINGS.pageTurnUp = SETTINGS.pageTurnDown =
          C::PAGE_DIRECTION_NEXT;
      turn(HalGPIO::BTN_UP, C::PREVIOUS_PAGE);
      turn(HalGPIO::BTN_DOWN, C::PAGE_TURN);
      if (deviceHasFrontButtons()) {
        turn(HalGPIO::BTN_LEFT, C::PREVIOUS_PAGE);
        turn(HalGPIO::BTN_RIGHT, C::PAGE_TURN);
      }
      if (SETTINGS.frontButtonLeft != HalGPIO::BTN_LEFT || SETTINGS.frontButtonRight != HalGPIO::BTN_RIGHT ||
          SETTINGS.sideButtonUpShort != C::PREVIOUS_PAGE || SETTINGS.sideButtonDownShort != C::PAGE_TURN)
        fail("Direction preferences rewrote a physical button assignment");

      const auto hold = [&](const uint8_t physical, const uint8_t action) {
        ReaderButtonShortcuts shortcuts;
        edge(physical, true);
        const std::array<B, 4> buttons{B::Up, B::Down, B::Left, B::Right};
        const auto logical =
            std::find_if(buttons.begin(), buttons.end(), [&](B button) { return input.wasPressed(button); });
        if (logical == buttons.end()) fail("No logical press for physical navigation key");
        // SDL_PushEvent latches the raw press but doesn't change SDL_GetKeyboardState.
        input.simulatorInjectPress(*logical);
        if (shortcuts.update(input, 100).triggered) fail("Assigned long press fired on press");
        input.simulatorClearInputFrame();
        gpio.beginFrame();
        input.update();
        if (shortcuts.update(input, 699).triggered) fail("Assigned long press fired early");
        const auto held = shortcuts.update(input, 700);
        if (!held.triggered || !held.longPress || held.action != action)
          fail("Rotation moved an assigned long press to a different physical key");
        input.simulatorInjectRelease(*logical);
        edge(physical, false);
        if (shortcuts.update(input, 800).triggered) fail("Long press also dispatched a short action");
        input.simulatorClearInputFrame();
        gpio.beginFrame();
        input.update();
      };
      SETTINGS.frontButtonLeftLong = SETTINGS.sideButtonUpLong = C::LIBRARY;
      SETTINGS.frontButtonRightLong = SETTINGS.sideButtonDownLong = C::FORCE_REFRESH;
      for (const auto mode : {C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS, C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS}) {
        SETTINGS.frontButtonOrientationAware = mode;
        for (const uint8_t rotation : {C::PORTRAIT, C::LANDSCAPE_CW, C::LANDSCAPE_CCW}) {
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
          SETTINGS.orientation = rotation;
          input.setMenuMode(false);
          hold(HalGPIO::BTN_UP, C::LIBRARY);
          hold(HalGPIO::BTN_DOWN, C::FORCE_REFRESH);
          if (deviceHasFrontButtons()) {
            hold(HalGPIO::BTN_LEFT, C::LIBRARY);
            hold(HalGPIO::BTN_RIGHT, C::FORCE_REFRESH);
          }
        }
      }

      if (deviceHasFrontButtons() && !deviceUsesMetalioFrontButtons()) {
        SETTINGS.frontButtonOrientationAware = C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS;
        SETTINGS.orientation = C::INVERTED;
        renderer.setOrientation(GfxRenderer::PortraitInverted);
        input.setMenuMode(false);
        // In All Buttons, upside-down portrait also moves Back/Confirm.
        // Preserve the existing long actions on the two resulting navigation keys.
        hold(HalGPIO::BTN_CONFIRM, C::LIBRARY);
        hold(HalGPIO::BTN_BACK, C::FORCE_REFRESH);
      }

      // Exercise the actual dictionary cursor in both landscape orientations.
      // A front direction moves one word, not a row; a side direction moves a row.
      for (const auto rotation : {GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
        renderer.setOrientation(rotation);
        SETTINGS.orientation = static_cast<uint8_t>(rotation);
        input.setMenuMode(false);
        WordSelectNavigator navigator;
        WordSelectNavigator::WordInfo words[4]{};
        WordSelectNavigator::Row rows[] = {{20, 0, 2}, {40, 2, 2}};
        for (int i = 0; i < 4; ++i) {
          words[i].row = i / 2;
          words[i].screenX = 20 + (i % 2) * 30;
          words[i].screenY = rows[i / 2].yPos;
          words[i].width = 12;
          words[i].textOffset = 2 * i;
          words[i].textLen = 1;
        }
        navigator.loadView(words, 4, rows, 2, "a\0b\0c\0d", false);
        navigator.setTouchSelection(0, 0);
        navigator.clearTouchSelection();
        const auto select = [&](const B button, const int expected, const bool changed = true) {
          input.simulatorInjectRelease(button);
          if (navigator.handleNavigation(input) != changed || navigator.getCurrentFlatIndex() != expected)
            fail("Dictionary word/line axes do not match clipping");
          input.simulatorClearInputFrame();
        };
        select(B::Right, 1);
        select(B::Down, 3);
        select(B::Left, 2);
        select(B::Up, 0);
        select(B::Back, 0, false);
      }

      SETTINGS.fromJson(original.as<JsonVariantConst>());
      renderer.setOrientation(savedOrientation);
      input.setReaderMode(false);
    }
  }

  static void verifyMenuOrientation() {
    RenderLock lock;
    applyRequestedTheme();
    using B = MappedInputManager::Button;
    using C = CrossPointSettings;
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto savedOrientation = renderer.getOrientation();
    MappedInputManager input(gpio, renderer);
    ButtonNavigator::setMappedInputManager(input);
    const auto edge = [&](const uint8_t physical, const bool pressed) {
      constexpr SDL_Scancode keys[] = {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_RETURN, SDL_SCANCODE_LEFT,
                                       SDL_SCANCODE_RIGHT,  SDL_SCANCODE_UP,     SDL_SCANCODE_DOWN};
      gpio.beginFrame();
      SDL_Event event{};
      event.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
      event.key.keysym.scancode = keys[physical];
      if (SDL_PushEvent(&event) != 1) fail("Cannot inject physical menu button");
      input.update();
    };
    size_t checks = 0;
    // Include custom front slots and reader-specific assignments, not just the defaults.
    constexpr bool metalio = deviceUsesMetalioFrontButtons();
    for (const bool custom : {false, true}) {
      SETTINGS.frontButtonBack = custom ? HalGPIO::BTN_CONFIRM : HalGPIO::BTN_BACK;
      SETTINGS.frontButtonConfirm = custom ? HalGPIO::BTN_BACK : HalGPIO::BTN_CONFIRM;
      SETTINGS.frontButtonLeft = HalGPIO::BTN_LEFT;
      SETTINGS.frontButtonRight = HalGPIO::BTN_RIGHT;
      SETTINGS.readerFrontButtonBack = HalGPIO::BTN_LEFT;
      SETTINGS.readerFrontButtonConfirm = HalGPIO::BTN_RIGHT;
      SETTINGS.readerFrontButtonLeft = HalGPIO::BTN_BACK;
      SETTINGS.readerFrontButtonRight = HalGPIO::BTN_CONFIRM;
      if constexpr (metalio) {
        SETTINGS.frontButtonBack = HalGPIO::BTN_BACK;
        SETTINGS.frontButtonConfirm = HalGPIO::BTN_CONFIRM;
        SETTINGS.frontButtonLeft = custom ? HalGPIO::BTN_RIGHT : HalGPIO::BTN_LEFT;
        SETTINGS.frontButtonRight = custom ? HalGPIO::BTN_LEFT : HalGPIO::BTN_RIGHT;
        SETTINGS.readerFrontButtonBack = HalGPIO::BTN_BACK;
        SETTINGS.readerFrontButtonConfirm = HalGPIO::BTN_RIGHT;
        SETTINGS.readerFrontButtonLeft = HalGPIO::BTN_LEFT;
        SETTINGS.readerFrontButtonRight = HalGPIO::BTN_CONFIRM;
      }
      for (const bool reader : {false, true}) {
        input.setReaderMode(reader);
        for (const bool readerMapping : {false, true}) {
          SETTINGS.readerFrontButtonsEnabled = readerMapping;
          for (const uint8_t aware : {C::FRONT_ORIENTATION_AWARE_OFF, C::FRONT_ORIENTATION_AWARE_NAV_BUTTONS,
                                      C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS}) {
            SETTINGS.frontButtonOrientationAware = aware;
            for (const bool sideAware : {false, true}) {
              SETTINGS.sideButtonOrientationAware = sideAware;
              for (int rotation = 0; rotation < 4; ++rotation) {
                SETTINGS.orientation = (rotation + 1) % 4;  // A menu may rotate independently of the book.
                renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
                input.setMenuMode(true);
                // Reproduce a theme's temporary portrait hint pass while input is dispatched.
                renderer.setOrientation(GfxRenderer::Portrait);
                const bool swap =
                    rotation == GfxRenderer::LandscapeCounterClockwise || rotation == GfxRenderer::PortraitInverted;
                const bool useReader = reader && readerMapping;
                const uint8_t back = useReader ? SETTINGS.readerFrontButtonBack : SETTINGS.frontButtonBack;
                const uint8_t confirm = useReader ? SETTINGS.readerFrontButtonConfirm : SETTINGS.frontButtonConfirm;
                const uint8_t left = useReader ? SETTINGS.readerFrontButtonLeft : SETTINGS.frontButtonLeft;
                const uint8_t right = useReader ? SETTINGS.readerFrontButtonRight : SETTINGS.frontButtonRight;
                const uint8_t expected[] = {back, confirm, swap ? right : left, swap ? left : right};
                const auto labels = input.mapLabels("Back", "Confirm", "Up", "Down");
                const char* physicalLabels[] = {labels.btn1, labels.btn2, labels.btn3, labels.btn4};
                constexpr const char* names[] = {"Back", "Confirm", "Up", "Down"};
                constexpr B logical[] = {B::Back, B::Confirm, B::Left, B::Right};
                if constexpr (metalio) {
                  if (*physicalLabels[HalGPIO::BTN_BACK] != '\0') fail("Metalio has no physical Back hint");
                }
                for (size_t i = metalio ? 1u : 0u; i < 4; ++i) {
                  if (std::strcmp(physicalLabels[expected[i]], names[i]) != 0) fail("Menu label rotation mismatch");
                  for (const bool pressed : {true, false}) {
                    edge(expected[i], pressed);
                    for (size_t j = 0; j < 4; ++j) {
                      const bool actual = pressed ? input.wasPressed(logical[j]) : input.wasReleased(logical[j]);
                      if (actual != (i == j)) fail("Menu action disagrees with its physical hint");
                      ++checks;
                    }
                  }
                }
                const bool landscape =
                    rotation == GfxRenderer::LandscapeClockwise || rotation == GfxRenderer::LandscapeCounterClockwise;
                const bool horizontalSide = deviceUsesHorizontalSideButtonsForMenus(gpio);
                if ((input.menuButton(B::Up) == B::Left) != (horizontalSide || landscape))
                  fail("Front menu Up/Down roles changed on rotation");
                const bool sideSwap = rotation == GfxRenderer::PortraitInverted ||
                                      rotation == (horizontalSide ? GfxRenderer::LandscapeCounterClockwise
                                                                  : GfxRenderer::LandscapeClockwise);
                for (const B direction : {B::Up, B::Down}) {
                  const bool physicalUp = (direction == B::Up) != sideSwap;
                  edge(physicalUp ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN, true);
                  if (!input.wasPressed(direction)) fail("Side menu press did not rotate");
                  edge(physicalUp ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN, false);
                  if (!input.wasReleased(direction)) fail("Side menu release did not rotate");
                  edge(physicalUp ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN, true);
                  input.suppressNextSideRelease(direction);
                  edge(physicalUp ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN, false);
                  if (input.wasReleased(direction)) fail("Rotated side-button release escaped suppression");
                  checks += 2;
                }
                // Returning from a menu must restore the existing reader preference.
                renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
                input.setMenuMode(false);
                SETTINGS.orientation = rotation;
                const bool readerSideSwap = reader && sideAware && sideSwap;
                edge(readerSideSwap ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP, true);
                if (!input.wasPressed(B::Up)) fail("Reader side-button preference changed");
                edge(readerSideSwap ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP, false);
                if (!input.wasReleased(B::Up)) fail("Reader side-button release changed");
                auto upAction = SETTINGS.sideButtonUpShort;
                auto downAction = SETTINGS.sideButtonDownShort;
                for (const bool remapped : {false, true}) {
                  SETTINGS.sideButtonUpShort = remapped ? C::PAGE_TURN : C::PREVIOUS_PAGE;
                  SETTINGS.sideButtonDownShort = remapped ? C::PREVIOUS_PAGE : C::PAGE_TURN;
                  for (const bool previous : {false, true}) {
                    const auto physical =
                        ((previous != remapped) != readerSideSwap) ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN;
                    edge(physical, true);
                    if (!input.wasPressed(previous ? B::PageBack : B::PageForward))
                      fail("Reader side-button page action did not follow its mapped direction");
                    edge(physical, false);
                    if (!input.wasReleased(previous ? B::PageBack : B::PageForward))
                      fail("Reader side-button page release did not follow its mapped direction");
                    checks += 2;
                  }
                }
                SETTINGS.sideButtonUpShort = SETTINGS.sideButtonDownShort = C::PAGE_TURN;
                for (const auto physical : {HalGPIO::BTN_UP, HalGPIO::BTN_DOWN}) {
                  edge(physical, true);
                  edge(physical, false);
                  if (!input.wasReleased(B::PageForward) || input.wasReleased(B::PageBack))
                    fail("Reader changed a Next/Next side-button mapping");
                  ++checks;
                }
                SETTINGS.sideButtonUpShort = upAction;
                SETTINGS.sideButtonDownShort = downAction;
                checks += 2;
                const auto pageLabels = input.mapLabels("Back", "Confirm", "Previous", "Next");
                const char* pagePhysical[] = {pageLabels.btn1, pageLabels.btn2, pageLabels.btn3, pageLabels.btn4};
                const uint8_t readerLeft = metalio && reader ? HalGPIO::BTN_LEFT : left;
                const uint8_t readerRight = metalio && reader ? HalGPIO::BTN_RIGHT : right;
                uint8_t pageLeft = readerLeft;
                if (reader && aware == C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS &&
                    rotation == GfxRenderer::PortraitInverted) {
                  constexpr uint8_t inverted[] = {3, 2, 1, 0};
                  constexpr uint8_t metalioInverted[] = {0, 1, 3, 2};
                  pageLeft = metalio ? metalioInverted[readerLeft] : inverted[readerLeft];
                } else if (reader && aware != C::FRONT_ORIENTATION_AWARE_OFF &&
                           (rotation == GfxRenderer::LandscapeCounterClockwise ||
                            rotation == GfxRenderer::PortraitInverted)) {
                  pageLeft = readerRight;
                }
                if (std::strcmp(pagePhysical[pageLeft], "Previous") != 0) fail("Reader page-turn preference changed");
                edge(pageLeft, true);
                if (!input.wasPressed(B::Left) || input.wasPressed(B::Right))
                  fail("Reader front page-back press disagrees with its Previous hint");
                edge(pageLeft, false);
                if (!input.wasReleased(B::Left) || input.wasReleased(B::Right))
                  fail("Reader front page-back release disagrees with its Previous hint");
                checks += 3;
              }
            }
          }
        }
      }
    }
    // Quick Actions is embedded in all three readers rather than pushed as an activity.
    SETTINGS.frontButtonOrientationAware = C::FRONT_ORIENTATION_AWARE_OFF;
    SETTINGS.readerFrontButtonsEnabled = false;
    SETTINGS.sideButtonOrientationAware = false;
    SETTINGS.frontButtonBack = HalGPIO::BTN_BACK;
    SETTINGS.frontButtonConfirm = HalGPIO::BTN_CONFIRM;
    SETTINGS.frontButtonLeft = HalGPIO::BTN_LEFT;
    SETTINGS.frontButtonRight = HalGPIO::BTN_RIGHT;
    SETTINGS.orientation = C::LANDSCAPE_CCW;
    renderer.setOrientation(GfxRenderer::LandscapeCounterClockwise);
    SETTINGS.quickActionSlots[0] = C::FORCE_REFRESH;
    SETTINGS.quickActionSlots[1] = C::LIBRARY;
    input.setReaderMode(true);
    const auto popupCheck = [&](auto& reader) {
      auto& popup = ReaderMenuOrientationSmokeTest::popup(reader);
      input.setMenuMode(reader.usesMenuButtonOrientation());
      if (input.isMenuMode()) fail("Reader unexpectedly uses menu mapping before popup");
      if (!reader.handleShortcutAction(C::QUICK_ACTIONS)) fail("Cannot open reader Quick Actions");
      input.setMenuMode(reader.usesMenuButtonOrientation());
      if (!input.isMenuMode()) fail("Embedded reader popup did not request menu mapping");
      popup.processRender(renderer, input);
      const int initial = popup.simulatorSelectedIndex();
      edge(HalGPIO::BTN_LEFT, true);
      popup.handleInput(input, [] {});
      edge(HalGPIO::BTN_LEFT, false);
      const bool nextReleased = input.wasReleased(B::Right);
      popup.handleInput(input, [] {});
      if (popup.simulatorSelectedIndex() != initial + 1)
        fail("Popup lower button did not move down (%d -> %d, mapped release=%d)", initial,
             popup.simulatorSelectedIndex(), nextReleased);
      edge(HalGPIO::BTN_RIGHT, true);
      popup.handleInput(input, [] {});
      edge(HalGPIO::BTN_RIGHT, false);
      popup.handleInput(input, [] {});
      if (popup.simulatorSelectedIndex() != initial) fail("Popup upper button did not move up");
      const bool oppositeEdges = deviceUsesHorizontalSideButtonsForMenus(gpio);
      const uint8_t bottom = oppositeEdges ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN;
      const uint8_t top = oppositeEdges ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP;
      for (const bool pressed : {true, false}) {
        edge(bottom, pressed);
        popup.handleInput(input, [] {});
      }
      if (popup.simulatorSelectedIndex() != initial + 1) fail("Popup bottom side button did not move down");
      for (const bool pressed : {true, false}) {
        edge(top, pressed);
        popup.handleInput(input, [] {});
      }
      if (popup.simulatorSelectedIndex() != initial) fail("Popup top side button did not move up");
      if constexpr (metalio) {
        input.simulatorInjectRelease(B::Back);
        popup.handleInput(input, [] {});
        input.simulatorClearInputFrame();
      } else {
        edge(HalGPIO::BTN_BACK, true);
        popup.handleInput(input, [] {});
        edge(HalGPIO::BTN_BACK, false);
        popup.handleInput(input, [] {});
      }
      input.setMenuMode(reader.usesMenuButtonOrientation());
      if (input.isMenuMode()) fail("Closing reader popup did not restore page mapping");
      input.update();
      checks += 6;
    };
    {
      EpubReaderActivity reader(renderer, input, nullptr, {}, 0);
      popupCheck(reader);
    }
    {
      TxtReaderActivity reader(renderer, input, nullptr, 0);
      popupCheck(reader);
    }
    {
      XtcReaderActivity reader(renderer, input, nullptr, 0);
      popupCheck(reader);
    }
    // Suggestions must ignore page-turn assignments, including swapped or disabled reader keys.
    std::filesystem::create_directories("fs_/menu-end");
    for (const char* name : {"a.epub", "b.epub", "c.epub"}) {
      const auto path = std::filesystem::path("fs_/menu-end") / name;
      FILE* file = std::fopen(path.c_str(), "wb");
      if (!file) fail("Cannot create end-menu fixture");
      std::fclose(file);
    }
    for (const auto orientation : {GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      SETTINGS.orientation = orientation;
      input.setMenuMode(true);
      const bool ccw = orientation == GfxRenderer::LandscapeCounterClockwise;
      const bool oppositeEdges = deviceUsesHorizontalSideButtonsForMenus(gpio);
      const bool swap = oppositeEdges ? ccw : !ccw;
      const uint8_t bottom = swap ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN;
      const uint8_t top = swap ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP;
      for (const bool aware : {false, true}) {
        SETTINGS.sideButtonOrientationAware = aware;
        for (const auto actions : {std::pair{C::PREVIOUS_PAGE, C::PAGE_TURN}, std::pair{C::PAGE_TURN, C::PREVIOUS_PAGE},
                                   std::pair{C::IGNORE, C::IGNORE}, std::pair{C::LIBRARY, C::FORCE_REFRESH}}) {
          SETTINGS.sideButtonUpShort = actions.first;
          SETTINGS.sideButtonDownShort = actions.second;
          EndOfBookOptions suggestions(renderer);
          suggestions.loadOnce("/menu-end/a.epub");
          if (!suggestions.menuActive()) fail("End-menu fixture has no suggestions");
          suggestions.render(renderer, input);
          const auto tap = [&](const uint8_t button, std::string* path = nullptr) {
            edge(button, true);
            suggestions.handleMenuInput(input, input.wasReleased(MappedInputManager::Button::Confirm), path);
            edge(button, false);
            return suggestions.handleMenuInput(input, input.wasReleased(MappedInputManager::Button::Confirm), path);
          };
          if (tap(bottom) != EndOfBookOptions::Action::Redraw) fail("Bottom side key did not move suggestions");
          std::string selected;
          if (tap(SETTINGS.frontButtonConfirm, &selected) != EndOfBookOptions::Action::OpenBook ||
              selected != "/menu-end/c.epub")
            fail("Bottom side key did not select the next suggestion");
          if (tap(top) != EndOfBookOptions::Action::Redraw) fail("Top side key did not move suggestions");
          if (tap(SETTINGS.frontButtonConfirm, &selected) != EndOfBookOptions::Action::OpenBook ||
              selected != "/menu-end/b.epub")
            fail("Top side key did not select the previous suggestion");
          checks += 4;
        }
      }
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    input.setReaderMode(false);
    input.setMenuMode(true);
    SETTINGS.frontButtonOrientationAware = C::FRONT_ORIENTATION_AWARE_OFF;
    for (const auto mode : {C::MENU_NAV_CLASSIC, C::MENU_NAV_DIRECTIONAL}) {
      SETTINGS.menuNavigation = mode;
      for (const auto orientation : {GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
        renderer.setOrientation(orientation);
        SETTINGS.orientation = orientation;
        input.setMenuMode(true);
        SettingsActivity menu(renderer, input);
        menu.onEnter();
        menu.render(std::move(lock));
        const auto tapPhysical = [&](const uint8_t physical) {
          edge(physical, true);
          menu.loop();
          edge(physical, false);
          menu.loop();
        };
        const bool oppositeEdges = deviceUsesHorizontalSideButtonsForMenus(gpio);
        const bool ccw = orientation == GfxRenderer::LandscapeCounterClockwise;
        const uint8_t frontNext = ccw ? SETTINGS.frontButtonLeft : SETTINGS.frontButtonRight;
        const uint8_t frontPrevious = ccw ? SETTINGS.frontButtonRight : SETTINGS.frontButtonLeft;
        const int category = menu.simulatorCategoryIndex();
        tapPhysical(frontNext);
        tapPhysical(frontNext);
        if (menu.simulatorSelectedIndex() != 2 || menu.simulatorCategoryIndex() != category)
          fail("Front Down changed tabs instead of moving rows");
        tapPhysical(frontPrevious);
        if (menu.simulatorSelectedIndex() != 1 || menu.simulatorCategoryIndex() != category)
          fail("Front Up changed tabs instead of moving rows");
        if (oppositeEdges) {
          if (input.menuButton(B::Up) != B::Left) fail("Front hints must remain Up/Down in landscape");
          const uint8_t bottom = ccw ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN;
          const uint8_t top = ccw ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP;
          tapPhysical(bottom);
          if (mode == C::MENU_NAV_DIRECTIONAL) {
            if (menu.simulatorCategoryIndex() == category) fail("Bottom side button did not advance Settings tabs");
          } else if (menu.simulatorSelectedIndex() != 2 || menu.simulatorCategoryIndex() != category) {
            fail("Classic side tap did not move down a row");
          }
          tapPhysical(top);
          if (menu.simulatorSelectedIndex() != 1 || menu.simulatorCategoryIndex() != category)
            fail("Top side button did not restore Settings selection");
          gpio.beginFrame();
          input.update();
          input.simulatorInjectPress(B::Down);
          menu.loop();
          input.simulatorClearInputFrame();
          delay(510);
          menu.loop();
          const int heldCategory = menu.simulatorCategoryIndex();
          if (heldCategory == category) fail("Held side button did not advance Settings tabs");
          input.simulatorInjectRelease(B::Down);
          menu.loop();
          input.simulatorClearInputFrame();
          if (menu.simulatorCategoryIndex() != heldCategory) fail("Side hold release changed an extra tab");
          tapPhysical(top);
          if (mode == C::MENU_NAV_DIRECTIONAL && menu.simulatorCategoryIndex() != category)
            fail("Previous side key did not restore Settings tab after hold");
          checks += 5;
        }
        checks += 2;
        menu.render(std::move(lock));
        captureStatusBarScreen((std::string("menu-") + (mode == C::MENU_NAV_CLASSIC ? "classic-" : "directional-") +
                                (orientation == GfxRenderer::LandscapeClockwise ? "cw" : "ccw"))
                                   .c_str());
        menu.onExit();
        renderer.setOrientation(orientation);
        input.setMenuMode(true);
        EpubReaderDrawerActivity drawer(renderer, input, {}, nullptr, 0.0f, 0, 0, false, false, false, false, false,
                                        false, false, false, true, true, 0, 0, 5, false);
        drawer.onEnter();
        drawer.render(std::move(lock));
        const auto tapDrawer = [&](const uint8_t physical) {
          edge(physical, true);
          drawer.loop();
          edge(physical, false);
          drawer.loop();
        };
        const auto initialTab = drawer.simulatorState().tab;
#if CROSSINK_APP_CAP_TOUCH
        if (input.hasTouchHardware()) {
          tapDrawer(SETTINGS.frontButtonConfirm);
          if (drawer.simulatorState().tab != initialTab || drawer.simulatorState().pane != ReaderDrawerPane::ReaderFont)
            fail("Confirm did not activate the selected touch drawer row");
          const auto nextTab = adjacentReaderDrawerTab(initialTab, true);
          const int tabX = (static_cast<int>(nextTab) * 2 + 1) * renderer.getScreenWidth() /
                           (2 * static_cast<int>(READER_DRAWER_TAB_COUNT));
          const int tabY = renderer.getScreenHeight() - 28;
          input.simulatorInjectTouchDown(tabX, tabY);
          drawer.loop();
          input.simulatorClearInputFrame();
          input.simulatorInjectTouchRelease(tabX, tabY);
          drawer.loop();
          input.simulatorClearInputFrame();
          if (drawer.simulatorState().tab != nextTab) fail("Touch could not navigate reader tabs");
        } else {
#endif
          tapDrawer(SETTINGS.frontButtonConfirm);
          if (drawer.simulatorState().tab == initialTab) fail("Confirm can no longer navigate reader tabs");
#if CROSSINK_APP_CAP_TOUCH
        }
#endif
        const auto tab = drawer.simulatorState().tab;
        if (input.hasTouchHardware()) {
          tapDrawer(frontNext);
        } else {
          tapDrawer(frontNext);  // Focus the first row from the tab band.
          tapDrawer(frontNext);
        }
        if (drawer.simulatorState().selectedIndex != 1 || drawer.simulatorState().tab != tab)
          fail("Reader front Down changed tabs instead of moving rows");
        tapDrawer(frontPrevious);
        if (drawer.simulatorState().selectedIndex != 0 || drawer.simulatorState().tab != tab)
          fail("Reader front Up changed tabs instead of moving rows");
        if (oppositeEdges) {
          tapDrawer(ccw ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN);
          if (mode == C::MENU_NAV_DIRECTIONAL) {
            if (drawer.simulatorState().tab != adjacentReaderDrawerTab(tab, true))
              fail("Reader bottom side button did not advance tabs");
          } else if (drawer.simulatorState().selectedIndex != 1 || drawer.simulatorState().tab != tab) {
            fail("Classic reader side tap did not move down a row");
          }
          tapDrawer(ccw ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP);
          if (drawer.simulatorState().selectedIndex != 0 || drawer.simulatorState().tab != tab)
            fail("Reader top side button did not restore selection");
          if (mode == C::MENU_NAV_DIRECTIONAL) {
            gpio.beginFrame();
            input.update();
            input.simulatorInjectPress(B::Down);
            drawer.loop();
            input.simulatorClearInputFrame();
            delay(510);
            drawer.loop();
            const auto heldTab = drawer.simulatorState().tab;
            if (heldTab != adjacentReaderDrawerTab(tab, true)) fail("Held reader side button did not advance tabs");
            input.simulatorInjectRelease(B::Down);
            drawer.loop();
            input.simulatorClearInputFrame();
            if (drawer.simulatorState().tab != heldTab) fail("Reader side hold release changed an extra tab");
            tapDrawer(ccw ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP);
            if (drawer.simulatorState().tab != tab) fail("Reader previous side key did not restore tab after hold");
            checks += 3;
          }
          checks += 2;
        }
        checks += 3;
        drawer.render(std::move(lock));
        captureStatusBarScreen((std::string("reader-menu-") +
                                (mode == C::MENU_NAV_CLASSIC ? "classic-" : "directional-") + (ccw ? "ccw" : "cw"))
                                   .c_str());
        drawer.onExit();
      }
    }
    // Slider value direction is independent of menu row direction and reader preferences.
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    SETTINGS.frontButtonBack = HalGPIO::BTN_BACK;
    SETTINGS.frontButtonConfirm = HalGPIO::BTN_CONFIRM;
    SETTINGS.frontButtonLeft = HalGPIO::BTN_LEFT;
    SETTINGS.frontButtonRight = HalGPIO::BTN_RIGHT;
    SETTINGS.readerFrontButtonsEnabled = false;
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                   GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      const bool oppositeEdges = deviceUsesHorizontalSideButtonsForMenus(gpio);
      const bool upIncreases =
          oppositeEdges
              ? (orientation == GfxRenderer::LandscapeClockwise || orientation == GfxRenderer::PortraitInverted)
              : (orientation == GfxRenderer::Portrait || orientation == GfxRenderer::LandscapeClockwise);
      const uint8_t increase = upIncreases ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN;
      const uint8_t decrease = upIncreases ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP;
      for (const bool aware : {false, true}) {
        SETTINGS.sideButtonOrientationAware = aware;
        SETTINGS.frontButtonOrientationAware =
            aware ? C::FRONT_ORIENTATION_AWARE_ALL_BUTTONS : C::FRONT_ORIENTATION_AWARE_OFF;
        SETTINGS.orientation = (orientation + 1) % 4;  // The menu's actual orientation owns slider input.
        input.setMenuMode(true);
        const auto tap = [&](auto& slider, const uint8_t physical) {
          edge(physical, true);
          slider.loop();
          edge(physical, false);
          slider.loop();
        };
        const auto checkDirections = [&](auto& slider, const bool checkHold = false) {
          const int before = SliderOrientationSmokeTest::value(slider);
          tap(slider, increase);
          const int raised = SliderOrientationSmokeTest::value(slider);
          if (raised <= before) fail("Upper/right slider button did not increase (orientation=%d)", orientation);
          tap(slider, decrease);
          if (SliderOrientationSmokeTest::value(slider) >= raised)
            fail("Lower/left slider button did not decrease (orientation=%d)", orientation);
          checks += 2;
          if (checkHold) {
            // SDL-pushed edges do not update SDL's held-key state; use the simulator hold API.
            gpio.beginFrame();
            input.update();
            const auto button = input.sliderIncreaseButton();
            input.simulatorInjectPress(button);
            slider.loop();
            input.simulatorClearInputFrame();
            const int pressedValue = SliderOrientationSmokeTest::value(slider);
            delay(510);
            slider.loop();
            const int heldValue = SliderOrientationSmokeTest::value(slider);
            if (heldValue <= pressedValue) fail("Held upper slider button did not repeat upward");
            input.simulatorInjectRelease(button);
            slider.loop();
            input.simulatorClearInputFrame();
            if (SliderOrientationSmokeTest::value(slider) != heldValue) fail("Slider hold release added a step");
            checks += 2;
          }
        };
        input.setReaderMode(false);
        IntervalSelectionActivity interval(renderer, input, "SliderOrientation", StrId::STR_LINE_SPACING, 100, 50, 200,
                                           1, 5);
        interval.onEnter();
        // Theme hint drawing temporarily switches the renderer to portrait.
        renderer.setOrientation(GfxRenderer::Portrait);
        checkDirections(interval, true);
        renderer.setOrientation(orientation);
        interval.render(std::move(lock));
        if (!aware) captureStatusBarScreen(("slider-settings-" + std::to_string(orientation)).c_str());
        interval.onExit();
        // Touch percent selection uses a keypad, and touch reader sliders route their own UI events.
        if (input.hasTouchHardware()) continue;
        const auto checkCharacterFrontKeys = [&](auto& picker) {
          const bool cw = orientation == GfxRenderer::LandscapeClockwise;
          const bool ccw = orientation == GfxRenderer::LandscapeCounterClockwise;
          const auto assignedLeft = SETTINGS.frontButtonLeft;
          const auto assignedRight = SETTINGS.frontButtonRight;
          const bool plusIsAssignedLeft = (cw && assignedLeft < assignedRight) ||
                                          (ccw && assignedLeft > assignedRight) ||
                                          orientation == GfxRenderer::PortraitInverted;
          const auto plus = plusIsAssignedLeft ? assignedLeft : assignedRight;
          const auto minus = plusIsAssignedLeft ? assignedRight : assignedLeft;
          const int before = SliderOrientationSmokeTest::value(picker);
          tap(picker, plus);
          if (SliderOrientationSmokeTest::value(picker) != before + 1) {
            fail("Upper character spacing front key did not increase by one (orientation=%d)", orientation);
          }
          tap(picker, minus);
          if (SliderOrientationSmokeTest::value(picker) != before) {
            fail("Lower character spacing front key did not decrease by one (orientation=%d)", orientation);
          }
          checks += 2;
        };
        IntervalSelectionActivity characterSpacing(renderer, input, "CharacterSpacingOrientation",
                                                   StrId::STR_CHARACTER_SPACING, 5, 0, 10, 1, 1);
        characterSpacing.onEnter();
        checkCharacterFrontKeys(characterSpacing);
        if (orientation == GfxRenderer::LandscapeClockwise || orientation == GfxRenderer::LandscapeCounterClockwise) {
          std::swap(SETTINGS.frontButtonLeft, SETTINGS.frontButtonRight);
          checkCharacterFrontKeys(characterSpacing);
          std::swap(SETTINGS.frontButtonLeft, SETTINGS.frontButtonRight);
        }
        if (!aware) {
          characterSpacing.render(std::move(lock));
          captureStatusBarScreen(("slider-character-settings-" + std::to_string(orientation)).c_str());
        }
        characterSpacing.onExit();
        input.setReaderMode(true);
        EpubReaderPercentSelectionActivity percentSlider(renderer, input, 50.0f);
        percentSlider.onEnter();
        checkDirections(percentSlider);
        if (!aware) {
          percentSlider.render(std::move(lock));
          captureStatusBarScreen(("slider-percent-" + std::to_string(orientation)).c_str());
          SliderOrientationSmokeTest::enterKeypad(percentSlider);
          percentSlider.render(std::move(lock));
          captureStatusBarScreen(("keypad-percent-" + std::to_string(orientation)).c_str());
        }
        percentSlider.onExit();
        EpubReaderPercentSelectionActivity stableSlider(renderer, input, uint32_t{50}, uint32_t{100});
        stableSlider.onEnter();
        checkDirections(stableSlider);
        if (!aware) {
          const bool swapFront =
              orientation == GfxRenderer::PortraitInverted || orientation == GfxRenderer::LandscapeCounterClockwise;
          const uint8_t frontDecrease = swapFront ? SETTINGS.frontButtonRight : SETTINGS.frontButtonLeft;
          const uint8_t frontIncrease = swapFront ? SETTINGS.frontButtonLeft : SETTINGS.frontButtonRight;
          const int stableBefore = SliderOrientationSmokeTest::value(stableSlider);
          tap(stableSlider, frontDecrease);
          if (SliderOrientationSmokeTest::value(stableSlider) != stableBefore - 1)
            fail("Stable page front Left did not decrease by one page");
          tap(stableSlider, frontIncrease);
          if (SliderOrientationSmokeTest::value(stableSlider) != stableBefore)
            fail("Stable page front Right did not increase by one page");
          checks += 2;
          stableSlider.render(std::move(lock));
          captureStatusBarScreen(("slider-stable-page-" + std::to_string(orientation)).c_str());
          SliderOrientationSmokeTest::enterKeypad(stableSlider);
          stableSlider.render(std::move(lock));
          captureStatusBarScreen(("keypad-stable-page-" + std::to_string(orientation)).c_str());
        }
        stableSlider.onExit();
        EpubReaderDrawerActivity drawer(renderer, input, {}, nullptr, 50.0f, 0, 0, false, false, false, false, false,
                                        false, false, false, true, true, 0, 0, 30, false);
        drawer.onEnter();
        for (const auto pane :
             {ReaderDrawerPane::Spacing, ReaderDrawerPane::Margins, ReaderDrawerPane::CharacterSpacing,
              ReaderDrawerPane::AutoPageTurn, ReaderDrawerPane::Percent}) {
          for (const uint8_t focus : {0, 1}) {
            if (focus && pane != ReaderDrawerPane::Spacing && pane != ReaderDrawerPane::Margins) continue;
            SliderOrientationSmokeTest::open(drawer, pane, focus);
            if (focus == 0 && (pane == ReaderDrawerPane::Spacing || pane == ReaderDrawerPane::Margins)) {
              const bool swap = orientation == GfxRenderer::PortraitInverted ||
                                orientation == (oppositeEdges ? GfxRenderer::LandscapeCounterClockwise
                                                              : GfxRenderer::LandscapeClockwise);
              tap(drawer, swap ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN);
              if (SliderOrientationSmokeTest::focus(drawer) != 1) fail("Slider row selection lost its Down control");
              tap(drawer, swap ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP);
              if (SliderOrientationSmokeTest::focus(drawer) != 0) fail("Slider row selection lost its Up control");
              checks += 2;
            }
            if (pane != ReaderDrawerPane::Percent && pane != ReaderDrawerPane::AutoPageTurn)
              tap(drawer, SETTINGS.frontButtonConfirm);  // Enter value editing through the real loop.
            checkDirections(drawer, pane == ReaderDrawerPane::Spacing && focus == 0);
            if (pane == ReaderDrawerPane::CharacterSpacing) {
              checkCharacterFrontKeys(drawer);
              if (!aware) {
                drawer.render(std::move(lock));
                captureStatusBarScreen(("slider-character-reader-" + std::to_string(orientation)).c_str());
              }
            }
            if (!aware && pane == ReaderDrawerPane::Spacing && focus == 0) {
              drawer.render(std::move(lock));
              captureStatusBarScreen(("slider-reader-line-height-" + std::to_string(orientation)).c_str());
            }
          }
        }
        drawer.onExit();
      }
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    renderer.setOrientation(savedOrientation);
    ButtonNavigator::setMappedInputManager(mappedInputManager);
    gpio.beginFrame();
    LOG_INF("SMOKE", "Verified %s side-button layout in menus and embedded reader popups",
            deviceUsesHorizontalSideButtonsForMenus(gpio) ? "opposite-edge" : "stacked");
    if constexpr (metalio) {
      const auto front = buildControlsFrontButtonSettingsList(getSettingsList());
      if (front.size() != 9 || !settingKeyIs(front[0], "frontButtonOrientationAware") ||
          front[1].type != SettingType::SECTION_HEADER || front[1].nameId != StrId::STR_DIR_LEFT ||
          !settingKeyIs(front[2], "frontButtonLeftShort") || front[2].nameId != StrId::STR_HOME_BUTTON_TAP ||
          !settingKeyIs(front[3], "frontButtonLeftDouble") || front[3].nameId != StrId::STR_HOME_BUTTON_DOUBLE_TAP ||
          !settingKeyIs(front[4], "frontButtonLeftLong") || front[4].nameId != StrId::STR_LONG_PRESS_ACTION ||
          front[5].type != SettingType::SECTION_HEADER || front[5].nameId != StrId::STR_DIR_RIGHT ||
          !settingKeyIs(front[6], "frontButtonRightShort") || front[6].nameId != StrId::STR_HOME_BUTTON_TAP ||
          !settingKeyIs(front[7], "frontButtonRightDouble") || front[7].nameId != StrId::STR_HOME_BUTTON_DOUBLE_TAP ||
          !settingKeyIs(front[8], "frontButtonRightLong") || front[8].nameId != StrId::STR_LONG_PRESS_ACTION)
        fail("Metalio Front Buttons menu has the wrong groups, labels, or mapping keys");
      JsonDocument old;
      old["frontButtonLeft"] = C::FRONT_HW_RIGHT;
      old["frontButtonRight"] = C::FRONT_HW_LEFT;
      old["frontButtonLeftLong"] = C::FORCE_REFRESH;
      SETTINGS.fromJson(old.as<JsonVariantConst>());
      if (SETTINGS.frontButtonLeftShort != C::PAGE_TURN || SETTINGS.frontButtonRightShort != C::PREVIOUS_PAGE ||
          SETTINGS.frontButtonRightLong != C::FORCE_REFRESH)
        fail("Metalio lost previous assignments migrating to short-press settings");
      SETTINGS.frontButtonLeftShort = C::IGNORE;
      SETTINGS.frontButtonRightShort = C::LIBRARY;
      SETTINGS.frontButtonLeftDouble = C::SIDE_NEXT_CHAPTER;
      SETTINGS.frontButtonRightDouble = C::FORCE_REFRESH;
      SETTINGS.sideShortcutDoubleTapAction = C::SIDE_SHORTCUT_READER_MENU;
      JsonDocument updated;
      SETTINGS.toJson(updated);
      SETTINGS.fromJson(old.as<JsonVariantConst>());
      if (SETTINGS.frontButtonLeftDouble != C::IGNORE || SETTINGS.frontButtonRightDouble != C::IGNORE ||
          SETTINGS.sideShortcutDoubleTapAction != C::IGNORE)
        fail("Old Metalio settings should disable Double Tap");
      SETTINGS.fromJson(updated.as<JsonVariantConst>());
      if (SETTINGS.frontButtonLeftDouble != C::SIDE_NEXT_CHAPTER ||
          SETTINGS.frontButtonRightDouble != C::FORCE_REFRESH ||
          SETTINGS.sideShortcutDoubleTapAction != C::SIDE_SHORTCUT_READER_MENU)
        fail("Metalio Double Tap settings lost");
      if (SETTINGS.frontButtonLeftShort != C::IGNORE || SETTINGS.frontButtonRightShort != C::LIBRARY ||
          SETTINGS.frontButtonRightLong != C::FORCE_REFRESH)
        fail("Metalio short-press settings did not persist independently");
      SETTINGS.fromJson(original.as<JsonVariantConst>());
      LOG_INF("SMOKE", "Metalio Front Buttons row order, migration, and persistence passed");
    }
    LOG_INF("SMOKE", "Menu orientation labels/actions and reader preferences passed (%u checks)",
            static_cast<unsigned>(checks));
  }

  static void verifyRotateShortcutPickers() {
    JsonDocument original;
    SETTINGS.toJson(original);
    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    for (const auto shortcut :
         {CrossPointSettings::ROTATE_FLIP, CrossPointSettings::ROTATE_CCW, CrossPointSettings::ROTATE_CW,
          CrossPointSettings::SEARCH_BOOK, CrossPointSettings::ZOOM_IMAGE}) {
      std::fill(std::begin(SETTINGS.quickActionSlots), std::end(SETTINGS.quickActionSlots), CrossPointSettings::IGNORE);
      RenderLock lock;
      QuickActionsActivity editor(renderer, mappedInputManager);
      editor.onEnter();
      const auto press = [&](MappedInputManager::Button button) {
        mappedInputManager.simulatorInjectPress(button);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectRelease(button);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.update();
      };
      const auto down = mappedInputManager.menuButton(MappedInputManager::Button::Down);
      press(down);
      press(MappedInputManager::Button::Confirm);
      bool found = false;
      for (const auto action : QuickActions::shortcutActionOrder) {
        if (!QuickActions::isQuickActionSlotActionAvailable(action)) continue;
        if (action == shortcut) {
          found = true;
          break;
        }
        press(down);
      }
      if (!found) fail("Shortcut missing from Quick Action slots");
      editor.render(std::move(lock));
      const char* prefix = shortcut == CrossPointSettings::SEARCH_BOOK  ? "search"
                           : shortcut == CrossPointSettings::ZOOM_IMAGE ? "zoom"
                                                                        : "rotate";
      captureStatusBarScreen((std::string(prefix) + "-quick-action-picker").c_str());
      press(MappedInputManager::Button::Confirm);
      editor.render(std::move(lock));
      captureStatusBarScreen((std::string(prefix) + "-quick-action-assigned").c_str());
      // The overview starts on Shortcut; move past all five slots to Save.
      for (int i = 0; i < 6; ++i) press(down);
      press(MappedInputManager::Button::Confirm);
      editor.onExit();
      if (SETTINGS.quickActionSlots[0] != shortcut) fail("Quick Action picker did not save shortcut");
      JsonDocument saved;
      SETTINGS.toJson(saved);
      SETTINGS.quickActionSlots[0] = CrossPointSettings::IGNORE;
      SETTINGS.fromJson(saved.as<JsonVariantConst>());
      if (SETTINGS.quickActionSlots[0] != shortcut) fail("Quick Action did not survive reload");
    }
    const auto all = getSettingsList();
    const auto controls = buildControlsSettingsParentList(all);
    using C = CrossPointSettings;
    const auto verifyChoices = [&](const SettingInfo& setting, uint8_t ccw, uint8_t cw, uint8_t search) {
      for (const auto [raw, label] : {std::pair{ccw, StrId::STR_ROTATE_CCW}, std::pair{cw, StrId::STR_ROTATE_CW},
                                      std::pair{search, StrId::STR_SEARCH_BOOK}}) {
        const auto choice = std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw);
        if (choice == setting.enumRawValues.end() ||
            std::count(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw) != 1 ||
            setting.enumValues[static_cast<size_t>(choice - setting.enumRawValues.begin())] != label)
          fail("Shortcut missing, duplicated or mislabeled: %s", setting.key);
        if (!setting.valuePtr) fail("Shortcut must have a persistent setting: %s", setting.key);
        SETTINGS.fromJson(original.as<JsonVariantConst>());
        SETTINGS.*setting.valuePtr = raw;
        JsonDocument saved;
        SETTINGS.toJson(saved);
        SETTINGS.*setting.valuePtr = 255;
        SETTINGS.fromJson(saved.as<JsonVariantConst>());
        if (SETTINGS.*setting.valuePtr != raw) fail("Shortcut did not reload: %s", setting.key);
      }
    };
    const auto unfiltered = getBaseSettingsList();
    const auto verifySetting = [&](const char* key, uint8_t ccw, uint8_t cw, uint8_t search) {
      const auto setting = std::find_if(unfiltered.begin(), unfiltered.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (setting == unfiltered.end()) fail("Rotation setting is missing: %s", key);
      verifyChoices(*setting, ccw, cw, search);
    };
    for (const auto* key : {"shortPwrBtn", "doublePwrBtn", "longPwrBtn", "homeButtonTapAction",
                            "homeButtonDoubleTapAction", "homeButtonLongPressAction"})
      verifySetting(key, C::ROTATE_CCW, C::ROTATE_CW, C::SEARCH_BOOK);
    for (const auto* key : {"longPressMenuAction", "longPressBackAction"})
      verifySetting(key, C::LONG_MENU_ROTATE_CCW, C::LONG_MENU_ROTATE_CW, C::LONG_MENU_SEARCH_BOOK);
    for (const auto* key : {"sideButtonChordAction", "powerChordAction"})
      verifySetting(key, C::CHORD_ROTATE_CCW, C::CHORD_ROTATE_CW, C::CHORD_SEARCH_BOOK);
    for (const auto* key :
         {"sideButtonUpShort", "sideButtonUpDouble", "sideButtonUpLong", "sideButtonDownShort", "sideButtonDownDouble",
          "sideButtonDownLong", "frontButtonLeftLong", "frontButtonRightLong"})
      verifySetting(key, C::SIDE_ROTATE_COUNTERCLOCKWISE, C::SIDE_ROTATE_CLOCKWISE, C::SEARCH_BOOK);
#if CROSSINK_APP_CAP_TOUCH
    for (const auto* key : {"twoFingerSwipeUp", "twoFingerSwipeDown", "twoFingerSwipeLeft", "twoFingerSwipeRight",
                            "leftEdgeUp", "leftEdgeDown", "rightEdgeUp", "rightEdgeDown"})
      verifySetting(key, C::TWO_FINGER_SWIPE_ROTATE_CCW, C::TWO_FINGER_SWIPE_ROTATE_CW,
                    C::TWO_FINGER_SWIPE_SEARCH_BOOK);
#endif
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    SETTINGS.menuNavigation = C::MENU_NAV_DIRECTIONAL;
    SETTINGS.quickActionSlots[0] = C::ROTATE_CW;
    const auto verify = [&](const SettingInfo& setting, const uint8_t raw) {
      const auto choice = std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw);
      if (choice == setting.enumRawValues.end() ||
          std::count(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw) != 1 ||
          sideButtonOptionLabel(setting, static_cast<uint8_t>(choice - setting.enumRawValues.begin())) !=
              tr(STR_ROTATE_FLIP))
        fail("Rotate Page 180 missing, duplicated, or mislabeled: %s", setting.key);
      SETTINGS.*setting.valuePtr = raw;
      JsonDocument saved;
      SETTINGS.toJson(saved);
      SETTINGS.*setting.valuePtr = 255;
      SETTINGS.fromJson(saved.as<JsonVariantConst>());
      if (SETTINGS.*setting.valuePtr != raw) fail("Rotate Page 180 did not reload: %s", setting.key);
    };
    // Home uses the same shared catalog on hardware with a Home key.
    const auto home = buildHomeButtonActionSetting(StrId::STR_HOME_BUTTON_TAP, &CrossPointSettings::homeButtonTapAction,
                                                   "homeButtonTapAction");
    const auto homeChoice =
        std::find(home.enumRawValues.begin(), home.enumRawValues.end(), CrossPointSettings::ROTATE_FLIP);
    if (homeChoice == home.enumRawValues.end() ||
        sideButtonOptionLabel(home, homeChoice - home.enumRawValues.begin()) != tr(STR_ROTATE_FLIP))
      fail("Home catalog is missing Rotate Page 180");
    for (const auto submenu : {SettingAction::ControlsPowerButton, SettingAction::ControlsFrontButtons,
                               SettingAction::ControlsSideButtons, SettingAction::ControlsHomeButton}) {
      const auto parent = std::find_if(controls.begin(), controls.end(),
                                       [submenu](const SettingInfo& s) { return s.action == submenu; });
      if (parent == controls.end()) continue;
      const auto rows = submenu == SettingAction::ControlsPowerButton    ? buildControlsPowerSettingsList(all)
                        : submenu == SettingAction::ControlsFrontButtons ? buildControlsFrontButtonSettingsList(all)
                        : submenu == SettingAction::ControlsHomeButton   ? buildControlsHomeButtonSettingsList(all)
                                                                         : buildControlsSideButtonSettingsList(all);
      for (size_t row = 0; row < rows.size(); ++row) {
        const auto& setting = rows[row];
        const auto trigger = QuickActions::triggerForSetting(setting.valuePtr);
        if (trigger == QuickActions::Trigger::None) continue;
        const bool chord = trigger == QuickActions::Trigger::PowerUp || trigger == QuickActions::Trigger::UpDown;
        const bool longPress = trigger == QuickActions::Trigger::LongBack || trigger == QuickActions::Trigger::LongMenu;
        const bool side =
            trigger == QuickActions::Trigger::SideUpShort || trigger == QuickActions::Trigger::SideUpLong ||
            trigger == QuickActions::Trigger::SideDownShort || trigger == QuickActions::Trigger::SideDownLong ||
            trigger == QuickActions::Trigger::FrontLeftLong || trigger == QuickActions::Trigger::FrontRightLong;
        const uint8_t raw = chord       ? CrossPointSettings::CHORD_ROTATE_FLIP
                            : longPress ? CrossPointSettings::LONG_MENU_ROTATE_FLIP
                            : side      ? CrossPointSettings::SIDE_ROTATE_FLIP
                                        : CrossPointSettings::ROTATE_FLIP;
        verify(setting, raw);
        const auto index =
            std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw) - setting.enumRawValues.begin();
        // Start on the preceding option, then select Rotate through the actual popup.
        SETTINGS.*setting.valuePtr = setting.enumRawValues[index - 1];
        RenderLock lock;
        SettingsActivity editor(renderer, mappedInputManager);
        editor.onEnter();
        const auto press = [&](MappedInputManager::Button button) {
          mappedInputManager.simulatorInjectRelease(button);
          editor.loop();
          mappedInputManager.simulatorClearInputFrame();
        };
        press(MappedInputManager::Button::Confirm);
        press(MappedInputManager::Button::Confirm);
        if (editor.simulatorCategoryIndex() != 2) fail("Cannot reach Controls");
        for (size_t i = 0; i <= static_cast<size_t>(parent - controls.begin()); ++i)
          press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        press(MappedInputManager::Button::Confirm);
        if (editor.simulatorActiveSubmenu() != submenu) fail("Cannot enter shortcut submenu");
        for (size_t i = 0; editor.simulatorSelectedIndex() != static_cast<int>(row + 1) && i <= rows.size(); ++i)
          press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        if (editor.simulatorSelectedIndex() != static_cast<int>(row + 1)) fail("Cannot reach shortcut row");
        editor.render(std::move(lock));
        press(MappedInputManager::Button::Confirm);
        press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        editor.render(std::move(lock));
        captureStatusBarScreen((std::string("rotate-") + setting.key).c_str());
        mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        press(MappedInputManager::Button::Confirm);
        if (SETTINGS.*setting.valuePtr != raw) fail("Picker did not select Rotate Page 180: %s", setting.key);
        editor.onExit();
        LOG_INF("SMOKE", "Rotate picker selected and captured: %s", setting.key);
      }
    }
    for (const bool textReader : {false, true}) {
      std::unique_ptr<Activity> reader;
      if (textReader)
        reader = std::make_unique<TxtReaderActivity>(renderer, mappedInputManager, nullptr, 0);
      else
        reader = std::make_unique<EpubReaderActivity>(renderer, mappedInputManager, nullptr,
                                                      EpubReaderActivity::BookReaderSettingsData{}, 0);
      if (!reader->handleShortcutAction(CrossPointSettings::QUICK_ACTIONS) || !reader->blocksGlobalInput())
        fail("Reader filtered out the configured Rotate Page CW Quick Action");
      mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
      reader->loop();
      mappedInputManager.simulatorClearInputFrame();
      if (reader->blocksGlobalInput()) fail("Could not dismiss Rotate Page CW Quick Action popup");
      for (uint8_t orientation = 0; orientation < CrossPointSettings::ORIENTATION_COUNT; ++orientation) {
        SETTINGS.orientation = orientation;
        ReaderUtils::applyOrientation(renderer, orientation);
        // Chords use the typed overload; Home uses the raw-value overload.
        if (!reader->handleShortcutAction(CrossPointSettings::ROTATE_FLIP) ||
            SETTINGS.orientation != ReaderUtils::flippedOrientation(orientation) ||
            renderer.getOrientation() != ReaderUtils::toRendererOrientation(SETTINGS.orientation))
          fail("Typed Rotate shortcut failed");
        if (!reader->handleShortcutAction(static_cast<uint8_t>(CrossPointSettings::ROTATE_FLIP)) ||
            SETTINGS.orientation != orientation ||
            renderer.getOrientation() != ReaderUtils::toRendererOrientation(orientation))
          fail("Raw Rotate shortcut failed");
        for (const bool clockwise : {false, true}) {
          const auto action = clockwise ? C::ROTATE_CW : C::ROTATE_CCW;
          const auto reverse = clockwise ? C::ROTATE_CCW : C::ROTATE_CW;
          const auto expected = static_cast<uint8_t>((orientation + (clockwise ? 1 : 3)) % C::ORIENTATION_COUNT);
          if (!reader->handleShortcutAction(action) || SETTINGS.orientation != expected ||
              renderer.getOrientation() != ReaderUtils::toRendererOrientation(expected))
            fail("Typed directional rotation shortcut failed");
          if (!reader->handleShortcutAction(static_cast<uint8_t>(reverse)) || SETTINGS.orientation != orientation ||
              renderer.getOrientation() != ReaderUtils::toRendererOrientation(orientation))
            fail("Raw directional rotation shortcut failed");
        }
      }
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
    LOG_INF("SMOKE", "Simulator smoke test passed: rotation shortcut pickers, settings reload, and EPUB/TXT handlers");
  }

  static void verifyChargePreparation() {
    const std::string path = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
    const std::string leaf = "/books/Author/Series";
    const std::string sibling = "/books/Second Author/Other.epub";
    const std::string hidden = "/books/.hidden/Skip.epub";
    std::filesystem::create_directories("fs_" + leaf);
    std::filesystem::create_directories("fs_/books/Second Author");
    std::filesystem::create_directories("fs_/books/.hidden");
    std::string deep = "/books";
    for (int i = 0; i < 16; ++i) deep += "/deep";
    std::filesystem::create_directories("fs_" + deep);
    deep += "/Skip.epub";
    std::filesystem::copy_file("fs_" + path, "fs_" + deep);
    std::vector<std::string> expectedBooks{path, sibling};
    for (int i = 1; i <= 4; ++i) {
      expectedBooks.push_back(leaf + "/Book " + std::to_string(i) + ".EPUB");
    }
    for (size_t i = 1; i < expectedBooks.size(); ++i) {
      std::filesystem::copy_file("fs_" + path, "fs_" + expectedBooks[i]);
    }
    std::filesystem::copy_file("fs_" + path, "fs_" + hidden);

    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    APP_STATE.chargePreparationFolder = "/books";
    activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
    activityManager.loop();
    const auto tap = [&](MappedInputManager::Button button) {
      mappedInputManager.simulatorInjectPress(button);
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectRelease(button);
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
    };
    const auto capture = [&](const char* name) {
      RenderLock lock;
      activityManager.simulatorCurrentActivity()->render(std::move(lock));
      captureStatusBarScreen(name);
    };
    const auto openOptions = [&] {
      const auto system = buildSystemSettingsParentList(getSettingsList());
      const auto row = std::find_if(system.begin(), system.end(), [](const SettingInfo& info) {
        return info.action == SettingAction::PrepareBooksCharging;
      });
      if (row == system.end()) fail("Missing charging preparation setting");
      for (size_t i = 0; i <= static_cast<size_t>(row - system.begin()); ++i)
        tap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      capture("charging-system");
      tap(MappedInputManager::Button::Confirm);
      const auto* editor = dynamic_cast<SettingsActivity*>(activityManager.simulatorCurrentActivity());
      if (!editor || !editor->simulatorOptionPopupActive()) fail("Charging folder options did not open");
      capture("charging-options");
      tap(MappedInputManager::Button::Confirm);
    };
    for (int i = 0; i < 3; ++i) tap(MappedInputManager::Button::Confirm);
    openOptions();
    const auto* picker = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
    if (!picker || picker->simulatorFolderPath() != "/books") fail("Folder picker did not retain its starting folder");
    // Confirm opens the popup selection on press; its release must not
    // descend, but the first subsequent Open must enter the highlighted folder.
    tap(MappedInputManager::Button::Confirm);
    picker = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
    if (!picker || picker->simulatorFolderPath() != "/books/Author") fail("First Open did not enter Author folder");
    tap(MappedInputManager::Button::Confirm);
    picker = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
    if (!picker || picker->simulatorFolderPath() != leaf) fail("Open did not enter nested Series folder");
    capture("charging-book-only-folder");
    tap(MappedInputManager::Button::Right);
    if (APP_STATE.chargePreparationFolder != leaf || !activityManager.isCurrentActivityNamed("Settings"))
      fail("Could not select EPUB-only folder");
    tap(MappedInputManager::Button::Confirm);
    tap(MappedInputManager::Button::Confirm);
    tap(MappedInputManager::Button::Back);
    tap(MappedInputManager::Button::Back);
    tap(MappedInputManager::Button::Right);
    if (APP_STATE.chargePreparationFolder != "/books") fail("Could not select parent Books folder");
    APP_STATE.chargePreparationFolder.clear();
    if (!APP_STATE.loadFromFile() || APP_STATE.chargePreparationFolder != "/books") fail("Charging folder lost");
    Epub book(path, "/.crosspoint");
    const std::string cache = book.getCachePath();
    SETTINGS.sleepScreen = CrossPointSettings::BLANK;
    const std::string previousBook = APP_STATE.openEpubPath;
    const auto chargeWhileAsleep = [](SleepTrigger trigger = SleepTrigger::PowerButton) {
      ChargingBookPreparation preparation;
      const bool monochrome = activityManager.goToSleep({.trigger = trigger}, &preparation);
      return std::pair{monochrome, preparation.pollWake()};
    };
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CHARGE_PREPARATION_SMALL_STACK")) {
      const auto [monochrome, woke] = chargeWhileAsleep();
      if (!monochrome || woke || Storage.exists(cache.c_str()))
        fail("Small render stack ran charging preparation or failed to sleep normally");
      LOG_INF("SMOKE", "Simulator smoke test passed: charging skips the small render stack");
      return;
    }
    const std::string priority = "/priority.epub";
    std::filesystem::copy_file("fs_" + path, "fs_" + priority);
    const std::string olderRecent = "/older-recent.epub";
    const std::string newerRecent = "/newer-recent.epub";
    for (const auto& recent : {olderRecent, newerRecent}) std::filesystem::copy_file("fs_" + path, "fs_" + recent);
    // The active book is not the newest entry. One recent is also inside Books
    // and must not be prepared again when the folder walker finds it.
    RECENT_BOOKS.addOrUpdateBook(priority, "Current", "", "");
    RECENT_BOOKS.addOrUpdateBook(olderRecent, "Older", "", "");
    RECENT_BOOKS.addOrUpdateBook(sibling, "In folder", "", "");
    RECENT_BOOKS.addOrUpdateBook(newerRecent, "Newer", "", "");
    const std::string missingRecent = "/missing-recent.epub";
    RECENT_BOOKS.addOrUpdateBook(missingRecent, "Missing", "", "");
    APP_STATE.openEpubPath = priority;
    const auto [cablePainted, cableWoke] = chargeWhileAsleep(SleepTrigger::CableBoot);
    if (cablePainted || cableWoke) fail("Charging cable boot replaced its retained sleep screen");
    const Epub priorityBook(priority, "/.crosspoint");
    const auto priorityChapter = priorityBook.getCachePath() + "/layout/0/0.bin";
    if (!Storage.exists(priorityChapter.c_str())) fail("Charging session skipped the open EPUB outside the folder");
    const auto priorityStamp = std::filesystem::last_write_time("fs_" + priorityChapter);
    const auto firstChapterStamp = [&](const std::string& recent) {
      const auto chapter = Epub::cachePathForFilePath(recent, "/.crosspoint") + "/layout/0/0.bin";
      if (!Storage.exists(chapter.c_str())) fail("Charging did not prepare %s", recent.c_str());
      return std::filesystem::last_write_time("fs_" + chapter);
    };
    const auto newerStamp = firstChapterStamp(newerRecent);
    const auto inFolderStamp = firstChapterStamp(sibling);
    const auto olderStamp = firstChapterStamp(olderRecent);
    if (!(priorityStamp < newerStamp && newerStamp < inFolderStamp && inFolderStamp < olderStamp &&
          olderStamp < firstChapterStamp(expectedBooks.back())))
      fail("Charging did not prepare current, recents newest first, then the selected folder");
    if (Storage.exists(Epub::cachePathForFilePath(missingRecent, "/.crosspoint").c_str()))
      fail("Charging created a cache for a missing recent EPUB");
    for (const auto& recent : {priority, olderRecent, newerRecent, sibling, missingRecent})
      RECENT_BOOKS.removeByPath(recent);
    if (APP_STATE.openEpubPath != priority) fail("Charging session changed the current book");

    // An open book and a book found by the folder walker can both have a
    // saved finish flag even if they've never had a layout prepared.
    const std::string finishedPriority = "/finished-open.epub";
    const std::string finishedRecent = "/finished-recent.epub";
    const std::string fallbackPriority = "/unfinished-recent.epub";
    const std::string finishedInFolder = leaf + "/Finished.epub";
    const auto saveCompletion = [&](const std::string& bookPath, bool isCompleted, bool legacy = false) {
      const auto cachePath = legacy ? "/.crosspoint/epub_" + std::to_string(Epub::legacyCachePathHash(bookPath))
                                    : Epub::cachePathForFilePath(bookPath, "/.crosspoint");
      BookReadingStats stats{};
      stats.isCompleted = isCompleted;
      if (!Storage.ensureDirectoryExists(cachePath.c_str()) || !stats.save(cachePath))
        fail("Could not seed completion for %s", bookPath.c_str());
      return cachePath;
    };
    for (const auto& extra : {finishedPriority, finishedRecent, fallbackPriority, finishedInFolder})
      std::filesystem::copy_file("fs_" + path, "fs_" + extra);
    const auto finishedPriorityCache = saveCompletion(finishedPriority, true);
    const auto finishedRecentCache = saveCompletion(finishedRecent, true);
    const auto finishedFolderCache = saveCompletion(finishedInFolder, true, true);
    RECENT_BOOKS.addOrUpdateBook(fallbackPriority, "Unfinished recent", "", "");
    RECENT_BOOKS.addOrUpdateBook(finishedRecent, "Finished recent", "", "");
    APP_STATE.openEpubPath = finishedPriority;
    chargeWhileAsleep(SleepTrigger::CableBoot);
    const auto fallbackChapter = Epub::cachePathForFilePath(fallbackPriority, "/.crosspoint") + "/layout/0/0.bin";
    if (!Storage.exists(fallbackChapter.c_str())) fail("Charging did not prioritize an unfinished recent EPUB");
    for (const auto& skippedCache : {finishedPriorityCache, finishedRecentCache, finishedFolderCache}) {
      if (!BookReadingStats::peekCompleted(skippedCache) || Storage.exists((skippedCache + "/layout").c_str()) ||
          Storage.exists((skippedCache + "/charging-source-v1").c_str()))
        fail("Charging modified a finished EPUB's cache: %s", skippedCache.c_str());
    }
    const auto finishedStableCache = Epub::cachePathForFilePath(finishedInFolder, "/.crosspoint");
    if (Storage.exists(finishedStableCache.c_str())) fail("Charging migrated a finished EPUB's legacy cache");
    if (APP_STATE.openEpubPath != finishedPriority) fail("Charging changed the current book when it was finished");

    // Marking a book unfinished makes it eligible again, including under the selected folder.
    saveCompletion(finishedInFolder, false, true);
    chargeWhileAsleep(SleepTrigger::CableBoot);
    if (!Storage.exists((finishedStableCache + "/layout/0/0.bin").c_str()))
      fail("Charging skipped a book marked unfinished again");
    RECENT_BOOKS.removeByPath(finishedRecent);
    RECENT_BOOKS.removeByPath(fallbackPriority);

    for (const auto& expected : expectedBooks) {
      Epub prepared(expected, "/.crosspoint");
      if (!prepared.load(false, true, Epub::XLocationLoadMode::Skip) || prepared.getSpineItemsCount() < 1)
        fail("Missing book metadata for %s", expected.c_str());
      const auto preparedCache = prepared.getCachePath();
      for (int i = 0; i < prepared.getSpineItemsCount(); ++i) {
        const auto chapter = preparedCache + "/layout/" + std::to_string(i / 32) + "/" + std::to_string(i) + ".bin";
        if (!Storage.exists(chapter.c_str())) fail("Charging session missed chapter %d of %s", i, expected.c_str());
      }
      if (std::filesystem::last_write_time("fs_" + preparedCache + "/layout/0/0.bin") <= priorityStamp)
        fail("Charging session prepared %s before the priority EPUB", expected.c_str());
      if (Storage.exists((preparedCache + "/progress.bin").c_str())) fail("Charging session wrote reading progress");
    }
    FolderBookIterator walker("/books", FolderBookIterator::TraversalLimit::Skip);
    std::string nextBook;
    size_t visited = 0;
    for (auto result = walker.next(nextBook); result != FolderBookIterator::Result::Done;
         result = walker.next(nextBook)) {
      if (result == FolderBookIterator::Result::Error) fail("Skip traversal rejected the depth limit");
      if (result == FolderBookIterator::Result::Book) ++visited;
    }
    if (visited != expectedBooks.size() + 1) fail("Skip traversal lost valid siblings or visited an excluded book");
    for (const auto& excluded : {hidden, deep}) {
      const Epub skipped(excluded, "/.crosspoint");
      if (Storage.exists(skipped.getCachePath().c_str())) fail("Charging session scanned %s", excluded.c_str());
    }
    APP_STATE.openEpubPath = previousBook;
    const std::string first = cache + "/layout/0/0.bin";
    const auto stamp = std::filesystem::last_write_time("fs_" + first);
    const std::string added = leaf + "/Added.epub";
    std::filesystem::copy_file("fs_" + path, "fs_" + added);
    chargeWhileAsleep(SleepTrigger::CableBoot);
    if (std::filesystem::last_write_time("fs_" + first) != stamp) fail("Rewrote a prepared chapter");
    Epub addedBook(added, "/.crosspoint");
    if (!Section(addedBook, 0, renderer).getCachedPageCount()) fail("Did not prepare the newly added EPUB");

    const auto originalMargin = SETTINGS.screenMarginHorizontal;
    SETTINGS.screenMarginHorizontal = originalMargin == 5 ? 10 : 5;
    const auto readChapter = [&] {
      std::ifstream input("fs_" + first, std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    };
    const auto previousLayout = readChapter();
    chargeWhileAsleep(SleepTrigger::CableBoot);
    if (readChapter() == previousLayout) fail("Skipped a changed charging layout");
    SETTINGS.screenMarginHorizontal = originalMargin;
    chargeWhileAsleep(SleepTrigger::CableBoot);

    if (!Storage.remove(first.c_str())) fail("Could not clear charging-test chapter");
    {
      RenderLock lock;
      bool cancelled = false;
      SectionBuildOptions options{};
      options.cancellationObserved = &cancelled;
      // Stop at the first parser checkpoint. A retry should see only completed chapters.
      static bool stopAtCheckpoint;
      stopAtCheckpoint = false;
      options.onBuildCheckpoint = [] { stopAtCheckpoint = true; };
      options.shouldCancel = [](void*) { return stopAtCheckpoint; };
      if (EpubReaderActivity::prepareBookWhileCharging(path, renderer, options) || !cancelled ||
          Storage.exists(first.c_str()) || Storage.exists((first + ".part").c_str()))
        fail("Cancelled charging build published an incomplete chapter");
    }
    chargeWhileAsleep();
    if (!Storage.exists(first.c_str())) fail("Interrupted chapter was not prepared on retry");

    const std::string longBook = "/charging-partial/book.epub";
    Epub partialBook(longBook, "/.crosspoint");
    Section shortChapter(partialBook, 0, renderer);
    Section longChapter(partialBook, 1, renderer);
    struct StopDuringChapter {
      std::string temporaryCache;
      int checks = 0;
    };
    const auto interruptLongChapter = [&] {
      RenderLock lock;
      StopDuringChapter stop{partialBook.getCachePath() + "/layout/0/1.bin.part"};
      bool cancelled = false;
      SectionBuildOptions options{};
      options.cancellationObserved = &cancelled;
      options.cancelContext = &stop;
      options.shouldCancel = [](void* context) {
        auto& stop = *static_cast<StopDuringChapter*>(context);
        // Let the short first chapter finish and the second parse several pages.
        return Storage.exists(stop.temporaryCache.c_str()) && ++stop.checks > 12;
      };
      const bool finished = EpubReaderActivity::prepareBookWhileCharging(longBook, renderer, options);
      return !finished && cancelled && shortChapter.getCachedPageCount() && !longChapter.getCachedPageCount() &&
             longChapter.getParagraphIndexForPage(0) && !Storage.exists(stop.temporaryCache.c_str());
    };
    if (!interruptLongChapter()) fail("Interrupted charging build did not preserve a readable partial chapter");
    const auto shortPath = "fs_" + partialBook.getCachePath() + "/layout/0/0.bin";
    const auto shortStamp = std::filesystem::last_write_time(shortPath);
    APP_STATE.chargePreparationFolder = "/charging-partial";
    chargeWhileAsleep();
    if (!longChapter.getCachedPageCount() || std::filesystem::last_write_time(shortPath) != shortStamp ||
        Storage.exists((partialBook.getCachePath() + "/progress.bin").c_str())) {
      fail("Charging retry did not finish the partial chapter safely");
    }
    const auto margin = SETTINGS.screenMarginHorizontal;
    SETTINGS.screenMarginHorizontal = margin == 5 ? 10 : 5;
    if (!interruptLongChapter()) fail("Interrupted charging build did not save pages after a layout change");
    SETTINGS.screenMarginHorizontal = margin;
    // Drop USB as soon as writes start. The final blank frame must replace the live indicator.
    const std::string unplugFolder = "/unplug";
    const std::string unplugBook = unplugFolder + "/book.epub";
    std::filesystem::create_directory("fs_" + unplugFolder);
    std::filesystem::copy_file("fs_" + longBook, "fs_" + unplugBook);
    static std::string unplugMarker;
    unplugMarker = "fs_" + Epub(unplugBook, "/.crosspoint").getCachePath() + "/charging-source-v1";
    APP_STATE.openEpubPath = unplugBook;
    APP_STATE.chargePreparationFolder = unplugFolder;
    ChargingBookPreparation unplugged([] { return !std::filesystem::exists(unplugMarker); });
    if (!activityManager.goToSleep({}, &unplugged) || !unplugged.showedIndicator() || unplugged.pluggedIn())
      fail("Unplug did not complete the sleep screen after showing Indexing");
    const auto* pixels = renderer.getFrameBuffer();
    if (!std::all_of(pixels, pixels + renderer.getBufferSize(), [](uint8_t byte) { return byte == 0xff; }))
      fail("Unplug left Indexing pixels in the final blank sleep frame");
    chargeWhileAsleep();
    ChargingBookPreparation unchanged;
    if (!activityManager.goToSleep({}, &unchanged) || unchanged.showedIndicator())
      fail("An unchanged folder displayed Indexing");
    LOG_INF("SMOKE", "Unplug cleared Indexing and a warm folder left it hidden");
    SETTINGS.shortPwrBtn = CrossPointSettings::WAKE_ONLY;
    SDL_Event powerTap{};
    powerTap.type = SDL_KEYDOWN;
    powerTap.key.keysym.scancode = SDL_SCANCODE_P;
    if (SDL_PushEvent(&powerTap) != 1) fail("Could not inject wake request");
    const auto [paintedOnWake, wakeRequested] = chargeWhileAsleep();
    if (!wakeRequested || paintedOnWake) fail("Charging sleep did not go directly to the pending wake");
    verifyChargingImageCancellation();
    LOG_INF("SMOKE", "Simulator smoke test passed: charging preparation");
  }

  static void verifyChargingImageCancellation() {
    const std::string path = "/charging-image.epub";
    const Epub book(path, "/.crosspoint");
    const auto cache = book.getCachePath();
    RenderLock lock;

    const auto userFiles = {"dictionary.bin", "links.bin", "links.bin.bak"};
    std::filesystem::create_directories("fs_" + cache);
    for (const auto name : userFiles) std::ofstream("fs_" + cache + "/" + name, std::ios::binary) << name;

    const auto staged = cache + "/book.bin.tmp";
    bool reachedMetadataWrite = false;
    std::pair metadataState{&staged, &reachedMetadataWrite};
    SectionBuildOptions metadataOptions{};
    metadataOptions.cancelContext = &metadataState;
    metadataOptions.shouldCancel = [](void* context) {
      const auto& [path, reached] = *static_cast<decltype(metadataState)*>(context);
      *reached = Storage.exists(path->c_str());
      return *reached;
    };
    if (EpubReaderActivity::prepareBookWhileCharging(path, renderer, metadataOptions) || !reachedMetadataWrite ||
        Storage.exists(staged.c_str()) || Storage.exists((cache + "/book.bin").c_str()))
      fail("Cancelling during book metadata creation did not discard the staged metadata");

    for (const auto name : userFiles) {
      std::ifstream saved("fs_" + cache + "/" + name, std::ios::binary);
      if (std::string{std::istreambuf_iterator<char>(saved), {}} != name)
        fail("First charging preparation lost saved dictionary or footnote state");
    }

    // The whole chapter fits in one parser step. Once the checkpoint admits the step,
    // a subsequent cancellation check inside the image read would drop the image and
    // finalize that altered page before control returns to charging preparation.
    static bool parsing;
    parsing = false;
    bool admittedStep = false;
    SectionBuildOptions options{};
    options.onBuildCheckpoint = [] { parsing = true; };
    options.cancelContext = &admittedStep;
    options.shouldCancel = [](void* context) {
      auto& admitted = *static_cast<bool*>(context);
      if (!parsing) return false;
      return std::exchange(admitted, true);
    };
    if (!EpubReaderActivity::prepareBookWhileCharging(path, renderer, options) || !admittedStep)
      fail("An admitted image parse step did not finish while cancellation was pending");
    std::ifstream chapter("fs_" + cache + "/layout/0/0.bin", std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(chapter), std::istreambuf_iterator<char>()};
    if (bytes.find("pixel.gif") == std::string::npos)
      fail("Charging cancellation committed a chapter without its image");
    chapter.close();
    if (bytes.find("Before") == std::string::npos) fail("Original charging fixture missing its text");
    const auto receipt = cache + "/layout/prepared.bin";
    if (!EpubReaderActivity::prepareBookWhileCharging(path, renderer, {}) || !Storage.exists(receipt.c_str()))
      fail("Same-path replacement test needs a completed preparation receipt");
    const auto source = "fs_" + path;
    const auto time = std::filesystem::last_write_time(source);
    if (std::filesystem::file_size(source) != std::filesystem::file_size("fs_/replacement.epub"))
      fail("Replacement must keep its original size");
    const auto progress = "fs_" + cache + "/progress.bin";
    std::ofstream(progress, std::ios::binary) << "saved position";
    std::filesystem::copy_file("fs_/replacement.epub", source, std::filesystem::copy_options::overwrite_existing);
    std::filesystem::last_write_time(source, time);
    if (!EpubReaderActivity::prepareBookWhileCharging(path, renderer, {})) fail("Replacement failed to prepare");
    std::ifstream revised("fs_" + cache + "/layout/0/0.bin", std::ios::binary);
    const std::string result{std::istreambuf_iterator<char>(revised), {}};
    std::ifstream savedProgress(progress, std::ios::binary);
    if (result.find("Second") == std::string::npos || result.find("Before") != std::string::npos ||
        std::string(std::istreambuf_iterator<char>(savedProgress), {}) != "saved position")
      fail("Same-path replacement retained old text or lost reading progress");
    if (!EpubReaderActivity::prepareBookWhileCharging(path, renderer, {}, [](void*) { return false; }))
      fail("An unchanged replacement entered the write path");
    LOG_INF("SMOKE", "Same-size, same-timestamp EPUB replacement refreshed text and preserved progress");
    LOG_INF("SMOKE", "Simulator smoke test passed: charging cancellation preserved the image");
  }

  static void verifySdDebugLog() {
    constexpr auto path = "/crossink-debug.log";
    auto read = []() { return std::string(Storage.readFile(path).c_str()); };
    if (Storage.exists(path) || SdDebugLog::active()) fail("Debug logging is not off by default");
    LOG_INF("SDLOGTEST", "off-before");
    {
      SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
      RenderLock lock;
      SettingsActivity editor(renderer, mappedInputManager);
      editor.onEnter();
      const auto press = [&](MappedInputManager::Button button) {
        mappedInputManager.simulatorInjectRelease(button);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
      };
      const auto confirmPopup = [&]() {
        mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        press(MappedInputManager::Button::Confirm);
      };
      for (int i = 0; i < 3; ++i) press(MappedInputManager::Button::Confirm);
      if (editor.simulatorCategoryIndex() != 3) fail("Cannot reach System settings");
      const auto system = buildSystemSettingsParentList(getSettingsList());
      const auto advanced = std::find_if(system.begin(), system.end(), [](const SettingInfo& setting) {
        return setting.action == SettingAction::SystemAdvanced;
      });
      if (advanced == system.end()) fail("Cannot find Advanced settings");
      const auto down = mappedInputManager.menuButton(MappedInputManager::Button::Down);
      for (size_t i = 0; i <= static_cast<size_t>(advanced - system.begin()); ++i) press(down);
      press(MappedInputManager::Button::Confirm);
      if (editor.simulatorActiveSubmenu() != SettingAction::SystemAdvanced) fail("Cannot open Advanced settings");
      for (int i = 0; i < 2; ++i) press(down);
      press(MappedInputManager::Button::Confirm);
      if (!editor.simulatorOptionPopupActive() || SdDebugLog::active()) fail("Debug log requires confirmation");
      editor.render(std::move(lock));
      captureStatusBarScreen("sd-debug-log-confirmation");
      confirmPopup();  // Cancel is selected by default.
      if (editor.simulatorOptionPopupActive() || SdDebugLog::active() || Storage.exists(path))
        fail("Cancel wrote a debug log");
      press(MappedInputManager::Button::Confirm);
      if (!editor.simulatorOptionPopupActive()) fail("Debug log confirmation did not reopen");
      press(MappedInputManager::Button::Up);
      confirmPopup();
      if (editor.simulatorOptionPopupActive() || !SdDebugLog::active()) fail("Cannot start SD recording from Settings");
      editor.render(std::move(lock));
      captureStatusBarScreen("sd-debug-log-active");
      press(MappedInputManager::Button::Confirm);
      if (SdDebugLog::active() || editor.simulatorOptionPopupActive()) fail("Turning off the debug log did not flush");
      editor.onExit();
      if (!SdDebugLog::start()) fail("Cannot restart recording for sleep test");
    }
    LOG_INF("SDLOGTEST", "sleep-marker");
    SdDebugLog::beforeSleep();
    if (read().find("sleep-marker") == std::string::npos) fail("Sleep did not flush debug messages");
    SdDebugLog::stop();  // Simulate the normal RAM objects being reinitialized.
    SdDebugLog::resumeAfterSleep(true);
    if (!SdDebugLog::active()) fail("Recording did not resume after sleep");
    LOG_INF("SDLOGTEST", "wake-marker");
    SdDebugLog::beforeUsbDrive();
    LOG_INF("SDLOGTEST", "off-after");
    const auto retained = read();
    if (SdDebugLog::active() || retained.find("wake-marker") == std::string::npos ||
        retained.find("resumed after sleep") == std::string::npos || retained.find("off-before") != std::string::npos ||
        retained.find("off-after") != std::string::npos)
      fail("Debug file did not preserve only the enabled session");
    if (!SdDebugLog::start()) fail("Cannot restart recording");
    SdDebugLog::beforeSleep();
    SdDebugLog::stop();
    SdDebugLog::resumeAfterSleep(false);
    if (SdDebugLog::active()) fail("Debug logging unexpectedly resumed after a normal reboot");
    if (!Storage.remove(path)) fail("Cannot reset debug log fixture");
    {
      char bytes[1024] = {};
      auto file = Storage.open(path, O_CREAT | O_WRONLY);
      if (!file) fail("Cannot create capped log fixture");
      for (int i = 0; i < 256; ++i) {
        if (file.write(bytes, sizeof(bytes)) != sizeof(bytes)) fail("Cannot fill capped log fixture");
      }
      if (!file.close()) fail("Cannot finish capped log fixture");
    }
    if (SdDebugLog::start() || SdDebugLog::active()) fail("Debug logging writes beyond the file limit");
    LOG_INF("SMOKE", "Simulator smoke test passed: SD debug log");
  }

  static void verifyWifiTransmitPowerSettings() {
    JsonDocument original;
    SETTINGS.toJson(original);
    JsonDocument saved;
    SETTINGS.toJson(saved);
    const auto all = getSettingsList();
    const auto advanced = buildSystemAdvancedSettingsList(all);
    if (advanced.size() != 5 || advanced[0].valuePtr != &CrossPointSettings::wifiTransmitPower ||
        advanced[0].enumRawValues != std::vector<uint8_t>({0, 60, 34, 20, 8}))
      fail("Wi-Fi power menu does not expose the supported driver limits");
    if (advanced[1].nameId != StrId::STR_BATTERY_LOGGING ||
        advanced[1].valuePtr != &CrossPointSettings::batteryLogging || advanced[1].type != SettingType::TOGGLE)
      fail("Battery Logging is missing from Advanced settings");
    if (advanced[2].nameId != StrId::STR_RECORD_DEBUG_LOG || advanced[2].action != SettingAction::RecordDebugLog)
      fail("SD Debug Logging is missing from Advanced settings");
    for (const uint8_t enabled : {uint8_t{0}, uint8_t{1}}) {
      saved["batteryLogging"] = enabled;
      if (!SETTINGS.fromJson(saved.as<JsonVariantConst>()) || !SETTINGS.saveToFile())
        fail("Could not save Battery Logging");
      SETTINGS.batteryLogging = !enabled;
      if (!SETTINGS.loadFromFile() || SETTINGS.batteryLogging != enabled)
        fail("Battery Logging did not survive a settings reload");
    }
    saved.remove("batteryLogging");
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.batteryLogging != 0) fail("Battery Logging must be opt-in when upgrading");

    for (const uint8_t power : WifiTransmitPower::TRANSMIT_POWER_LEVELS) {
      saved["wifiTransmitPower"] = power;
      if (!SETTINGS.fromJson(saved.as<JsonVariantConst>()) || SETTINGS.wifiTransmitPower != power ||
          WifiTransmitPower::getLimit() != power)
        fail("Wi-Fi transmit power did not survive JSON import");
      if (!SETTINGS.saveToFile()) fail("Cannot save Wi-Fi transmit power");
      SETTINGS.wifiTransmitPower = 255;
      WifiTransmitPower::setLimit(0);
      if (!SETTINGS.loadFromFile() || SETTINGS.wifiTransmitPower != power || WifiTransmitPower::getLimit() != power)
        fail("Wi-Fi transmit power did not survive a settings reload");
    }
    saved.remove("wifiTransmitPower");
    SETTINGS.wifiTransmitPower = 34;
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.wifiTransmitPower != 0 || WifiTransmitPower::getLimit() != 0)
      fail("Old settings must leave Wi-Fi transmit power at Default");
    saved["wifiTransmitPower"] = 255;
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.wifiTransmitPower != 0 || WifiTransmitPower::getLimit() != 0)
      fail("Invalid Wi-Fi transmit power did not fall back to Default");

    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    RenderLock lock;
    applyRequestedTheme();
    SettingsActivity editor(renderer, mappedInputManager);
    editor.onEnter();
    const auto press = [&](MappedInputManager::Button button) {
      mappedInputManager.simulatorInjectRelease(button);
      editor.loop();
      mappedInputManager.simulatorClearInputFrame();
    };
    for (int i = 0; i < 3; ++i) press(MappedInputManager::Button::Confirm);
    if (editor.simulatorCategoryIndex() != 3) fail("Cannot reach System settings");
    const auto system = buildSystemSettingsParentList(all);
    const auto row = std::find_if(system.begin(), system.end(), [](const SettingInfo& setting) {
      return setting.action == SettingAction::SystemAdvanced;
    });
    if (row == system.end()) fail("Advanced settings submenu is missing");
    for (size_t i = 0; i <= static_cast<size_t>(row - system.begin()); ++i)
      press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
    press(MappedInputManager::Button::Confirm);
    if (editor.simulatorActiveSubmenu() != SettingAction::SystemAdvanced) fail("Cannot open Advanced settings");
    editor.render(std::move(lock));
    captureStatusBarScreen("wifi-power-advanced");
    press(MappedInputManager::Button::Confirm);
    if (!editor.simulatorOptionPopupActive()) fail("Wi-Fi power picker did not open");
    editor.render(std::move(lock));
    captureStatusBarScreen("wifi-power-options");
    for (int i = 0; i < 2; ++i) press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
    editor.loop();
    mappedInputManager.simulatorClearInputFrame();
    if (editor.simulatorOptionPopupActive() || SETTINGS.wifiTransmitPower != 34 || WifiTransmitPower::getLimit() != 34)
      fail("Wi-Fi power picker did not select 8.5 dBm");
    SETTINGS.wifiTransmitPower = 0;
    if (!SETTINGS.loadFromFile() || SETTINGS.wifiTransmitPower != 34)
      fail("Wi-Fi power picker did not persist its selection");
    editor.render(std::move(lock));
    captureStatusBarScreen("wifi-power-selected");
    editor.onExit();
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    if (!SETTINGS.saveToFile()) fail("Cannot restore Wi-Fi power test settings");
    LOG_INF("SMOKE", "Simulator smoke test passed: Wi-Fi transmit power defaults, validation, persistence and picker");
  }

  static void verifyIndexingPolicy() {
    const bool fullAvailable = ESP.getPsramSize() == 0;
    if (CrossPointSettings::defaultIndexingMethod() != CrossPointSettings::INDEXING_INCREMENTAL ||
        CrossPointSettings::fullSectionIndexingAvailable() != fullAvailable)
      fail("Indexing default/capability mismatch");
    JsonDocument original;
    SETTINGS.toJson(original);
    for (const uint8_t value : {uint8_t{0}, uint8_t{1}, uint8_t{255}}) {
      JsonDocument changed;
      changed.set(original.as<JsonVariantConst>());
      changed["indexingMethod"] = value;
      const uint8_t wanted = fullAvailable && value == 1 ? 1 : 0;
      SETTINGS.fromJson(changed.as<JsonVariantConst>());
      JsonDocument saved;
      SETTINGS.toJson(saved);
      if (SETTINGS.indexingMethod != wanted || saved["indexingMethod"].as<uint8_t>() != wanted)
        fail("Indexing mode did not normalize imported settings");
    }
    const auto all = getSettingsList();
    const auto hasIndexing = [](const auto& rows) {
      return std::any_of(rows.begin(), rows.end(),
                         [](const SettingInfo& setting) { return setting.nameId == StrId::STR_INDEXING_METHOD; });
    };
    if (hasIndexing(all) != fullAvailable || hasIndexing(buildReaderSettingsParentList(all)) != fullAvailable ||
        hasIndexing(buildBookReaderSettingsParentList(all)) != fullAvailable)
      fail("Indexing setting visibility does not match PSRAM capability");
    // Version 18 snapshot with just an indexing override and legacy Full Section.
    const std::string cache = "/.crosspoint/indexing-policy-smoke";
    if (!Storage.mkdir(cache.c_str())) fail("Cannot make indexing policy fixture");
    const std::string path = cache + "/reader_settings.bin";
    std::array<uint8_t, 165> record{};
    record[0] = 18;   // Reader settings version.
    record[1] = 1;    // Custom reader settings flag.
    record[23] = 1;   // Full Section.
    record[155] = 2;  // Indexing override bit 17.
    SETTINGS.indexingMethod = CrossPointSettings::INDEXING_INCREMENTAL;
    auto file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!file || file.write(record.data(), record.size()) != record.size() || !file.sync())
      fail("Cannot write indexing policy fixture");
    file.close();
    EpubReaderActivity::BookSettingsReadStatus status;
    const auto book = EpubReaderActivity::readBookReaderSettingsForSupport(cache, status);
    if (status != EpubReaderActivity::BookSettingsReadStatus::Loaded ||
        book.readerSettings.indexingMethod != (fullAvailable ? 1 : 0) || book.hasCustomReaderSettings != fullAvailable)
      fail("Old book indexing override did not obey available memory");
    if (!Storage.remove(path.c_str()) || !Storage.rmdir(cache.c_str())) fail("Cannot clear indexing policy fixture");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    LOG_INF("SMOKE", "Simulator smoke test passed: indexing policy PSRAM=%d, default incremental, full choice=%d",
            !fullAvailable, fullAvailable);
  }

  static void verifyTiltPageTurnSettings() {
    // Device/web lists own their descriptors. Persistence visits the identical
    // catalog without retaining a global copy or depending on UI lifetimes.
    {
      auto first = getBaseSettingsList();
      const auto second = getBaseSettingsList();
      if (first.size() > getBaseSettingsCapacity()) fail("Settings capacity is too small");
      size_t index = 0;
      forEachBaseSetting([&](const SettingInfo& setting) {
        if (index >= second.size()) fail("Streamed catalog has extra descriptors");
        const auto& expected = second[index++];
        if (setting.nameId != expected.nameId || setting.type != expected.type ||
            setting.valuePtr != expected.valuePtr || setting.value16Ptr != expected.value16Ptr ||
            setting.stringOffset != expected.stringOffset || setting.stringMaxLen != expected.stringMaxLen ||
            setting.obfuscated != expected.obfuscated || setting.key != expected.key ||
            setting.enumValues != expected.enumValues || setting.enumRawValues != expected.enumRawValues ||
            setting.enumStringValues != expected.enumStringValues)
          fail("Streamed settings descriptor differs from owned catalog");
      });
      if (index != second.size()) fail("Streamed catalog is missing descriptors");
      first.front().enumRawValues.clear();
      if (second.front().enumRawValues.empty()) fail("Settings lists share mutable storage");
      JsonDocument saved;
      SETTINGS.toJson(saved);
      for (const auto& setting : second) {
        if (!setting.key || (!setting.valuePtr && !setting.value16Ptr && !setting.stringOffset)) continue;
        const std::string key = std::string(setting.key) + (setting.obfuscated ? "_obf" : "");
        if (saved[key].isNull()) fail("Persisted descriptor missing from settings JSON: %s", key.c_str());
      }
      const uint8_t originalTracking = SETTINGS.trackReadingStats;
      const uint8_t originalShortcut = SETTINGS.shortPwrBtn;
      SETTINGS.trackReadingStats = 0;
      SETTINGS.shortPwrBtn = CrossPointSettings::READING_STATS;
      JsonDocument disabled;
      SETTINGS.toJson(disabled);
      SETTINGS.fromJson(disabled.as<JsonVariantConst>());
      if (SETTINGS.shortPwrBtn != CrossPointSettings::READING_STATS)
        fail("Disabled stats tracking discarded a persisted shortcut");
      const auto hidden = getSettingsList();
      const auto power = std::find_if(hidden.begin(), hidden.end(),
                                      [](const SettingInfo& setting) { return settingKeyIs(setting, "shortPwrBtn"); });
      if (power == hidden.end() || std::find(power->enumRawValues.begin(), power->enumRawValues.end(),
                                             CrossPointSettings::READING_STATS) != power->enumRawValues.end())
        fail("Stats shortcut still offered while tracking is disabled");
      SETTINGS.trackReadingStats = originalTracking;
      SETTINGS.shortPwrBtn = originalShortcut;
      LOG_INF("SMOKE", "Settings catalog ownership and streamed persistence checks passed (%zu entries)", index);
    }
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto all = getSettingsList();
    const auto controls = buildControlsSettingsParentList(all);
    const auto verifyRows = [](const std::vector<SettingInfo>& rows) {
      const auto direction = std::find_if(rows.begin(), rows.end(), [](const SettingInfo& setting) {
        return settingKeyIs(setting, "tiltPageTurnDirection");
      });
      const auto sensitivity = std::find_if(rows.begin(), rows.end(), [](const SettingInfo& setting) {
        return settingKeyIs(setting, "tiltSensitivity");
      });
      const auto nextOnly = std::find_if(rows.begin(), rows.end(), [](const SettingInfo& setting) {
        return settingKeyIs(setting, "tiltNextPageOnly");
      });
      if (!QuickActions::supportsTiltPageTurn()) {
        if (direction != rows.end() || sensitivity != rows.end() || nextOnly != rows.end())
          fail("Tilt settings exposed without a gyroscope");
        return;
      }
      if (direction == rows.end() || sensitivity == rows.end() || sensitivity != direction + 1 ||
          sensitivity->type != SettingType::ENUM || sensitivity->nameId != StrId::STR_TILT_SENSITIVITY ||
          sensitivity->valuePtr != &CrossPointSettings::tiltSensitivity ||
          sensitivity->enumValues != std::vector<StrId>({StrId::STR_SENSITIVITY_LOW, StrId::STR_SENSITIVITY_NORMAL,
                                                         StrId::STR_SENSITIVITY_HIGH}) ||
          std::count_if(rows.begin(), rows.end(),
                        [](const SettingInfo& setting) { return settingKeyIs(setting, "tiltSensitivity"); }) != 1 ||
          nextOnly == rows.end() || nextOnly != sensitivity + 1 || nextOnly->type != SettingType::TOGGLE ||
          nextOnly->nameId != StrId::STR_TILT_NEXT_PAGE_ONLY ||
          nextOnly->valuePtr != &CrossPointSettings::tiltNextPageOnly ||
          std::count_if(rows.begin(), rows.end(),
                        [](const SettingInfo& setting) { return settingKeyIs(setting, "tiltNextPageOnly"); }) != 1)
        fail("Tilt Next Page Only row order, binding, or availability mismatch");
    };
    verifyRows(all);
    verifyRows(controls);
    if (SETTINGS.tiltSensitivity != TiltSensitivity::NORMAL) fail("Tilt sensitivity must default to Normal");
    JsonDocument sensitivitySettings;
    SETTINGS.toJson(sensitivitySettings);
    for (const uint8_t sensitivity :
         {TiltSensitivity::LOW_SENSITIVITY, TiltSensitivity::NORMAL, TiltSensitivity::HIGH_SENSITIVITY}) {
      sensitivitySettings["tiltSensitivity"] = sensitivity;
      SETTINGS.fromJson(sensitivitySettings.as<JsonVariantConst>());
      if (SETTINGS.tiltSensitivity != sensitivity) fail("Tilt sensitivity JSON import changed a valid value");
      if (!SETTINGS.saveToFile()) fail("Cannot save tilt sensitivity");
      SETTINGS.tiltSensitivity = 255;
      if (!SETTINGS.loadFromFile() || SETTINGS.tiltSensitivity != sensitivity)
        fail("Tilt sensitivity did not survive disk reload");
    }
    sensitivitySettings.remove("tiltSensitivity");
    SETTINGS.fromJson(sensitivitySettings.as<JsonVariantConst>());
    if (SETTINGS.tiltSensitivity != TiltSensitivity::NORMAL) fail("Old settings must restore Normal tilt sensitivity");
    sensitivitySettings["tiltSensitivity"] = 255;
    SETTINGS.tiltSensitivity = TiltSensitivity::HIGH_SENSITIVITY;
    SETTINGS.fromJson(sensitivitySettings.as<JsonVariantConst>());
    if (SETTINGS.tiltSensitivity != TiltSensitivity::NORMAL) fail("Invalid tilt sensitivity must fall back to Normal");
    if (!QuickActions::supportsTiltPageTurn()) {
      SETTINGS.tiltPageTurn = 1;
      SETTINGS.tiltPageTurnDirection = 2;
      SETTINGS.tiltNextPageOnly = 1;
      if (!SETTINGS.saveToFile()) fail("Cannot save tilt settings without a gyroscope");
      SETTINGS.tiltPageTurn = 0;
      SETTINGS.tiltPageTurnDirection = 0;
      SETTINGS.tiltNextPageOnly = 0;
      if (!SETTINGS.loadFromFile() || SETTINGS.tiltPageTurn != 1 || SETTINGS.tiltPageTurnDirection != 2 ||
          SETTINGS.tiltNextPageOnly != 1)
        fail("Failed IMU probe lost saved tilt settings");
      SETTINGS.fromJson(original.as<JsonVariantConst>());
      if (!SETTINGS.saveToFile()) fail("Cannot restore tilt settings after persistence check");
      LOG_INF("SMOKE", "Simulator smoke test passed: tilt settings persist and remain hidden without a gyroscope");
      return;
    }
    if (SETTINGS.tiltNextPageOnly != 0) fail("Tilt Next Page Only must default to Off");

    SETTINGS.tiltNextPageOnly = 1;
    if (!SETTINGS.saveToFile()) fail("Cannot save tilt preference");
    SETTINGS.tiltNextPageOnly = 0;
    if (!SETTINGS.loadFromFile() || SETTINGS.tiltNextPageOnly != 1) fail("Tilt preference did not reload from disk");
    JsonDocument saved;
    SETTINGS.toJson(saved);
    SETTINGS.tiltNextPageOnly = 0;
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.tiltNextPageOnly != 1) fail("Tilt preference did not survive JSON export/import");
    saved.remove("tiltNextPageOnly");
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.tiltNextPageOnly != 0) fail("Old settings export must restore bidirectional tilt");
    saved["tiltNextPageOnly"] = 255;
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.tiltNextPageOnly != 0) fail("Invalid tilt preference did not fall back to Off");

    // Activate the actual Controls row, then reload its saved value.
    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    SETTINGS.tiltPageTurn = 1;
    RenderLock lock;
    SettingsActivity editor(renderer, mappedInputManager);
    editor.onEnter();
    const auto press = [&](MappedInputManager::Button button) {
      mappedInputManager.simulatorInjectRelease(button);
      editor.loop();
      mappedInputManager.simulatorClearInputFrame();
    };
    press(MappedInputManager::Button::Confirm);
    press(MappedInputManager::Button::Confirm);
    if (editor.simulatorCategoryIndex() != 2) fail("Cannot reach Controls for tilt preference");
    const auto row = std::find_if(controls.begin(), controls.end(),
                                  [](const SettingInfo& setting) { return settingKeyIs(setting, "tiltNextPageOnly"); });
    for (size_t i = 0; i <= static_cast<size_t>(row - controls.begin()); ++i)
      press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
    editor.render(std::move(lock));
    captureStatusBarScreen("tilt-next-page-only-off");
    press(MappedInputManager::Button::Confirm);
    if (SETTINGS.tiltNextPageOnly != 1) fail("Controls row did not enable Next Page Only");
    editor.render(std::move(lock));
    captureStatusBarScreen("tilt-next-page-only-on");
    SETTINGS.tiltNextPageOnly = 0;
    if (!SETTINGS.loadFromFile() || SETTINGS.tiltNextPageOnly != 1)
      fail("Controls row did not persist tilt preference");
    // Exercise the real sensitivity picker and its persisted selection.
    press(mappedInputManager.menuButton(MappedInputManager::Button::Up));
    press(MappedInputManager::Button::Confirm);
    if (!editor.simulatorOptionPopupActive()) fail("Tilt sensitivity picker did not open");
    editor.render(std::move(lock));
    captureStatusBarScreen("tilt-sensitivity-options");
    press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
    editor.loop();
    mappedInputManager.simulatorClearInputFrame();
    if (editor.simulatorOptionPopupActive() || SETTINGS.tiltSensitivity != TiltSensitivity::HIGH_SENSITIVITY)
      fail("Tilt sensitivity picker did not select High");
    editor.render(std::move(lock));
    captureStatusBarScreen("tilt-sensitivity-high");
    SETTINGS.tiltSensitivity = TiltSensitivity::NORMAL;
    if (!SETTINGS.loadFromFile() || SETTINGS.tiltSensitivity != TiltSensitivity::HIGH_SENSITIVITY)
      fail("Tilt sensitivity picker did not persist High");
    editor.onExit();
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    if (!SETTINGS.saveToFile()) fail("Cannot restore tilt test settings");
    LOG_INF("SMOKE", "Simulator smoke test passed: tilt settings order, device toggle, disk and JSON persistence");
  }

  static void verifyReaderControlsSettings() {
    const auto all = getSettingsList();
    const auto controls = buildControlsSettingsParentList(all);
    if (!deviceHasFrontButtons()) {
      if (hasSettingByName(all, StrId::STR_MENU_NAVIGATION) || hasSettingByName(controls, StrId::STR_MENU_NAVIGATION))
        fail("Menu navigation must be hidden on devices without front buttons");
    } else if (controls.empty() || controls.back().valuePtr != &CrossPointSettings::menuNavigation) {
      fail("Menu navigation must be the last shared Controls setting on front-button devices");
    }
    JsonDocument navigationOriginal;
    SETTINGS.toJson(navigationOriginal);
    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    JsonDocument legacyNavigation;
    SETTINGS.fromJson(legacyNavigation.as<JsonVariantConst>());
    if (SETTINGS.menuNavigation != CrossPointSettings::MENU_NAV_DIRECTIONAL)
      fail("Missing menu navigation must preserve the Directional default");
    for (const uint8_t mode : {CrossPointSettings::MENU_NAV_DIRECTIONAL, CrossPointSettings::MENU_NAV_CLASSIC}) {
      SETTINGS.menuNavigation = mode;
      JsonDocument saved;
      SETTINGS.toJson(saved);
      if (saved["menuNavigation"].as<uint8_t>() != mode) fail("Menu navigation missing from settings JSON");
      SETTINGS.menuNavigation = 255;
      SETTINGS.fromJson(saved.as<JsonVariantConst>());
      if (SETTINGS.menuNavigation != mode) fail("Menu navigation JSON round trip failed");
    }
    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    legacyNavigation["menuNavigation"] = 255;
    SETTINGS.fromJson(legacyNavigation.as<JsonVariantConst>());
    if (SETTINGS.menuNavigation != CrossPointSettings::MENU_NAV_DIRECTIONAL)
      fail("Invalid menu navigation must preserve the default");
    SETTINGS.fromJson(navigationOriginal.as<JsonVariantConst>());
    const auto gestures = buildControlsTapsGesturesSettingsList(all);
    if (gpio.hasTouch()) {
      if (hasSettingByName(all, StrId::STR_TOUCH_READER_CONTROLS)) fail("Retired touch setting still visible");
      if (gestures.size() < 3 || gestures[0].nameId != StrId::STR_NEXT_PAGE ||
          gestures[1].nameId != StrId::STR_PREV_PAGE)
        fail("Page gesture settings missing");
      JsonDocument beforeEditor;
      SETTINGS.toJson(beforeEditor);
      SETTINGS.disablePageTurnGestures = 1;
      RenderLock editorLock;
      SettingsActivity editor(renderer, mappedInputManager);
      editor.onEnter();
      const auto press = [&](MappedInputManager::Button button) {
        mappedInputManager.simulatorInjectRelease(button);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
      };
      press(MappedInputManager::Button::Confirm);
      press(MappedInputManager::Button::Confirm);
      if (editor.simulatorCategoryIndex() != 2) fail("Cannot reach Controls settings");
      const auto gestureMenu = std::find_if(controls.begin(), controls.end(), [](const SettingInfo& setting) {
        return setting.action == SettingAction::ControlsTapsGestures;
      });
      if (gestureMenu == controls.end()) fail("Taps & Gestures submenu missing");
      for (size_t i = 0; i <= static_cast<size_t>(gestureMenu - controls.begin()); ++i) {
        press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      }
      press(MappedInputManager::Button::Confirm);
      if (editor.simulatorActiveSubmenu() != SettingAction::ControlsTapsGestures)
        fail("Cannot open Taps & Gestures settings");
      editor.render(std::move(editorLock));
      captureStatusBarScreen("page-gestures-disabled");
      press(MappedInputManager::Button::Confirm);
      if (editor.simulatorOptionPopupActive()) fail("Disabled page gesture opened picker");
      SETTINGS.disablePageTurnGestures = 0;
      editor.render(std::move(editorLock));
      captureStatusBarScreen("taps-and-gestures");
      press(MappedInputManager::Button::Confirm);
      if (!editor.simulatorOptionPopupActive()) fail("Enabled page gesture picker unavailable");
      press(MappedInputManager::Button::Back);
      const auto hold = std::find_if(gestures.begin(), gestures.end(), [](const SettingInfo& setting) {
        return setting.nameId == StrId::STR_WORD_HOLD_ACTION;
      });
      if (hold == gestures.end() || hold->enumValues.size() <= CrossPointSettings::WORD_HOLD_ASK ||
          hold->enumValues[CrossPointSettings::WORD_HOLD_ASK] != StrId::STR_ASK)
        fail("Missing Ask option for long-press text");
      for (int i = 0; i < std::distance(gestures.begin(), hold); ++i)
        press(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      press(MappedInputManager::Button::Confirm);
      if (!editor.simulatorOptionPopupActive()) fail("Long-press text picker unavailable");
      editor.render(std::move(editorLock));
      captureStatusBarScreen("long-press-text-options");
      press(MappedInputManager::Button::Back);
      editor.simulatorOpenFrontButtons();
      editor.render(std::move(editorLock));
      captureStatusBarScreen("front-button-shortcuts");
      editor.onExit();
      SETTINGS.fromJson(beforeEditor.as<JsonVariantConst>());
    } else if (!gestures.empty()) {
      fail("Touch gestures exposed on a button-only device");
    }
    LOG_INF("SMOKE", "Reader touch device settings visibility and activation passed");
    const auto& base = getBaseSettingsList();
    const size_t expectedBaseSettingsCapacity = getBaseSettingsCapacity();
    if (base.size() != expectedBaseSettingsCapacity || base.capacity() < expectedBaseSettingsCapacity) {
      fail("Base settings allocation mismatch: size=%zu expected=%zu capacity=%zu", base.size(),
           expectedBaseSettingsCapacity, base.capacity());
    }
    const auto device = buildSystemDeviceSettingsList(all);
    if (device.size() < 3 || device[1].nameId != StrId::STR_TIME_TO_SLEEP ||
        device[2].nameId != StrId::STR_CUSTOM_BOOTSCREEN) {
      fail("Custom bootscreen setting order mismatch");
    }
    JsonDocument original;
    SETTINGS.toJson(original);
    for (const bool importingCrossPoint : {false, true}) {
      for (uint8_t spacing = 0; spacing <= CrossPointSettings::MAX_WORD_SPACING; ++spacing) {
        JsonDocument savedSpacing;
        savedSpacing["wordSpacing"] = spacing;
        SETTINGS.fromJson(savedSpacing.as<JsonVariantConst>(), importingCrossPoint);
        if (SETTINGS.wordSpacing != spacing) fail("CrossInk word spacing changed during settings load");
      }
    }
    JsonDocument crossPointSpacing;
    crossPointSpacing["wordSpacing"] = 100;
    SETTINGS.fromJson(crossPointSpacing.as<JsonVariantConst>(), true);
    if (SETTINGS.wordSpacing != 0) fail("CrossPoint normal word spacing did not migrate to level 0");
    JsonDocument migratedSpacing;
    SETTINGS.toJson(migratedSpacing);
    SETTINGS.wordSpacing = 4;
    SETTINGS.fromJson(migratedSpacing.as<JsonVariantConst>());
    if (SETTINGS.wordSpacing != 0) fail("Migrated word spacing did not survive reload");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    for (uint8_t mode = 0; mode <= CrossPointSettings::PAGE_TURN_GESTURE_DISABLED; ++mode) {
      JsonDocument legacy;
      legacy["pageTurnGesture"] = mode;
      SETTINGS.fromJson(legacy.as<JsonVariantConst>());
      if (SETTINGS.pageTurnGesture != mode || SETTINGS.previousPageGesture != mode) {
        fail("Legacy page gesture migration mismatch");
      }
    }
    constexpr uint8_t importedGestures[] = {CrossPointSettings::TAP_AND_SWIPE, CrossPointSettings::TAP_ONLY,
                                            CrossPointSettings::SWIPE_ONLY, CrossPointSettings::INVERTED_TAP};
    for (uint8_t mode = 0; mode < 4; ++mode) {
      JsonDocument crosspoint;
      crosspoint["touchReaderControls"] = mode;
      crosspoint["disableReaderTouchscreen"] = 1;
      SETTINGS.fromJson(crosspoint.as<JsonVariantConst>(), true);
      if (SETTINGS.disableReaderTouchscreen || SETTINGS.disablePageTurnGestures ||
          SETTINGS.pageTurnGesture != importedGestures[mode] ||
          SETTINGS.previousPageGesture != importedGestures[mode]) {
        fail("CrossPoint touch settings migration mismatch");
      }
      JsonDocument migrated;
      SETTINGS.toJson(migrated);
      SETTINGS.disableReaderTouchscreen = 1;
      SETTINGS.pageTurnGesture = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
      SETTINGS.previousPageGesture = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
      SETTINGS.fromJson(migrated.as<JsonVariantConst>());
      if (SETTINGS.disableReaderTouchscreen || SETTINGS.disablePageTurnGestures ||
          SETTINGS.pageTurnGesture != importedGestures[mode] ||
          SETTINGS.previousPageGesture != importedGestures[mode]) {
        fail("Migrated CrossPoint touch settings did not survive reload");
      }
    }
    // The namespaced file must preserve intentional locks, including older files without gesture keys.
    JsonDocument locked;
    locked["touchReaderControls"] = 1;
    locked["disableReaderTouchscreen"] = 1;
    SETTINGS.fromJson(locked.as<JsonVariantConst>());
    if (!SETTINGS.disableReaderTouchscreen) fail("CrossInk touch lock was lost");
    locked["pageTurnGesture"] = CrossPointSettings::TAP_ONLY;
    locked["previousPageGesture"] = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
    SETTINGS.fromJson(locked.as<JsonVariantConst>(), true);
    if (!SETTINGS.disableReaderTouchscreen || SETTINGS.pageTurnGesture != CrossPointSettings::TAP_ONLY ||
        SETTINGS.previousPageGesture != CrossPointSettings::PAGE_TURN_GESTURE_DISABLED) {
      fail("Legacy CrossInk gesture settings were treated as CrossPoint");
    }
    SETTINGS.previousPageGesture = CrossPointSettings::SWIPE_ONLY;
    SETTINGS.pageTurnGesture = CrossPointSettings::TAP_ONLY;
    SETTINGS.customBootscreenEnabled = 0;
    SETTINGS.tapToHideStatusBar = 0;
    JsonDocument saved;
    SETTINGS.toJson(saved);
    SETTINGS.previousPageGesture = CrossPointSettings::TAP_AND_SWIPE;
    SETTINGS.customBootscreenEnabled = 1;
    SETTINGS.tapToHideStatusBar = 1;
    SETTINGS.fromJson(saved.as<JsonVariantConst>());
    if (SETTINGS.previousPageGesture != CrossPointSettings::SWIPE_ONLY ||
        SETTINGS.pageTurnGesture != CrossPointSettings::TAP_ONLY || SETTINGS.customBootscreenEnabled ||
        SETTINGS.tapToHideStatusBar) {
      fail("Reader controls settings round-trip mismatch");
    }
    constexpr char CROSSINK_SETTINGS_FILE_BAK[] = "/.crosspoint/crossink-settings.json.bak";
    constexpr char LEGACY_SETTINGS_FILE_JSON[] = "/.crosspoint/settings.json";
    const char* const crossInkSettingsPath = CrossPointSettings::getFilePath();
    const bool hadCrossInkSettings = Storage.exists(crossInkSettingsPath);
    const String savedCrossInkSettings = hadCrossInkSettings ? Storage.readFile(crossInkSettingsPath) : String();
    const bool hadCrossInkSettingsBackup = Storage.exists(CROSSINK_SETTINGS_FILE_BAK);
    const String savedCrossInkSettingsBackup =
        hadCrossInkSettingsBackup ? Storage.readFile(CROSSINK_SETTINGS_FILE_BAK) : String();
    const bool hadLegacySettings = Storage.exists(LEGACY_SETTINGS_FILE_JSON);
    const String savedLegacySettings = hadLegacySettings ? Storage.readFile(LEGACY_SETTINGS_FILE_JSON) : String();

    JsonDocument crossInkSettings;
    crossInkSettings["touchReaderControls"] = 1;
    crossInkSettings["pageTurnGesture"] = CrossPointSettings::TAP_ONLY;
    crossInkSettings["previousPageGesture"] = CrossPointSettings::SWIPE_ONLY;
    crossInkSettings["disableReaderTouchscreen"] = 0;
    crossInkSettings["wordSpacing"] = 4;
    String crossInkJson;
    serializeJson(crossInkSettings, crossInkJson);

    JsonDocument crossPointSettings;
    crossPointSettings["touchReaderControls"] = 2;
    crossPointSettings["disableReaderTouchscreen"] = 1;
    crossPointSettings["wordSpacing"] = 100;
    String crossPointJson;
    serializeJson(crossPointSettings, crossPointJson);

    if (!Storage.writeFile(crossInkSettingsPath, crossInkJson) ||
        !Storage.writeFile(LEGACY_SETTINGS_FILE_JSON, crossPointJson)) {
      fail("Could not write settings migration test fixture");
    }
    SETTINGS.disableReaderTouchscreen = 1;
    SETTINGS.pageTurnGesture = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
    SETTINGS.previousPageGesture = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
    if (!SETTINGS.loadFromFile() || SETTINGS.disableReaderTouchscreen ||
        SETTINGS.pageTurnGesture != CrossPointSettings::TAP_ONLY ||
        SETTINGS.previousPageGesture != CrossPointSettings::SWIPE_ONLY || SETTINGS.wordSpacing != 4) {
      fail("CrossInk settings file did not take precedence over CrossPoint settings");
    }

    // A corrupt CrossInk file still blocks the foreign fallback. It is safer
    // to leave settings unchanged than to silently import CrossPoint values.
    if (!Storage.writeFile(crossInkSettingsPath, "{")) fail("Could not corrupt CrossInk settings test fixture");
    if (SETTINGS.loadFromFile() || SETTINGS.disableReaderTouchscreen ||
        SETTINGS.pageTurnGesture != CrossPointSettings::TAP_ONLY ||
        SETTINGS.previousPageGesture != CrossPointSettings::SWIPE_ONLY) {
      fail("Corrupt CrossInk settings fell through to CrossPoint settings");
    }

    // An interrupted atomic replacement leaves the CrossInk backup as the
    // sole namespaced file. Recover it before considering CrossPoint's file.
    if (!Storage.writeFile(CROSSINK_SETTINGS_FILE_BAK, crossInkJson) || !Storage.remove(crossInkSettingsPath)) {
      fail("Could not create interrupted CrossInk settings fixture");
    }
    SETTINGS.disableReaderTouchscreen = 1;
    SETTINGS.pageTurnGesture = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
    SETTINGS.previousPageGesture = CrossPointSettings::PAGE_TURN_GESTURE_DISABLED;
    if (!SETTINGS.loadFromFile() || SETTINGS.disableReaderTouchscreen ||
        SETTINGS.pageTurnGesture != CrossPointSettings::TAP_ONLY ||
        SETTINGS.previousPageGesture != CrossPointSettings::SWIPE_ONLY || !Storage.exists(crossInkSettingsPath) ||
        Storage.exists(CROSSINK_SETTINGS_FILE_BAK) || SETTINGS.wordSpacing != 4) {
      fail("Interrupted CrossInk settings save did not recover before CrossPoint import");
    }

    if (!Storage.remove(crossInkSettingsPath)) fail("Could not remove CrossInk settings migration fixture");
    if (!SETTINGS.loadFromFile() || SETTINGS.wordSpacing != 0 || !Storage.exists(crossInkSettingsPath)) {
      fail("CrossPoint word spacing file migration failed");
    }
    SETTINGS.wordSpacing = 4;
    if (!SETTINGS.loadFromFile() || SETTINGS.wordSpacing != 0) {
      fail("Migrated word spacing was not saved to CrossInk settings");
    }
    LOG_INF("SMOKE", "CrossPoint word spacing migration and CrossInk spacing preservation passed");

    if (hadCrossInkSettings) {
      if (!Storage.writeFile(crossInkSettingsPath, savedCrossInkSettings)) fail("Could not restore CrossInk settings");
    } else if (Storage.exists(crossInkSettingsPath) && !Storage.remove(crossInkSettingsPath)) {
      fail("Could not remove CrossInk settings test fixture");
    }
    if (hadCrossInkSettingsBackup) {
      if (!Storage.writeFile(CROSSINK_SETTINGS_FILE_BAK, savedCrossInkSettingsBackup)) {
        fail("Could not restore CrossInk settings backup");
      }
    } else if (Storage.exists(CROSSINK_SETTINGS_FILE_BAK) && !Storage.remove(CROSSINK_SETTINGS_FILE_BAK)) {
      fail("Could not remove CrossInk settings backup fixture");
    }
    if (hadLegacySettings) {
      if (!Storage.writeFile(LEGACY_SETTINGS_FILE_JSON, savedLegacySettings)) fail("Could not restore legacy settings");
    } else if (Storage.exists(LEGACY_SETTINGS_FILE_JSON) && !Storage.remove(LEGACY_SETTINGS_FILE_JSON)) {
      fail("Could not remove legacy settings test fixture");
    }

    SETTINGS.librarySortMethod = 3;
    SETTINGS.librarySortDescending = 0;
    SETTINGS.libraryListExpanded = 1;
    SETTINGS.recentBooksView = CrossPointSettings::RECENT_BOOKS_GRID;
    SETTINGS.libraryShowMarkdown = 0;
    SETTINGS.libraryHideFinishedBooks = 1;
    JsonDocument librarySaved;
    SETTINGS.toJson(librarySaved);
    SETTINGS.librarySortMethod = 0;
    SETTINGS.librarySortDescending = 1;
    SETTINGS.libraryListExpanded = 0;
    SETTINGS.recentBooksView = CrossPointSettings::RECENT_BOOKS_LIST;
    SETTINGS.libraryShowMarkdown = 1;
    SETTINGS.libraryHideFinishedBooks = 0;
    SETTINGS.fromJson(librarySaved.as<JsonVariantConst>());
    if (SETTINGS.librarySortMethod != 3 || SETTINGS.librarySortDescending || !SETTINGS.libraryListExpanded ||
        SETTINGS.recentBooksView != CrossPointSettings::RECENT_BOOKS_GRID || SETTINGS.libraryShowMarkdown ||
        !SETTINGS.libraryHideFinishedBooks) {
      fail("Library settings round-trip mismatch");
    }
    librarySaved["librarySortMethod"] = 99;
    librarySaved["libraryShowTxt"] = 2;
    librarySaved["libraryHideFinishedBooks"] = 2;
    librarySaved["recentBooksView"] = 2;
    SETTINGS.fromJson(librarySaved.as<JsonVariantConst>());
    if (SETTINGS.librarySortMethod != 3 || SETTINGS.libraryShowTxt != 1 || !SETTINGS.libraryHideFinishedBooks ||
        SETTINGS.recentBooksView != CrossPointSettings::RECENT_BOOKS_LIST) {
      fail("Invalid Library settings were not rejected");
    }
    librarySaved.remove("recentBooksView");
    SETTINGS.recentBooksView = CrossPointSettings::RECENT_BOOKS_GRID;
    SETTINGS.fromJson(librarySaved.as<JsonVariantConst>());
    if (SETTINGS.recentBooksView != CrossPointSettings::RECENT_BOOKS_LIST)
      fail("Missing Recently Opened view did not default to List");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
  }

  static void verifyUpDownShortcutAvailability() {
    const auto allSettings = getSettingsList();
    const auto frontSettings = buildControlsFrontButtonSettingsList(allSettings);
    const bool hasMenuHold = hasSettingByName(frontSettings, StrId::STR_LONG_PRESS_MENU_ACTION);
    if (hasMenuHold == deviceUsesMetalioFrontButtons()) fail("Front Menu hold does not match the device layout");
    if constexpr (deviceUsesMetalioFrontButtons()) {
      if (QuickActionsActivityTest::isTriggerAvailable(QuickActions::Trigger::LongMenu))
        fail("Metalio exposes the obsolete Menu hold trigger");
      const auto legacy = SETTINGS.longPressMenuAction;
      SETTINGS.longPressMenuAction = CrossPointSettings::LONG_MENU_QUICK_LOCK;
      if (SETTINGS.effectiveLongPressMenuAction() != CrossPointSettings::LONG_MENU_OFF)
        fail("Metalio executes obsolete Menu hold action");
      SETTINGS.longPressMenuAction = legacy;
    }
    const auto sideButtonSettings = buildControlsSideButtonSettingsList(allSettings);
    const bool hasSideButtonChord =
        std::any_of(sideButtonSettings.begin(), sideButtonSettings.end(),
                    [](const SettingInfo& setting) { return setting.nameId == StrId::STR_SIDE_BUTTON_CHORD; });
    if (hasSideButtonChord != deviceSupportsSideButtonChord(gpio)) {
      fail("Side-button chord availability does not match device controls");
    }

    if (QuickActionsActivityTest::isTriggerAvailable(QuickActions::Trigger::UpDown) !=
        deviceSupportsSideButtonChord(gpio)) {
      fail("Quick Actions Up + Down availability does not match device controls");
    }

    const auto chordSetting = std::find_if(allSettings.begin(), allSettings.end(), [](const SettingInfo& setting) {
      return settingKeyIs(setting, "powerChordAction");
    });
    if (chordSetting == allSettings.end()) fail("Power chord setting is missing");
    if (std::find(chordSetting->enumRawValues.begin(), chordSetting->enumRawValues.end(),
                  CrossPointSettings::CHORD_QUICK_ACTIONS) == chordSetting->enumRawValues.end()) {
      fail("Quick Actions is missing from the Power + Up chord setting");
    }
    if (CrossPointSettings::HOME_READER != 36 || CrossPointSettings::SELECT_CHAPTER != 38 ||
        CrossPointSettings::SHORT_PWRBTN_COUNT != 45 || CrossPointSettings::CHORD_HOME_READER != 32 ||
        CrossPointSettings::CHORD_SELECT_CHAPTER != 34 || CrossPointSettings::POWER_CHORD_ACTION_COUNT != 41) {
      fail("Home/Reader changed persisted shortcut IDs or counts");
    }
    if (QuickActions::actionLabel(CrossPointSettings::HOME_READER) != StrId::STR_HOME_READER) {
      fail("Home/Reader shortcut label mismatch");
    }
    if (!QuickActions::isActionAvailable(CrossPointSettings::HOME_READER)) {
      fail("Home/Reader is unavailable on this device");
    }
    const auto containsShortcut = [](const std::vector<SettingInfo>& settings, const char* key,
                                     const ShortcutOptionCatalog catalog,
                                     const CrossPointSettings::SHORT_PWRBTN action = CrossPointSettings::HOME_READER) {
      const auto setting = std::find_if(settings.begin(), settings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (setting == settings.end()) return false;
      const uint8_t raw = shortcutRawValue(catalog, action);
      const auto choice = std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), raw);
      return choice != setting->enumRawValues.end() &&
             setting->enumValues[static_cast<size_t>(choice - setting->enumRawValues.begin())] ==
                 QuickActions::actionLabel(action) &&
             std::count(setting->enumRawValues.begin(), setting->enumRawValues.end(), raw) == 1;
    };
    if (!containsShortcut(allSettings, "shortPwrBtn", ShortcutOptionCatalog::PowerButton) ||
        !containsShortcut(sideButtonSettings, "sideButtonUpShort", ShortcutOptionCatalog::SideButton) ||
        !containsShortcut(allSettings, "powerChordAction", ShortcutOptionCatalog::ButtonChord)) {
      fail("Home/Reader shortcut availability or settings mapping mismatch");
    }
    for (const auto action : {CrossPointSettings::BACK_HOME, CrossPointSettings::HOME_READER}) {
      if (!QuickActions::isQuickActionSlotActionAvailable(action)) fail("Navigation missing from Quick Actions");
      for (const char* key : {"shortPwrBtn", "longPwrBtn", "doublePwrBtn"}) {
        if (!containsShortcut(allSettings, key, ShortcutOptionCatalog::PowerButton, action))
          fail("Navigation missing from power shortcut %s", key);
      }
      for (const char* key : {"longPressMenuAction", "longPressBackAction"}) {
        if (!containsShortcut(allSettings, key, ShortcutOptionCatalog::LongPress, action))
          fail("Navigation missing from long-press shortcut %s", key);
      }
      if (!containsShortcut(allSettings, "powerChordAction", ShortcutOptionCatalog::ButtonChord, action))
        fail("Navigation missing from power chord");
      if (deviceSupportsSideButtonChord(gpio) &&
          !containsShortcut(allSettings, "sideButtonChordAction", ShortcutOptionCatalog::ButtonChord, action))
        fail("Navigation missing from side chord");
      for (const char* key : {"sideButtonUpShort", "sideButtonUpLong", "sideButtonDownShort", "sideButtonDownLong"}) {
        if (!containsShortcut(sideButtonSettings, key, ShortcutOptionCatalog::SideButton, action))
          fail("Navigation missing from side shortcut %s", key);
      }
      if (gpio.hasHomeKey()) {
        for (const char* key : {"homeButtonTapAction", "homeButtonDoubleTapAction", "homeButtonLongPressAction"}) {
          if (!containsShortcut(allSettings, key, ShortcutOptionCatalog::HomeButton, action))
            fail("Navigation missing or duplicated in Home shortcut %s", key);
        }
      }
    }
    if (CrossPointSettings::BACK_HOME != 37 || CrossPointSettings::CHORD_BACK_HOME != 33 ||
        CrossPointSettings::HOME_BUTTON_BACK_HOME != 23 || CrossPointSettings::LONG_MENU_HOME_READER != 25 ||
        CrossPointSettings::LONG_MENU_BACK_HOME != 26)
      fail("Navigation changed persisted IDs");
    JsonDocument savedNavigationSettings;
    SETTINGS.toJson(savedNavigationSettings);
    for (const auto action : {CrossPointSettings::BACK_HOME, CrossPointSettings::HOME_READER}) {
      const auto chord = shortcutRawValue(ShortcutOptionCatalog::ButtonChord, action);
      const auto longPress = shortcutRawValue(ShortcutOptionCatalog::LongPress, action);
      SETTINGS.shortPwrBtn = action;
      SETTINGS.longPwrBtn = action;
      SETTINGS.powerChordAction = chord;
      SETTINGS.sideButtonUpLong = action;
      SETTINGS.longPressMenuAction = longPress;
      SETTINGS.longPressBackAction = longPress;
      SETTINGS.quickActionSlots[0] = action;
      JsonDocument roundTrip;
      SETTINGS.toJson(roundTrip);
      SETTINGS.fromJson(savedNavigationSettings.as<JsonVariantConst>());
      SETTINGS.fromJson(roundTrip.as<JsonVariantConst>());
      if (SETTINGS.shortPwrBtn != action || SETTINGS.longPwrBtn != action || SETTINGS.powerChordAction != chord ||
          SETTINGS.sideButtonUpLong != action || SETTINGS.longPressMenuAction != longPress ||
          SETTINGS.longPressBackAction != longPress || SETTINGS.quickActionSlots[0] != action)
        fail("Navigation assignments did not survive settings reload");
    }
    SETTINGS.fromJson(savedNavigationSettings.as<JsonVariantConst>());
    for (const auto action :
         {CrossPointSettings::TWO_FINGER_SWIPE_BACK_HOME, CrossPointSettings::TWO_FINGER_SWIPE_HOME_READER}) {
      if (!CrossPointSettings::isTwoFingerSwipeActionAvailable(action, false, false))
        fail("Navigation swipe unexpectedly requires a frontlight");
      if (gpio.hasTouch()) {
        SETTINGS.leftEdgeUp = action;
        if (gpio.supportsMultiTouch()) SETTINGS.twoFingerSwipeUp = action;
        JsonDocument swipeRoundTrip;
        SETTINGS.toJson(swipeRoundTrip);
        SETTINGS.fromJson(savedNavigationSettings.as<JsonVariantConst>());
        SETTINGS.fromJson(swipeRoundTrip.as<JsonVariantConst>());
        if (SETTINGS.leftEdgeUp != action || (gpio.supportsMultiTouch() && SETTINGS.twoFingerSwipeUp != action))
          fail("Navigation swipe did not survive settings reload");
      }
    }
    SETTINGS.fromJson(savedNavigationSettings.as<JsonVariantConst>());
    if (gpio.hasHomeKey()) {
      const auto homeSettings = buildControlsHomeButtonSettingsList(allSettings);
      for (const char* key : {"homeButtonTapAction", "homeButtonDoubleTapAction", "homeButtonLongPressAction"}) {
        if (!containsShortcut(homeSettings, key, ShortcutOptionCatalog::HomeButton)) {
          fail("Home/Reader is missing from a Home-button shortcut picker");
        }
      }
      for (auto field : {&CrossPointSettings::homeButtonTapAction, &CrossPointSettings::homeButtonDoubleTapAction,
                         &CrossPointSettings::homeButtonLongPressAction}) {
        const uint8_t saved = SETTINGS.*field;
        SETTINGS.*field = CrossPointSettings::HOME_READER;
        JsonDocument homeRoundTrip;
        SETTINGS.toJson(homeRoundTrip);
        SETTINGS.*field = CrossPointSettings::IGNORE;
        SETTINGS.fromJson(homeRoundTrip.as<JsonVariantConst>());
        if (SETTINGS.*field != CrossPointSettings::HOME_READER) {
          fail("Home/Reader Home-button assignment did not survive settings reload");
        }
        SETTINGS.*field = saved;
      }
    }
    const uint8_t savedPowerAction = SETTINGS.shortPwrBtn;
    const uint8_t savedChordAction = SETTINGS.powerChordAction;
    const uint8_t savedQuickActionSlot = SETTINGS.quickActionSlots[0];
    SETTINGS.shortPwrBtn = CrossPointSettings::HOME_READER;
    SETTINGS.powerChordAction = CrossPointSettings::CHORD_HOME_READER;
    SETTINGS.quickActionSlots[0] = CrossPointSettings::HOME_READER;
    JsonDocument shortcutRoundTrip;
    SETTINGS.toJson(shortcutRoundTrip);
    SETTINGS.shortPwrBtn = CrossPointSettings::IGNORE;
    SETTINGS.powerChordAction = CrossPointSettings::CHORD_DISABLED;
    SETTINGS.quickActionSlots[0] = CrossPointSettings::IGNORE;
    SETTINGS.fromJson(shortcutRoundTrip.as<JsonVariantConst>());
    if (SETTINGS.shortPwrBtn != CrossPointSettings::HOME_READER ||
        SETTINGS.powerChordAction != CrossPointSettings::CHORD_HOME_READER ||
        SETTINGS.quickActionSlots[0] != CrossPointSettings::HOME_READER) {
      fail("Home/Reader settings round-trip did not match device availability");
    }
    SETTINGS.shortPwrBtn = savedPowerAction;
    SETTINGS.powerChordAction = savedChordAction;
    SETTINGS.quickActionSlots[0] = savedQuickActionSlot;
    if (!gpio.hasHomeKey() &&
        std::find(chordSetting->enumRawValues.begin(), chordSetting->enumRawValues.end(),
                  CrossPointSettings::CHORD_TOGGLE_HOME_BUTTON) != chordSetting->enumRawValues.end()) {
      fail("Toggle Home Button is still offered without a Home key");
    }
    if (std::find(chordSetting->enumRawValues.begin(), chordSetting->enumRawValues.end(),
                  CrossPointSettings::CHORD_PREVIOUS_PAGE) == chordSetting->enumRawValues.end()) {
      fail("Previous Page was removed by an unrelated power-button action ID");
    }
    if (!gpio.hasTouch() &&
        std::find(chordSetting->enumRawValues.begin(), chordSetting->enumRawValues.end(),
                  CrossPointSettings::CHORD_TOGGLE_TOUCHSCREEN) != chordSetting->enumRawValues.end()) {
      fail("Toggle Touchscreen is still offered without touch hardware");
    }
    if (!Frontlight.present() &&
        std::find(chordSetting->enumRawValues.begin(), chordSetting->enumRawValues.end(),
                  CrossPointSettings::CHORD_TOGGLE_FRONTLIGHT) != chordSetting->enumRawValues.end()) {
      fail("Toggle Frontlight is still offered without a frontlight");
    }

    const auto hasLibrary = [](const SettingInfo& setting, const ShortcutOptionCatalog catalog) {
      const auto raw = shortcutRawValue(catalog, CrossPointSettings::LIBRARY);
      const auto choice = std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), raw);
      return choice != setting.enumRawValues.end() &&
             setting.enumValues[static_cast<size_t>(choice - setting.enumRawValues.begin())] == StrId::STR_LIBRARY;
    };
    const auto verifyLibraryChoice = [&](const char* key, const ShortcutOptionCatalog catalog) {
      const auto setting = std::find_if(allSettings.begin(), allSettings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (setting == allSettings.end() || !hasLibrary(*setting, catalog)) {
        fail("Library shortcut is missing or mislabeled in %s", key);
      }
    };
    verifyLibraryChoice("shortPwrBtn", ShortcutOptionCatalog::PowerButton);
    verifyLibraryChoice("longPwrBtn", ShortcutOptionCatalog::PowerButton);
    for (const char* key : {"sideButtonUpShort", "sideButtonUpLong", "sideButtonDownShort", "sideButtonDownLong"}) {
      verifyLibraryChoice(key, ShortcutOptionCatalog::SideButton);
      const auto setting = std::find_if(allSettings.begin(), allSettings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      for (const auto [action, suffix] :
           {std::pair{CrossPointSettings::SIDE_ROTATE_COUNTERCLOCKWISE, StrId::STR_ROTATE_CCW},
            std::pair{CrossPointSettings::SIDE_ROTATE_CLOCKWISE, StrId::STR_ROTATE_CW},
            std::pair{CrossPointSettings::SIDE_ROTATE_FLIP, StrId::STR_ROTATE_FLIP}}) {
        const auto choice = std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), action);
        const std::string expected = I18N.get(suffix);
        if (choice == setting->enumRawValues.end() ||
            sideButtonOptionLabel(*setting, static_cast<uint8_t>(choice - setting->enumRawValues.begin())) !=
                expected) {
          fail("Orientation shortcut is missing or mislabeled in %s", key);
        }
      }
    }
    for (uint8_t orientation = 0; orientation < CrossPointSettings::ORIENTATION_COUNT; ++orientation) {
      if (ReaderUtils::flippedOrientation(ReaderUtils::flippedOrientation(orientation)) != orientation ||
          ReaderUtils::flippedOrientation(orientation) !=
              ReaderUtils::rotatedOrientation(ReaderUtils::rotatedOrientation(orientation, true), true)) {
        fail("Flip must turn the screen 180 degrees from every orientation");
      }
    }
    verifyLibraryChoice("powerChordAction", ShortcutOptionCatalog::ButtonChord);
    verifyLibraryChoice("longPressMenuAction", ShortcutOptionCatalog::LongPress);
    verifyLibraryChoice("longPressBackAction", ShortcutOptionCatalog::LongPress);
    const auto verifySleepChoice = [&](const char* key, const ShortcutOptionCatalog catalog) {
      const auto setting = std::find_if(allSettings.begin(), allSettings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      const auto raw = shortcutRawValue(catalog, CrossPointSettings::SLEEP);
      if (setting == allSettings.end() || raw == SHORTCUT_OPTION_UNAVAILABLE) {
        fail("Sleep shortcut is missing from %s", key);
      }
      const auto choice = std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), raw);
      const std::string expected = catalog == ShortcutOptionCatalog::PowerButton
                                       ? std::string(tr(STR_SLEEP)) + "/" + tr(STR_WAKE)
                                       : tr(STR_SLEEP);
      if (choice == setting->enumRawValues.end() ||
          sideButtonOptionLabel(*setting, static_cast<uint8_t>(choice - setting->enumRawValues.begin())) != expected) {
        fail("Sleep shortcut has the wrong label in %s", key);
      }
    };
    verifySleepChoice("shortPwrBtn", ShortcutOptionCatalog::PowerButton);
    verifySleepChoice("longPwrBtn", ShortcutOptionCatalog::PowerButton);
    for (const char* key : {"shortPwrBtn", "longPwrBtn", "doublePwrBtn"}) {
      const auto setting = std::find_if(allSettings.begin(), allSettings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (setting == allSettings.end()) fail("Power shortcut setting is missing: %s", key);
      // Double presses are recognized only while awake. Neither wake nor
      // the combined sleep/wake action belongs in that picker.
      const bool doublePress = settingKeyIs(*setting, "doublePwrBtn");
      if (doublePress && std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(),
                                   CrossPointSettings::SLEEP) != setting->enumRawValues.end())
        fail("Double power press offers Sleep/Wake");
      for (const auto [action, label] : {std::pair{CrossPointSettings::SLEEP_ONLY, StrId::STR_SLEEP},
                                         std::pair{CrossPointSettings::WAKE_ONLY, StrId::STR_WAKE}}) {
        const auto choice = std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), action);
        if (doublePress && action == CrossPointSettings::WAKE_ONLY) {
          if (choice != setting->enumRawValues.end()) fail("Double power press offers Wake");
          continue;
        }
        if (choice == setting->enumRawValues.end() ||
            sideButtonOptionLabel(*setting, static_cast<uint8_t>(choice - setting->enumRawValues.begin())) !=
                I18N.get(label)) {
          fail("Power-only shortcut is missing or mislabeled in %s", key);
        }
      }
    }
    const uint8_t savedShortPowerAction = SETTINGS.shortPwrBtn;
    for (const auto [action, wakes] :
         {std::pair{CrossPointSettings::IGNORE, false}, std::pair{CrossPointSettings::SLEEP_ONLY, false},
          std::pair{CrossPointSettings::WAKE_ONLY, true}, std::pair{CrossPointSettings::SLEEP, true}}) {
      SETTINGS.shortPwrBtn = action;
      if (SETTINGS.shortPowerPressWakes() != wakes) fail("Short Power wake policy does not match its shortcut");
    }
    SETTINGS.shortPwrBtn = savedShortPowerAction;
    verifySleepChoice("powerChordAction", ShortcutOptionCatalog::ButtonChord);
    verifySleepChoice("longPressMenuAction", ShortcutOptionCatalog::LongPress);
    verifySleepChoice("longPressBackAction", ShortcutOptionCatalog::LongPress);
    for (const char* key : {"sideButtonUpShort", "sideButtonUpLong", "sideButtonDownShort", "sideButtonDownLong"}) {
      const auto side = std::find_if(sideButtonSettings.begin(), sideButtonSettings.end(),
                                     [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (side != sideButtonSettings.end()) {
        const auto sleep = std::find(side->enumRawValues.begin(), side->enumRawValues.end(), CrossPointSettings::SLEEP);
        if (sleep == side->enumRawValues.end() ||
            sideButtonOptionLabel(*side, static_cast<uint8_t>(sleep - side->enumRawValues.begin())) != tr(STR_SLEEP)) {
          fail("Sleep shortcut has the wrong label in %s", key);
        }
      }
    }
    if (gpio.hasHomeKey()) {
      verifyLibraryChoice("homeButtonTapAction", ShortcutOptionCatalog::HomeButton);
      verifyLibraryChoice("homeButtonDoubleTapAction", ShortcutOptionCatalog::HomeButton);
      verifyLibraryChoice("homeButtonLongPressAction", ShortcutOptionCatalog::HomeButton);
      verifySleepChoice("homeButtonTapAction", ShortcutOptionCatalog::HomeButton);
      verifySleepChoice("homeButtonDoubleTapAction", ShortcutOptionCatalog::HomeButton);
      verifySleepChoice("homeButtonLongPressAction", ShortcutOptionCatalog::HomeButton);
    }
    if (hasSideButtonChord) {
      const auto side =
          std::find_if(sideButtonSettings.begin(), sideButtonSettings.end(),
                       [](const SettingInfo& setting) { return settingKeyIs(setting, "sideButtonChordAction"); });
      if (side == sideButtonSettings.end() || !hasLibrary(*side, ShortcutOptionCatalog::ButtonChord)) {
        fail("Library shortcut is missing from the filtered Up + Down choices");
      }
      const auto sleep =
          std::find(side->enumRawValues.begin(), side->enumRawValues.end(), CrossPointSettings::CHORD_SLEEP);
      if (sleep == side->enumRawValues.end() ||
          sideButtonOptionLabel(*side, static_cast<uint8_t>(sleep - side->enumRawValues.begin())) != tr(STR_SLEEP)) {
        fail("Sleep shortcut is missing or mislabeled in the filtered Up + Down choices");
      }
    }
    if (!QuickActions::isQuickActionSlotActionAvailable(CrossPointSettings::LIBRARY) ||
        QuickActions::actionLabel(CrossPointSettings::LIBRARY) != StrId::STR_LIBRARY) {
      fail("Library is missing from Quick Actions choices");
    }

    const auto verifyReaderChoices = [&](const char* key, const uint8_t raw, const uint8_t zoom) {
      const auto setting = std::find_if(allSettings.begin(), allSettings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (setting == allSettings.end()) fail("Missing shortcut setting: %s", key);
      const auto image = std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), zoom);
      if (image == setting->enumRawValues.end() ||
          setting->enumValues[image - setting->enumRawValues.begin()] != StrId::STR_ZOOM_IMAGE)
        fail("Zoom Image missing or mislabeled in %s", key);
      const auto choice = std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), raw);
      if (choice == setting->enumRawValues.end() ||
          setting->enumValues[static_cast<size_t>(choice - setting->enumRawValues.begin())] !=
              StrId::STR_SELECT_CHAPTER) {
        fail("Select Chapter is missing or mislabeled in %s", key);
      }
    };
    for (const char* key : {"shortPwrBtn", "longPwrBtn", "sideButtonUpShort", "sideButtonUpLong", "sideButtonDownShort",
                            "sideButtonDownLong"}) {
      verifyReaderChoices(key, CrossPointSettings::SELECT_CHAPTER, CrossPointSettings::ZOOM_IMAGE);
    }
    verifyReaderChoices("powerChordAction", CrossPointSettings::CHORD_SELECT_CHAPTER,
                        CrossPointSettings::CHORD_ZOOM_IMAGE);
    verifyReaderChoices("longPressMenuAction", CrossPointSettings::LONG_MENU_SELECT_CHAPTER,
                        CrossPointSettings::LONG_MENU_ZOOM_IMAGE);
    verifyReaderChoices("longPressBackAction", CrossPointSettings::LONG_MENU_SELECT_CHAPTER,
                        CrossPointSettings::LONG_MENU_ZOOM_IMAGE);
    if (hasSideButtonChord)
      verifyReaderChoices("sideButtonChordAction", CrossPointSettings::CHORD_SELECT_CHAPTER,
                          CrossPointSettings::CHORD_ZOOM_IMAGE);
    if (gpio.hasHomeKey()) {
      for (const char* key : {"homeButtonTapAction", "homeButtonLongPressAction", "homeButtonDoubleTapAction"})
        verifyReaderChoices(key, CrossPointSettings::SELECT_CHAPTER, CrossPointSettings::ZOOM_IMAGE);
    }
    if (gpio.hasTouch()) {
      for (const char* key : {"twoFingerSwipeUp", "twoFingerSwipeDown", "twoFingerSwipeLeft", "twoFingerSwipeRight",
                              "leftEdgeUp", "leftEdgeDown", "rightEdgeUp", "rightEdgeDown"})
        verifyReaderChoices(key, CrossPointSettings::TWO_FINGER_SWIPE_SELECT_CHAPTER,
                            CrossPointSettings::TWO_FINGER_SWIPE_ZOOM_IMAGE);
    }
    if (!QuickActions::isQuickActionSlotActionAvailable(CrossPointSettings::SELECT_CHAPTER) ||
        QuickActions::actionLabel(CrossPointSettings::SELECT_CHAPTER) != StrId::STR_SELECT_CHAPTER) {
      fail("Select Chapter is missing from Quick Actions");
    }
    JsonDocument originalChapterSettings;
    SETTINGS.toJson(originalChapterSettings);
    JsonDocument chapterSettings;
    SETTINGS.toJson(chapterSettings);
    chapterSettings["shortPwrBtn"] = CrossPointSettings::SELECT_CHAPTER;
    chapterSettings["longPwrBtn"] = CrossPointSettings::SELECT_CHAPTER;
    chapterSettings["powerChordAction"] = CrossPointSettings::CHORD_SELECT_CHAPTER;
    chapterSettings["longPressMenuAction"] = CrossPointSettings::LONG_MENU_SELECT_CHAPTER;
    chapterSettings["longPressBackAction"] = CrossPointSettings::LONG_MENU_SELECT_CHAPTER;
    chapterSettings["quickActionSlots"][0] = CrossPointSettings::SELECT_CHAPTER;
    SETTINGS.fromJson(chapterSettings.as<JsonVariantConst>());
    if (SETTINGS.shortPwrBtn != CrossPointSettings::SELECT_CHAPTER ||
        SETTINGS.longPwrBtn != CrossPointSettings::SELECT_CHAPTER ||
        SETTINGS.powerChordAction != CrossPointSettings::CHORD_SELECT_CHAPTER ||
        SETTINGS.longPressMenuAction != CrossPointSettings::LONG_MENU_SELECT_CHAPTER ||
        SETTINGS.longPressBackAction != CrossPointSettings::LONG_MENU_SELECT_CHAPTER ||
        SETTINGS.quickActionSlots[0] != CrossPointSettings::SELECT_CHAPTER) {
      fail("Select Chapter settings did not survive reload");
    }
    SETTINGS.fromJson(originalChapterSettings.as<JsonVariantConst>());

    const uint8_t savedTrackReadingStats = SETTINGS.trackReadingStats;
    SETTINGS.trackReadingStats = 0;
    const auto statsDisabledSettings = getSettingsList();
    SETTINGS.trackReadingStats = savedTrackReadingStats;
    for (const char* key : {"sideButtonUpShort", "sideButtonUpLong", "sideButtonDownShort", "sideButtonDownLong"}) {
      const auto setting = std::find_if(statsDisabledSettings.begin(), statsDisabledSettings.end(),
                                        [key](const SettingInfo& candidate) { return settingKeyIs(candidate, key); });
      if (setting == statsDisabledSettings.end() ||
          std::find(setting->enumRawValues.begin(), setting->enumRawValues.end(), CrossPointSettings::READING_STATS) !=
              setting->enumRawValues.end()) {
        fail("Reading Stats remains available in %s while tracking is disabled", key);
      }
    }
  }

  static void verifySideButtonMigrationAndInput() {
    JsonDocument original;
    SETTINGS.toJson(original);
    JsonDocument legacy;
    SETTINGS.toJson(legacy);
    for (const char* key : {"sideButtonUpShort", "sideButtonUpLong", "sideButtonDownShort", "sideButtonDownLong"}) {
      legacy[key] = nullptr;
    }
    legacy["sideButtonLayout"] = CrossPointSettings::NEXT_PREV;
    legacy["sideButtonLongPress"] = CrossPointSettings::SIDE_LONG_CHAPTER_SKIP;
    SETTINGS.fromJson(legacy.as<JsonVariantConst>());
    if (SETTINGS.sideButtonUpShort != CrossPointSettings::PAGE_TURN ||
        SETTINGS.sideButtonDownShort != CrossPointSettings::PREVIOUS_PAGE ||
        SETTINGS.sideButtonUpLong != CrossPointSettings::SIDE_NEXT_CHAPTER ||
        SETTINGS.sideButtonDownLong != CrossPointSettings::SIDE_PREVIOUS_CHAPTER)
      fail("Swapped side-button layout migration failed");

    legacy["sideButtonLayout"] = CrossPointSettings::SIDE_BUTTONS_DISABLED;
    legacy["sideButtonLongPress"] = CrossPointSettings::SIDE_LONG_FONT_SIZE;
    SETTINGS.fromJson(legacy.as<JsonVariantConst>());
    if (SETTINGS.sideButtonUpShort != CrossPointSettings::IGNORE ||
        SETTINGS.sideButtonDownShort != CrossPointSettings::IGNORE ||
        SETTINGS.sideButtonUpLong != CrossPointSettings::SIDE_INCREASE_FONT ||
        SETTINGS.sideButtonDownLong != CrossPointSettings::SIDE_DECREASE_FONT)
      fail("Disabled layout with font hold migration failed");

    legacy["sideButtonUpShort"] = CrossPointSettings::LIBRARY;
    SETTINGS.fromJson(legacy.as<JsonVariantConst>());
    if (SETTINGS.sideButtonUpShort != CrossPointSettings::LIBRARY ||
        SETTINGS.sideButtonDownShort != CrossPointSettings::IGNORE)
      fail("Partially migrated side-button choices were overwritten");

    SETTINGS.fromJson(original.as<JsonVariantConst>());
    const auto sideSettings = buildControlsSideButtonSettingsList(getSettingsList());
    const size_t expected = 9 + (deviceSupportsSideButtonChord(gpio) ? 1u : 0u) +
                            (deviceUsesMetalioFrontButtons() ? 4u : 0u) +
                            (SETTINGS.sideButtonOrientationAware ? 1u : 0u);
    if (sideSettings.size() != expected) fail("Side-button menu row count mismatch");
    for (const char* key : {"sideButtonUpShort", "sideButtonUpDouble", "sideButtonUpLong", "sideButtonDownShort",
                            "sideButtonDownDouble", "sideButtonDownLong"}) {
      if (std::find_if(sideSettings.begin(), sideSettings.end(),
                       [key](const SettingInfo& setting) { return settingKeyIs(setting, key); }) == sideSettings.end())
        fail("Side-button menu is missing an individual shortcut");
    }

    SETTINGS.sideButtonUpDouble = SETTINGS.sideButtonDownDouble = CrossPointSettings::IGNORE;
    ReaderButtonShortcuts shortcuts;
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Up);
    const auto heldUp = shortcuts.update(mappedInputManager, 1000);
    if (!heldUp.consumed) fail("Side-button press was not captured");
    mappedInputManager.injectRelease(MappedInputManager::Button::Right);
    if (ReaderButtonShortcuts::shouldConsume(heldUp, mappedInputManager))
      fail("Side-button hold swallowed a chord page turn");
    mappedInputManager.clearInjectedReleases();
    mappedInputManager.simulatorClearInputFrame();
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Up);
    const auto shortResult = shortcuts.update(mappedInputManager, 1200);
    if (!shortResult.triggered || shortResult.longPress || shortResult.action != SETTINGS.sideButtonUpShort)
      fail("Side-button short action did not dispatch once");
    mappedInputManager.simulatorClearInputFrame();
    if (shortcuts.update(mappedInputManager, 1300).triggered) fail("Side-button release dispatched twice");

    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Down);
    shortcuts.update(mappedInputManager, 2000);
    mappedInputManager.simulatorClearInputFrame();
    const auto longResult = shortcuts.update(mappedInputManager, 2800);
    if (!longResult.triggered || !longResult.longPress || longResult.action != SETTINGS.sideButtonDownLong)
      fail("Side-button long action did not dispatch");
    mappedInputManager.suppressNextSideRelease(MappedInputManager::Button::Down);
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Down);
    if (mappedInputManager.wasReleased(MappedInputManager::Button::Down) ||
        shortcuts.update(mappedInputManager, 2900).triggered)
      fail("Side-button long release leaked into the next activity");
    mappedInputManager.simulatorClearInputFrame();
    // The synthetic release above is not a physical GPIO release, so update
    // once after the frame ends to expire the physical release suppression.
    mappedInputManager.update();
    if (shortcuts.update(mappedInputManager, 3000).triggered) fail("Side-button long action dispatched twice");

    ButtonShortcutController lock;
    lock.toggleQuickLock(4000, QuickLockTrigger::SideUpShort);
    if (lock.tryUnlockSide(4100, true, true, false, true, false, false, false, true, ReaderUtils::SKIP_HOLD_MS) ||
        !lock.isQuickLocked())
      fail("Side-button Quick Lock unlocked on press instead of release");
    if (!lock.tryUnlockSide(4200, false, false, true, true, false, false, false, true, ReaderUtils::SKIP_HOLD_MS) ||
        lock.isQuickLocked())
      fail("Side-button short Quick Lock did not unlock on a fresh release");
    lock.toggleQuickLock(5000, QuickLockTrigger::SideDownLong);
    if (lock.tryUnlockSide(5100, false, false, false, true, true, false, false, true, ReaderUtils::SKIP_HOLD_MS))
      fail("An inherited side-button hold unlocked Quick Lock");
    lock.tryUnlockSide(5200, false, false, false, true, false, false, true, true, ReaderUtils::SKIP_HOLD_MS);
    lock.tryUnlockSide(5300, false, false, false, true, true, true, false, true, ReaderUtils::SKIP_HOLD_MS);
    if (!lock.tryUnlockSide(6000, false, false, false, true, true, false, false, true, ReaderUtils::SKIP_HOLD_MS) ||
        lock.isQuickLocked())
      fail("Side-button long Quick Lock did not unlock on a fresh hold");
    SETTINGS.sideButtonUpDouble = CrossPointSettings::SIDE_NEXT_CHAPTER;
    SETTINGS.sideButtonDownDouble = CrossPointSettings::QUICK_LOCK;
    SETTINGS.doublePwrBtn = CrossPointSettings::QUICK_ACTIONS;
    JsonDocument doubleSettings;
    SETTINGS.toJson(doubleSettings);
    SETTINGS.sideButtonUpDouble = SETTINGS.sideButtonDownDouble = SETTINGS.doublePwrBtn = CrossPointSettings::IGNORE;
    SETTINGS.fromJson(doubleSettings.as<JsonVariantConst>());
    if (SETTINGS.sideButtonUpDouble != CrossPointSettings::SIDE_NEXT_CHAPTER ||
        SETTINGS.sideButtonDownDouble != CrossPointSettings::QUICK_LOCK ||
        SETTINGS.doublePwrBtn != CrossPointSettings::QUICK_ACTIONS)
      fail("Double-press settings did not survive reload");

    const auto tap = [&](const MappedInputManager::Button key, const uint32_t now) {
      mappedInputManager.simulatorInjectPress(key);
      if (shortcuts.update(mappedInputManager, now).triggered) fail("Double-enabled side action fired on press");
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectRelease(key);
      const auto action = shortcuts.update(mappedInputManager, now + 30);
      mappedInputManager.simulatorClearInputFrame();
      return action;
    };
    if (tap(MappedInputManager::Button::Up, 7000).triggered) fail("Side single ran before double-press deadline");
    const auto single = shortcuts.update(mappedInputManager, 7330);
    if (!single.triggered || single.doublePress || single.action != SETTINGS.sideButtonUpShort)
      fail("Side single did not fire after deadline");
    if (tap(MappedInputManager::Button::Down, 8000).triggered) fail("First Down fired");
    const auto doublePress = tap(MappedInputManager::Button::Down, 8130);
    if (!doublePress.triggered || !doublePress.doublePress || doublePress.action != SETTINGS.sideButtonDownDouble ||
        ReaderButtonShortcuts::quickLockTrigger(doublePress) != QuickLockTrigger::SideDownDouble ||
        shortcuts.update(mappedInputManager, 8530).triggered)
      fail("Down double did not dispatch exactly once");
    if (tap(MappedInputManager::Button::Up, 9000).triggered) fail("First Up fired");
    mappedInputManager.cancelDoublePressContext();
    if (shortcuts.update(mappedInputManager, 9430).triggered) fail("Side single survived context change");
    if constexpr (deviceUsesMetalioFrontButtons()) {
      using C = CrossPointSettings;
      using B = MappedInputManager::Button;
      if (!settingKeyIs(sideSettings[expected - 2], "sideShortcutDoubleTapAction") ||
          sideSettings[expected - 2].nameId != StrId::STR_DOUBLE_PRESS_ACTION)
        fail("Missing Metalio Side Shortcut Double Tap");
      SETTINGS.frontButtonLeftDouble = C::LIBRARY;
      SETTINGS.frontButtonRightDouble = C::FORCE_REFRESH;
      for (const auto button : {B::Left, B::Right}) {
        if (tap(button, 10000).triggered) fail("Front single fired before deadline");
        const auto result = tap(button, 10100);
        if (!result.triggered || !result.front || !result.doublePress ||
            result.action != (button == B::Left ? C::LIBRARY : C::FORCE_REFRESH))
          fail("Wrong Metalio front Double Tap action");
      }
      if (tap(B::Left, 11000).triggered) fail("Front single fired on release");
      mappedInputManager.cancelDoublePressContext();
      if (shortcuts.update(mappedInputManager, 11600).triggered) fail("Stale Metalio front tap");

      SideShortcutRouting route;
      SideShortcutRouting::Context context{&route, C::SIDE_SHORTCUT_SELECT, true, false, true, C::LIBRARY,
                                           true,   C::FORCE_REFRESH,        true};
      const auto frame = [&](uint32_t time, bool down = false, bool release = false) {
        return route.update(context, down, down, release, time, 400, 200);
      };
      const auto sideTap = [&](uint32_t time) {
        if (!frame(time, true).suppressSelect) fail("Side Shortcut leaked press to Select");
        const auto result = frame(time + 20, false, true);
        if (!result.suppressSelect) fail("Side Shortcut leaked release to Select");
        return result;
      };
      if (sideTap(0).dispatchAssigned || frame(219).dispatchAssigned) fail("Side Shortcut fired early");
      const auto select = frame(220);
      if (!select.dispatchAssigned || select.action != C::SIDE_SHORTCUT_SELECT) fail("Lost delayed Select");
      if (sideTap(300).dispatchAssigned) fail("Side Shortcut first tap fired");
      const auto twice = sideTap(400);
      if (!twice.dispatchAssigned || twice.action != C::FORCE_REFRESH || frame(700).dispatchAssigned)
        fail("Side Shortcut Double Tap did not fire exactly once");
      sideTap(800);
      frame(900, true);
      const auto hold = frame(1400, false, true);
      if (!hold.dispatchAssigned || hold.action != C::LIBRARY || frame(1700).dispatchAssigned)
        fail("Side Shortcut hold did not cancel first tap");
      sideTap(1800);
      ++context.inputEpoch;
      if (frame(2100).dispatchAssigned) fail("Stale Side Shortcut fired");
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    LOG_INF("SMOKE", "Side-button migration, persistence and single/double/long presses passed");
  }

  // Keeps remote-progress.json (first.epub at page 7 of 10) for `bookPath`,
  // as a pull that could not apply it would.
  static bool parkRemoteFixture(const char* bookPath, const float scale = 1.0f) {
    JsonDocument remote;
    if (deserializeJson(remote, Storage.readFile("/remote-progress.json").c_str())) return false;
    KOReaderProgressChange parked;
    parked.document = BookSyncFile::documentId(bookPath);
    parked.percentage = remote["percentage"].as<float>() * scale;
    parked.progress = remote["progress"].as<const char*>();
    parked.device = "Phone";
    parked.timestamp = 2;
    return !parked.document.empty() && SyncParked::park(parked);
  }

  static bool writeProgressSnapshot(const char* bookPath, const char* outputPath = "/progress-result.json") {
    const Epub epub(bookPath, "/.crosspoint");
    EpubReaderUtils::Progress progress;
    if (!EpubReaderUtils::loadProgress(epub, progress, "SMOKE")) return false;
    JsonDocument snapshot;
    snapshot["spine"] = progress.spineIndex;
    snapshot["page"] = progress.pageNumber;
    snapshot["pages"] = progress.pageCount;
    snapshot["offset"] = progress.visibleTextOffset;
    snapshot["hasOffset"] = progress.hasVisibleTextOffset;
    std::string serialized;
    serializeJson(snapshot, serialized);
    return Storage.writeFile(outputPath, serialized.c_str());
  }

  [[noreturn]] static void fail(const char* message) {
    LOG_ERR("SMOKE", "%s", message);
    std::_Exit(2);
  }

  template <typename... Args>
  [[noreturn]] static void fail(const char* format, Args... args) {
    logPrintf("ERR", "SMOKE", format, args...);
    logPrintf("ERR", "SMOKE", "\n");
    std::_Exit(2);
  }

  static void renderCurrentStep(const char* name) {
    LOG_INF("SMOKE", "Rendering %s", name);
    if (activityManager.requestUpdateAndWait() != RequestUpdateResult::Rendered) {
      fail("Render was rejected for %s", name);
    }
  }

  void queueStep(const char* name, SmokeStep nextStep, int framesToSettle = 3) {
    activeStepName = name;
    settleFrames = framesToSettle;
    step = nextStep;
  }

  static void verifyBatteryLevel() {
    renderer.setOrientation(GfxRenderer::Portrait);
    const auto& metrics = UITheme::getInstance().getMetrics();
    for (const int width : {StatusBarMetrics::batteryWidth, metrics.batteryWidth}) {
      const Rect icon{20, 20, width, metrics.batteryHeight};
      for (const bool foregroundBlack : {true, false}) {
        for (const int percentage : {0, 25, 55, 100}) {
          renderer.clearScreen(foregroundBlack ? 0xff : 0x00);
          BaseTheme::drawBatteryLevel(renderer, icon, percentage, foregroundBlack);
          int runs = 0;
          bool lastFilled = false;
          for (int x = icon.x + 2; x <= icon.x + icon.width - 3; ++x) {
            const bool filled = renderer.isPixelBlack(x, icon.y + icon.height / 2) == foregroundBlack;
            if (filled && !lastFilled) ++runs;
            lastFilled = filled;
          }
          const int expectedRuns = (percentage > 10) + (percentage > 40) + (percentage > 70);
          if (runs != expectedRuns || lastFilled != (percentage == 100))
            fail("Battery fill does not fit its %dpx outline at %d%%", icon.width, percentage);
        }
      }
    }
  }

  void verifyStatusBarFeature() {
    const auto displayTextFits = [&] {
      // Larger displays use their own header metrics instead of the 19px legacy lane.
      const int available = device_ui::scaled ? UITheme::getInstance().getMetrics().batteryBarHeight
                                              : 19 + UITheme::getDisplayStatusBarHeightIncrease();
      return UITheme::getDisplayStatusBarTextHeight(renderer) <= available;
    };
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto originalOrientation = renderer.getOrientation();
    SETTINGS.clockDateHasBeenSynced = true;
    SETTINGS.dateFormat = CrossPointSettings::DATE_FORMAT_DAY_MONTH_YEAR_LONG;
    SETTINGS.displayStatusBar.slots = {ReaderStatusBarItem::Clock, ReaderStatusBarItem::Date,
                                       ReaderStatusBarItem::Battery};
    ReaderStatusBarConfig crowded = migrateBottomStatusBar({true, true, true, 1, 2, true, 2, 0, 2});
    crowded.slots[2] = ReaderStatusBarItem::Clock;
    SETTINGS.topReaderStatusBar = crowded;
    SETTINGS.bottomReaderStatusBar = crowded;
    RenderLock lock;
    const auto capture = [&](const std::string& name) { captureStatusBarScreen(name.c_str()); };
    const char* longTitle = "Les paramètres globaux très longs avec descendantes gypsy jumping";
    if (device_ui::scaled && mappedInputManager.hasTouchHardware()) {
      // The preparing and connected USB screens both hide the Back control.
      // Their divider must nevertheless use the same expanded touch header.
      const auto savedTheme = SETTINGS.uiTheme;
      const auto savedScale = SETTINGS.uiScale;
      SETTINGS.uiTheme = CrossPointSettings::MINIMAL;
      SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
      UITheme::getInstance().reload();
      for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise}) {
        renderer.setOrientation(orientation);
        for (const uint8_t size : {0, 2}) {
          SETTINGS.displayStatusBarTextSize = size;
          const auto header = TouchHeaderBackButton::compactHeaderRect(renderer);
          const auto& metrics = UITheme::getInstance().getMetrics();
          auto usb = std::make_unique<UsbDriveActivity>(renderer, mappedInputManager);
          usb->render(std::move(lock));
          int dividerY = -1;
          for (int y = header.y + header.height - 5; y < header.y + header.height; ++y) {
            bool solid = true;
            for (int x = 0; x < renderer.getScreenWidth(); ++x) solid &= renderer.isPixelBlack(x, y);
            if (solid) {
              dividerY = y;
              break;
            }
          }
          if (dividerY < 0) fail("USB Drive divider did not retain its expanded touch header");
          const int titleX = header.x + metrics.contentSidePadding;
          const int titleRight = titleX + renderer.getTextWidth(UI_12_FONT_ID, tr(STR_USB_DRIVE), EpdFontFamily::BOLD);
          int titleBottom = -1;
          for (int y = header.y + metrics.batteryBarHeight; y < dividerY; ++y) {
            for (int x = titleX; x < titleRight; ++x) {
              if (renderer.isPixelBlack(x, y)) titleBottom = y;
            }
          }
          if (titleBottom < 0 || dividerY - titleBottom - 1 < device_ui::pixels(4))
            fail("USB Drive title too close to divider");
          capture("usb-drive-header-o-" + std::to_string(orientation) + "-global-" + std::to_string(size));
        }
      }
      SETTINGS.uiTheme = savedTheme;
      SETTINGS.uiScale = savedScale;
      SETTINGS.displayStatusBarTextSize = 0;
      UITheme::getInstance().reload();
      renderer.setOrientation(originalOrientation);
    }
    {
      // A frame keeps its sample even if a new poll becomes due between its two bars.
      renderer.setOrientation(GfxRenderer::Portrait);
      ReaderStatusBarConfig batteryBar;
      batteryBar.slots.fill(ReaderStatusBarItem::Empty);
      batteryBar.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::Battery;
      batteryBar.progressBar = CrossPointSettings::HIDE_PROGRESS;
      ReaderStatusBarContent content;
      for (const auto style : {ReaderStatusBarBatteryStyle::IconAndPercent, ReaderStatusBarBatteryStyle::IconOnly,
                               ReaderStatusBarBatteryStyle::PercentOnly}) {
        batteryBar.batteryStyle = style;
        for (const auto position : {ReaderStatusBarPosition::Top, ReaderStatusBarPosition::Bottom}) {
          const auto drawSample = [&](const int percent) {
            content.batteryPercentage = percent;
            renderer.clearScreen();
            GUI.drawReaderStatusBar(renderer, position, content, &batteryBar);
            return hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
          };
          const auto low = drawSample(10);
          const auto high = drawSample(90);
          // USB icons intentionally show a fixed lightning bolt, independent of percentage.
          const bool showsPercentage = style != ReaderStatusBarBatteryStyle::IconOnly || !gpio.isUsbConnected();
          if ((showsPercentage && low == high) || drawSample(10) != low) {
            fail("Reader bar ignored its frame's battery snapshot (style=%d, position=%d)", static_cast<int>(style),
                 static_cast<int>(position));
          }
        }
      }
      content.batteryPercentage = 13;
      batteryBar.batteryStyle = ReaderStatusBarBatteryStyle::IconAndPercent;
      renderer.clearScreen();
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content, &batteryBar);
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content, &batteryBar);
      capture("battery-shared-snapshot-13");
      LOG_INF("SMOKE", "Battery frame snapshots verified across both bars and all styles");
    }
    {
      // Centered bars: every separator, then a long title on a bookmarked page.
      renderer.setOrientation(GfxRenderer::Portrait);
      ReaderStatusBarContent content;
      content.bookProgress = 64;
      content.chapterPage = 4;
      content.chapterPageCount = 12;
      content.chapterTitle = "Chapter 3";
      content.timeLeftChapter = "12m";
      content.previewClock = "10:30";
      ReaderStatusBarConfig centeredBar;
      centeredBar.centered = true;
      centeredBar.slots = {ReaderStatusBarItem::Clock,
                           ReaderStatusBarItem::TimeLeftChapter,
                           ReaderStatusBarItem::Empty,
                           ReaderStatusBarItem::TitleChapter,
                           ReaderStatusBarItem::ChapterPageCount,
                           ReaderStatusBarItem::BookProgressPercentage,
                           ReaderStatusBarItem::Battery};
      std::array<uint64_t, static_cast<size_t>(ReaderStatusBarSeparator::None)> hashes{};
      for (uint8_t sep = 0; sep < hashes.size(); ++sep) {
        centeredBar.separator = static_cast<ReaderStatusBarSeparator>(sep);
        renderer.clearScreen();
        GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content, &centeredBar);
        GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content, &centeredBar);
        hashes[sep] = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
        capture("centered-separator-" + std::to_string(sep));
      }
      if (hashes[0] == hashes[1] || hashes[1] == hashes[2] || hashes[0] == hashes[2])
        fail("Centered status bar separators did not change the rendered bar");
      auto alignedBar = centeredBar;
      alignedBar.centered = false;
      alignedBar.alignedSeparator = ReaderStatusBarSeparator::MiddleDot;
      renderer.clearScreen();
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content, &alignedBar);
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content, &alignedBar);
      const auto alignedHash = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
      capture("aligned-middle-dot");
      alignedBar.alignedSeparator = ReaderStatusBarSeparator::None;
      renderer.clearScreen();
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content, &alignedBar);
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content, &alignedBar);
      if (alignedHash == hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize()) || alignedHash == hashes[3])
        fail("Aligned separators did not render distinctly from off and centered");
      capture("aligned-off");
      content.chapterTitle = longTitle;
      content.bookmarked = true;
      centeredBar.separator = ReaderStatusBarSeparator::Bullet;
      renderer.clearScreen();
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content, &centeredBar);
      GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content, &centeredBar);
      capture("centered-long-title-bookmarked");
    }
    for (uint8_t theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      if (theme == CrossPointSettings::COVER_GRID && !UITheme::supportsCoverGrid()) continue;
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::PortraitInverted,
                                     GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
        renderer.setOrientation(orientation);
        for (uint8_t uiScale = 0; uiScale < CrossPointSettings::UI_SCALE_COUNT; ++uiScale) {
          SETTINGS.uiScale = uiScale;
          const auto stem =
              "theme-" + std::to_string(theme) + "-o-" + std::to_string(orientation) + "-ui-" + std::to_string(uiScale);
          for (uint8_t size = 0; size < 3; ++size) {
            SETTINGS.displayStatusBarTextSize = size;
            const auto& metrics = UITheme::getInstance().getMetrics();
            const auto name = stem + "-global-" + std::to_string(size);
            if (!displayTextFits()) fail("Global metric enlargement is smaller than the measured font lane");
            const int readerHeight = UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Bottom, renderer);
            renderer.clearScreen();
            GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                           longTitle);
            capture(name + "-full");
            renderer.clearScreen();
            if (mappedInputManager.hasTouchHardware())
              TouchHeaderBackButton::drawCompact(renderer, longTitle, false, true);
            else
              CompactHeader::drawTitle(renderer, longTitle, true);
            capture(name + "-compact");
            // The first content row is outlined to make overlap visible in the captures.
            renderer.clearScreen();
            if (mappedInputManager.hasTouchHardware())
              TouchHeaderBackButton::drawCompact(renderer, longTitle, false, true);
            else
              CompactHeader::drawTitle(renderer, longTitle, true);
            const int contentTop = TouchHeaderBackButton::compactContentTop(renderer, mappedInputManager);
            renderer.drawRect(0, contentTop, renderer.getScreenWidth(), 38);
            capture(name + "-content");
            // The clock can change minutes during this large matrix. Keep
            // captures complete, but compare deterministic date/battery pixels.
            const auto clockSlot = SETTINGS.displayStatusBar.slots[0];
            SETTINGS.displayStatusBar.slots[0] = ReaderStatusBarItem::Empty;
            renderer.clearScreen();
            if (mappedInputManager.hasTouchHardware())
              TouchHeaderBackButton::drawCompact(renderer, longTitle, false, true);
            else
              CompactHeader::drawTitle(renderer, longTitle, true);
            const auto globalHash = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
            for (uint8_t readerSize = 0; readerSize < 3; ++readerSize) {
              SETTINGS.statusBarTextSize = readerSize;
              renderer.clearScreen();
              if (mappedInputManager.hasTouchHardware())
                TouchHeaderBackButton::drawCompact(renderer, longTitle, false, true);
              else
                CompactHeader::drawTitle(renderer, longTitle, true);
              if (globalHash != hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize()))
                fail("Reader text size changed global header pixels");
            }
            SETTINGS.displayStatusBar.slots[0] = clockSlot;
            SETTINGS.statusBarTextSize = 0;
            if (readerHeight != UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Bottom, renderer))
              fail("Global text size changed the reader's reserved space");
            if (mappedInputManager.hasTouchHardware()) {
              const auto header = TouchHeaderBackButton::compactHeaderRect(renderer);
              const auto base = CompactHeader::headerRect(renderer);
              const auto target = TouchHeaderBackButton::navigationLayout(renderer, header);
              const auto baseTarget = TouchHeaderBackButton::layout(base);
              const int added = header.height - base.height;
              if (header.y != base.y || target.iconRect.y - baseTarget.iconRect.y != added ||
                  contentTop - CompactHeader::contentTop(renderer) != added)
                fail("Touch header did not put all added space above its navigation row");
              if (target.touchRect.height < 68 || target.iconRect.y + target.iconRect.height > header.y + header.height)
                fail("Enlarged global status strip broke the Back/search action target");
            }
            if (uiScale == CrossPointSettings::UI_SCALE_LARGE) {
              renderer.clearScreen();
              const GlobalReadingStats stats{};
              renderGlobalStatsPage(renderer, &mappedInputManager, tr(STR_READING_STATS), stats, true, false);
              capture(name + "-stats");
              const BookReadingStats bookStats{};
              renderPerBookStatsPage(renderer, &mappedInputManager, longTitle, bookStats, 75, false, 0, true, true,
                                     true);
              capture(name + "-book-stats");
              if (!halClock.isAvailable()) {
                renderNoRtcCombinedStatsPage(renderer, &mappedInputManager, longTitle, bookStats, 75, false, 0, stats,
                                             &stats, true);
                capture(name + "-combined-stats");
              }
              renderEditBookDatesPage(renderer, &mappedInputManager, longTitle, bookStats, 0, true);
              capture(name + "-edit-dates");
            }
          }
        }
      }
    }
    // Cached languages stay pinned until reboot. Run the same render matrix
    // for each language through the runner's --language-file boot fixture.
    const auto language = I18N.getLanguage();
    for (uint8_t theme = 0; theme < CrossPointSettings::UI_THEME_COUNT; ++theme) {
      if (theme == CrossPointSettings::COVER_GRID && !UITheme::supportsCoverGrid()) continue;
      SETTINGS.uiTheme = theme;
      UITheme::getInstance().reload();
      for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::PortraitInverted,
                                     GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
        renderer.setOrientation(orientation);
        for (const uint8_t size : {0, 2}) {
          SETTINGS.displayStatusBarTextSize = size;
          if (!displayTextFits()) fail("Localized status text exceeds the global font lane");
          renderer.clearScreen();
          if (mappedInputManager.hasTouchHardware())
            TouchHeaderBackButton::drawCompact(renderer, tr(STR_STATUS_BAR_TEXT_SIZE), false, true);
          else
            CompactHeader::drawTitle(renderer, tr(STR_STATUS_BAR_TEXT_SIZE), true);
          capture("localized-lang-" + std::to_string(static_cast<int>(language)) + "-theme-" + std::to_string(theme) +
                  "-o-" + std::to_string(orientation) + "-global-" + std::to_string(size));
        }
      }
    }

    SETTINGS.uiTheme = CrossPointSettings::LYRA;
    UITheme::getInstance().reload();
    SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::PortraitInverted,
                                   GfxRenderer::LandscapeClockwise, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      for (uint8_t size = 0; size < 3; ++size) {
        SETTINGS.statusBarTextSize = size;
        for (unsigned mask = 0; mask < 4; ++mask) {
          SETTINGS.topReaderStatusBar.hidden = mask & 1;
          SETTINGS.bottomReaderStatusBar.hidden = mask & 2;
          const auto topSlots = SETTINGS.topReaderStatusBar.slots;
          const auto bottomSlots = SETTINGS.bottomReaderStatusBar.slots;
          JsonDocument persisted;
          SETTINGS.toJson(persisted);
          if (!SETTINGS.saveToFile()) fail("Cannot persist status bar feature settings");
          SETTINGS.topReaderStatusBar.hidden = false;
          SETTINGS.bottomReaderStatusBar.hidden = false;
          SETTINGS.displayStatusBarTextSize = 0;
          if (!SETTINGS.loadFromFile()) fail("Cannot reload status bar feature settings");
          if (SETTINGS.topReaderStatusBar.hidden != bool(mask & 1) ||
              SETTINGS.bottomReaderStatusBar.hidden != bool(mask & 2) ||
              SETTINGS.topReaderStatusBar.slots != topSlots || SETTINGS.bottomReaderStatusBar.slots != bottomSlots ||
              SETTINGS.statusBarTextSize != size || SETTINGS.displayStatusBarTextSize != 2)
            fail("Independent visibility/sizes/slots failed disk persistence");
          if ((mask & 1) && ReaderUtils::getTopStatusBarReservedHeight(renderer))
            fail("Hidden top still reserves reader space");
          if ((mask & 2) &&
              (UITheme::getStatusBarHeight(renderer) || UITheme::getProgressBarHeight() ||
               ReaderUtils::getReaderFooterReservedHeight(renderer, true) != SETTINGS.screenMarginVertical))
            fail("Hidden bottom still reserves status or auto-turn space");
          renderer.clearScreen();
          ReaderStatusBarContent content;
          content.previewClock = "12:34";
          content.chapterTitle = longTitle;
          content.timeLeftBook = "3h 40m";
          content.chapterPage = 888;
          content.chapterPageCount = 999;
          content.stablePage = 1234;
          content.stablePageCount = 9999;
          content.bookProgress = 75.12f;
          content.bookmarked = true;
          content.autoTurnLabel = "Auto 20s";
          GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content);
          GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content);
          capture("reader-o-" + std::to_string(orientation) + "-size-" + std::to_string(size) + "-hidden-" +
                  std::to_string(mask));
          if (mask == 3) {
            const auto* pixels = renderer.getFrameBuffer();
            if (!std::all_of(pixels, pixels + renderer.getBufferSize(), [](uint8_t b) { return b == 0xff; }))
              fail("Hidden bars drew progress, bookmark or auto-turn pixels");
          }
        }
      }
    }
    renderer.setOrientation(GfxRenderer::Portrait);
    if (!StatusBarFeatureSmokeTest::settings(lock, capture)) fail("Status bar popup controls failed");
    renderer.setOrientation(GfxRenderer::Portrait);
    if (!StatusBarFeatureSmokeTest::txt(lock, capture)) fail("TXT hide/show offset or reopen failed");
    if (!StatusBarFeatureSmokeTest::xtc(lock, capture)) fail("XTC bitmap hide/show failed");
    JsonDocument invalid;
    SETTINGS.toJson(invalid);
    invalid["displayStatusBarTextSize"] = 99;
    SETTINGS.fromJson(invalid.as<JsonVariantConst>());
    if (SETTINGS.displayStatusBarTextSize != 0) fail("Invalid global status size accepted");
    invalid.remove("displayStatusBarTextSize");
    SETTINGS.fromJson(invalid.as<JsonVariantConst>());
    if (SETTINGS.displayStatusBarTextSize != 0) fail("Old settings did not default global size to Small");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    renderer.setOrientation(originalOrientation);
    UITheme::getInstance().reload();
    renderer.clearScreen();
    LOG_INF("SMOKE", "Status bar feature render matrix, independent sizes, hidden geometry and disk reload passed");
  }

  void verifyStatusBarTextSizes() {
    JsonDocument original;
    SETTINGS.toJson(original);
    const auto originalOrientation = renderer.getOrientation();
    const ReaderStatusBarConfig empty{};
    ReaderStatusBarConfig crowded;
    crowded.slots = {ReaderStatusBarItem::Battery,
                     ReaderStatusBarItem::TimeLeftBook,
                     ReaderStatusBarItem::Clock,
                     ReaderStatusBarItem::TitleChapter,
                     ReaderStatusBarItem::ChapterPageCount,
                     ReaderStatusBarItem::StablePageNumber,
                     ReaderStatusBarItem::BookProgressPercentage};
    ReaderStatusBarContent content;
    content.previewOriginY = 100;
    content.previewClock = "12:34";
    content.chapterTitle = "A long chapter title with descenders: gypsy jumping";
    content.timeLeftBook = "3h 40m";
    content.chapterPage = 888;
    content.chapterPageCount = 999;
    content.stablePage = 1234;
    content.stablePageCount = 9999;
    content.bookProgress = 75.12f;
    content.bookmarked = true;
    RenderLock lock;
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise}) {
      renderer.setOrientation(orientation);
      int previousHeight = 0;
      uint64_t displayBarHash = 0;
      for (uint8_t size = 0; size < 3; ++size) {
        SETTINGS.statusBarTextSize = size;
        JsonDocument saved;
        SETTINGS.toJson(saved);
        SETTINGS.statusBarTextSize = 0;
        SETTINGS.fromJson(saved.as<JsonVariantConst>());
        if (SETTINGS.statusBarTextSize != size) fail("Status bar text size did not survive settings round trip");
        const int height = UITheme::getReaderStatusBarTextHeight(renderer);
        if (height <= previousHeight) fail("Larger status bar text did not reserve more reading space");
        previousHeight = height;
        // Display headers share the drawing path but keep their existing text size.
        ReaderStatusBarContent displayContent;
        displayContent.outsideReader = true;
        displayContent.previewOriginY = 100;
        displayContent.previewClock = "12:34";
        ReaderStatusBarConfig displayConfig;
        displayConfig.slots[0] = ReaderStatusBarItem::Clock;
        displayConfig.slots[6] = ReaderStatusBarItem::Battery;
        renderer.clearScreen();
        GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, displayContent, &displayConfig);
        const uint64_t currentDisplayBarHash = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
        if (size == 0)
          displayBarHash = currentDisplayBarHash;
        else if (currentDisplayBarHash != displayBarHash)
          fail("Reader text size changed the Display status bar");
        SETTINGS.topReaderStatusBar = empty;
        SETTINGS.bottomReaderStatusBar = empty;
        if (UITheme::getStatusBarHeight(renderer) ||
            UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Top, renderer))
          fail("Text size reserved space for an empty status bar");
        if (ReaderUtils::getReaderFooterReservedHeight(renderer, true) < height + ReaderUtils::STATUS_BAR_TEXT_PADDING)
          fail("Automatic page turn did not reserve its enlarged label");
        SETTINGS.topReaderStatusBar = crowded;
        SETTINGS.bottomReaderStatusBar = crowded;
        for (const auto position : {ReaderStatusBarPosition::Top, ReaderStatusBarPosition::Bottom}) {
          renderer.clearScreen();
          GUI.drawReaderStatusBar(renderer, position, content);
          // Verify the text stays above the reading area (including its existing padding).
          const int end = content.previewOriginY + UITheme::getReaderStatusBarHeight(position, renderer) +
                          ReaderUtils::STATUS_BAR_TEXT_PADDING;
          // Erase the allowed rectangle in logical coordinates, so partial framebuffer
          // bytes at a rotated boundary cannot look like text outside the bar.
          renderer.fillRect(0, 0, renderer.getScreenWidth(), end, false);
          const uint8_t* pixels = renderer.getFrameBuffer();
          if (!std::all_of(pixels, pixels + renderer.getBufferSize(), [](uint8_t byte) { return byte == 0xff; }))
            fail("Status bar text escaped its reserved reading space: size=%u orientation=%u position=%u end=%d", size,
                 static_cast<unsigned>(orientation), static_cast<unsigned>(position), end);
        }
      }
    }
    JsonDocument invalid;
    SETTINGS.toJson(invalid);
    invalid["statusBarTextSize"] = 99;
    SETTINGS.statusBarTextSize = 0;
    SETTINGS.fromJson(invalid.as<JsonVariantConst>());
    if (SETTINGS.statusBarTextSize != 0) fail("Invalid status bar text size was not rejected");
    invalid.remove("statusBarTextSize");
    SETTINGS.fromJson(invalid.as<JsonVariantConst>());
    if (SETTINGS.statusBarTextSize != 0) fail("Legacy settings did not retain Small status bar text");
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    renderer.setOrientation(originalOrientation);
    renderer.clearScreen();
    LOG_INF("SMOKE", "Status bar text sizes, persistence, empty bars, auto-turn and crowded layout passed");
  }

  void verifyLoadingPopupBackdrop() {
    RenderLock lock;
    const auto originalOrientation = renderer.getOrientation();
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                   GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
      renderer.setOrientation(orientation);
      const int width = renderer.getScreenWidth();
      const int height = renderer.getScreenHeight();
      renderer.clearScreen();
      for (int y = 0; y < height; y += 7) renderer.drawLine(0, y, width - 1, y);
      const size_t bytes = renderer.getRegionByteSize(0, 0, width, height);
      std::vector<uint8_t> before(bytes), after(bytes);
      if (!renderer.copyRegionToBuffer(0, 0, width, height, before.data(), bytes))
        fail("Could not snapshot loading popup backdrop");
      GUI.drawPopup(renderer, tr(STR_LOADING), true);
      if (!renderer.copyRegionToBuffer(0, 0, width, height, after.data(), bytes) || before != after)
        fail("Loading popup changed the underlying framebuffer");
    }
    renderer.setOrientation(originalOrientation);
    renderer.clearScreen();
    LOG_INF("SMOKE", "Loading popup preserves backdrop in all orientations");
  }

  static void verifyWakePowerReaderShortcut() {
    if (!activityManager.isCurrentActivityNamed("EpubReader")) return;
    auto* reader = activityManager.simulatorCurrentActivity();
    const uint8_t savedShort = SETTINGS.shortPwrBtn;
    const uint8_t savedLong = SETTINGS.longPwrBtn;
    const uint8_t savedSlot = SETTINGS.quickActionSlots[0];
    SETTINGS.shortPwrBtn = CrossPointSettings::SHORT_PWRBTN::QUICK_LOCK;
    SETTINGS.longPwrBtn = CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS;
    SETTINGS.quickActionSlots[0] = CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH;

    // Apply the same mapped-input guards as a Power-button wake, then exercise
    // the reader's independent long-press route across the hold and release.
    mappedInputManager.suppressNextPowerRelease();
    mappedInputManager.suppressNextPowerConfirmRelease();
    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Power);
    mappedInputManager.update();
    delay(SETTINGS.getPowerButtonLongPressDuration() + 10);
    if (!mappedInputManager.isPhysicalPressed(MappedInputManager::Button::Power)) fail("Wake test lost Power hold");
    reader->loop();
    if (reader->blocksGlobalInput()) fail("Wake Power hold opened Quick Actions");

    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Power);
    mappedInputManager.update();
    reader->loop();
    if (reader->blocksGlobalInput()) fail("Wake Power release opened Quick Actions");
    mappedInputManager.simulatorClearInputFrame();
    mappedInputManager.update();

    mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Power);
    mappedInputManager.update();
    delay(SETTINGS.getPowerButtonLongPressDuration() + 10);
    reader->loop();
    if (!reader->blocksGlobalInput()) fail("Fresh long Power press did not open Quick Actions");
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Power);
    mappedInputManager.update();
    reader->loop();
    mappedInputManager.simulatorClearInputFrame();
    mappedInputManager.update();
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
    reader->loop();
    mappedInputManager.simulatorClearInputFrame();
    if (reader->blocksGlobalInput()) fail("Wake test could not close Quick Actions");
    SETTINGS.shortPwrBtn = savedShort;
    SETTINGS.longPwrBtn = savedLong;
    SETTINGS.quickActionSlots[0] = savedSlot;
    LOG_INF("SMOKE", "Wake Power hold/release ignored; fresh long press opens Quick Actions");
  }

  static void verifyCachedHomeProgressMigration() {
    const RecentBook book{"/books/legacy-home-smoke.epub", "Legacy Home smoke", {}, {}};
    const std::string legacy = "/.crosspoint/epub_" + std::to_string(std::hash<std::string>{}(book.path));
    const std::string current = Epub::cachePathForFilePath(book.path, "/.crosspoint");
    if (legacy == current || Storage.exists(book.path.c_str())) fail("Invalid legacy Home fixture");
    if (!Storage.mkdir(legacy.c_str())) fail("Cannot create legacy Home cache");
    RecentBookProgress::saveCachedEpubPercent(legacy, 42.5f);
    // There is deliberately no EPUB or book.bin. This must migrate and read the
    // tiny saved percentage without attempting to open, parse or index a book.
    if (RecentBookProgress::loadCachedEpubPercent(book) != 42.5f || Storage.exists(legacy.c_str()) ||
        !Storage.exists(current.c_str()) || BookMetadataCache::exists(current))
      fail("Home did not recover legacy cached progress without opening the EPUB");
    const std::string percentFile = current + "/progress_percent.bin";
    const std::string hostPercentFile = "fs_" + percentFile;
    // Force an old timestamp so this check does not depend on filesystem clock resolution.
    const auto oldTime = std::filesystem::file_time_type::clock::now() - std::chrono::hours(24);
    std::filesystem::last_write_time(hostPercentFile, oldTime);
    const auto savedTime = std::filesystem::last_write_time(hostPercentFile);
    RecentBookProgress::saveCachedEpubPercent(current, 42.5001f);
    if (std::filesystem::last_write_time(hostPercentFile) != savedTime)
      fail("Saving the same rounded Home percentage rewrote the cache");
    RecentBookProgress::saveCachedEpubPercent(current, 43.5f);
    if (RecentBookProgress::loadCachedEpubPercent(book) != 43.5f) fail("Changed Home percentage was not saved");
    std::filesystem::resize_file(hostPercentFile, 2);
    RecentBookProgress::saveCachedEpubPercent(current, 43.5f);
    if (RecentBookProgress::loadCachedEpubPercent(book) != 43.5f || std::filesystem::file_size(hostPercentFile) != 7)
      fail("Saving Home percentage did not repair a truncated cache");
    if (!Storage.remove(percentFile.c_str())) fail("Cannot remove Home percent fixture");
    RecentBookProgress::saveCachedEpubPercent(current, 42.5f);
    LOG_INF("SMOKE", "Home percentage skips unchanged writes and repairs missing/truncated caches");
    if (!Storage.mkdir(legacy.c_str())) fail("Cannot recreate stale legacy Home cache");
    RecentBookProgress::saveCachedEpubPercent(legacy, 90.0f);
    if (RecentBookProgress::loadCachedEpubPercent(book) != 42.5f || !Storage.exists(legacy.c_str()))
      fail("Stale legacy progress replaced the current Home cache");
    if (!Storage.removeDir(legacy.c_str()) || !Storage.removeDir(current.c_str())) fail("Cannot remove Home fixtures");
    LOG_INF("SMOKE", "Legacy Home progress migration without EPUB loading passed");
  }

  static uint64_t hashBytes(const uint8_t* bytes, size_t size, uint64_t hash = 14695981039346656037ull) {
    for (size_t i = 0; i < size; ++i) {
      hash ^= bytes[i];
      hash *= 1099511628211ull;
    }
    return hash;
  }

  static uint64_t hashCarouselCache() {
    FsFile file;
    if (!Storage.openFileForRead("SMOKE", "/.crosspoint/home_carousel_cache_0.bin", file)) {
      fail("Carousel did not publish an artwork cache");
    }
    if (file.size() < renderer.getBufferSize() || file.size() >= 2 * renderer.getBufferSize()) {
      file.close();
      fail("Carousel snapshot must contain only one viewed artwork frame");
    }
    uint64_t hash = 14695981039346656037ull;
    uint8_t bytes[128];
    int count;
    while ((count = file.read(bytes, sizeof(bytes))) > 0) hash = hashBytes(bytes, count, hash);
    file.close();
    return hash;
  }

  void queueCarouselSwipe(bool next) {
    ++carouselCachePass;
    inputScript.clear();
    scriptIndex = 0;
    inputCompletionStep = SmokeStep::CarouselHome;
#if CROSSINK_APP_CAP_TOUCH
    if (mappedInputManager.hasTouchHardware()) {
      const int startX = renderer.getScreenWidth() * (next ? 3 : 1) / 4;
      const int endX = renderer.getScreenWidth() * (next ? 1 : 3) / 4;
      const int y = renderer.getScreenHeight() / 2;
      inputScript.push_back(touchDown(startX, y));
      inputScript.push_back(touchMove(endX, y));
      inputScript.push_back(touchRelease(endX, y));
    } else
#endif
    {
      addTap(next ? MappedInputManager::Button::Right : MappedInputManager::Button::Left);
    }
    inputScript.push_back(render("Carousel viewed position", 8));
    step = SmokeStep::ReaderInput;
  }

  void verifyCarouselCacheReturn() {
    const auto writtenAt = std::filesystem::last_write_time("fs_/.crosspoint/home_carousel_cache_0.bin");
    const uint64_t cacheHash = hashCarouselCache();
    uint64_t screenHash;
    {
      RenderLock lock;
      screenHash = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
    }
    if (carouselCachePass == 0) {
      if (Storage.exists("/.crosspoint/home_carousel_cache_1.bin") ||
          Storage.exists("/.crosspoint/home_carousel_cache_2.bin")) {
        fail("Carousel eagerly prepared unviewed positions");
      }
      carouselCacheWrittenAt = writtenAt;
      carouselCacheHash = cacheHash;
      const RecentBook& book = RECENT_BOOKS.getBooks().front();
      const std::string cachePath = Epub::resolveCachePathForFilePath(book.path, "/.crosspoint");
      const float oldProgress = RecentBookProgress::loadCachedEpubPercent(book);
      RecentBookProgress::saveCachedEpubPercent(cachePath, oldProgress < 50.0f ? 75.0f : 25.0f);
      BookReadingStats stats = BookReadingStats::load(cachePath);
      stats.sessionCount = 1;
      stats.totalReadingSeconds += 7200;
      if (!stats.save(cachePath)) fail("Cannot save carousel stats fixture");
    } else if (carouselCachePass <= 2) {
      if (writtenAt != carouselCacheWrittenAt || cacheHash != carouselCacheHash) {
        fail("Reading progress/stats or tracking settings rebuilt the carousel artwork");
      }
      if (screenHash == carouselScreenHash) fail("Carousel restored stale progress/stats or menu pixels");
      if (carouselCachePass == 1) {
        SETTINGS.trackReadingStats = 0;
      } else {
        SETTINGS.screenInverted = !SETTINGS.screenInverted;
      }
    } else if (carouselCachePass == 3) {
      if (cacheHash == carouselCacheHash) fail("Dark Mode did not invalidate carousel artwork");
      carouselCacheHash = cacheHash;
      const RecentBook book = RECENT_BOOKS.getBooks().front();
      if (!RECENT_BOOKS.updateBook(book.path, "Changed carousel title", book.author, book.coverBmpPath,
                                   book.coverState))
        fail("Cannot update carousel title fixture");
    } else if (carouselCachePass == 4) {
      if (cacheHash == carouselCacheHash) fail("Title changes did not invalidate carousel artwork");
      carouselCacheHash = cacheHash;
      carouselCacheWrittenAt = writtenAt;
      queueCarouselSwipe(true);
      return;
    } else {
      if (cacheHash != carouselCacheHash || writtenAt != carouselCacheWrittenAt) {
        fail("Navigating the carousel rewrote an already cached position");
      }
      const bool secondExists = Storage.exists("/.crosspoint/home_carousel_cache_1.bin");
      if (!secondExists || Storage.exists("/.crosspoint/home_carousel_cache_2.bin")) {
        fail("Carousel navigation did not cache only the viewed position");
      }
      const auto secondWrittenAt = std::filesystem::last_write_time("fs_/.crosspoint/home_carousel_cache_1.bin");
      const int selected = carouselCachePass == 5 ? 1 : 0;
      if (activityManager.getCurrentBookPath() != RECENT_BOOKS.getBooks()[selected].path) {
        fail("Carousel swipe did not select the expected book");
      }
      if (carouselCachePass == 5) {
        carouselSecondWrittenAt = secondWrittenAt;
        queueCarouselSwipe(false);
        return;
      }
      if (secondWrittenAt != carouselSecondWrittenAt) fail("Carousel rewrote the previous position while leaving it");
      LOG_INF("SMOKE", "Carousel lazy cache, live progress/stats/menu, Dark Mode and title invalidation passed");
      step = SmokeStep::Done;
      return;
    }
    carouselScreenHash = screenHash;
    ++carouselCachePass;
    activityManager.goHome();
    queueStep("Carousel return cache", SmokeStep::CarouselHome, 8);
  }

  void verifyBlockFontSizes(const int readerFontId, const char* captureName = "block-font-sizes") {
    RenderLock lock;
    const int baseFont = renderer.getFontIdForSize(readerFontId, 12);
    if (renderer.getFontPointSize(baseFont) != 12) fail("Missing body size");
    for (const uint8_t points : {8, 12, 24, 32, 44}) {
#if CROSSINK_SCALABLE_FONTS
      if (!renderer.isSdCardFont(baseFont) &&
          renderer.getFontPointSize(renderer.getFontIdForSize(baseFont, points)) != points)
        fail("Missing scalable content size %u", unsigned(points));
#endif
      const int chosen = renderer.getFontIdForSize(baseFont, points);
      if (!renderer.getFontPointSize(chosen)) fail("Bitmap size missing");
    }
    const std::string path = "/block-font-smoke.xhtml";
    if (!Storage.writeFile(path.c_str(),
                           "<html><body><h1>Heading Heading Heading Heading Heading</h1>"
                           "<p style=\"font-size:150%\">Large Large Large</p><p>Body Body Body</p>"
                           "<p>Body <span style=\"font-size:150%\">Large</span> Body</p>"
                           "<p style=\"font-size:50%\">Small Small Small</p></body></html>"))
      fail("Cannot write block font fixture");
    Epub book("/block-font-smoke.epub", "/.crosspoint");
    CssParser css("/.crosspoint/block-font-smoke");
    unsigned checked = 0;
    const int height = std::min(600, renderer.getScreenHeight() - 40);
    ChapterHtmlSlimParser parser(
        book, path, renderer, baseFont, 1.0f, false, false, 1, 320, height, false, false, false, 0,
        [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
          FsFile file;
          if (!Storage.openFileForWrite("SMOKE", "/block-font-page", file) || !page->serialize(file))
            fail("Cannot save sized page");
          file.close();
          if (!Storage.openFileForRead("SMOKE", "/block-font-page", file)) fail("Cannot reload sized page");
          auto restored = Page::deserialize(file);
          file.close();
          if (!restored) fail("Sized page cache did not round trip");
          int bottom = 0;
          for (const auto& element : restored->elements) {
            if (element->getTag() != TAG_PageLine) continue;
            const auto& line = static_cast<const PageLine&>(*element);
            const auto& block = *line.getBlock();
            if (!block.wordCount()) continue;
            const char* word = block.wordText(0);
            const int requested = std::strcmp(word, "Heading") == 0 ? 24
                                  : std::strcmp(word, "Large") == 0 ? 18
                                  : std::strcmp(word, "Small") == 0 ? 8
                                                                    : 12;
            const int expected = renderer.getFontPointSize(renderer.getFontIdForSize(baseFont, requested));
            if (requested > 12 && expected <= 12) fail("Heading/CSS enlargement did not apply");
            const int actualFont = block.resolvedFontId(renderer, baseFont);
            if (block.getBlockStyle().fontSize != expected || renderer.getFontPointSize(actualFont) != expected ||
                block.getBlockStyle().lineHeight < renderer.getLineHeight(actualFont))
              fail("Sized page metrics mismatch: %s", word);
            for (uint16_t i = 0; i < block.wordCount(); ++i) {
              const char* text = block.wordText(i);
              const int wanted = std::strcmp(text, "Heading") == 0 ? 24
                                 : std::strcmp(text, "Large") == 0 ? 18
                                 : std::strcmp(text, "Small") == 0 ? 8
                                                                   : 12;
              const int chosen = block.wordFontId(renderer, baseFont, i);
              if (renderer.getFontPointSize(chosen) !=
                  renderer.getFontPointSize(renderer.getFontIdForSize(baseFont, wanted)))
                fail("Inline bitmap size was lost in page cache");
              if (block.getBlockStyle().lineHeight < renderer.getLineHeight(chosen)) fail("Inline size height clipped");
            }
            if (line.yPos < bottom || line.yPos + block.getBlockStyle().lineHeight > height)
              fail("Sized page lines overlap or overflow");
            bottom = line.yPos + block.getBlockStyle().lineHeight;
            ++checked;
          }
          renderer.clearScreen();
          restored->renderText(renderer, baseFont, 20, 20);
          captureStatusBarScreen(captureName);
        },
        true, "", "", 0, {}, nullptr, &css);
    if (!parser.parseAndBuildPages() || checked < 3) fail("Block font parser smoke failed");
    WordSelectNavigator navigator;
    WordSelectNavigator::WordInfo word;
    word.textLen = word.lookupLen = 7;
    word.screenX = 20;
    word.screenY = 20;
    word.width = 100;
    word.setLineHeight(60);
    word.fontId = renderer.getFontIdForSize(baseFont, 24);
    navigator.load({word}, {{20, 0, 1}}, "Heading", false);
    bool hit = false;
    navigator.selectWordAtPoint(50, 75, 20, &hit);
    if (!hit) fail("Heading word selection used body height");
    Storage.remove(path.c_str());
    Storage.remove("/block-font-page");
    LOG_INF("SMOKE", "Block font sizes: layout, cache, rendering and selection passed");
  }

  void verifyCssPartialRetry() {
    RenderLock lock;
    struct Fingerprint {
      size_t size;
      uint64_t hash;
    };
    const auto fingerprint = [&](const std::string& path) {
      FsFile file;
      if (!Storage.openFileForRead("SMOKE", path, file)) fail("Could not open CSS retry cache: %s", path.c_str());
      Fingerprint result{file.size(), 14695981039346656037ull};
      uint8_t bytes[256];
      int count = 0;
      while ((count = file.read(bytes, sizeof(bytes))) > 0) result.hash = hashBytes(bytes, count, result.hash);
      const bool readOk = count == 0 && file.close();
      if (!readOk) fail("Could not read CSS retry cache: %s", path.c_str());
      return result;
    };
    const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
    if (!bookPath) fail("CSS retry smoke needs a book path");
    const std::string cacheRoot = "/.crosspoint/css-retry-smoke";
    std::string cachePath;
    std::string cssCachePath;
    std::string layoutPath;
    Fingerprint partialCss{};
    Fingerprint matchedLayout{};
    {
      Epub initial(bookPath, cacheRoot);
      if (!initial.load(true, true, Epub::XLocationLoadMode::Skip))
        fail("Could not prepare metadata for partial CSS retry smoke");
      cachePath = initial.getCachePath();
      cssCachePath = cachePath + "/css_rules.cache";
      layoutPath = cachePath + "/layout/0/0-css-retry.bin";
      const bool parsed = initial.ensureCssCache();
      auto* css = initial.getCssParser();
      if (!parsed || !css || css->inspectCache() != CssParser::CacheStatus::Partial)
        fail("Missing stylesheet did not produce a usable partial cache");
      if (!css->loadFromCache() || css->ruleCount() == 0)
        fail("The partial stylesheet cache did not retain parsed rules");
      css->clear();

      auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
      spec.embeddedStyle = true;
      Section section(initial, 0, renderer, "-css-retry");
      if (!section.createSectionFile(spec) || !section.loadSectionFile(spec) || !section.pageCount)
        fail("Could not build the layout matched to the partial stylesheet");
      partialCss = fingerprint(cssCachePath);
      matchedLayout = fingerprint(layoutPath);
    }

    {
      Epub retry(bookPath, cacheRoot);
      const bool opened = retry.load(false, false, Epub::XLocationLoadMode::Skip);
      auto* css = retry.getCssParser();
      if (!opened || !css || css->inspectCache() != CssParser::CacheStatus::Partial)
        fail("Warm CSS completion retry did not leave its usable partial cache");
      const auto cssAfterRetry = fingerprint(cssCachePath);
      if (cssAfterRetry.size != partialCss.size || cssAfterRetry.hash != partialCss.hash)
        fail("Failed CSS completion retry replaced the last good cache bytes");
      const auto layoutAfterRetry = fingerprint(layoutPath);
      if (layoutAfterRetry.size != matchedLayout.size || layoutAfterRetry.hash != matchedLayout.hash)
        fail("Failed CSS completion retry replaced the layout matched to its cache");
    }

    const char* repairedBookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_CSS_RETRY_REPAIRED_BOOK");
    if (!repairedBookPath) fail("CSS retry smoke needs its repaired EPUB fixture");
    const std::string failedBookBackup = std::string(bookPath) + ".css-retry-backup";
    if (!Storage.rename(bookPath, failedBookBackup.c_str())) fail("Could not stage the failed CSS EPUB source");
    if (!Storage.rename(repairedBookPath, bookPath)) {
      Storage.rename(failedBookBackup.c_str(), bookPath);
      fail("Could not install the repaired CSS EPUB source");
    }

    {
      Epub recovered(bookPath, cacheRoot);
      if (!recovered.load(false, false, Epub::XLocationLoadMode::Skip))
        fail("Repaired CSS completion retry failed to reopen the book");
      auto* css = recovered.getCssParser();
      if (!css || css->inspectCache() != CssParser::CacheStatus::Complete)
        fail("Repaired CSS completion retry did not upgrade the cache");
      const auto completeCss = fingerprint(cssCachePath);
      if (completeCss.size == partialCss.size && completeCss.hash == partialCss.hash)
        fail("Successful CSS completion retry did not replace the partial cache");
      if (Storage.exists(layoutPath.c_str()))
        fail("Successful CSS completion retry kept a layout matched to old rules");
      auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
      spec.embeddedStyle = true;
      Section section(recovered, 0, renderer, "-css-retry");
      if (!section.createSectionFile(spec) || !section.loadSectionFile(spec) || !section.pageCount)
        fail("Could not rebuild the section after CSS completion");
    }
    if (!Storage.remove(failedBookBackup.c_str())) fail("Could not clean up the failed CSS EPUB source");
    LOG_INF("SMOKE", "Partial CSS retry preserved cache/layout bytes, then completed and rebuilt cleanly");
  }

  void verifyChapterStylesheets() {
    RenderLock lock;
    Epub book("/books/stylesheet-scope.epub", "/.crosspoint");
    if (!book.load(true, false, Epub::XLocationLoadMode::Skip) || book.getSpineItemsCount() != 4)
      fail("Could not open scope fixture");
    auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
    spec.embeddedStyle = true;
    // Chapters share the class and tag names but link different style sets.
    // The fourth chapter deliberately has no links but keeps an inline style.
    static constexpr uint8_t expected[] = {EpdFontFamily::ITALIC, EpdFontFamily::BOLD, EpdFontFamily::ITALIC,
                                           EpdFontFamily::ITALIC};
    for (const bool incremental : {true, false}) {
      for (const int index : {1, 0, 2, 3, 0}) {
        Section section(book, index, renderer, incremental ? "-scope-incremental" : "-scope-full");
        if (incremental) {
          SectionBuildOptions options;
          options.streamFirstPage = true;
          options.deferAdvancePrewarm = true;
          if (!section.startBuild(spec, options)) fail("Could not start incremental stylesheet test");
          while (section.isBuilding()) {
            if (!section.buildSomeMore(1)) fail("Could not continue incremental stylesheet test");
          }
        } else if (!section.createSectionFile(spec)) {
          fail("Could not complete full section stylesheet test");
        }
        if (!section.loadSectionFile(spec)) fail("Could not reopen scoped layout");
        section.currentPage = 0;
        const auto page = section.loadPageFromSectionFile();
        if (!page) fail("Could not load scoped page");
        bool found = false;
        for (const auto& element : page->elements) {
          if (element->getTag() != TAG_PageLine) continue;
          const auto& text = *static_cast<const PageLine&>(*element).getBlock();
          for (uint16_t word = 0; word < text.wordCount(); ++word) {
            if (std::strcmp(text.wordText(word), "Scopecheck") != 0) continue;
            if ((text.wordStyle(word) & 3) != expected[index]) fail("Stylesheet scope or link order was wrong");
            found = true;
          }
        }
        if (!found) fail("Could not find synthetic stylesheet test word");
      }
    }
    LOG_INF("SMOKE", "Stylesheet scope, link order, warm reuse and inline-only layouts passed");
  }

  void verifyCssToggle() {
    RenderLock lock;
    const char* path = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
    constexpr char cache[] = "/.crosspoint/css-toggle-smoke";
    float expectedProgress;
    bool expectedLocations;
    {
      Epub baseline(path, cache);
      if (!baseline.load(true, true)) fail("Could not load the cached progress baseline");
      expectedProgress = baseline.calculateProgress(0, 0.5f);
      expectedLocations = baseline.hasXLocations();
    }
    {
      Epub progressBook(path, cache);
      if (!progressBook.loadCachedProgressMetadata() || progressBook.getCssParser())
        fail("Cached progress reader initialized CSS or could not load cached metadata");
      if (progressBook.hasXLocations() != expectedLocations ||
          progressBook.calculateProgress(0, 0.5f) != expectedProgress)
        fail("Cached progress reader changed the saved percentage");
    }
    Epub book(path, cache);
    if (!book.load(false, true, Epub::XLocationLoadMode::Skip))
      fail("Could not open CSS-toggle fixture with styles skipped");
    auto* css = book.getCssParser();
    if (!css || css->hasCache()) fail("CSS-toggle fixture unexpectedly had a CSS cache after skip-loading");
    const auto spineCount = book.getSpineItemsCount();
    const auto firstSpineHref = spineCount ? book.getSpineItem(0).href : std::string{};
    const auto metadataPath = book.getCachePath() + "/book.bin";
    const auto metadataBackupPath = book.getCachePath() + "/book.bin.css-toggle-backup";
    if (spineCount <= 0 || firstSpineHref.empty() || !Storage.rename(metadataPath.c_str(), metadataBackupPath.c_str()))
      fail("Could not stage CSS-toggle metadata-cache preservation probe");
    const bool cssBuilt = book.ensureCssCache();
    const bool metadataRestored = Storage.rename(metadataBackupPath.c_str(), metadataPath.c_str());
    if (!metadataRestored) fail("Could not restore CSS-toggle metadata cache after on-demand CSS creation");
    if (!cssBuilt || !css->hasCache() || !css->loadFromCache()) fail("On-demand CSS cache creation or reload failed");
    if (book.getSpineItemsCount() != spineCount || book.getSpineItem(0).href != firstSpineHref)
      fail("On-demand CSS creation discarded the active in-memory spine metadata");

    auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
    spec.embeddedStyle = true;
    Section full(book, 0, renderer, "-css-toggle-full");
    if (!full.createSectionFile(spec) || !full.loadSectionFile(spec) || !full.pageCount)
      fail("Full section indexing failed after on-demand CSS creation");

    Section incremental(book, 0, renderer, "-css-toggle-incremental");
    if (!incremental.startBuild(spec) || !incremental.buildSomeMore(1))
      fail("Incremental section indexing failed after on-demand CSS creation");
    while (incremental.isBuilding())
      if (!incremental.buildSomeMore(1)) fail("Incremental CSS-toggle build did not resume");
    if (!incremental.loadSectionFile(spec) || incremental.pageCount != full.pageCount)
      fail("Incremental CSS-toggle section did not match the full build");
    LOG_INF("SMOKE", "CSS toggle loaded styles on demand and built full/incremental sections");
  }

#if CROSSINK_SCALABLE_FONTS
  void verifyScalableDropCaps() {
    const std::string htmlPath = "/scalable-drop-cap.xhtml";
    if (!Storage.writeFile(htmlPath.c_str(),
                           "<html><body><p><span style=\"float:left;font-size:2em\">R</span>"
                           "eading should start with a sharp letter. This paragraph wraps alongside the opening "
                           "letter for two lines before returning to the left margin.</p></body></html>"))
      fail("Cannot write scalable drop-cap excerpt");

    Epub book("/scalable-drop-cap.epub", "/.crosspoint");
    CssParser css(book.getCachePath());
    ensureScalableBuiltinFamily(renderer, CrossPointSettings::BITTER);
    for (const uint8_t points : {14, 16, 22}) {
      const int body = scalableBuiltinReaderFontId(CrossPointSettings::BITTER, points);
      if (renderer.getFontPointSize(body) != points) fail("Bitter body font is unavailable at %u pt", unsigned(points));
      const unsigned expected = points == 14 ? 42 : ScalableContentMaxPointSize;
      unsigned caps = 0;
      ChapterHtmlSlimParser parser(
          book, htmlPath, renderer, body, 1.0f, false, false, CrossPointSettings::BOOK_STYLE,
          renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40, false, false, false, 0,
          [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
            for (const auto& element : page->elements) {
              if (element->getTag() != TAG_PageDropCap) continue;
              const auto& cap = static_cast<const PageDropCap&>(*element);
              if (std::strcmp(cap.getText(), "R") || cap.getFontSize() != expected)
                fail("Bitter %u pt drop cap used a %u pt glyph, expected %u pt", unsigned(points),
                     unsigned(cap.getFontSize()), expected);
              ++caps;
            }
            renderer.setRenderMode(GfxRenderer::BW);
            renderer.clearScreen();
            page->renderText(renderer, body, 20, 20);
            char name[32];
            std::snprintf(name, sizeof(name), "bitter-drop-cap-%u-pt", unsigned(points));
            captureStatusBarScreen(name);
          },
          true, "", "", 0, {}, nullptr, &css);
      if (!parser.parseAndBuildPages() || caps != 1) fail("Expected one Bitter %u pt drop cap", unsigned(points));
    }
    LOG_INF("SMOKE", "Bitter drop caps use 42/44/44 pt glyphs at 14/16/22 pt body sizes");
  }

  void verifyPublisherFonts() {
    RenderLock lock;
    verifyScalableDropCaps();
    const auto savedMode = SETTINGS.publisherFonts;
    if (savedMode != static_cast<uint8_t>(PublisherFonts::Accents))
      fail("Fresh settings did not default to Ignore Body Font");
    Epub book(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), "/.crosspoint");
    if (!book.load()) fail("Cannot open publisher-font fixture");
    const auto publisherFontCachePath = book.getCachePath();
    const auto cleanupPublisherFontCache = [&]() {
      for (const auto& entry : Storage.listFiles(publisherFontCachePath.c_str(), 200)) {
        const std::string name(entry.c_str());
        if (name.rfind("publisher-font-", 0) == 0 || name.rfind(".publisher-font-", 0) == 0)
          Storage.remove((publisherFontCachePath + "/" + name).c_str());
      }
    };
    const auto publisherFontSlotExists = [&](const unsigned faceIndex) {
      char name[48];
      std::snprintf(name, sizeof(name), "/publisher-font-%u.", faceIndex);
      const std::string prefix = name + 1;
      for (const auto& entry : Storage.listFiles(publisherFontCachePath.c_str(), 200))
        if (std::string(entry.c_str()).rfind(prefix, 0) == 0) return true;
      return false;
    };
    const auto readPublisherMarker = [&](const std::string& path, std::array<uint8_t, 52>& bytes) {
      HalFile marker;
      if (!Storage.openFileForRead("SMOKE", path, marker)) return false;
      const bool ok = marker.fileSize() == bytes.size() && marker.read(bytes.data(), bytes.size()) == bytes.size();
      const bool closed = marker.close();
      return ok && closed;
    };
    const auto hashPublisherSlot = [&](const std::string& path) {
      HalFile font;
      if (!Storage.openFileForRead("SMOKE", path, font)) return uint32_t{0};
      uint8_t buffer[256];
      uint32_t hash = 2166136261U;
      bool readOk = true;
      while (true) {
        const int read = font.read(buffer, sizeof(buffer));
        if (read < 0) {
          readOk = false;
          break;
        }
        if (read == 0) break;
        for (int i = 0; i < read; ++i) hash = (hash ^ buffer[i]) * 16777619U;
      }
      const bool closed = font.close();
      return readOk && closed ? hash : 0U;
    };
    const auto markerU32 = [](const uint8_t* bytes) {
      return uint32_t(bytes[0]) | uint32_t(bytes[1]) << 8 | uint32_t(bytes[2]) << 16 | uint32_t(bytes[3]) << 24;
    };
    const auto damagePublisherMarker = [&](const std::string& path, std::array<uint8_t, 52>& bytes,
                                           const size_t offset) {
      bytes[offset] ^= 1;
      uint32_t checksum = 2166136261U;
      for (size_t i = 0; i < 48; ++i) checksum = (checksum ^ bytes[i]) * 16777619U;
      for (size_t i = 0; i < 4; ++i) bytes[48 + i] = uint8_t(checksum >> (i * 8));
      auto marker = Storage.open(path.c_str(), O_WRONLY | O_TRUNC);
      if (!marker) return false;
      const bool written = marker.write(bytes.data(), bytes.size()) == bytes.size();
      const bool synced = marker.sync();
      const bool closed = marker.close();
      return written && synced && closed;
    };
    cleanupPublisherFontCache();
    const auto settingsPath = book.getCachePath() + "/reader_settings.bin";
    uint8_t record[160]{};
    record[0] = 13;
    record[1] = 1;
    record[155] = 32;  // Publisher-font override bit 21.
    record[159] = 2;
    auto writeSettingsFixture = [&](size_t bytes) {
      auto file = Storage.open(settingsPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
      if (!file || file.write(record, bytes) != bytes || !file.sync()) fail("Publisher settings fixture write failed");
      file.close();
    };
    writeSettingsFixture(sizeof(record));
    if (EpubReaderActivity::readBookReaderSettings(book).readerSettings.publisherFonts != 2 ||
        !EpubReaderActivity::saveBookRenderMode(book.getPath(), 0) ||
        EpubReaderActivity::readBookReaderSettings(book).readerSettings.publisherFonts != 2)
      fail("Publisher book setting did not survive reload/save");
    record[0] = 12;
    record[155] = 16;  // Existing character-spacing override bit 20.
    record[158] = 3;
    SETTINGS.publisherFonts = 1;
    writeSettingsFixture(sizeof(record) - 1);
    const auto legacy = EpubReaderActivity::readBookReaderSettings(book);
    if (legacy.readerSettings.characterSpacing != 3 || legacy.readerSettings.publisherFonts != 1 ||
        (legacy.readerSettingsOverrideMask & (1U << 21)))
      fail("Publisher mode broke version 12 inheritance");
    Storage.remove(settingsPath.c_str());
    // Heading/root fonts and inline overrides must not be mistaken for body prose.
    auto* bodyCss = book.getCssParser();
    if (!bodyCss || !bodyCss->loadFromCache()) fail("Cannot load body-font probe CSS");
    const auto probePath = book.getCachePath() + "/body-font-probe.xhtml";
    for (const auto html :
         {"<html><body style=\"font-family:'Publisher Accent'\"><h1>Decorative title</h1>"
          "<p style=\"font-family:'Publisher Body'\">Ordinary paragraph body text.</p></body></html>",
          "<html><body><h1 style=\"font-family:'Publisher Accent'\">Decorative title</h1>"
          "<p><span style=\"font-family:'Publisher Body'\">Ordinary paragraph body text.</span></p></body></html>",
          "<html><body><div style=\"font-family:'Publisher Body'\">Ordinary body text without a p tag.</div>"
          "</body></html>"}) {
      if (!Storage.writeFile(probePath.c_str(), html) ||
          ChapterHtmlSlimParser::publisherBodyFontFamily(probePath, *bodyCss) !=
              CssParser::hashFontFamily("Publisher Body"))
        fail("Body probe selected a decorative font");
    }
    for (const auto html :
         {"<html><body><h1 style=\"font-family:'Publisher Accent'\">Decorative title</h1>"
          "<p style=\"font-family:serif\">Ordinary reader-font body text.</p></body></html>",
          "<html><body style=\"font-family:'Publisher Accent'\"><h1>Heading only</h1></body></html>"}) {
      if (!Storage.writeFile(probePath.c_str(), html) ||
          ChapterHtmlSlimParser::publisherBodyFontFamily(probePath, *bodyCss) != 0)
        fail("Body probe invented a publisher body font");
    }
    Storage.remove(probePath.c_str());
    bodyCss->clear();
    const int readerFont = sdFontSystem.ensureBuiltInReaderFont(renderer);
    bool publisherCacheIntegrityTested = false;
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise}) {
      renderer.setOrientation(orientation);
      for (uint8_t mode = 0; mode < 3; ++mode) {
        SETTINGS.publisherFonts = mode;
        bookFontSystem.close();
        bookFontSystem.ensure(book, renderer, mode != 0);
        if (bookFontSystem.requestedFaces()) fail("Opening book eagerly requested fonts");
        if (mode == 2) {
          const auto bodyFamily = CssParser::hashFontFamily("Publisher Body");
          const size_t before = renderer.getFontMap().size();
          const int firstSize = bookFontSystem.resolve(bodyFamily, 18);
          if (!firstSize || renderer.getFontMap().size() != before + 1 ||
              bookFontSystem.resolve(bodyFamily, 18) != firstSize || renderer.getFontMap().size() != before + 1 ||
              !bookFontSystem.resolve(bodyFamily, 22) || renderer.getFontMap().size() != before + 2)
            fail("Publisher fonts registered unused sizes eagerly or duplicated a size");
          LOG_INF("SMOKE", "Publisher live size registrations: 2 requested sizes -> 2 renderer entries");
        }
        auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
        spec.publisherFontSignature = mode ? bookFontSystem.signature() : 0;
        Section section(book, 0, renderer, "-publisher-smoke");
        if (!section.createSectionFile(spec) || !section.loadSectionFile(spec)) fail("Publisher layout/cache failed");
        if (!ReaderDrawerLayoutSmokeTest::verifyPublisherBodyFont(
                lock, book, section, mode, [&](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Publisher body font name, disabled row or reader fallback failed");
        bool publisherWord = false, readerWord = false;
        for (uint16_t index = 0; index < section.pageCount; ++index) {
          section.currentPage = index;
          auto page = section.loadPageFromSectionFile();
          if (!page) fail("Publisher page cache failed");
          for (const auto& element : page->elements) {
            if (element->getTag() != TAG_PageLine) continue;
            const auto& text = *static_cast<const PageLine&>(*element).getBlock();
            for (uint16_t word = 0; word < text.wordCount(); ++word) {
              const int id = text.wordFontId(renderer, readerFont, word);
              const uint8_t points = renderer.getFontPointSize(id);
              const bool isReader = id == renderer.getFontIdForSize(readerFont, points);
              publisherWord |= !isReader;
              readerWord |= isReader;
            }
          }
          renderer.setRenderMode(GfxRenderer::BW);
          renderer.clearScreen();
          page->renderText(renderer, readerFont, 20, 20);
          char capture[72];
          std::snprintf(capture, sizeof(capture), "publisher-mode-%u-orientation-%u-page-%u", unsigned(mode),
                        unsigned(orientation), unsigned(index));
          captureStatusBarScreen(capture);
        }
        if (mode == 0 && (publisherWord || !readerWord)) fail("Off changed the reader font");
        if (mode == 1 && (!publisherWord || !readerWord)) fail("Ignore Body Font did not retain the reader body font");
        if (mode == 2 && (!publisherWord || readerWord)) fail("All Text did not use publisher fonts");
        if (mode == 1 && bookFontSystem.hasLoadedFamily(CssParser::hashFontFamily("Publisher Body")))
          fail("Ignore Body Font extracted the ignored body face");
        if (mode == 2) {
          Section incremental(book, 0, renderer, "-publisher-body-incremental");
          if (!incremental.startBuild(spec) || !incremental.buildSomeMore(1) ||
              incremental.publisherBodyFontFamily() != CssParser::hashFontFamily("Publisher Body"))
            fail("Incremental body font probe failed");
          while (incremental.isBuilding()) {
            if (!incremental.buildSomeMore(1)) fail("Body font probe prevented incremental build resume");
          }
          if (!incremental.loadSectionFile(spec) || incremental.pageCount != section.pageCount)
            fail("Body font probe changed incremental pages");
        }
        const uint32_t requested = bookFontSystem.requestedFaces();
        std::array<std::array<uint8_t, 52>, 2> bodyMarkerBefore{};
        std::array<bool, 2> hasBodyMarkerBefore{};
        if (mode == 2) {
          for (size_t slotIndex = 0; slotIndex < 2; ++slotIndex) {
            const char slot = slotIndex == 0 ? 'a' : 'b';
            const auto markerPath = book.getCachePath() + "/publisher-font-0." + slot + ".meta";
            hasBodyMarkerBefore[slotIndex] = readPublisherMarker(markerPath, bodyMarkerBefore[slotIndex]);
          }
          if (!hasBodyMarkerBefore[0] && !hasBodyMarkerBefore[1])
            fail("Publisher font extraction did not publish a verified cache marker");
        }
        bookFontSystem.close();
        bookFontSystem.ensure(book, renderer, mode != 0);
        const size_t rendererFontsBeforeRestore = renderer.getFontMap().size();
        if (bookFontSystem.requestedFaces() || !section.loadSectionFile(spec) ||
            bookFontSystem.requestedFaces() != requested)
          fail("Publisher cache did not restore its demanded families");
        if (mode == 2) {
          if (renderer.getFontMap().size() != rendererFontsBeforeRestore)
            fail("Publisher section replay eagerly registered sizes before page rendering");
          LOG_INF("SMOKE", "Publisher section-cache replay restored families with 0 eager size entries");

          // Cache replay marks the historical family representative but must
          // not claim a point-size ID occupied by an unrelated font.
          const auto bodyFamily = CssParser::hashFontFamily("Publisher Body");
          const auto rendererReaderFont = renderer.getFontMap().find(readerFont);
          if (rendererReaderFont == renderer.getFontMap().end()) fail("Reader font missing for collision probe");
          uint8_t collisionPoints = 0;
          int collisionId = 0;
          for (uint8_t points = ScalableContentMinPointSize; points <= ScalableContentMaxPointSize; ++points) {
            collisionId = static_cast<int>((bodyFamily * 16777619U ^ points ^ 0x424b4600U) | 0x80000000U);
            if (!renderer.getFontMap().count(collisionId)) {
              collisionPoints = points;
              break;
            }
          }
          if (!collisionPoints) fail("Could not reserve an ID for the publisher font collision probe");
          renderer.insertFont(collisionId, rendererReaderFont->second);
          if (bookFontSystem.resolve(bodyFamily, collisionPoints) != 0)
            fail("Publisher font ID collision returned the other font instead of falling back");
          renderer.removeFont(collisionId);

          bool restoredBody = false, restoredAccent = false, restoredHeadingStyle = false;
          const auto accentFamily = CssParser::hashFontFamily("Publisher Accent");
          section.currentPage = 0;
          const auto cachedPage = section.loadPageFromSectionFile();
          if (!cachedPage) fail("Could not reopen a publisher page after cache replay");
          for (const auto& element : cachedPage->elements) {
            if (element->getTag() != TAG_PageLine) continue;
            const auto& text = *static_cast<const PageLine&>(*element).getBlock();
            for (uint16_t word = 0; word < text.wordCount(); ++word) {
              const char* content = text.wordText(word);
              if (std::strcmp(content, "stays") == 0 || std::strcmp(content, "phrase") == 0 ||
                  std::strcmp(content, "Publisher") == 0) {
                const int id = text.wordFontId(renderer, readerFont, word);
                uint8_t points = text.wordFontSize(word);
                if (!points) points = renderer.getFontPointSize(text.resolvedFontId(renderer, readerFont));
                const uint8_t resolvedPoints = renderer.getFontPointSize(id);
                if (!points || resolvedPoints != points) {
                  LOG_ERR("SMOKE", "Cached publisher word '%s': stored=%u reader=%u resolved=%u id=%d", content,
                          unsigned(text.wordFontSize(word)),
                          unsigned(renderer.getFontPointSize(text.resolvedFontId(renderer, readerFont))),
                          unsigned(resolvedPoints), id);
                  fail("Publisher cache replay lost a word's requested point size");
                }
                if (std::strcmp(content, "stays") == 0)
                  restoredBody = id == bookFontSystem.resolve(bodyFamily, points);
                else {
                  restoredAccent = id == bookFontSystem.resolve(accentFamily, points);
                  restoredHeadingStyle |=
                      std::strcmp(content, "Publisher") == 0 && (text.wordStyle(word) & EpdFontFamily::BOLD);
                }
              }
            }
          }
          if (!restoredBody || !restoredAccent || !restoredHeadingStyle)
            fail("Publisher cache replay did not preserve body/accent families or heading style");
          const size_t replaySizes = renderer.getFontMap().size() - rendererFontsBeforeRestore;
          constexpr size_t AllPublisherSizes = (ScalableContentMaxPointSize - ScalableContentMinPointSize + 1) * 2;
          if (!replaySizes || replaySizes >= AllPublisherSizes)
            fail("Publisher page replay did not register only the sizes it used");
          LOG_INF("SMOKE", "Publisher page replay registered %u on-demand size entries for body/accent text",
                  unsigned(replaySizes));
          bool unchanged = false;
          for (size_t slotIndex = 0; slotIndex < 2; ++slotIndex) {
            if (!hasBodyMarkerBefore[slotIndex]) continue;
            const char slot = slotIndex == 0 ? 'a' : 'b';
            const auto markerPath = book.getCachePath() + "/publisher-font-0." + slot + ".meta";
            std::array<uint8_t, 52> after{};
            if (readPublisherMarker(markerPath, after) && after == bodyMarkerBefore[slotIndex])
              unchanged = true;
            else
              fail("Warm publisher-font restore changed its cache marker");
          }
          if (!unchanged) fail("Warm publisher-font restore repeated extraction instead of reusing its cache");
          if (!publisherCacheIntegrityTested) {
            size_t damagedSlot = 0;
            if (!hasBodyMarkerBefore[0] || (hasBodyMarkerBefore[1] && markerU32(bodyMarkerBefore[1].data() + 28) >
                                                                          markerU32(bodyMarkerBefore[0].data() + 28)))
              damagedSlot = 1;
            const char damagedName = damagedSlot == 0 ? 'a' : 'b';
            auto damaged = bodyMarkerBefore[damagedSlot];
            const uint32_t originalCrc = markerU32(damaged.data() + 8);
            const uint32_t originalSequence = markerU32(damaged.data() + 28);
            const auto damagedPath = book.getCachePath() + "/publisher-font-0." + damagedName + ".meta";
            if (!damagePublisherMarker(damagedPath, damaged, 20)) fail("Could not damage publisher font marker");

            bookFontSystem.close();
            bookFontSystem.ensure(book, renderer, true);
            const auto bodyFamily = CssParser::hashFontFamily("Publisher Body");
            if (!bookFontSystem.resolve(bodyFamily, 18)) fail("Damaged publisher font cache was not rebuilt");
            const size_t rebuiltSlot = 1 - damagedSlot;
            const char rebuiltName = rebuiltSlot == 0 ? 'a' : 'b';
            const auto rebuiltPath = book.getCachePath() + "/publisher-font-0." + rebuiltName + ".meta";
            std::array<uint8_t, 52> rebuilt{};
            if (!readPublisherMarker(rebuiltPath, rebuilt) || markerU32(rebuilt.data() + 8) != originalCrc ||
                markerU32(rebuilt.data() + 28) <= originalSequence)
              fail("Damaged publisher font cache did not rebuild into the spare slot");

            // Damage both cached identities while leaving the font files
            // intact. Neither marker may be trusted, so rebuild into the older
            // slot only after parsing and fingerprinting a fresh extraction.
            auto changedIdentity = rebuilt;
            const uint32_t rebuiltSequence = markerU32(rebuilt.data() + 28);
            if (!damagePublisherMarker(rebuiltPath, changedIdentity, 8))
              fail("Could not change publisher font cache identity");
            std::array<uint8_t, 52> fallbackIdentity{};
            if (!readPublisherMarker(damagedPath, fallbackIdentity) ||
                !damagePublisherMarker(damagedPath, fallbackIdentity, 8))
              fail("Could not change publisher font fallback identity");
            bookFontSystem.close();
            bookFontSystem.ensure(book, renderer, true);
            if (!bookFontSystem.resolve(bodyFamily, 18)) fail("Changed publisher font cache was not rejected");
            const char replacedName = damagedName;
            const auto replacedPath = book.getCachePath() + "/publisher-font-0." + replacedName + ".meta";
            std::array<uint8_t, 52> repairedIdentity{};
            if (!readPublisherMarker(replacedPath, repairedIdentity) ||
                markerU32(repairedIdentity.data() + 8) != originalCrc ||
                markerU32(repairedIdentity.data() + 28) <= rebuiltSequence)
              fail("Changed publisher font identity did not rebuild its cache");
            publisherCacheIntegrityTested = true;
          }
        }
        auto changed = spec;
        changed.publisherFontSignature ^= 1;
        if (section.loadSectionFile(changed)) fail("Publisher font identity did not invalidate section cache");
      }
    }
    bookFontSystem.close();
    SETTINGS.publisherFonts = 1;
    if (!EpubReaderActivity::drawCurrentPageToBuffer(book.getPath(), renderer))
      fail("Publisher sleep-page reconstruction failed");
    bool extracted = false;
    for (unsigned i = 1; i < 32; ++i) extracted |= publisherFontSlotExists(i);
    if (!extracted || bookFontSystem.signature() || bookFontSystem.requestedFaces())
      fail("Sleep reconstruction did not load and release publisher fonts");
    const auto sleepPageHash = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
    if (!EpubReaderActivity::drawCurrentPageToBuffer(book.getPath(), renderer) ||
        sleepPageHash != hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize()))
      fail("Publisher sleep page changed when reopening its cache");
    if (const char* keyChangeBook = std::getenv("CROSSINK_SIMULATOR_SMOKE_ADOBE_KEY_CHANGE_BOOK")) {
      // The host runner verifies these archives contain identical body-font
      // ZIP bytes and sizes but a different package UUID. Replace the same
      // mounted path so its existing cache directory is reused.
      std::array<bool, 2> priorSlotPresent{};
      std::array<std::array<uint8_t, 52>, 2> priorMarkers{};
      std::array<uint32_t, 2> priorFontHashes{};
      for (size_t slot = 0; slot < 2; ++slot) {
        const char suffix = slot == 0 ? 'a' : 'b';
        const auto slotBase = book.getCachePath() + "/publisher-font-0." + suffix;
        priorSlotPresent[slot] = readPublisherMarker(slotBase + ".meta", priorMarkers[slot]);
        if (priorSlotPresent[slot]) priorFontHashes[slot] = hashPublisherSlot(slotBase);
        if (priorSlotPresent[slot] && !priorFontHashes[slot])
          fail("Could not snapshot the valid publisher-font cache before the Adobe-key change");
      }
      if (!priorSlotPresent[0] && !priorSlotPresent[1]) fail("No valid publisher-font cache before Adobe-key change");
      bookFontSystem.close();
      const std::string mountedBookPath = "fs_" + book.getPath();
      std::error_code copyError;
      std::filesystem::copy_file(keyChangeBook, mountedBookPath, std::filesystem::copy_options::overwrite_existing,
                                 copyError);
      if (copyError) fail("Could not install Adobe key-change fixture");
      Epub changedBook(book.getPath(), "/.crosspoint");
      if (!changedBook.load()) fail("Could not load Adobe key-change fixture at the existing path");
      bookFontSystem.ensure(changedBook, renderer, true);
      const auto bodyFamily = CssParser::hashFontFamily("Publisher Body");
      if (bookFontSystem.resolve(bodyFamily, 18) || bookFontSystem.hasLoadedFamily(bodyFamily))
        fail("Publisher font cache ignored a changed Adobe key for an identical ZIP member");
      for (size_t slot = 0; slot < 2; ++slot) {
        if (!priorSlotPresent[slot]) continue;
        const char suffix = slot == 0 ? 'a' : 'b';
        const auto slotBase = changedBook.getCachePath() + "/publisher-font-0." + suffix;
        std::array<uint8_t, 52> markerAfter{};
        if (!readPublisherMarker(slotBase + ".meta", markerAfter) || markerAfter != priorMarkers[slot] ||
            hashPublisherSlot(slotBase) != priorFontHashes[slot])
          fail("Failed extraction after Adobe-key change damaged the last valid publisher-font cache");
      }
      LOG_INF("SMOKE", "Adobe key change rejected cached font for unchanged ZIP member");
      bookFontSystem.close();
    }
    const char* recoveryInitialBook = std::getenv("CROSSINK_SIMULATOR_SMOKE_PUBLISHER_RECOVERY_INITIAL_BOOK");
    const char* recoveryBook = std::getenv("CROSSINK_SIMULATOR_SMOKE_PUBLISHER_RECOVERY_BOOK");
    if (bool(recoveryInitialBook) != bool(recoveryBook)) fail("Publisher recovery fixtures were incomplete");
    if (recoveryInitialBook) {
      constexpr const char* RecoveryBookPath = "/books/publisher-font-recovery.epub";
      const std::string mountedRecoveryBook = "fs_" + std::string(RecoveryBookPath);
      const auto installRecoveryBook = [&](const char* source) {
        std::error_code copyError;
        std::filesystem::copy_file(source, mountedRecoveryBook, std::filesystem::copy_options::overwrite_existing,
                                   copyError);
        return !copyError;
      };
      if (!installRecoveryBook(recoveryInitialBook)) fail("Could not install bold-only publisher recovery book");
      SETTINGS.publisherFonts = static_cast<uint8_t>(PublisherFonts::All);
      {
        Epub initialBook(RecoveryBookPath, "/.crosspoint");
        if (!initialBook.load()) fail("Could not open bold-only publisher recovery book");
        bookFontSystem.close();
        bookFontSystem.ensure(initialBook, renderer, true);
        const auto bodyFamily = CssParser::hashFontFamily("Publisher Body");
        auto recoverySpec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
        recoverySpec.publisherFontSignature = bookFontSystem.signature();
        Section initialSection(initialBook, 0, renderer, "-publisher-recovery");
        if (!initialSection.createSectionFile(recoverySpec) || !initialSection.loadSectionFile(recoverySpec))
          fail("Could not build initial bold-only publisher section");
        const uint32_t initiallyLoaded = bookFontSystem.loadedFaces();
        if ((initiallyLoaded & 1U) || !(initiallyLoaded & 2U) || !bookFontSystem.resolve(bodyFamily, 18))
          fail("Initial publisher recovery did not use the available bold face");
        bookFontSystem.close();
      }

      if (!installRecoveryBook(recoveryBook)) fail("Could not install repaired publisher recovery book");
      {
        Epub repairedBook(RecoveryBookPath, "/.crosspoint");
        if (!repairedBook.load()) fail("Could not open repaired publisher recovery book");
        bookFontSystem.close();
        bookFontSystem.ensure(repairedBook, renderer, true);
        const auto bodyFamily = CssParser::hashFontFamily("Publisher Body");
        auto recoverySpec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
        recoverySpec.publisherFontSignature = bookFontSystem.signature();
        Section repairedSection(repairedBook, 0, renderer, "-publisher-recovery");
        if (repairedSection.loadSectionFile(recoverySpec))
          fail("Changed regular face unexpectedly reused the bold-only section signature");
        if (!repairedSection.createSectionFile(recoverySpec) || !repairedSection.loadSectionFile(recoverySpec))
          fail("Could not rebuild the section after regular publisher face recovery");
        const uint32_t repairedLoaded = bookFontSystem.loadedFaces();
        if (!(repairedLoaded & 1U) || !(repairedLoaded & 2U) || !bookFontSystem.resolve(bodyFamily, 18))
          fail("Rebuilt publisher section did not admit both recovered body styles");

        bookFontSystem.close();
        bookFontSystem.ensure(repairedBook, renderer, true);
        const size_t fontsBeforeReplay = renderer.getFontMap().size();
        Section warmSection(repairedBook, 0, renderer, "-publisher-recovery");
        if (!warmSection.loadSectionFile(recoverySpec))
          fail("Repaired publisher section signature was not reusable on the next open");
        if (renderer.getFontMap().size() != fontsBeforeReplay)
          fail("Repaired publisher cache replay eagerly registered point sizes");
        LOG_INF("SMOKE", "Publisher recovery rebuilt once from bold-only to regular; next cache replay passed");
        bookFontSystem.close();
      }
      SETTINGS.publisherFonts = static_cast<uint8_t>(PublisherFonts::Accents);
    }
    cleanupPublisherFontCache();
    const auto globalRows = buildReaderSettingsParentList(getSettingsList());
    if (std::any_of(globalRows.begin(), globalRows.end(),
                    [](const auto& row) { return row.valuePtr == &CrossPointSettings::publisherFonts; }))
      fail("Publisher fonts remained in the global Reader parent menu");
    const auto fontRows = buildReaderFontSettingsList(getSettingsList());
    const auto publisherRow = std::find_if(fontRows.begin(), fontRows.end(), [](const auto& row) {
      return row.valuePtr == &CrossPointSettings::publisherFonts;
    });
    if (publisherRow == fontRows.end()) fail("Global Publisher fonts setting is missing from Font Options");
    const int publisherIndex = static_cast<int>(std::distance(fontRows.begin(), publisherRow)) + 1;
    const std::string savedFamily = SETTINGS.sdFontFamilyName;
    lock.unlock();  // Opening Font Options takes its own render lock.
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise}) {
      for (const bool useTtf : {false, true}) {
        const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY");
        if (useTtf && !family) continue;
        std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", useTtf ? family : "");
        renderer.setOrientation(orientation);
        SETTINGS.publisherFonts = 1;
        SettingsActivity globalSettings(renderer, mappedInputManager);
        globalSettings.onEnter();
        const auto release = [&](MappedInputManager::Button button) {
          mappedInputManager.simulatorInjectRelease(button);
          globalSettings.loop();
          mappedInputManager.simulatorClearInputFrame();
        };
        release(MappedInputManager::Button::Confirm);  // Display tab to Reader tab.
        release(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        release(MappedInputManager::Button::Confirm);  // Reader > Font Options.
        RenderLock globalLock;
        globalSettings.render(std::move(globalLock));
        const int expectedIndex = publisherIndex + (useTtf ? 1 : 0);
        for (int i = 1; i < expectedIndex; ++i)
          release(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        if (globalSettings.simulatorCategoryIndex() != 1 || globalSettings.simulatorSelectedIndex() != expectedIndex)
          fail("Global Publisher fonts row was not reachable in Font Options");
        globalSettings.render(std::move(globalLock));
        char globalCapture[72];
        std::snprintf(globalCapture, sizeof(globalCapture), "publisher-global-ttf-%u-orientation-%u", unsigned(useTtf),
                      unsigned(orientation));
        captureStatusBarScreen(globalCapture);
        release(MappedInputManager::Button::Confirm);
        if (!globalSettings.simulatorOptionPopupActive()) fail("Global Publisher fonts picker did not open");
        globalSettings.render(std::move(globalLock));
        std::snprintf(globalCapture, sizeof(globalCapture), "publisher-global-options-ttf-%u-orientation-%u",
                      unsigned(useTtf), unsigned(orientation));
        captureStatusBarScreen(globalCapture);
        release(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        mappedInputManager.simulatorInjectPress(MappedInputManager::Button::Confirm);
        globalSettings.loop();
        mappedInputManager.simulatorClearInputFrame();
        release(MappedInputManager::Button::Confirm);
        if (SETTINGS.publisherFonts != 2) fail("Global Publisher fonts picker did not apply All Text");
        globalSettings.onExit();
      }
      std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", savedFamily.c_str());
      RenderLock menuLock;
      renderer.setOrientation(orientation);
      for (uint8_t mode = 0; mode < 3; ++mode) {
        SETTINGS.publisherFonts = mode;
        ReaderDrawerState state;
        state.tab = ReaderDrawerTab::Font;
        const auto catalog = makeReaderDrawerCatalog({});
        const auto& rows = catalog[static_cast<size_t>(state.tab)];
        state.selectedIndex = 1;
        state.rootTopIndex[static_cast<size_t>(state.tab)] = 0;
        if (rows.items[state.selectedIndex] != ReaderDrawerCatalogItem::PublisherFonts)
          fail("Publisher menu row missing");
        EpubReaderDrawerActivity editor(renderer, mappedInputManager, {}, nullptr, 0.0f, 0, 0, false, false, false,
                                        false, false, false, false, false, true, true, 0, 0, 5, false, nullptr, nullptr,
                                        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 0, false,
                                        nullptr, nullptr, state);
        editor.onEnter();
        renderer.clearScreen();
        editor.render(std::move(menuLock));
        char capture[64];
        std::snprintf(capture, sizeof(capture), "publisher-menu-%u-orientation-%u", unsigned(mode),
                      unsigned(orientation));
        captureStatusBarScreen(capture);
        mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Confirm);
        editor.loop();
        mappedInputManager.simulatorClearInputFrame();
        editor.render(std::move(menuLock));
        if (editor.simulatorState().pane != ReaderDrawerPane::EnumOptions ||
            editor.simulatorState().selectedIndex != mode)
          fail("Publisher menu did not open the current choice");
        std::snprintf(capture, sizeof(capture), "publisher-options-%u-orientation-%u", unsigned(mode),
                      unsigned(orientation));
        captureStatusBarScreen(capture);
        editor.onExit();
      }
    }
    bookFontSystem.close();
    if (renderer.resolveBookFont(readerFont, CssParser::hashFontFamily("Publisher Body")) != readerFont)
      fail("Publisher fonts survived close");
    SETTINGS.publisherFonts = savedMode;
    renderer.setOrientation(GfxRenderer::Portrait);
    LOG_INF("SMOKE", "Publisher fonts: modes, orientations, cache identity and cleanup passed");
  }
#endif

  void verifyBitmapBook(const int fontId, const char* label) {
    if (!std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_SIZE_BOOK")) return;
    const char* initial = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_SIZE_INITIAL");
    if (!initial) initial = "R";
    RenderLock lock;
    Epub book(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), "/.crosspoint");
    if (!book.load()) fail("Cannot load supplied font-size book");
    unsigned dropCaps = 0, pages = 0;
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise}) {
      renderer.setOrientation(orientation);
      auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
      spec.fontId = fontId;
      spec.embeddedStyle = true;
      spec.paragraphAlignment = CrossPointSettings::BOOK_STYLE;
      for (int spine = 0; spine < book.getSpineItemsCount(); ++spine) {
        Section section(book, spine, renderer, "-font-size-smoke");
        if (!section.loadSectionFile(spec) && (!section.createSectionFile(spec) || !section.loadSectionFile(spec)))
          fail("Supplied book section failed: %d", spine);
        for (uint16_t index = 0; index < section.pageCount; ++index) {
          section.currentPage = index;
          auto page = section.loadPageFromSectionFile();
          if (!page) fail("Supplied book page cache failed: %d/%u", spine, unsigned(index));
          for (const auto& element : page->elements) {
            if (element->getTag() == TAG_PageDropCap) {
              const auto& cap = static_cast<const PageDropCap&>(*element);
              if (std::strcmp(cap.getText(), initial)) fail("Opening drop cap lost its letter");
              ++dropCaps;
            }
          }
          renderer.setRenderMode(GfxRenderer::BW);
          renderer.clearScreen();
          if (auto* cache = renderer.getFontCacheManager()) {
            FontCacheManager::PrewarmScope scope(*cache, FontCacheManager::PreparationPolicy::Normal);
            page->renderText(renderer, fontId, 20, 20);
            if (!scope.endScanAndPrewarm()) fail("Supplied book page prewarm failed");
            page->renderText(renderer, fontId, 20, 20);
          } else {
            page->renderText(renderer, fontId, 20, 20);
          }
          char name[96];
          std::snprintf(name, sizeof(name), "publisher-%s-o%u-s%d-p%u", label, unsigned(orientation), spine,
                        unsigned(index));
          captureStatusBarScreen(name);
          ++pages;
        }
      }
    }
    if (dropCaps != 2) fail("Supplied book opening drop cap missing after layout/cache");
    LOG_INF("SMOKE", "Supplied book %s: %u pages rendered, opening drop cap preserved in both orientations", label,
            pages);
  }

  void verifyCpfontHeadingSizes(const char* family) {
    RenderLock lock;
    const std::string cssPath = "/cpfont-headings.css";
    if (!Storage.writeFile(cssPath.c_str(), "h1 { font-size: 1.33em; } h2 { font-size: 1.17em; }"))
      fail("Cannot write heading stylesheet");
    CssParser css("/.crosspoint");
    FsFile file;
    if (!Storage.openFileForRead("SMOKE", cssPath, file) || !css.loadFromStream(file))
      fail("Cannot parse heading stylesheet");
    file.close();
    if (!css.saveToCache()) fail("Cannot cache heading stylesheet");
    css.clear();
    sdFontSystem.setContentSizeScales(css.contentFontSizeScales());
    SETTINGS.readerFontPointSize = 10;
    sdFontSystem.ensureLoaded(renderer);
    const int body = SETTINGS.getReaderFontId();
    if (renderer.getFontPointSize(body) != 10 || renderer.getFontPointSize(renderer.getFontIdForSize(body, 13)) != 13 ||
        renderer.getFontPointSize(renderer.getFontIdForSize(body, 12)) != 12)
      fail("Publisher heading sizes did not match the stylesheet");
#if !CROSSINK_SCALABLE_FONTS
    // The fixture has larger sizes available on SD. The heading IDs must
    // resolve for measurement and drawing without registering those files.
    if (renderer.getSdCardFonts().size() != 1 || !renderer.isSdCardFont(renderer.getFontIdForSize(body, 13)))
      fail("Publisher heading did not reuse the loaded SD font");
#endif
    const std::string htmlPath = "/cpfont-headings.xhtml";
    if (!Storage.writeFile(htmlPath.c_str(),
                           "<html><body><h1>Chapter Length</h1>"
                           "<h2>Among Oddly Engineered Audio</h2><p>Body text at ten points.</p></body></html>"))
      fail("Cannot write heading excerpt");
    Epub book("/cpfont-headings.epub", "/.crosspoint");
    if (!css.loadFromCache()) fail("Cannot load heading CSS");
    unsigned headings = 0;
    ChapterHtmlSlimParser parser(
        book, htmlPath, renderer, body, 1.0f, false, false, 1, 400, 700, false, false, false, 0,
        [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
          for (const auto& element : page->elements) {
            if (element->getTag() != TAG_PageLine) continue;
            const auto& block = *static_cast<const PageLine&>(*element).getBlock();
            if (!block.wordCount()) continue;
            const char* word = block.wordText(0);
            const unsigned size = !std::strcmp(word, "Chapter") ? 13 : !std::strcmp(word, "Among") ? 12 : 10;
            if (block.getBlockStyle().fontSize != size) fail("Heading layout used the wrong size");
            if (size != 10) ++headings;
          }
          renderer.setRenderMode(GfxRenderer::BW);
          renderer.clearScreen();
          page->renderText(renderer, body, 20, 20);
          captureStatusBarScreen("cpfont-publisher-headings");
        },
        true, "", "", 0, {}, nullptr, &css);
    if (!parser.parseAndBuildPages() || headings != 2) fail("Publisher heading excerpt did not render");
    css.clear();
    sdFontSystem.releaseLoadedFont(renderer);
    sdFontSystem.ensureLoaded(renderer);
    if (SETTINGS.getReaderFontId() != body) fail("Heading-size identity changed on reload");
    const auto dictionary = sdFontSystem.activateDictionaryFont(renderer, family, 8);
    if (!dictionary.usingDictionaryFont || sdFontSystem.restoreReaderFont(renderer) != body)
      fail("Dictionary return lost the publisher heading sizes");
    SETTINGS.readerFontPointSize = 12;
    sdFontSystem.ensureLoaded(renderer);
    const int resized = SETTINGS.getReaderFontId();
    if (renderer.getFontPointSize(renderer.getFontIdForSize(resized, 16)) != 16 ||
        renderer.getFontPointSize(renderer.getFontIdForSize(resized, 14)) != 14)
      fail("Heading targets did not follow the new body size");
    sdFontSystem.setContentSizeScales({512, 192});
    sdFontSystem.ensureLoaded(renderer);
    LOG_INF("SMOKE", "Publisher cpfont headings: sizes, layout, reload, dictionary and resize passed");
  }

  void verifyFontCacheIdentity() {
    RenderLock lock;
    const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY");
    Epub book(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), "/.crosspoint");
    if (!family || !book.load() || book.getSpineItemsCount() == 0) fail("Font identity fixtures unavailable");
    std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", family);
    SETTINGS.readerFontPointSize = 17;
    sdFontSystem.setContentSizeScales({512, 192});
    sdFontSystem.ensureLoaded(renderer);
    const int original = SETTINGS.getReaderFontId();
    if (!renderer.isSdCardFont(original) || renderer.getFontPointSize(original) != 17 ||
        renderer.getFontPointSize(renderer.getFontIdForSize(original, 14)) != 14 ||
        renderer.getFontPointSize(renderer.getFontIdForSize(original, 21)) != 21)
      fail("Font identity requires installed bitmap sizes 14, 17 and 21");
    auto spec = SETTINGS.readerRenderSpec(renderer.getScreenWidth() - 40, renderer.getScreenHeight() - 40);
    spec.fontId = original;
    Section section(book, std::min(4, book.getSpineItemsCount() - 1), renderer, "-font-identity-smoke");
    if (!section.createSectionFile(spec) || !section.loadSectionFile(spec)) fail("Cannot create font identity cache");
    renderer.ensureSdCardFontReady(original, "Cache identity probe", 0x01);
    for (unsigned pass = 0; pass < 4; ++pass) {
      // At 17pt both policies choose 14/21pt, in opposite admission order.
      sdFontSystem.releaseRegistry();
      sdFontSystem.setContentSizeScales(pass % 2 ? std::array<uint16_t, 2>{512, 192}
                                                 : std::array<uint16_t, 2>{192, 363});
      sdFontSystem.ensureLoaded(renderer);
      const int current = SETTINGS.getReaderFontId();
      if (current != original || !renderer.getSdCardFonts().at(current)->hasAdvanceTable())
        fail("Equivalent size hints reloaded the active font or changed its identity");
      spec.fontId = current;
      if (!section.loadSectionFile(spec)) fail("Equivalent size hints rejected cached pages");
    }
    // A genuinely different font-size set must still invalidate the layout.
    sdFontSystem.setContentSizeScales({256, 256});
    sdFontSystem.ensureLoaded(renderer);
    spec.fontId = SETTINGS.getReaderFontId();
    if (spec.fontId == original || section.loadSectionFile(spec)) fail("Changed size set reused stale layout");
    sdFontSystem.setContentSizeScales({192, 363});
    sdFontSystem.ensureLoaded(renderer);
    spec.fontId = SETTINGS.getReaderFontId();
    if (spec.fontId != original) fail("Restored font set lost its cache identity");
    // Section removes an incompatible file when rejecting the changed set.
    if (!section.createSectionFile(spec) || !section.loadSectionFile(spec)) fail("Cannot rebuild restored font cache");
    renderer.ensureSdCardFontReady(original, "Cache identity probe", 0x01);
    sdFontSystem.markRegistryDirty();
    sdFontSystem.ensureLoaded(renderer);
    if (SETTINGS.getReaderFontId() != original || renderer.getSdCardFonts().at(original)->hasAdvanceTable())
      fail("Font file invalidation did not force reload");
    LOG_INF("SMOKE", "Font identity: equivalent requests reuse fonts/pages; changed sets and files reload");
  }

#if !CROSSINK_SCALABLE_FONTS
  void verifyEnlargedRuledHeading(const int bodyFont, const char* captureName) {
    RenderLock lock;
    const std::string path = "/ruled-font-size.xhtml";
    if (!Storage.writeFile(path.c_str(),
                           "<html><body><p>Heading control</p>"
                           "<h2 style=\"font-size:1.45em; margin:0\">Heading</h2>"
                           "<p>Next paragraph</p></body></html>"))
      fail("Cannot write ruled heading fixture");
    Epub book("/ruled-font-size.epub", "/.crosspoint");
    CssParser css("/.crosspoint/ruled-font-size");
    unsigned rows = 0;
    const int width = renderer.getScreenWidth() - 40;
    const int height = renderer.getScreenHeight() - 40;
    ChapterHtmlSlimParser parser(
        book, path, renderer, bodyFont, 1.0f, false, false, 1, width, height, false, false, false, 0,
        [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
          constexpr const char* pagePath = "/ruled-font-page";
          FsFile file;
          if (!Storage.openFileForWrite("SMOKE", pagePath, file) || !page->serialize(file))
            fail("Cannot save ruled heading page");
          file.close();
          if (!Storage.openFileForRead("SMOKE", pagePath, file)) fail("Cannot read ruled heading page");
          auto restored = Page::deserialize(file);
          file.close();
          if (!restored) fail("Cannot restore ruled heading page");

          renderer.setRenderMode(GfxRenderer::BW);
          renderer.clearScreen();
          restored->renderText(renderer, bodyFont, 20, 20);
          int previousBottom = 0;
          int bodyInkHeight = 0;
          for (const auto& element : restored->elements) {
            if (element->getTag() != TAG_PageLine) continue;
            const auto& line = static_cast<const PageLine&>(*element);
            const auto& block = *line.getBlock();
            const auto& style = block.getBlockStyle();
            const int rowTop = line.yPos - style.ruledTextOffset;
            const int rowBottom = rowTop + style.lineHeight;
            const int font = block.resolvedFontId(renderer, bodyFont);
            const unsigned expected = rows == 1 ? 23 : 16;
            if (renderer.getFontPointSize(font) != expected || rowTop < previousBottom || rowBottom > height)
              fail("%s row %u (%s): %u pt, expected %u pt, row [%d, %d), previous bottom %d, viewport %d", captureName,
                   rows, block.wordText(0), unsigned(renderer.getFontPointSize(font)), expected, rowTop, rowBottom,
                   previousBottom, height);
            const int x = line.xPos + block.wordXpos(0) + 20;
            const int y = rowTop + 20;
            const int wordWidth = renderer.getTextAdvanceX(font, block.wordText(0), block.wordStyle(0));
            int top = y, bottom = y + style.lineHeight;
            while (top < bottom && !renderer.hasBlackPixels(x, top, wordWidth, 1)) ++top;
            while (bottom > top && !renderer.hasBlackPixels(x, bottom - 1, wordWidth, 1)) --bottom;
            if (rows == 0) bodyInkHeight = bottom - top;
            if (rows == 1 && (bodyInkHeight <= 0 || bottom - top <= bodyInkHeight))
              fail("Ruled heading glyphs did not get taller");
            previousBottom = rowBottom;
            ++rows;
          }
          ReaderRuling{1, 20, width, height + 20, 100}.drawPage(renderer, *restored, bodyFont, 20);
          captureStatusBarScreen(captureName);
          Storage.remove(pagePath);
        },
        true, "", "", 0, {}, nullptr, &css);
    parser.setRuled(true);
    if (!parser.parseAndBuildPages() || rows != 3) fail("Ruled heading did not render all three rows");
    Storage.remove(path.c_str());
    LOG_INF("SMOKE", "Ruled heading: 16pt body, 23pt heading, cache and visible glyph height passed");
  }
#endif

  void verifyBitmapFontSizes() {
    const auto orientation = renderer.getOrientation();
#if CROSSINK_SCALABLE_FONTS
    verifyBlockFontSizes(sdFontSystem.ensureBuiltInReaderFont(renderer), "s3-scalable");
#else
    for (const int base : {BITTER_12_FONT_ID, LEXENDDECA_12_FONT_ID}) {
      if (renderer.getFontPointSize(base) != 12) fail("Bitmap body size missing");
      for (const auto pair : {std::pair<uint8_t, uint8_t>{8, 10}, {11, 10}, {13, 14}, {15, 16}, {44, 44}}) {
        const int chosen = renderer.getFontIdForSize(base, pair.first);
        if (renderer.getFontPointSize(chosen) != pair.second) fail("Bitmap size snapping failed");
      }
      renderer.setOrientation(GfxRenderer::Portrait);
      verifyEnlargedRuledHeading(renderer.getFontIdForSize(base, 16),
                                 base == BITTER_12_FONT_ID ? "c3-bitter-ruled-heading" : "c3-lexend-ruled-heading");
      verifyBlockFontSizes(base, base == BITTER_12_FONT_ID ? "c3-bitter" : "c3-lexend");
      renderer.setOrientation(GfxRenderer::LandscapeClockwise);
      verifyBlockFontSizes(base, base == BITTER_12_FONT_ID ? "c3-bitter-landscape" : "c3-lexend-landscape");
      verifyBitmapBook(base, base == BITTER_12_FONT_ID ? "bitter12" : "lexend12");
      verifyBitmapBook(renderer.getFontIdForSize(base, 16), base == BITTER_12_FONT_ID ? "bitter16" : "lexend16");
      renderer.setOrientation(orientation);
    }
#endif
    if (renderer.getFontPointSize(UI_12_FONT_ID) != 0 || renderer.getFontIdForSize(UI_12_FONT_ID, 24) != UI_12_FONT_ID)
      fail("Reader sizing changed UI fonts");
    if (const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY")) {
      std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", family);
      SETTINGS.readerFontPointSize = 12;
      sdFontSystem.ensureLoaded(renderer);
      const int original = SETTINGS.getReaderFontId();
      if (!renderer.isSdCardFont(original)) fail("Bitmap SD family not loaded");
      renderer.setOrientation(GfxRenderer::Portrait);
      verifyBlockFontSizes(original, "bitmap-sd");
      renderer.setOrientation(GfxRenderer::LandscapeClockwise);
      verifyBlockFontSizes(original, "bitmap-sd-landscape");
      renderer.setOrientation(orientation);
      sdFontSystem.releaseLoadedFont(renderer);
      sdFontSystem.ensureLoaded(renderer);
      if (SETTINGS.getReaderFontId() != original) fail("Bitmap SD size identity changed on reload");
      verifyBlockFontSizes(original, "bitmap-sd-reloaded");
      if (renderer.getFontPointSize(renderer.getFontIdForSize(original, 8)) >= 12)
        fail("Bitmap SD shrinking unavailable");
      const auto dictionary = sdFontSystem.activateDictionaryFont(renderer, family, 8);
      if (!dictionary.usingDictionaryFont || dictionary.fontId == original) fail("Bitmap dictionary font did not swap");
      if (sdFontSystem.restoreReaderFont(renderer) != original) fail("Bitmap dictionary return lost content sizes");
      verifyBlockFontSizes(original, "bitmap-sd-dictionary-return");
      verifyBitmapBook(original, "sd12");
      if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CPFONT_HEADINGS")) verifyCpfontHeadingSizes(family);
    }
    renderer.setOrientation(orientation);
    LOG_INF("SMOKE", "Bitmap size snapping, page cache and selection passed");
  }

  void tickFileBrowserSyncReturn() {
#if CROSSINK_APP_CAP_TOUCH
    const char* contextMenu = std::getenv("CROSSINK_SIMULATOR_SMOKE_CONTEXT_MENU_SYNC_RETURN");
    const bool fromLibrary = contextMenu && std::string_view(contextMenu) == "library";
    const bool fromHome = contextMenu && std::string_view(contextMenu) == "home";
    const bool fromHomeDrawer = contextMenu && std::string_view(contextMenu) == "home-drawer";
    const bool fromReaderDrawer = contextMenu && std::string_view(contextMenu) == "reader-drawer";
    const bool fromFrontlightDrawer = fromHomeDrawer || fromReaderDrawer;
    const char* phase = std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE");
    if (!phase) {
      const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
      if (!bookPath || !Storage.exists(bookPath)) fail("Browser sync book fixture missing");
      for (int row = 0; row < 24; ++row) {
        const std::string path = "/books/a-sync-fixture-" + std::to_string(row) + ".txt";
        if (!Storage.writeFile(path.c_str(), "Fixture")) fail("Cannot create browser row fixture");
      }
      APP_STATE.openEpubPath = bookPath;
      if (!APP_STATE.saveToFile()) fail("Cannot save browser sync book path");
      KOREADER_STORE.setCredentials("smoke", "smoke");
      if (!KOREADER_STORE.saveToFile()) fail("Cannot save browser sync credentials");
      if (fromLibrary) {
        RECENT_BOOKS.addOrUpdateBook(bookPath, "Sync EPUB", "", "");
        for (int row = 0; row < 12; ++row) {
          const std::string path = "/books/a-sync-fixture-" + std::to_string(row) + ".txt";
          RECENT_BOOKS.addOrUpdateBook(path, "Sync fixture", "", "");
        }
        if (!RECENT_BOOKS.saveToFile()) fail("Cannot save Library sync fixture");
        activityManager.goToLibrary();
      } else if (fromHome || fromFrontlightDrawer) {
        RECENT_BOOKS.addOrUpdateBook(bookPath, "Sync EPUB", "", "", RecentBook::CoverState::Missing);
        if (fromFrontlightDrawer)
          activityManager.goToReader(bookPath, true);
        else
          activityManager.goHome();
      } else if (!contextMenu) {
        // The Frontlight shortcut syncs the last opened book, so it needs the
        // same saved EPUB metadata that a previously opened book would have.
        activityManager.goToReader(bookPath, true);
      } else {
        activityManager.goToFileBrowser(bookPath);
      }
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE",
             fromHomeDrawer || !contextMenu ? "warm-drawer-book" : "launch", 1);
      settleFrames = 4;
      return;
    }
    if (std::string_view(phase) == "warm-drawer-book") {
      if (!activityManager.isCurrentActivityNamed("EpubReader") ||
          activityManager.requestUpdateAndWait() != RequestUpdateResult::Rendered)
        fail("Could not prepare the previously opened EPUB for Frontlight sync");
      if (fromHomeDrawer)
        activityManager.goHome();
      else
        activityManager.goToFileBrowser(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"));
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "launch", 1);
      settleFrames = 4;
      return;
    }
    if (std::string_view(phase) == "launch" && fromHome) {
      if (!activityManager.isCurrentActivityNamed("Home")) fail("Expected Home before menu sync");
      activityManager.requestUpdateAndWait();
      const auto [x, y] = homeCoverTouchPoint(0);
      mappedInputManager.simulatorInjectTouchDown(x, y);
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
      delay(525);
      activityManager.loop();
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "drawer", 1);
      inputScript = {render("Home cover menu opened", 4), assertActivity("FileBrowserAction")};
      for (int row = 0; row < 3; ++row) addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      inputScript.push_back(press(MappedInputManager::Button::Confirm));
      scriptIndex = 0;
      return;
    }
    if (std::string_view(phase) == "launch" && fromLibrary) {
      auto* library = dynamic_cast<LibraryActivity*>(activityManager.simulatorCurrentActivity());
      if (!library) fail("Expected Library before menu sync");
      {
        RenderLock lock;
        library->simulatorSetView(4, true, "Sync");
        library->simulatorSelectRow(12);
        // Restore the view even if saved global preferences differ.
        SETTINGS.librarySortMethod = 1;
        SETTINGS.librarySortDescending = false;
        if (!SETTINGS.saveToFile()) fail("Cannot save Library sync settings fixture");
        library->requestUpdate();
      }
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "library-view", 1);
      settleFrames = 4;
      return;
    }
    if (std::string_view(phase) == "library-view") {
      auto* library = dynamic_cast<LibraryActivity*>(activityManager.simulatorCurrentActivity());
      if (!library) fail("Expected settled Library before menu sync");
      {
        RenderLock lock;
        const std::string selection = std::to_string(library->simulatorSelection());
        const std::string scroll = std::to_string(library->simulatorTopIndex());
        setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SELECTION", selection.c_str(), 1);
        setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SCROLL", scroll.c_str(), 1);
        library->simulatorOpenContextMenu();
      }
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "drawer", 1);
      inputScript = {render("Library context menu opened", 4), assertActivity("FileBrowserAction")};
      addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      inputScript.push_back(press(MappedInputManager::Button::Confirm));
      scriptIndex = 0;
      return;
    }
    if (std::string_view(phase) == "launch") {
      if (fromFrontlightDrawer) {
        if (!activityManager.isCurrentActivityNamed(fromReaderDrawer ? "EpubReader" : "Home"))
          fail("Expected the book or Home before opening the Frontlight drawer");
        const int width = renderer.getScreenWidth();
        const int height = renderer.getScreenHeight();
        setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "drawer", 1);
        inputScript = {touchDown(width / 2, 8),
                       touchMove(width / 2, height / 4),
                       touchRelease(width / 2, height / 4),
                       render("Frontlight drawer opened", 4),
                       {ScriptActionType::OpenFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 0, 0},
                       render("Frontlight sync choices opened", 4),
                       press(MappedInputManager::Button::Confirm)};
        scriptIndex = 0;
        return;
      }
      auto* browser = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
      if (!browser || browser->simulatorFolderPath() != "/books" || browser->simulatorSelectedIndex() == 0)
        fail("Expected a selected book inside its folder before sync");
      const std::string selection = std::to_string(browser->simulatorSelectedIndex());
      const std::string scroll = std::to_string(browser->simulatorTopIndex());
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SELECTION", selection.c_str(), 1);
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SCROLL", scroll.c_str(), 1);
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "drawer", 1);
      if (contextMenu) {
        {
          RenderLock lock;
          browser->simulatorOpenContextMenu();
        }
        inputScript = {render("Browser context menu opened", 4), assertActivity("FileBrowserAction")};
        for (int row = 0; row < 3; ++row) addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        inputScript.push_back(press(MappedInputManager::Button::Confirm));
        scriptIndex = 0;
        return;
      }
      const int width = renderer.getScreenWidth();
      const int height = renderer.getScreenHeight();
      inputScript = {touchDown(width / 2, 8),
                     touchMove(width / 2, height / 4),
                     touchRelease(width / 2, height / 4),
                     render("Browser sync drawer opened", 4),
                     {ScriptActionType::OpenFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 0, 0},
                     render("Browser sync choices opened", 4),
                     press(MappedInputManager::Button::Confirm)};
      scriptIndex = 0;
      return;
    }
    if (std::string_view(phase) == "drawer") {
      if (scriptIndex + 1 == inputScript.size())
        setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "network", 1);
      runReaderInputScript();
      return;
    }
    if (std::string_view(phase) == "network") {
      if (!activityManager.isCurrentActivityNamed("WifiSelection")) fail("Expected Wi-Fi selection after reboot");
      const auto expectedOrigin = fromHome      ? PendingOverlayOrigin::Home
                                  : fromLibrary ? PendingOverlayOrigin::Library
                                                : PendingOverlayOrigin::FileBrowser;
      if (!fromFrontlightDrawer &&
          (APP_STATE.pendingOverlayResume.origin != expectedOrigin ||
           (fromHome && !APP_STATE.pendingOverlayResume.returnsToHomeAfterBookSync()) ||
           (!fromHome && !fromLibrary && APP_STATE.pendingOverlayResume.fileBrowserPath != "/books") ||
           (fromLibrary && APP_STATE.pendingOverlayResume.libraryQuery != "Sync")))
        fail("Book list return route was lost across network reboot");
      setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "returned", 1);
      inputScript = {press(MappedInputManager::Button::Back), release(MappedInputManager::Button::Back)};
      scriptIndex = 0;
      return;
    }
    // The Back input exits Wi-Fi selection and sync, then performs the cleanup
    // reboot. Until that happens, keep feeding the real activity input loop.
    if (!inputScript.empty()) {
      if (scriptIndex < inputScript.size()) {
        runReaderInputScript();
        return;
      }
      if (std::string_view(phase) != "frontlight-closed-book") return;
    }
    if (fromFrontlightDrawer) {
      if (std::string_view(phase) == "returned") {
        if (!activityManager.isCurrentActivityNamed("EpubReader") ||
            activityManager.getCurrentBookPath() != std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"))
          fail("Frontlight sync did not resume directly in the book");
        setenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_PHASE", "frontlight-closed-book", 1);
        inputScript = {press(MappedInputManager::Button::Back), release(MappedInputManager::Button::Back),
                       render("Closed the book after Frontlight sync", 4)};
        scriptIndex = 0;
        return;
      }
      if (!activityManager.isCurrentActivityNamed("Home") || APP_STATE.pendingOverlayResume.valid())
        fail("Frontlight drawer reopened after closing the synced book");
      LOG_INF("SMOKE", "Simulator smoke test passed: Frontlight Book Sync keeps the drawer closed");
      std::_Exit(0);
    }
    if (fromHome) {
      if (!activityManager.isCurrentActivityNamed("Home") ||
          activityManager.getCurrentBookPath() != std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"))
        fail("Sync did not return to the Home book");
      if (APP_STATE.pendingOverlayResume.origin != PendingOverlayOrigin::None)
        fail("Home sync return route was not cleared");
      LOG_INF("SMOKE", "Simulator smoke test passed: Home cover menu sync returns through both reboots");
      std::_Exit(0);
    }
    if (fromLibrary) {
      auto* library = dynamic_cast<LibraryActivity*>(activityManager.simulatorCurrentActivity());
      if (!library || library->simulatorQuery() != "Sync" || library->simulatorSort() != 4 ||
          !library->simulatorDescending())
        fail("Sync did not restore the Library view");
      if (library->simulatorSelection() !=
              std::atoi(std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SELECTION")) ||
          library->simulatorTopIndex() != std::atoi(std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SCROLL"))) {
        LOG_ERR("SMOKE", "Library actual selection=%d scroll=%d expected=%s/%s rows=%d", library->simulatorSelection(),
                library->simulatorTopIndex(), std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SELECTION"),
                std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SCROLL"), library->simulatorRowCount());
        fail("Library selection or scroll changed after sync");
      }
      if (APP_STATE.pendingOverlayResume.valid()) fail("Library sync return route was not consumed");
      LOG_INF("SMOKE", "Simulator smoke test passed: Library menu sync returns through both reboots");
      std::_Exit(0);
    }
    auto* browser = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
    if (!browser || browser->simulatorFolderPath() != "/books") fail("Sync did not return to the original folder");
    if (browser->simulatorSelectedIndex() !=
            static_cast<size_t>(std::atoi(std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SELECTION"))) ||
        browser->simulatorTopIndex() != std::atoi(std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_SCROLL")))
      fail("Browser selection or scroll changed after sync");
    if (APP_STATE.pendingOverlayResume.valid()) fail("Browser sync return route was not consumed");
    LOG_INF("SMOKE", "Simulator smoke test passed: browser sync returns through both reboots");
    std::_Exit(0);
#else
    fail("Browser sync return smoke requires a touch device");
#endif
  }

  void tickFilenameFont() {
#if CROSSINK_SCALABLE_FONTS
    // A translated label containing the probe must have loaded the font during
    // rendering. For Latin-only labels, trigger the lazy load explicitly.
    const auto canLoadFallback = [](const char* label) {
      if (!std::strstr(label, "一")) renderer.getTextWidth(UI_10_FONT_ID, "一");
      return renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00);
    };
    const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FILENAME_FONT");
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    switch (filenameFontPhase++) {
      case 0: {
        RenderLock lock;
        SETTINGS.filenameFallbackFont[0] = '\0';
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_SMALL;
        SETTINGS.uiTheme = CrossPointSettings::LYRA;
        UITheme::getInstance().reload();
        filenameFontSystem.invalidate();
        if (!filenameFontSystem.ensureLoaded(renderer)) fail("None filename font failed");
        std::strncpy(SETTINGS.filenameFallbackFont, family, sizeof(SETTINGS.filenameFallbackFont) - 1);
        filenameFontSystem.invalidate();
        filenameFontSystem.refreshIfLoaded(renderer);
        renderer.getTextWidth(UI_10_FONT_ID, "English title");
        if (filenameFontSystem.fingerprint()) fail("Built-in Latin text loaded the SD fallback");
        renderer.getTextWidth(UI_10_FONT_ID, "\xE4\xB8\x80");
        if (!filenameFontSystem.fingerprint() || !renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00))
          fail("Measuring a missing character did not load the SD fallback");
        SETTINGS.filenameFallbackFont[0] = '\0';
        filenameFontSystem.invalidate();
        if (!filenameFontSystem.ensureLoaded(renderer)) fail("Cannot restore no fallback before picker test");
        const auto device = buildSystemDeviceSettingsList(getSettingsList());
        if (std::none_of(device.begin(), device.end(), [](const SettingInfo& setting) {
              return setting.action == SettingAction::FilenameFallbackFont;
            }))
          fail("Filename setting missing from Device settings");
        std::vector<FilenameFontSystem::Family> names;
        if (!filenameFontSystem.discover(names) || std::none_of(names.begin(), names.end(), [&](const auto& entry) {
              return entry.name == family && entry.error == FontLoadError::None;
            }))
          fail("Filename fixture family missing");
        for (const auto& entry : names) {
          if (entry.name == "Bitmap Only") fail("Bitmap filename font offered");
          if ((entry.name == "Variable Only" || entry.name == "Corrupt Only") && entry.error == FontLoadError::None)
            fail("Unsupported filename font lacks a failure reason");
        }
        activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
        queueStep("Filename Settings entry", SmokeStep::Start, 4);
        break;
      }
      case 1: {
        const auto device = buildSystemDeviceSettingsList(getSettingsList());
        const auto fontSetting = std::find_if(device.begin(), device.end(), [](const SettingInfo& setting) {
          return setting.action == SettingAction::FilenameFallbackFont;
        });
        for (int i = 0; i < 3; ++i) addTap(MappedInputManager::Button::Confirm);
        addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Filename Device settings", 4));
        inputScript.push_back(assertSettingsNavigation(3, 1));
        for (int i = 0; i < std::distance(device.begin(), fontSetting); ++i)
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        inputScript.push_back(render("Filename fallback setting", 4));
        break;
      }
      case 2: {
        RenderLock lock;
        captureStatusBarScreen("filename-device-setting");
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Filename font picker", 4));
        break;
      }
      case 3: {
        RenderLock lock;
        const auto* settings = dynamic_cast<SettingsActivity*>(activityManager.simulatorCurrentActivity());
        if (!settings || !settings->simulatorOptionPopupActive()) fail("Filename picker did not open");
        const auto& names = settings->simulatorFilenameFontNames();
        const char* failedFamily = std::getenv("CROSSINK_SIMULATOR_SMOKE_FILENAME_FONT_ERROR");
        if (!failedFamily) failedFamily = "Corrupt Only";
        const auto unavailable =
            std::find_if(names.begin(), names.end(), [&](const auto& entry) { return entry.name == failedFamily; });
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FILENAME_FONT_ERROR") && unavailable == names.end())
          fail("Expected failing family is missing from picker");
        if (unavailable != names.end() && filenameFontErrorPhase < 3) {
          if (unavailable->error == FontLoadError::None) fail("Unavailable picker family lacks a failure reason");
          switch (filenameFontErrorPhase++) {
            case 0:
              for (int i = 0; i < std::distance(names.begin(), unavailable); ++i)
                addTap(MappedInputManager::Button::Down);
              inputScript.push_back(render("Unavailable UI font highlighted", 4));
              break;
            case 1:
              captureStatusBarScreen("filename-font-unavailable");
              addTap(MappedInputManager::Button::Confirm);
              inputScript.push_back(render("Unavailable UI font selected", 4));
              break;
            case 2:
              if (SETTINGS.filenameFallbackFont[0] || renderer.filenameFontId(UI_10_FONT_ID) != UI_10_FONT_ID)
                fail("Failed font selection changed the previous None choice");
              captureStatusBarScreen("filename-font-load-error");
              addTap(MappedInputManager::Button::Confirm);  // Dismiss the error.
              addTap(MappedInputManager::Button::Confirm);  // Reopen the picker.
              inputScript.push_back(render("UI font picker retry", 4));
              break;
          }
          --filenameFontPhase;
          break;
        }
        const auto found =
            std::find_if(names.begin(), names.end(), [&](const auto& entry) { return entry.name == family; });
        if (found == names.end()) fail("Filename picker lacks selected family");
        captureStatusBarScreen("filename-font-picker");
        for (int i = 0; i < std::distance(names.begin(), found); ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Filename font applied", 5));
        break;
      }
      case 4: {
        RenderLock lock;
        if (std::strcmp(SETTINGS.filenameFallbackFont, family) != 0) fail("Filename selection was not applied");
        const auto& fonts = renderer.getFontMap();
        for (int id : {SMALL_FONT_ID, UI_10_FONT_ID, UI_12_FONT_ID}) {
          const int compositeId = renderer.filenameFontId(id);
          if (compositeId == id) fail("Filename composite missing");
          const auto& primary = fonts.at(id);
          const auto& composite = fonts.at(compositeId);
          for (auto style : {EpdFontFamily::REGULAR, EpdFontFamily::BOLD}) {
            EpdGlyph decoded;
            const auto latin = primary.getGlyphData(decoded, 'A', style);
            const auto compositeLatin = composite.getGlyphData(decoded, 'A', style);
            if (!latin.glyph || latin.fontData != primary.getData(style) || latin.fontData != compositeLatin.fontData ||
                latin.index != compositeLatin.index)
              fail("Filename font replaced built-in Latin");
            const auto cjk = composite.getGlyphData(decoded, 0x4e00, style);
            if (!composite.hasCodepoint(0x4e00) || !cjk.glyph || cjk.fontData == primary.getData(style))
              fail("Missing CJK fallback glyph");
            const bool covered = primary.hasCodepoint(0x4e00, style);
            const auto sharedCjk = primary.getGlyphData(decoded, 0x4e00, style);
            const int sharedWidth = renderer.getTextWidth(id, "Menu 一 Հայերեն", style);
            const int aliasWidth = renderer.getTextWidth(compositeId, "Menu 一 Հայերեն", style);
            // Scalable glyph descriptors rotate through scratch slots; compare
            // their owning font and measured text, not transient addresses.
            if (!covered || !sharedCjk.glyph || sharedCjk.fontData != cjk.fontData || sharedWidth != aliasWidth) {
              LOG_ERR("SMOKE", "UI font %d style %d: covered=%d width=%d/%d", id, int(style), covered, sharedWidth,
                      aliasWidth);
              fail("Shared UI font does not measure/draw the fallback");
            }
          }
        }
        JsonDocument saved;
        SETTINGS.toJson(saved);
        saved["filenameFallbackFont"] = std::string(family);  // own bytes before mutating the settings buffer
        SETTINGS.filenameFallbackFont[0] = '\0';
        SETTINGS.fromJson(saved.as<JsonVariantConst>());
        if (std::strcmp(SETTINGS.filenameFallbackFont, family) != 0) fail("Filename JSON round trip failed");
        captureStatusBarScreen("filename-device-selected");
        Storage.mkdir("/books/日本語");
        if (!Storage.writeFile("/books/日本語/Latin 一丁.txt", "Filename font smoke"))
          fail("Cannot create mixed title");
        activityManager.replaceActivity(
            std::make_unique<FileBrowserActivity>(renderer, mappedInputManager, "/books/日本語"));
        queueStep("Filename mixed browser small", SmokeStep::Start, 8);
        break;
      }
      case 5: {
        RenderLock lock;
        captureStatusBarScreen("filename-browser-small");
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
        UITheme::getInstance().reload();
        activityManager.replaceActivity(
            std::make_unique<FileBrowserActivity>(renderer, mappedInputManager, "/books/日本語"));
        queueStep("Filename mixed browser large", SmokeStep::Start, 8);
        break;
      }
      case 6: {
        RenderLock lock;
        captureStatusBarScreen("filename-browser-large");
        RECENT_BOOKS.addOrUpdateBook("/books/日本語/Latin 一丁.txt", "Latin 一丁 日本語", "Author 日本語", "");
        SETTINGS.uiTheme = CrossPointSettings::LYRA;
        UITheme::getInstance().reload();
        activityManager.replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInputManager));
        queueStep("Filename mixed Home", SmokeStep::Start, 20);
        break;
      }
      case 7: {
        RenderLock lock;
        captureStatusBarScreen("filename-home");
        auto* home = dynamic_cast<HomeActivity*>(activityManager.simulatorCurrentActivity());
        if (!home) fail("Filename Home missing");
        home->onFrontlightPanelOpened();
        SETTINGS.filenameFallbackFont[0] = '\0';
        filenameFontSystem.ensureLoaded(renderer);
        home->onFrontlightPanelClosed();
        queueStep("Filename Home refreshed after None", SmokeStep::Start, 20);
        break;
      }
      case 8: {
        RenderLock lock;
        captureStatusBarScreen("filename-home-none");
        auto* home = dynamic_cast<HomeActivity*>(activityManager.simulatorCurrentActivity());
        if (!home || renderer.filenameFontId(UI_10_FONT_ID) != UI_10_FONT_ID) fail("Filename None Home mismatch");
        home->onFrontlightPanelOpened();
        std::strncpy(SETTINGS.filenameFallbackFont, family, sizeof(SETTINGS.filenameFallbackFont) - 1);
        if (!filenameFontSystem.ensureLoaded(renderer)) fail("Filename Home reenable failed");
        home->onFrontlightPanelClosed();
        queueStep("Filename Home refreshed after selection", SmokeStep::Start, 20);
        break;
      }
      case 9: {
        RenderLock lock;
        captureStatusBarScreen("filename-home-reenabled");
        SETTINGS.librarySortMethod = 4;  // Recently Read includes TXT fixtures
        SETTINGS.libraryUseMetadata = 1;
        SETTINGS.libraryShowTxt = 1;
        SETTINGS.libraryHideFinishedBooks = 0;
        activityManager.replaceActivity(std::make_unique<LibraryActivity>(renderer, mappedInputManager));
        queueStep("Filename mixed Library", SmokeStep::Start, 12);
        break;
      }
      case 10: {
        RenderLock lock;
        captureStatusBarScreen("filename-library");
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<StatsUploadActivity>(renderer, mappedInputManager), [](const ActivityResult&) {});
        queueStep("UI font remains available to network child", SmokeStep::Start, 5);
        break;
      }
      case 11: {
        RenderLock lock;
        if (!renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00))
          fail("Network child lost translated UI fallback");
        captureStatusBarScreen("ui-translated-network");
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Filename Library restored after network child", 6));
        inputScript.push_back(assertActivity("Library"));
        break;
      }
      case 12: {
        RenderLock lock;
        if (renderer.filenameFontId(UI_10_FONT_ID) == UI_10_FONT_ID) fail("Network child return lost filename font");
        captureStatusBarScreen("filename-library-after-network");
        sdFontSystem.releaseForNetwork(renderer);
        if (!renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00))
          fail("Network release removed shared UI glyphs");
        filenameFontSystem.suspend(renderer);
        filenameFontSystem.suspend(renderer);
        filenameFontSystem.resume();
        if (filenameFontSystem.ensureLoaded(renderer) || renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00))
          fail("Nested storage suspension reloaded UI font");
        filenameFontSystem.resume();
        if (!filenameFontSystem.ensureLoaded(renderer)) fail("UI font failed after storage release");
        const auto identity = filenameFontSystem.fingerprint();
        sdFontSystem.releaseLoadedFont(renderer);
        if (renderer.filenameFontId(UI_10_FONT_ID) == UI_10_FONT_ID || filenameFontSystem.fingerprint() != identity)
          fail("Reader font release changed filename fallback");
        // Simulate direct entry after a cold resume/network release: reader
        // metadata screens must load their own fallback, without visiting Home.
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_SMALL;
        UITheme::getInstance().reload();
        filenameFontSystem.release(renderer);
        auto epub = std::make_shared<Epub>(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), "/.crosspoint");
        if (!epub->load()) fail("Metadata EPUB could not load");
        activityManager.replaceActivity(std::make_unique<EpubReaderChapterSelectionActivity>(
            renderer, mappedInputManager, epub, epub->getPath(), 0));
        queueStep("Metadata chapters after cold entry", SmokeStep::Start, 8);
        break;
      }
      case 13: {
        RenderLock lock;
        if (!canLoadFallback(tr(STR_SELECT_CHAPTER))) fail("Chapter entry did not load fallback");
        captureStatusBarScreen("metadata-chapters-small");
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
        UITheme::getInstance().reload();
        auto epub = std::make_shared<Epub>(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), "/.crosspoint");
        if (!epub->load()) fail("Large metadata EPUB could not load");
        activityManager.replaceActivity(std::make_unique<EpubReaderChapterSelectionActivity>(
            renderer, mappedInputManager, epub, epub->getPath(), 0));
        queueStep("Metadata chapters large", SmokeStep::Start, 6);
        break;
      }
      case 14: {
        RenderLock lock;
        captureStatusBarScreen("metadata-chapters-large");
        if (!BOOKMARKS.loadForBook("/books/metadata.epub", "Metadata", "Author", "epub"))
          fail("Metadata bookmark store failed");
        BOOKMARKS.clearAll();
        BOOKMARKS.addBookmark(0, 0.5f, 1, "Chapter 一 Հայերեն", UINT16_MAX, "Latin title 一 Հայերեն");
        activityManager.replaceActivity(std::make_unique<EpubReaderBookmarkListActivity>(renderer, mappedInputManager));
        queueStep("Metadata bookmarks", SmokeStep::Start, 6);
        break;
      }
      case 15: {
        RenderLock lock;
        captureStatusBarScreen("metadata-bookmarks");
        if (!CLIPPINGS.loadForBook("/books/metadata.epub", "Latin 一 Հայերեն", "Author", "epub"))
          fail("Metadata clipping store failed");
        if (CLIPPINGS.addClipping(0, 0, 0, 1, 0, 4, 5, "Chapter 一 Հայերեն", 0,
                                  "Latin excerpt 一 Հայերեն with more words for wrapping.", 0,
                                  0) != ClippingStore::AddResult::Added)
          fail("Metadata clipping fixture failed");
        activityManager.replaceActivity(std::make_unique<EpubReaderClippingListActivity>(renderer, mappedInputManager));
        queueStep("Metadata clippings", SmokeStep::Start, 6);
        break;
      }
      case 16: {
        RenderLock lock;
        captureStatusBarScreen("metadata-clippings");
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Metadata clipping detail", 6));
        break;
      }
      case 17: {
        RenderLock lock;
        captureStatusBarScreen("metadata-clipping-detail");
        activityManager.replaceActivity(
            std::make_unique<XtcReaderMenuActivity>(renderer, mappedInputManager, "Latin book title 一 Հայերեն", true,
                                                    false, true, true, 0, ReaderTimeLeftLabels{}));
        queueStep("Metadata book menu", SmokeStep::Start, 6);
        break;
      }
      case 18: {
        RenderLock lock;
        captureStatusBarScreen("metadata-book-menu");
        SETTINGS.filenameFallbackFont[0] = '\0';
        filenameFontSystem.ensureLoaded(renderer);
        activityManager.simulatorCurrentActivity()->requestUpdate();
        queueStep("Metadata book menu without fallback", SmokeStep::Start, 6);
        break;
      }
      case 19: {
        RenderLock lock;
        captureStatusBarScreen("metadata-book-menu-none");
        std::strcpy(SETTINGS.filenameFallbackFont, "Missing Family");
        if (filenameFontSystem.ensureLoaded(renderer) || renderer.filenameFontId(UI_10_FONT_ID) != UI_10_FONT_ID ||
            std::strcmp(SETTINGS.filenameFallbackFont, "Missing Family") != 0)
          fail("Missing family did not recover safely");
        std::strncpy(SETTINGS.filenameFallbackFont, family, sizeof(SETTINGS.filenameFallbackFont) - 1);
        if (!filenameFontSystem.ensureLoaded(renderer)) fail("Filename reload failed");
        SETTINGS.filenameFallbackFont[0] = '\0';
        if (!filenameFontSystem.ensureLoaded(renderer) || renderer.filenameFontId(UI_10_FONT_ID) != UI_10_FONT_ID)
          fail("None did not remove filename fallback");
        if (renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00))
          fail("None left shared UI fallback registered");
        std::strncpy(SETTINGS.filenameFallbackFont, family, sizeof(SETTINGS.filenameFallbackFont) - 1);
        filenameFontSystem.invalidate();
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_SMALL;
        UITheme::getInstance().reload();
        activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
        queueStep("Translated Settings cold entry", SmokeStep::Start, 6);
        break;
      }
      case 20: {
        RenderLock lock;
        if (!canLoadFallback(tr(STR_SETTINGS_TITLE))) fail("Cold Settings entry did not load UI font");
        captureStatusBarScreen("ui-translated-settings-small");
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
        UITheme::getInstance().reload();
        activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
        queueStep("Translated Settings large", SmokeStep::Start, 6);
        break;
      }
      case 21: {
        RenderLock lock;
        captureStatusBarScreen("ui-translated-settings-large");
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<UsbDriveActivity>(renderer, mappedInputManager), [](const ActivityResult&) {});
        queueStep("USB Drive suspends UI font", SmokeStep::Start, 6);
        break;
      }
      case 22: {
        RenderLock lock;
        if (renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00) || filenameFontSystem.ensureLoaded(renderer))
          fail("USB Drive reopened UI font while storage is handed off");
        activityManager.popActivity();
        queueStep("Translated Settings restored after USB", SmokeStep::Start, 6);
        break;
      }
      case 23: {
        RenderLock lock;
        if (!canLoadFallback(tr(STR_SETTINGS_TITLE))) fail("Settings return did not restore UI fallback");
        captureStatusBarScreen("ui-translated-settings-after-usb");
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<CrossPointWebServerActivity>(renderer, mappedInputManager), [](const ActivityResult&) {});
        queueStep("File Transfer child keeps UI font suspended", SmokeStep::Start, 6);
        break;
      }
      case 24: {
        RenderLock lock;
        if (renderer.getFontMap().at(UI_10_FONT_ID).hasCodepoint(0x4e00) || filenameFontSystem.ensureLoaded(renderer))
          fail("File Transfer child reloaded the selected UI font");
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Home restored after File Transfer cancellation", 8));
        break;
      }
      case 25: {
        RenderLock lock;
        if (!activityManager.simulatorCurrentActivity()->isHomeActivity() || !canLoadFallback(tr(STR_LIBRARY)))
          fail("File Transfer exit did not restore UI fallback");
        SETTINGS.filenameFallbackFont[0] = '\0';
        filenameFontSystem.ensureLoaded(renderer);
        for (int id : {SMALL_FONT_ID, UI_10_FONT_ID, UI_12_FONT_ID}) {
          if (renderer.getFontMap().at(id).hasCodepoint(0x4e00)) fail("None retained borrowed UI glyphs");
        }
        LOG_INF("SMOKE",
                "Simulator smoke test passed: filename picker, mixed Latin/CJK, both UI sizes, Library, Home refresh, "
                "chapter lists, bookmarks, clippings, reader-menu titles, cold entry, persistence, storage "
                "suspension, network labels, shared UI fonts, Settings return and reader independence");
        std::_Exit(0);
      }
    }
#else
    fail("Filename font smoke requires S3 scalable fonts");
#endif
  }

  void tickHyphenation() {
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    const char* savedStage = std::getenv("CROSSINK_HYPHENATION_SMOKE_STAGE");
    const int stage = savedStage ? std::atoi(savedStage) : 0;
    auto* manager = dynamic_cast<HyphenationManagerActivity*>(activityManager.simulatorCurrentActivity());
    if (stage == 2) {
      switch (hyphenationPhase++) {
        case 0: {
          const char* ui = std::getenv("CROSSINK_HYPHENATION_SMOKE_UI");
          if (ui && std::strcmp(I18N.getCode(), ui)) fail("Pack removal changed the UI language");
          if (Hyphenator::patternIdentity("de-DE") || !Hyphenator::patternIdentity("en") ||
              !HyphenationPackStore::hasSource("de"))
            fail("Pack removal changed the wrong resources");
          SETTINGS.hyphenationEnabled = true;
          activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
          inputScript.push_back(render("Missing pack reader", 8));
          break;
        }
        case 1:
        case 4:
          if (!activityManager.isCurrentActivityNamed("Confirmation")) {
            --hyphenationPhase;
            break;  // Wait for the first laid-out page and its missing-pack prompt.
          }
          {
            RenderLock lock;
            captureStatusBarScreen("hyphenation-missing");
          }
          if (hyphenationPhase == 2) {
            addTap(MappedInputManager::Button::Back);
            inputScript.push_back(render("Read without missing pack", 12));
          } else {
            addTap(MappedInputManager::Button::Down);
            addTap(MappedInputManager::Button::Confirm);
            inputScript.push_back(render("Open manager from reader", 8));
          }
          break;
        case 2:
          if (!activityManager.isCurrentActivityNamed("EpubReader")) fail("Missing pack cancel did not resume reading");
          activityManager.goHome();
          inputScript.push_back(render("Home before new reader session", 4));
          break;
        case 3:
          activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
          inputScript.push_back(render("New reader session", 8));
          break;
        case 5:
          if (!manager) fail("Missing pack prompt did not open its manager");
          if (!manager->allowPowerAsConfirmInReaderMode()) fail("Reader manager disabled Power-as-Confirm");
          addTap(MappedInputManager::Button::Back);
          inputScript.push_back(render("Reader after manager cancel", 12));
          break;
        default:
          if (!activityManager.isCurrentActivityNamed("EpubReader")) fail("Manager cancel did not resume reading");
          LOG_INF("SMOKE",
                  "Simulator smoke test passed: hyphenation install/remove reboots, UI language preservation, "
                  "missing-pack prompt and reader return");
          std::_Exit(0);
      }
      return;
    }
    switch (hyphenationPhase++) {
      case 0: {
        const char* ui = std::getenv("CROSSINK_HYPHENATION_SMOKE_UI");
        if (ui && std::strcmp(I18N.getCode(), ui)) fail("Hyphenation update changed the UI language");
        if (HyphenationPackStore::isInstalled("de") != (stage == 1)) fail("Hyphenation boot selection mismatch");
        if (!HyphenationPackStore::hasSource("de")) fail("Hyphenation source was removed");
        if (!Hyphenator::patternIdentity("en")) fail("Built-in English unavailable");
        if (stage == 0 && HyphenationPackStore::install("fr") != hyphenation_pack::Result::Invalid)
          fail("A renamed pack bypassed language identity validation");
        if (stage == 1) {
          Hyphenator::setPreferredLanguage("GER");
          if (Hyphenator::breakOffsets("Satellitensystems", false).empty()) fail("Installed German patterns unused");
        }
        const auto settings = buildReaderPageLayoutSettingsList(getSettingsList());
        auto row = std::find_if(settings.begin(), settings.end(),
                                [](const auto& setting) { return setting.nameId == StrId::STR_HYPHENATION; });
        if (row == settings.end() || ++row == settings.end() || row->action != SettingAction::ManageHyphenation)
          fail("Hyphenation manager is not next to its setting");
        activityManager.replaceActivity(
            std::make_unique<HyphenationManagerActivity>(renderer, mappedInputManager, "de"));
        inputScript.push_back(render("Hyphenation language list", 5));
        break;
      }
      case 1: {
        if (!manager || manager->simulatorOptionDisabled(0)) fail("Built-in English is crossed out");
        const char* expected = stage ? tr(STR_INSTALLED) : tr(STR_HYPHENATION_INSTALL_ACTION);
        if (!std::strstr(manager->simulatorLabel(2), expected) ||
            std::strstr(manager->simulatorLabel(2), tr(STR_ASSET_USE)))
          fail("Hyphenation row status does not match pack state");
        const auto communityIndex = getLanguageEntries().size;
        const auto* communityLabel = manager->simulatorLabel(communityIndex);
        if (std::strncmp(communityLabel, "zz:", 3) ||
            !std::strstr(communityLabel, tr(STR_HYPHENATION_INSTALL_ACTION)) ||
            *manager->simulatorLabel(communityIndex + 1))
          fail("Hyphenation list did not filter community packs by header identity");
        {
          RenderLock lock;
          captureStatusBarScreen(stage ? "hyphenation-installed" : "hyphenation-sd");
        }
        // A pack with an SD source installs directly, with no actions menu.
        if (!stage) setenv("CROSSINK_HYPHENATION_SMOKE_STAGE", "1", 1);
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render(stage ? "Hyphenation actions" : "Install hyphenation from SD", stage ? 4 : 10));
        break;
      }
      case 2:
        if (!stage) fail("Hyphenation install from SD did not restart");
        if (!manager || std::strcmp(manager->simulatorOptionLabel(0), tr(STR_UPDATE)) ||
            std::strcmp(manager->simulatorOptionLabel(1), tr(STR_DELETE)) ||
            std::strcmp(manager->simulatorOptionLabel(2), tr(STR_CANCEL)))
          fail("Installed pack does not offer Update, Delete and Cancel");
        {
          RenderLock lock;
          captureStatusBarScreen("hyphenation-remove");
        }
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Cancel hyphenation actions", 4));
        break;
      case 3:
        if (!HyphenationPackStore::isInstalled("de")) fail("Cancel changed installed hyphenation");
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Reopen hyphenation actions", 4));
        break;
      case 4:
        setenv("CROSSINK_HYPHENATION_SMOKE_STAGE", "2", 1);
        addTap(MappedInputManager::Button::Up);  // Cancel -> Delete
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Delete hyphenation pack", 10));
        break;
      default:
        fail("Hyphenation operation did not restart");
    }
  }

  void tickCalibration() {
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_THEME_CALIBRATION")) {
      if (!ScreenCalibrationSmokeTest::dashboardChapterOnEntry()) fail("Dashboard chapter-on-entry regression");
      RenderLock lock;
      if (!ScreenCalibrationSmokeTest::themeArtwork(
              [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
        fail("Theme calibration artwork escaped the safe area");
      if (!ScreenCalibrationSmokeTest::themeCoverGeneration(
              [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
        fail("Theme thumbnail generation did not match its displayed size");
      if (!ScreenCalibrationSmokeTest::legacyXtcThumbnails()) fail("Theme reused an old XTC thumbnail size");
      LOG_INF("SMOKE", "Simulator smoke test passed: Minimal/Dashboard calibrated home and sleep artwork");
      std::_Exit(0);
    }
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    const auto renderCapture = [&](const char* name) {
      RenderLock lock;
      captureStatusBarScreen(name);
    };
    const auto tapControl = [&](ScreenCalibrationActivity& editor, int value) {
#if CROSSINK_APP_CAP_TOUCH
      freeink::ui::Interaction hit;
      bool found = false;
      for (int y = 48; y < renderer.getScreenHeight() - 48 && !found; y += 4) {
        for (int x = 48; x < renderer.getScreenWidth() - 48; x += 4) {
          if (editor.simulatorHit(x, y, hit) && hit.value == value) {
            found = true;
            break;
          }
        }
      }
      if (!found) fail("Calibration touch target not published: %d", value);
      inputScript.push_back(touchDown(hit.rect.x + hit.rect.width / 2, hit.rect.y + hit.rect.height / 2));
      inputScript.push_back(touchRelease(hit.rect.x + hit.rect.width / 2, hit.rect.y + hit.rect.height / 2));
#else
      (void)editor;
      (void)value;
#endif
    };
    const auto openTimePicker = [&] {
      {
        RenderLock lock;
        SETTINGS.uiTheme = calibrationPickerPass == 0 ? CrossPointSettings::CLASSIC : CrossPointSettings::ROUNDEDRAFF;
        SETTINGS.uiScale = CrossPointSettings::UI_SCALE_SMALL;
        UITheme::getInstance().reload();
        renderer.setOrientation(GfxRenderer::Portrait);
        renderer.setViewableInsets(ScreenInsets{{{32, 32, 32, 32}}});
      }
      calibrationPickerResult = -1;
      activityManager.simulatorCurrentActivity()->startActivityForResult(
          std::make_unique<FrontlightTimePickerActivity>(renderer, mappedInputManager, StrId::STR_FRONTLIGHT_SCHEDULE,
                                                         8 * 60 + 3),
          [this](const ActivityResult& result) {
            if (!result.isCancelled && std::holds_alternative<IntervalResult>(result.data))
              calibrationPickerResult = static_cast<int>(std::get<IntervalResult>(result.data).value);
          });
      queueStep("Calibration time picker entry", SmokeStep::Start, 4);
    };
    const auto tapTimePicker = [&](const int16_t value) {
      auto* picker = dynamic_cast<FrontlightTimePickerActivity*>(activityManager.simulatorCurrentActivity());
      RenderLock lock;
      freeink::ui::Interaction hit;
      if (!picker || !ScreenCalibrationSmokeTest::timePickerHit(*picker, value, hit))
        fail("Calibration time picker key %d or field bounds failed", value);
#if CROSSINK_APP_CAP_TOUCH
      inputScript.push_back(touchDown(hit.rect.x + hit.rect.width / 2, hit.rect.y + hit.rect.height / 2));
      inputScript.push_back(touchRelease(hit.rect.x + hit.rect.width / 2, hit.rect.y + hit.rect.height / 2));
#endif
      inputScript.push_back(render("Calibration time picker touch", 4));
    };
    switch (calibrationPhase++) {
      case 0: {
        {
          RenderLock lock;
          renderer.setOrientation(GfxRenderer::LandscapeClockwise);
        }
        activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
        queueStep("Calibration Settings entry", SmokeStep::Start, 4);
        break;
      }
      case 1: {
        const auto settings = buildGroupedDisplaySettingsList(getSettingsList());
        const auto it = std::find_if(settings.begin(), settings.end(), [](const auto& setting) {
          return setting.action == SettingAction::ScreenCalibration;
        });
        if (it == settings.end()) fail("Calibration missing from Display Settings");
        for (auto i = settings.begin(); i <= it; ++i)
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration opened from Settings", 4));
        inputScript.push_back(assertActivity("ScreenCalibration"));
        break;
      }
      case 2: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor || renderer.getOrientation() != GfxRenderer::Portrait) fail("Calibration portrait entry failed");
        renderCapture("calibration-initial");
        calibrationExpected = renderer.getViewableInsets();
        addTap(MappedInputManager::Button::Confirm);
        for (int i = 0; i < 12; ++i) addTap(MappedInputManager::Button::Up);
        for (int i = 0; i < 20; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        for (int i = 0; i < 5; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        calibrationExpected.edges[0] = 20;
        calibrationExpected.adjust(1, 5);
        inputScript.push_back(render("Calibration button draft", 4));
        break;
      }
      case 3: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor || editor->simulatorDraft() != calibrationExpected ||
            renderer.getViewableInsets() != ScreenInsets{})
          fail("Calibration draft changed live geometry");
        renderCapture("calibration-edited-buttons");
        // Tune both corner rows with buttons, independently of edge calibration.
        for (int i = 0; i < 3; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        for (int i = 0; i < 40; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        for (int i = 0; i < 12; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        calibrationExpected.cornerInsets = {{40, 12}};
        for (int i = 0; i < 2; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration saved back to Settings", 4));
        inputScript.push_back(assertActivity("Settings"));
        break;
      }
      case 4:
        if (renderer.getViewableInsets() != calibrationExpected ||
            HalScreenCalibration::load() != calibrationExpected ||
            renderer.getOrientation() != GfxRenderer::LandscapeClockwise)
          fail("Calibration save or orientation restore failed");
        {
          const auto* settings = dynamic_cast<SettingsActivity*>(activityManager.simulatorCurrentActivity());
          if (!settings) fail("Calibration did not return to Settings");
          const auto safe = settings->simulatorSafeRect();
          const auto expected = calibrationExpected.rotated(static_cast<unsigned>(renderer.getOrientation()));
          if (safe.x != expected.edges[3] || safe.y != expected.edges[0] ||
              safe.width != renderer.getScreenWidth() - expected.edges[1] - expected.edges[3] ||
              safe.height != renderer.getScreenHeight() - expected.edges[0] - expected.edges[2])
            fail("Settings kept its old calibration safe area");
        }
        renderCapture("calibration-save-return");
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration reopened", 4));
        break;
      case 5: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor || editor->simulatorDraft() != calibrationExpected)
          fail("Calibration reopen lost persisted values");
        renderCapture("calibration-custom-corners");
        for (int i = 0; i < 6; ++i) addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration reset draft", 4));
        break;
      }
      case 6: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor || editor->simulatorDraft() != ScreenInsets{} ||
            renderer.getViewableInsets() != calibrationExpected || HalScreenCalibration::load() != calibrationExpected)
          fail("Calibration Reset was not transactional");
        renderCapture("calibration-reset-draft");
        addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Down);
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration cancelled", 4));
        inputScript.push_back(assertActivity("Settings"));
        break;
      }
      case 7:
        if (renderer.getViewableInsets() != calibrationExpected ||
            HalScreenCalibration::load() != calibrationExpected ||
            renderer.getOrientation() != GfxRenderer::LandscapeClockwise)
          fail("Calibration Cancel changed saved geometry");
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration touch entry", 4));
        break;
      case 8: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor) fail("Calibration touch entry failed");
        if (mappedInputManager.hasTouch()) {
          tapControl(*editor, 16);  // Right edge increase.
          calibrationExpected.adjust(1, 1);
          tapControl(*editor, 19);  // Top corner increase.
          tapControl(*editor, 14);  // Bottom corner decrease.
          calibrationExpected.adjustCorner(0, 1);
          calibrationExpected.adjustCorner(1, -1);
        } else {
          addTap(MappedInputManager::Button::Confirm);
          addTap(MappedInputManager::Button::Down);
          addTap(MappedInputManager::Button::Confirm);
          calibrationExpected.adjust(0, 1);
        }
        inputScript.push_back(render("Calibration touch draft", 4));
        break;
      }
      case 9: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor || editor->simulatorDraft() != calibrationExpected) fail("Calibration touch adjustment failed");
        renderCapture("calibration-edited-touch");
        if (mappedInputManager.hasTouch())
          tapControl(*editor, 7);
        else {
          for (int i = 0; i < 7; ++i) addTap(MappedInputManager::Button::Down);
          addTap(MappedInputManager::Button::Confirm);
        }
        inputScript.push_back(render("Calibration touch saved", 4));
        break;
      }
      case 10: {
        if (!activityManager.isCurrentActivityNamed("Settings") ||
            renderer.getViewableInsets() != calibrationExpected || HalScreenCalibration::load() != calibrationExpected)
          fail("Calibration touch save failed");
        {
          RenderLock lock;
          SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
        }
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Calibration current language large UI", 4));
        break;
      }
      case 11: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor) fail("Calibration localized reopen failed");
        renderCapture("calibration-localized-large");
        const char* storage = std::getenv("CROSSINK_CALIBRATION_PATH");
        calibrationStoragePath = storage ? storage : ".screen-calibration.nvs";
        setenv("CROSSINK_CALIBRATION_PATH", "/missing-calibration-directory/settings", 1);
        if (mappedInputManager.hasTouch()) {
          tapControl(*editor, 15);
          inputScript.push_back(render("Calibration unsaved touch edit", 4));
          tapControl(*editor, 7);
        } else {
          addTap(MappedInputManager::Button::Confirm);
          addTap(MappedInputManager::Button::Down);
          addTap(MappedInputManager::Button::Confirm);
          for (int i = 0; i < 7; ++i) addTap(MappedInputManager::Button::Down);
          addTap(MappedInputManager::Button::Confirm);
        }
        inputScript.push_back(render("Calibration save error", 4));
        break;
      }
      case 12: {
        auto* editor = dynamic_cast<ScreenCalibrationActivity*>(activityManager.simulatorCurrentActivity());
        if (!editor || !editor->simulatorSaveFailed() || renderer.getViewableInsets() != calibrationExpected)
          fail("Calibration save error changed live geometry or dismissed the editor");
        renderCapture("calibration-save-failed");
        setenv("CROSSINK_CALIBRATION_PATH", calibrationStoragePath.c_str(), 1);
        if (HalScreenCalibration::load() != calibrationExpected) fail("Failed save changed persisted geometry");
        if (mappedInputManager.hasTouch())
          tapControl(*editor, 8);
        else
          addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Calibration save failure cancelled", 4));
        break;
      }
      case 13: {
        if (!activityManager.isCurrentActivityNamed("Settings"))
          fail("Calibration error cancel did not restore Settings");
        RenderLock lock;
        if (!ScreenCalibrationSmokeTest::safeAreaContract(
                lock, [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Calibration default/custom UI boundary contract failed");
        if (!ScreenCalibrationSmokeTest::geometry(
                lock, [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Calibration maximum headers, status, touch targets, or list bounds failed");
        if (!ScreenCalibrationSmokeTest::calibrationEditor(
                lock, [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Calibration responsive controls or draft preview failed");
        if (!ScreenCalibrationSmokeTest::coverGridCorners(
                [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Cover Grid corner clearance narrowed book rows or missed bottom tabs");
        if (!ScreenCalibrationSmokeTest::cornerClearance(
                [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Corner clearance changed status bar vertical position");
        if (!ScreenCalibrationSmokeTest::statusBarOrigin(lock))
          fail("Calibration status bar origin differs between screens");
        if (!ScreenCalibrationSmokeTest::lyraButtonHints(
                [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Lyra wide button hints did not fit the translated labels or calibrated layout");
        if (!ScreenCalibrationSmokeTest::keyboardAndHints(
                lock, [this](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
          fail("Calibration hints, keyboard edge keys, or font picker resume failed");
        for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                       GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
          renderer.setOrientation(orientation);
          renderer.clearScreen();
          const auto safe = UITheme::getInstance().getScreenSafeArea(renderer);
          const auto expected = calibrationExpected.rotated(static_cast<unsigned>(orientation));
          if (safe.x != expected.edges[3] || safe.y != expected.edges[0] ||
              safe.width != renderer.getScreenWidth() - expected.edges[1] - expected.edges[3] ||
              safe.height != renderer.getScreenHeight() - expected.edges[0] - expected.edges[2])
            fail("Calibration safe area did not rotate");
          renderer.drawRect(safe.x, safe.y, safe.width, safe.height);
          GUI.drawHeader(renderer, Rect{safe.x, safe.y + 40, safe.width, 100}, tr(STR_SCREEN_CALIBRATION));
          captureStatusBarScreen(("calibration-orientation-" + std::to_string(static_cast<int>(orientation))).c_str());
        }
        renderer.setOrientation(GfxRenderer::Portrait);
        if (!ScreenCalibrationSmokeTest::txt(lock))
          fail("TXT calibration reflow or reading-position preservation failed");
        captureStatusBarScreen("calibration-txt-reflow");
        lock.unlock();
        activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"));
        queueStep("Calibration EPUB entry", SmokeStep::Start, 5);
        break;
      }
      case 14: {
        auto* reader = dynamic_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
        if (!reader || !ScreenCalibrationSmokeTest::epubReady(*reader)) {
          --calibrationPhase;
          queueStep("Calibration EPUB ready", SmokeStep::Start, 4);
          break;
        }
        renderCapture("calibration-epub-before-reflow");
        if (!ScreenCalibrationSmokeTest::reflowEpub(*reader))
          fail("EPUB did not invalidate changed calibration dimensions");
        queueStep("Calibration EPUB reflow", SmokeStep::Start, 5);
        break;
      }
      case 15: {
        auto* reader = dynamic_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
        if (!reader || !ScreenCalibrationSmokeTest::epubReady(*reader)) {
          --calibrationPhase;
          queueStep("Calibration EPUB reflow complete", SmokeStep::Start, 4);
          break;
        }
        RenderLock lock;
        if (!ScreenCalibrationSmokeTest::reflowedEpub(*reader))
          fail("EPUB calibration reflow lost position or viewport");
        captureStatusBarScreen("calibration-epub-after-reflow");
        lock.unlock();
        activityManager.goHome();
        queueStep("Calibration Home resume entry", SmokeStep::Start, 4);
        break;
      }
      case 16: {
        auto* home = dynamic_cast<HomeActivity*>(activityManager.simulatorCurrentActivity());
        if (!home) fail("Calibration Home entry failed");
        calibrationResumedHome = home;
        home->onFrontlightPanelOpened();
        {
          RenderLock lock;
          renderer.setViewableInsets(ScreenInsets{{{32, 32, 32, 32}}});
        }
        home->onFrontlightPanelClosed();
        queueStep("Calibration Home geometry rebuilt", SmokeStep::Start, 4);
        break;
      }
      case 17: {
        if (!activityManager.isCurrentActivityNamed("Home") ||
            activityManager.simulatorCurrentActivity() == calibrationResumedHome)
          fail("Home did not recreate layout after calibration returned from panel");
        renderCapture("calibration-home-resume-max32");
        activityManager.goToFileBrowser("/books");
        queueStep("Calibration browser resume entry", SmokeStep::Start, 4);
        break;
      }
      case 18: {
        auto* browser = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
        if (!browser || browser->simulatorSafeRect().x != 32) fail("Browser initial calibration bounds failed");
        {
          RenderLock lock;
          renderer.setViewableInsets(ScreenInsets{});
        }
        browser->onFrontlightPanelClosed();
        queueStep("Calibration browser defaults restored", SmokeStep::Start, 4);
        break;
      }
      case 19: {
        auto* browser = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
        if (!browser || browser->simulatorSafeRect().x != ScreenInsets{}.edges[3] ||
            browser->simulatorSafeRect().y != ScreenInsets{}.edges[0])
          fail("Browser retained old SDK bounds after calibration reset");
        renderCapture("calibration-browser-resume-reset");
        if (mappedInputManager.hasTouchHardware()) {
          openTimePicker();
          break;
        }
        LOG_INF("SMOKE",
                "Simulator smoke test passed: calibration buttons/touch, persistence/errors, localization, rotations, "
                "headers/list bounds, suspended Home/browser/menu, TXT/EPUB reflow");
        std::_Exit(0);
      }
      case 20:
        renderCapture(calibrationPickerPass == 0 ? "calibration-time-picker-classic-max32"
                                                 : "calibration-time-picker-roundedraff-max32");
        tapTimePicker(1);
        break;
      case 21:
        // The pending first digit enables the adjacent backspace target.
        {
          auto* picker = dynamic_cast<FrontlightTimePickerActivity*>(activityManager.simulatorCurrentActivity());
          RenderLock lock;
          freeink::ui::Interaction hit;
          if (!picker || !ScreenCalibrationSmokeTest::timePickerHit(*picker, -1, hit))
            fail("Calibration time picker backspace bounds failed");
        }
        tapTimePicker(-1);
        break;
      case 22:
        tapTimePicker(0);
        break;
      case 23: {
        const auto* picker = dynamic_cast<FrontlightTimePickerActivity*>(activityManager.simulatorCurrentActivity());
        if (!picker || !ScreenCalibrationSmokeTest::timePickerHourIsTwelve(*picker))
          fail("Calibration time picker 0 did not select 12 AM");
        tapTimePicker(-2);
        break;
      }
      case 24:
        if (!activityManager.isCurrentActivityNamed("FileBrowser") || calibrationPickerResult != 3)
          fail("Calibration time picker OK did not return 12:03 AM");
        if (++calibrationPickerPass < 2) {
          calibrationPhase = 20;
          openTimePicker();
          break;
        }
        LOG_INF("SMOKE", "Simulator smoke test passed: calibration and max32 Classic/RoundedRaff time picker touch");
        std::_Exit(0);
    }
  }

  void tickReceiveFolder() {
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    static constexpr const char* paths[] = {"/", "/receive", "/receive/empty"};
    switch (receiveFolderPhase++) {
      case 0: {
        Storage.mkdir("/receive");
        Storage.mkdir("/receive/empty");
        {
          RenderLock lock;
          SETTINGS.uiTheme = receiveFolderPass < 8 ? CrossPointSettings::CLASSIC : CrossPointSettings::LYRA;
          SETTINGS.uiScale =
              receiveFolderPass % 2 ? CrossPointSettings::UI_SCALE_LARGE : CrossPointSettings::UI_SCALE_SMALL;
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>((receiveFolderPass / 2) % 4));
          renderer.setViewableInsets(ScreenInsets{{{32, 32, 32, 32}}});
          UITheme::getInstance().reload();
        }
        receiveFolderReturned = false;
        receiveFolderResult.clear();
        const char* path = receiveFolderPass == 18   ? "/receive"
                           : receiveFolderPass == 19 ? "/receive/empty"
                           : receiveFolderPass >= 16 ? "/"
                                                     : paths[receiveFolderPass % 3];
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<FileBrowserActivity>(renderer, mappedInputManager, path,
                                                  FileBrowserActivity::Mode::PickDirectory),
            [this](const ActivityResult& result) {
              receiveFolderReturned = true;
              receiveFolderCancelled = result.isCancelled;
              if (const auto* selected = std::get_if<FilePathResult>(&result.data))
                receiveFolderResult = selected->path;
            });
        queueStep("Receive folder picker opened", SmokeStep::Start, 4);
        break;
      }
      case 1: {
        auto* picker = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
        if (!picker) fail("Receive folder picker missing");
        if ((receiveFolderPass == 18 && picker->simulatorFolderPath() == "/receive") ||
            (receiveFolderPass == 19 && picker->simulatorFolderPath() == "/receive/empty")) {
          addTap(receiveFolderPass == 18 ? MappedInputManager::Button::Confirm : MappedInputManager::Button::Back);
          inputScript.push_back(render("Receive folder navigation", 4));
          receiveFolderPhase = 1;
          break;
        }
        {
          RenderLock lock;
          captureStatusBarScreen(("receive-folder-" + std::to_string(receiveFolderPass)).c_str());
        }
        if (receiveFolderPass == 16) {
          addTap(MappedInputManager::Button::Back);
        } else if (receiveFolderPass == 17 || !mappedInputManager.hasTouchHardware()) {
          addTap(MappedInputManager::Button::Right);
        } else {
#if CROSSINK_APP_CAP_TOUCH
          const auto button = picker->simulatorDirectorySelectRect();
          const auto safe = picker->simulatorSafeRect();
          if (button.width <= 0 || button.height < 44 || button.x < safe.x || button.y < safe.y ||
              button.right() > safe.right() || button.bottom() > safe.bottom())
            fail("Receive folder Select button missing or outside safe bounds");
          const int x = button.x + button.width / 2;
          const int y = button.y + button.height / 2;
          inputScript = {touchDown(x, y), touchRelease(x, y)};
#endif
        }
        inputScript.push_back(render("Receive folder picker returned", 4));
        break;
      }
      case 2:
        if (!receiveFolderReturned || receiveFolderCancelled != (receiveFolderPass == 16))
          fail("Receive folder selection/cancellation did not return to caller");
        if (receiveFolderPass != 16 &&
            receiveFolderResult != (receiveFolderPass == 18   ? "/receive/empty"
                                    : receiveFolderPass == 19 ? "/receive"
                                    : receiveFolderPass >= 16 ? "/"
                                                              : paths[receiveFolderPass % 3]))
          fail("Receive folder picker returned wrong directory");
        if (++receiveFolderPass < 20) {
          receiveFolderPhase = 0;
          queueStep("Next receive folder layout", SmokeStep::Start, 2);
        } else {
          LOG_INF("SMOKE",
                  "Simulator smoke test passed: receive folder touch selection, empty/root folders, "
                  "navigation, cancellation and physical selection across themes/scales/rotations");
          std::_Exit(0);
        }
        break;
    }
  }

  // What's New: shown once over Home, Close marks it seen and saves, Settings reopens it without touching that state.
  void tickReleaseNotes() {
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    switch (releaseNotesPhase) {
      case 0: {
        // A fresh state file has revision 0, so Home hands over to What's New on its own.
        if (!activityManager.isCurrentActivityNamed("ReleaseNotes")) {
          if (++releaseNotesWait > 600) fail("What's New was not shown over Home on a fresh state");
          return;
        }
        auto* notes = dynamic_cast<ReleaseNotesActivity*>(activityManager.simulatorCurrentActivity());
        if (!notes) fail("What's New activity type mismatch");
        if (APP_STATE.releaseNotesSeen != 0) fail("What's New was marked seen before it was dismissed");
        if (std::strcmp(I18N.getCode(), "EN")) fail("Release notes smoke expects the English UI");
        if (!I18N.hasTranslation(StrId::STR_WHATS_NEW) || releaseNotesNeedLanguageUpdate() ||
            notes->simulatorUpdateOffered())
          fail("English must not offer a language update");
        if (notes->simulatorPageCount() < 1) fail("What's New has no pages");
        if (notes->simulatorPageCount() > 1) {
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Up));
        }
        inputScript.push_back(render("What's New over Home", 4));
        releaseNotesPhase = 1;
        break;
      }
      case 1:
        captureStatusBarScreen("release-notes-first-run");
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("What's New closed", 6));
        releaseNotesPhase = 2;
        releaseNotesWait = 0;
        break;
      case 2: {
        if (activityManager.isCurrentActivityNamed("ReleaseNotes")) fail("What's New did not close");
        if (APP_STATE.releaseNotesSeen != RELEASE_NOTES_REVISION) fail("Close did not mark What's New seen");
        const String saved = Storage.readFile(CrossPointState::getFilePath());
        JsonDocument doc;
        if (deserializeJson(doc, saved) || doc["releaseNotesSeen"].as<int>() != RELEASE_NOTES_REVISION)
          fail("Close did not save releaseNotesSeen");
        if (++releaseNotesWait < 60) return;  // Stay on Home long enough for a repeat push to show up.
        if (!activityManager.isCurrentActivityNamed("Home")) fail("Expected Home after closing What's New");
        // Reopen from Settings with an unseen revision: it must not touch the stored value.
        APP_STATE.releaseNotesSeen = 0;
        activityManager.goToSettings();
        queueStep("Settings for Release Notes", SmokeStep::Start, 4);
        releaseNotesPhase = 3;
        break;
      }
      case 3: {
        const auto settings = buildSystemSettingsParentList(getSettingsList());
        if (settings.size() < 2 || settings[settings.size() - 2].action != SettingAction::ReleaseNotes ||
            settings.back().action != SettingAction::About)
          fail("Release Notes row is not directly above About");
        for (int i = 0; i < 3; ++i) addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Release Notes System tab", 3));
        for (size_t i = 0; i < settings.size(); ++i)
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        addTap(mappedInputManager.menuButton(MappedInputManager::Button::Up));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Release Notes opened from Settings", 4));
        inputScript.push_back(assertActivity("ReleaseNotes"));
        releaseNotesPhase = 4;
        break;
      }
      case 4:
        if (APP_STATE.releaseNotesSeen != 0) fail("Opening Release Notes from Settings changed the seen revision");
        if (currentReleaseNotes().simulatorActionRect(0).width <= 0)
          fail("Manually opened Release Notes must still offer Install Languages");
        captureStatusBarScreen("release-notes-from-settings");
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Release Notes closed to Settings", 4));
        inputScript.push_back(assertActivity("Settings"));
        releaseNotesPhase = 5;
        break;
      case 5:
        if (APP_STATE.releaseNotesSeen != 0) fail("Leaving Release Notes from Settings changed the seen revision");
        // Saved German that is not installed (upgrade from built-in translations) gets one-click Update,
        // until an update was tried for this revision. English and unknown custom codes never do.
        if (!releaseNotesOfferLanguageUpdate("DE", "EN", 0)) fail("Saved but inactive German should offer Update");
        if (releaseNotesOfferLanguageUpdate("DE", "EN", RELEASE_NOTES_REVISION))
          fail("Update must not be offered again after it was tried");
        if (releaseNotesOfferLanguageUpdate("EN", "EN", 0)) fail("English must not offer Update");
        if (releaseNotesOfferLanguageUpdate("XX-CUSTOM", "EN", 0)) fail("Custom languages must not offer Update");
        activityManager.goHome();
        queueStep("Home before fresh What's New", SmokeStep::Start, 4);
        releaseNotesPhase = 6;
        break;
      case 6:
        if (!activityManager.isCurrentActivityNamed("Home")) fail("Expected Home before fresh What's New");
        saveReleaseNotesState(0, RELEASE_NOTES_REVISION);
        openFirstRunReleaseNotes("Fresh What's New without Install Languages");
        releaseNotesPhase = 7;
        break;
      case 7: {
        const auto& notes = currentReleaseNotes();
        if (notes.simulatorUpdateOffered() || notes.simulatorActionRect(1).width > 0 ||
            (notes.simulatorActionRect(0).width > 0) != mappedInputManager.hasTouch())
          fail("Fresh What's New must show only Later on touch and no on-screen button otherwise");
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Fresh What's New dismissed", 6));
        inputScript.push_back(assertActivity("Home"));
        releaseNotesPhase = 8;
        break;
      }
      case 8:
        if (APP_STATE.releaseNotesSeen != RELEASE_NOTES_REVISION ||
            savedStateValue("releaseNotesSeen") != RELEASE_NOTES_REVISION)
          fail("Dismissing fresh What's New did not save releaseNotesSeen");
        releaseNotesPhase = 9;
        break;
      case 9:
        // Update: a saved German preference that is not active offers the one-click language download.
        if (!activityManager.isCurrentActivityNamed("Home")) fail("Expected Home before What's New Update");
        std::snprintf(SETTINGS.languageCode, sizeof(SETTINGS.languageCode), "%s", "DE");
        saveReleaseNotesState(0, 0);
        capturedNetworkRestart = CapturedNetworkRestart{};
        capturedNetworkRestart.armed = true;
        openFirstRunReleaseNotes("What's New for Update");
        releaseNotesPhase = 10;
        break;
      case 10:
        if (!currentReleaseNotes().simulatorUpdateOffered()) fail("Saved inactive German must offer Update");
        {
          RenderLock lock;
          captureStatusBarScreen("release-notes-update-offered");
        }
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("What's New Update", 4));
        releaseNotesPhase = 11;
        break;
      case 11: {
        const uint32_t payload = AssetDownloadActivity::bootPayload(AssetCatalog::Kind::Translation,
                                                                    static_cast<uint8_t>(I18n::languageFromCode("DE")));
        if (capturedNetworkRestart.count != 1 ||
            capturedNetworkRestart.target != static_cast<uint32_t>(NetworkBootTarget::DOWNLOAD_ASSETS) ||
            capturedNetworkRestart.payload != payload)
          fail("Update did not request one German language download reboot (count=%d target=%u payload=%u)",
               capturedNetworkRestart.count, capturedNetworkRestart.target, capturedNetworkRestart.payload);
        if (APP_STATE.releaseNotesUpdateTried != RELEASE_NOTES_REVISION ||
            savedStateValue("releaseNotesUpdateTried") != RELEASE_NOTES_REVISION)
          fail("Update did not save releaseNotesUpdateTried");
        if (APP_STATE.releaseNotesSeen != 0 || savedStateValue("releaseNotesSeen") != 0)
          fail("Update marked What's New seen before the translated notes were shown");
        // A real device has rebooted by now; leaving must still not mark the notes seen.
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("What's New closed after Update", 4));
        releaseNotesPhase = 12;
        break;
      }
      case 12:
        if (APP_STATE.releaseNotesSeen != 0 || savedStateValue("releaseNotesSeen") != 0)
          fail("Leaving after Update marked What's New seen");
        capturedNetworkRestart.armed = false;
        std::snprintf(SETTINGS.languageCode, sizeof(SETTINGS.languageCode), "%s", "EN");
        if (!SETTINGS.saveToFile()) fail("Cannot restore the English language setting");
#if CROSSINK_APP_CAP_TOUCH
        releaseNotesPhase = 13;
#else
        releaseNotesPhase = 17;
#endif
        activityManager.goHome();
        queueStep("Home after What's New Update", SmokeStep::Start, 4);
        break;
#if CROSSINK_APP_CAP_TOUCH
      case 13:
        // Touch: only a completed tap on Later dismisses; a swipe that starts on the buttons pages.
        if (!activityManager.isCurrentActivityNamed("Home")) fail("Expected Home before What's New touch checks");
        saveReleaseNotesState(0, RELEASE_NOTES_REVISION);
        {
          RenderLock lock;
          const GfxRenderer::Orientation orientations[] = {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                                           GfxRenderer::LandscapeCounterClockwise,
                                                           GfxRenderer::PortraitInverted};
          renderer.setOrientation(orientations[releaseNotesPass % 4]);
        }
        openFirstRunReleaseNotes("What's New for touch");
        releaseNotesPhase = 14;
        break;
      case 14: {
        const auto& notes = currentReleaseNotes();
        char captureName[48];
        std::snprintf(captureName, sizeof(captureName), "release-notes-touch-orientation-%d", releaseNotesPass);
        captureStatusBarScreen(captureName);
        const Rect later = notes.simulatorActionRect(0);
        if (later.width <= 0 || later.height <= 0) fail("What's New has no Later button");
        const int x = later.x + later.width / 2;
        const int y = later.y + later.height / 2;
        // First check a fresh-screen tap in each orientation, then a swipe followed by a tap.
        if (releaseNotesPass < 4) {
          releaseNotesPhase = 15;
          break;
        }
        inputScript = {touchDown(x, y),
                       touchMove(x, y - 120),
                       touchMove(x, y - 240),
                       touchRelease(x, y - 240),
                       render("What's New swipe from Later", 4),
                       assertActivity("ReleaseNotes")};
        releaseNotesPhase = 15;
        break;
      }
      case 15: {
        const auto& notes = currentReleaseNotes();
        const int expectedPage = releaseNotesPass < 4 || notes.simulatorPageCount() < 2 ? 0 : 1;
        if (notes.simulatorPage() != expectedPage)
          fail("Later touch check expected page %d, got %d", expectedPage, notes.simulatorPage());
        if (APP_STATE.releaseNotesSeen != 0) fail("Swipe from Later marked What's New seen");
        const Rect later = notes.simulatorActionRect(0);
        const int x = later.x + later.width / 2;
        const int y = later.y + later.height / 2;
        inputScript = {touchDown(x, y), touchRelease(x, y), render("What's New Later tapped", 6),
                       assertActivity("Home")};
        releaseNotesPhase = 16;
        break;
      }
      case 16:
        if (APP_STATE.releaseNotesSeen != RELEASE_NOTES_REVISION ||
            savedStateValue("releaseNotesSeen") != RELEASE_NOTES_REVISION)
          fail("Later tap did not save releaseNotesSeen");
        if (++releaseNotesPass < 8) {
          releaseNotesPhase = 13;
          break;
        }
        releaseNotesPass = 0;
        {
          RenderLock lock;
          renderer.setOrientation(GfxRenderer::Portrait);
        }
        releaseNotesPhase = 17;
        break;
#endif
      case 17:
        // Landscape: rotating an open What's New rebuilds its pages, and every page stays clear of the hints.
        if (!activityManager.isCurrentActivityNamed("Home")) fail("Expected Home before What's New landscape checks");
        saveReleaseNotesState(0, RELEASE_NOTES_REVISION);
        openFirstRunReleaseNotes("What's New for landscape");
        releaseNotesPhase = 18;
        break;
      case 18: {
        auto& notes = currentReleaseNotes();
        if (renderer.getOrientation() != GfxRenderer::Orientation::Portrait) fail("Landscape check expects portrait");
        releaseNotesPortraitPages = notes.simulatorPageCount();
        releaseNotesPortraitWidth = notes.simulatorLayoutWidth();
        rotateReleaseNotes(notes, releaseNotesPass == 0 ? GfxRenderer::Orientation::LandscapeClockwise
                                                        : GfxRenderer::Orientation::LandscapeCounterClockwise);
        releaseNotesPhase = 19;
        break;
      }
      case 19:
        checkReleaseNotesLandscapePage(true);
        releaseNotesPhase = 20;
        break;
      case 20: {
        auto& notes = currentReleaseNotes();
        if (notes.simulatorPage() + 1 < notes.simulatorPageCount()) {
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
          inputScript.push_back(render("What's New landscape next page", 3));
          releaseNotesPhase = 21;
          break;
        }
        if (++releaseNotesPass < 2) {
          rotateReleaseNotes(notes, GfxRenderer::Orientation::LandscapeCounterClockwise);
          releaseNotesPhase = 19;
          break;
        }
        rotateReleaseNotes(notes, GfxRenderer::Orientation::Portrait);
        releaseNotesPhase = 22;
        break;
      }
      case 21:
        checkReleaseNotesLandscapePage(false);
        releaseNotesPhase = 20;
        break;
      case 22: {
        const auto& notes = currentReleaseNotes();
        if (notes.simulatorLayoutWidth() != releaseNotesPortraitWidth ||
            notes.simulatorPageCount() != releaseNotesPortraitPages)
          fail("Rotating back to portrait did not restore the portrait pages");
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("What's New closed after rotation", 4));
        inputScript.push_back(assertActivity("Home"));
        releaseNotesPhase = 23;
        break;
      }
      case 23:
        LOG_INF(
            "SMOKE",
            "Simulator smoke test passed: release notes shown once over Home, Close saves seen, Settings row "
            "opens notes without changing seen, fresh English omits Install Languages, saved inactive language offers "
            "Update, "
            "manual notes retain Install Languages, Update reboots to the language download without marking seen"
#if CROSSINK_APP_CAP_TOUCH
            ", Later tap dismisses but a swipe from the buttons pages"
#endif
            ", landscape rebuilds pages clear of the button hints");
        std::_Exit(0);
    }
  }

  static void saveReleaseNotesState(const uint16_t seen, const uint16_t updateTried) {
    APP_STATE.releaseNotesSeen = seen;
    APP_STATE.releaseNotesUpdateTried = updateTried;
    if (!APP_STATE.saveToFile()) fail("Cannot save release notes state");
  }

  static int savedStateValue(const char* key) {
    const String saved = Storage.readFile(CrossPointState::getFilePath());
    JsonDocument doc;
    if (deserializeJson(doc, saved)) fail("Cannot parse saved state");
    return doc[key] | -1;
  }

  static ReleaseNotesActivity& currentReleaseNotes() {
    auto* notes = dynamic_cast<ReleaseNotesActivity*>(activityManager.simulatorCurrentActivity());
    if (!notes) fail("Expected What's New to be the current activity");
    return *notes;
  }

  void openFirstRunReleaseNotes(const char* label) {
    activityManager.pushActivity(
        std::make_unique<ReleaseNotesActivity>(renderer, mappedInputManager, ReleaseNotesActivity::Mode::FirstRun));
    inputScript.push_back(render(label, 4));
    inputScript.push_back(assertActivity("ReleaseNotes"));
  }

  void rotateReleaseNotes(ReleaseNotesActivity& notes, const GfxRenderer::Orientation orientation) {
    {
      RenderLock lock;
      renderer.setOrientation(orientation);
      notes.simulatorSetPage(0);
    }
    inputScript.push_back(render("What's New rotated", 4));
  }

  // Pages must be rebuilt for the rotated screen, the text and header stay inside the area the hints leave free,
  // and the hint strip itself looks the same on every page, so no page draws text under it.
  void checkReleaseNotesLandscapePage(const bool firstPage) {
    const auto& notes = currentReleaseNotes();
    {
      RenderLock lock;
      char name[64];
      std::snprintf(name, sizeof(name), "release-notes-landscape-%s-page-%d", releaseNotesPass == 0 ? "cw" : "ccw",
                    notes.simulatorPage() + 1);
      captureStatusBarScreen(name);
    }
    const int width = renderer.getScreenWidth();
    const int height = renderer.getScreenHeight();
    if (width <= height) fail("What's New landscape check is not in landscape");
    if (notes.simulatorLayoutWidth() != width || notes.simulatorLayoutHeight() != height)
      fail("What's New pages were not rebuilt after rotation");
    if (firstPage && notes.simulatorPage() != 0) fail("What's New landscape check did not start on page 1");
    const bool touch = mappedInputManager.hasTouch();
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, !touch, false);
    const Rect body = notes.simulatorBodyRect();
    const Rect header = notes.simulatorHeaderRect();
    for (const Rect& r : {body, header}) {
      if (r.x < safe.x || r.x + r.width > safe.x + safe.width || r.y < safe.y || r.y + r.height > safe.y + safe.height)
        fail("What's New content escaped the hint-safe area (%d,%d %dx%d vs %d,%d %dx%d)", r.x, r.y, r.width, r.height,
             safe.x, safe.y, safe.width, safe.height);
    }
    // FirstRun without a language update only draws Later on touch devices.
    const Rect action = notes.simulatorActionRect(0);
    if (action.width <= 0 || action.x < safe.x || action.x + action.width > safe.x + safe.width ||
        action.y + action.height > safe.y + safe.height)
      fail("What's New action button escaped the hint-safe area in landscape");
    if (body.y + body.height > action.y) fail("What's New text overlaps the action button in landscape");

    std::vector<uint8_t> strip;
    {
      RenderLock lock;
      for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
          const bool inSafe = x >= safe.x && x < safe.x + safe.width && y >= safe.y && y < safe.y + safe.height;
          if (!inSafe) strip.push_back(renderer.isPixelBlack(x, y) ? 1 : 0);
        }
      }
    }
    if (!touch && std::find(strip.begin(), strip.end(), 1) == strip.end())
      fail("What's New landscape drew no button hints");
    if (firstPage) {
      releaseNotesHintStrip = std::move(strip);
    } else if (strip != releaseNotesHintStrip) {
      fail("What's New page %d drew under the side button hints", notes.simulatorPage() + 1);
    }
    LOG_INF("SMOKE", "What's New landscape %s page %d/%d (portrait had %d pages)", releaseNotesPass == 0 ? "cw" : "ccw",
            notes.simulatorPage() + 1, notes.simulatorPageCount(), releaseNotesPortraitPages);
  }

  void tickAbout() {
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    switch (aboutPhase++) {
      case 0: {
        // Repeat the actual Settings entry/return route at both scales and rotations.
        {
          RenderLock lock;
          SETTINGS.uiScale = aboutPass % 2 ? CrossPointSettings::UI_SCALE_LARGE : CrossPointSettings::UI_SCALE_SMALL;
          SETTINGS.uiTheme = aboutPass < 2 ? CrossPointSettings::LYRA : CrossPointSettings::CLASSIC;
          static constexpr GfxRenderer::Orientation orientations[] = {
              GfxRenderer::Orientation::Portrait, GfxRenderer::Orientation::LandscapeClockwise,
              GfxRenderer::Orientation::PortraitInverted, GfxRenderer::Orientation::LandscapeCounterClockwise};
          renderer.setOrientation(orientations[aboutPass / 2]);
          UITheme::getInstance().reload();
        }
        activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
        queueStep("About Settings entry", SmokeStep::Start, 4);
        break;
      }
      case 1: {
        const auto settings = buildSystemSettingsParentList(getSettingsList());
        if (settings.back().action != SettingAction::About) fail("About missing from System");
        for (int i = 0; i < 3; ++i) addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("About System tab", 3));
        for (size_t i = 0; i < settings.size(); ++i)
          addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        inputScript.push_back(assertSettingsNavigation(3, static_cast<int>(settings.size())));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("About opened from Settings", 4));
        inputScript.push_back(assertActivity("About"));
        break;
      }
      case 2: {
        auto* about = dynamic_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (!about || about->simulatorTopIndex() != 0) fail("About initial viewport mismatch");
        if (aboutPass % 2 && !about->simulatorFirstHeading()) {
          RenderLock lock;
          about->simulatorSetFirstHeading(
              "Geräteprofil mit ausführlicher Hardwarebeschreibung und Diagnoseinformationen");
          aboutPhase = 2;
          inputScript.push_back(render("About long localized heading", 3));
          break;
        }
#if CROSSINK_APP_CAP_TOUCH
        const auto action = about->simulatorExportButtonRect();
        const auto header = TouchHeaderBackButton::headerRect(renderer, mappedInputManager);
        if (action.width <= 0 || action.height < 56 || action.x < UITheme::getInstance().getMetrics().listSidePadding ||
            action.y < header.y + header.height ||
            action.x + action.width > renderer.getScreenWidth() - UITheme::getInstance().getMetrics().listSidePadding ||
            action.y + action.height >= renderer.getScreenHeight())
          fail("About full-width export action escaped content bounds");
        {
          RenderLock lock;
          if (!renderer.isPixelBlack(action.x, action.y + action.height / 2) ||
              !renderer.isPixelBlack(action.x + action.width / 2, action.y))
            fail("About export action has no visible outline");
        }
#else
        if (about->simulatorExportButtonRect().width != 0) fail("About export action shown on button device");
#endif
        const auto& snapshot = about->simulatorSnapshot();
        if (!snapshot.simulated || !snapshot.device || snapshot.width != display.getDisplayWidth() ||
            snapshot.height != display.getDisplayHeight() || snapshot.chip || snapshot.sdk || snapshot.internalFree)
          fail("About simulator presented real hardware data");
        if ((snapshot.touch == HalDeviceInfo::Presence::Simulated) != gpio.hasTouch())
          fail("About touch profile mismatch");
        aboutSnapshotUptime = snapshot.uptimeSeconds;
        {
          RenderLock lock;
          captureStatusBarScreen(("about-first-" + std::to_string(aboutPass)).c_str());
        }
        const int nextPage =
            std::min(about->simulatorVisibleRows(), about->simulatorRowCount() - about->simulatorVisibleRows());
        // Even a slow release must page once, with no auto-repeat before release.
        for (const auto button : {MappedInputManager::Button::Down, MappedInputManager::Button::Up}) {
          const bool down = button == MappedInputManager::Button::Down;
          inputScript.push_back(press(button));
          inputScript.push_back({ScriptActionType::WaitForNavigationHold, button, nullptr, 0, 0, 0});
          inputScript.push_back({ScriptActionType::AssertAboutTopIndex, button, nullptr, 0, down ? 0 : nextPage, 0});
          inputScript.push_back(release(button));
          inputScript.push_back(render("About single page after held-button release", 3));
          inputScript.push_back({ScriptActionType::AssertAboutTopIndex, button, nullptr, 0, down ? nextPage : 0, 0});
        }
        addTap(MappedInputManager::Button::Down);
        inputScript.push_back(render("About next page", 3));
        break;
      }
      case 3: {
        const auto* about = dynamic_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (!about ||
            about->simulatorTopIndex() !=
                std::min(about->simulatorVisibleRows(), about->simulatorRowCount() - about->simulatorVisibleRows()))
          fail("About Down skipped or repeated a page");
        // Repeated paging must reach the last diagnostic and clamp at the end.
        for (int i = 0; i < 30; ++i) addTap(MappedInputManager::Button::Right);
        inputScript.push_back(render("About last page", 3));
        inputScript.push_back(assertActivity("About"));
        break;
      }
      case 4: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (about->simulatorTopIndex() + about->simulatorVisibleRows() != about->simulatorRowCount() ||
            about->simulatorSnapshot().uptimeSeconds != aboutSnapshotUptime)
          fail("About last page or stable snapshot mismatch");
        {
          RenderLock lock;
          captureStatusBarScreen(("about-last-" + std::to_string(aboutPass)).c_str());
        }
#if CROSSINK_APP_CAP_TOUCH
        const int x = renderer.getScreenWidth() / 2;
        const int y = renderer.getScreenHeight() / 2;
        inputScript = {touchDown(x, y), touchMove(x, y + 120), touchRelease(x, y + 120),
                       render("About swipe previous", 3)};
#else
        addTap(MappedInputManager::Button::Up);
        inputScript.push_back(render("About previous page", 3));
#endif
        break;
      }
      case 5: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (about->simulatorTopIndex() != std::max(0, about->simulatorRowCount() - about->simulatorVisibleRows() * 2))
          fail("About Up skipped or repeated a page");
#if CROSSINK_APP_CAP_TOUCH
        // The edge of the full-width outline belongs to the action too.
        const auto hit = about->simulatorExportButtonRect();
        // Wait for the activity's own repaint; a forced render masks broken feedback.
        inputScript = {touchDown(hit.x + 1, hit.y + hit.height / 2), render(nullptr, 6)};
#else
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("About export scope via physical Confirm", 3));
#endif
        break;
      }
      case 6: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
#if CROSSINK_APP_CAP_TOUCH
        if (!about->simulatorExportPressed() || about->simulatorScopePopupActive())
          fail("About export press feedback or release timing mismatch");
        {
          RenderLock lock;
          const auto hit = about->simulatorExportButtonRect();
          if (!renderer.isPixelBlack(hit.x + 3, hit.y + 3)) fail("About export press did not invert the action");
          captureStatusBarScreen(("about-pressed-" + std::to_string(aboutPass)).c_str());
        }
        const auto hit = about->simulatorExportButtonRect();
        inputScript = {touchRelease(hit.x + 1, hit.y + hit.height / 2), render("About export edge release", 3)};
#else
        if (!about->simulatorScopePopupActive()) fail("About Confirm did not open export scope");
#endif
        break;
      }
      case 7: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (!about->simulatorScopePopupActive()) fail("About export full-width hitbox missed its edge");
        {
          RenderLock lock;
          captureStatusBarScreen(("about-scope-" + std::to_string(aboutPass)).c_str());
        }
        // Cancel is still selected by default on scope entry.
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("About default scope cancellation", 3));
        break;
      }
      case 8: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (about->simulatorScopePopupActive() || Storage.exists(SupportInfo::Path))
          fail("About scope cancellation wrote export or stayed open");
#if CROSSINK_APP_CAP_TOUCH
        const auto hit = about->simulatorExportButtonRect();
        // Horizontal drag-off does not page the list, so only the activity's
        // press-state repaint can clear the inversion after cancellation.
        inputScript = {touchDown(hit.x + hit.width / 2, hit.y + hit.height / 2),
                       touchMove(hit.x - 1, hit.y + hit.height / 2), touchRelease(hit.x - 1, hit.y + hit.height / 2),
                       render(nullptr, 6)};
#endif
        break;
      }
      case 9: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (about->simulatorScopePopupActive() || about->simulatorExportPressed())
          fail("About drag-off activated export or left pressed feedback");
#if CROSSINK_APP_CAP_TOUCH
        const auto hit = about->simulatorExportButtonRect();
        {
          RenderLock lock;
          if (renderer.isPixelBlack(hit.x + 3, hit.y + 3)) fail("About drag-off did not repaint cleared feedback");
        }
        inputScript = {touchDown(hit.x + hit.width / 2, hit.y + hit.height + 2),
                       touchRelease(hit.x + hit.width / 2, hit.y + hit.height + 2),
                       render("About tap outside export", 3)};
#endif
        break;
      }
      case 10: {
        const auto* about = static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (about->simulatorScopePopupActive()) fail("About export hitbox extends below its outline");
        supportOpenScope();
        break;
      }
      case 11:
        supportSelectScope(1);
        break;
      case 12: {
        RenderLock lock;
        captureStatusBarScreen(("about-confirmation-" + std::to_string(aboutPass)).c_str());
        // Confirm without moving the selection must choose the default Cancel.
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("About default confirmation cancellation", 4));
        inputScript.push_back(assertActivity("About"));
        break;
      }
      case 13: {
        if (Storage.exists(SupportInfo::Path)) fail("About confirmation cancellation wrote export");
#if CROSSINK_APP_CAP_TOUCH
        const auto header = TouchHeaderBackButton::headerRect(renderer, mappedInputManager);
        const auto hit = TouchHeaderBackButton::layout(header).touchRect;
        inputScript = {touchDown(hit.x + hit.width / 2, hit.y + hit.height / 2),
                       touchRelease(hit.x + hit.width / 2, hit.y + hit.height / 2)};
#else
        addTap(MappedInputManager::Button::Back);
#endif
        inputScript.push_back(render("About returns to Settings", 4));
        inputScript.push_back(
            assertSettingsNavigation(3, static_cast<int>(buildSystemSettingsParentList(getSettingsList()).size())));
        break;
      }
      case 14:
        if (++aboutPass < 8) {
          aboutPhase = 0;
          break;
        }
        LOG_INF("SMOKE",
                "Simulator smoke test passed: About navigation, paging, snapshot, bold/long headings, full-width "
                "export outline/press/hitbox, default cancellations, scales and orientations");
        std::_Exit(0);
    }
  }

  void supportOpenScope() {
    auto* about = dynamic_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
    if (!about) fail("Support export did not return to About");
#if CROSSINK_APP_CAP_TOUCH
    const auto hit = about->simulatorExportButtonRect();
    inputScript = {touchDown(hit.x + hit.width / 2, hit.y + hit.height / 2),
                   touchRelease(hit.x + hit.width / 2, hit.y + hit.height / 2)};
#else
    addTap(MappedInputManager::Button::Confirm);
#endif
    inputScript.push_back(render("Support scope selection", 3));
  }
  void supportSelectScope(int scope) {
    auto* about = dynamic_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
    if (!about || !about->simulatorScopePopupActive()) fail("Support scope popup missing");
#if CROSSINK_APP_CAP_TOUCH
    const auto hit = about->simulatorScopePopup().simulatorOptionRect(scope);
    if (hit.width <= 0 || hit.height <= 0) fail("Support scope option is not visible");
    inputScript = {touchDown(hit.x + hit.width / 2, hit.y + hit.height / 2),
                   touchRelease(hit.x + hit.width / 2, hit.y + hit.height / 2)};
#else
    for (int i = 0; i < scope; ++i) addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
    addTap(MappedInputManager::Button::Confirm);
#endif
    inputScript.push_back(render("Support scope confirmation", 4));
    inputScript.push_back(assertActivity("Confirmation"));
  }
  void supportConfirmWrite() {
    addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Support export result", 4));
    inputScript.push_back(assertActivity("About"));
  }
  void checkSupportExport(bool book) {
    const std::string contents = Storage.readFile(SupportInfo::Path).c_str();
    if (contents.find("PRIVATE_SUPPORT") != std::string::npos) fail("Support export leaked private data");
    JsonDocument doc;  // Host-only regression inspection, never part of firmware export.
    if (deserializeJson(doc, contents)) fail("Support export invalid JSON");
    if (doc["version"].as<int>() != 1 || !doc["about"]["runtimeData"].is<const char*>())
      fail("Support export schema missing");
    if (std::strcmp(doc["about"]["chipAndMemoryStatus"], "unsupported") || !doc["about"]["internalFreeBytes"].isNull())
      fail("Support export invented simulator heap");
    if (std::strcmp(doc["firmware"]["freeinkSdkSha"], AppVersion::sdkSha()))
      fail("Support export SDK provenance mismatch");
    if (!book) {
      if (std::strcmp(doc["bookContext"]["status"], "excluded") ||
          !doc["bookContext"]["effectiveReaderPreferences"].isNull())
        fail("Device scope included book settings");
    } else {
      const auto prefs = doc["bookContext"]["effectiveReaderPreferences"];
      if (std::strcmp(doc["bookContext"]["status"], "loaded") ||
          prefs["readerFontPointSize"]["value"].as<int>() != 27 ||
          std::strcmp(prefs["readerFontPointSize"]["source"], "book_override") ||
          std::strcmp(prefs["orientation"]["source"], "global_default") ||
          !doc["bookContext"]["fontSelectionOverride"].as<bool>() ||
          !doc["bookContext"]["dictionaryOverride"].as<bool>())
        fail("Support book inheritance mismatch");
    }
  }
  void checkSupportLegacyAndMissingRecords() {
    const auto cache = Epub::cachePathForFilePath(APP_STATE.openEpubPath, "/.crosspoint");
    const auto path = cache + "/reader_settings.bin";
    uint8_t legacy[88]{};  // Actual v4 format: single margin, legacy dark byte, no dictionary or mask.
    legacy[0] = 4;
    legacy[1] = 1;
    legacy[6] = 2;
    legacy[8] = 255;
    legacy[9] = 99;
    legacy[10] = 255;
    legacy[12] = 99;
    legacy[13] = 2;
    legacy[17] = 99;
    auto writeRecord = [&] {
      auto file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
      if (!file || file.write(legacy, sizeof(legacy)) != sizeof(legacy) || !file.sync())
        fail("Legacy support fixture write failed");
      file.close();
    };
    auto exportDocument = [&] {
      if (SupportInfoExport::save(true) != SupportInfo::Result::Saved) fail("Support context export failed");
      JsonDocument document;
      const auto contents = Storage.readFile(SupportInfo::Path);
      if (deserializeJson(document, contents)) fail("Support context invalid JSON");
      if (std::strstr(contents.c_str(), "PRIVATE_SUPPORT")) fail("Support context leaked private data");
      return document;
    };
    // A v11 image override must not be mistaken for a custom-font override.
    uint8_t grayscale[158]{};
    grayscale[0] = 11;
    grayscale[1] = 1;
    grayscale[155] = 4;  // Image grayscale is bit 18; custom font moved to bit 19.
    grayscale[157] = SETTINGS.imageGrayscale ? 0 : 1;
    {
      auto file = Storage.open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
      if (!file || file.write(grayscale, sizeof(grayscale)) != sizeof(grayscale) || !file.sync())
        fail("Grayscale support fixture write failed");
      file.close();
      auto d = exportDocument();
      auto field = d["bookContext"]["effectiveReaderPreferences"]["imageGrayscale"];
      if (!field["value"].is<int>() || field["value"].as<int>() != grayscale[157] ||
          std::strcmp(field["source"], "book_override") || d["bookContext"]["fontSelectionOverride"].as<bool>())
        fail("Support grayscale override confused with custom font");
    }
    writeRecord();
    {
      auto d = exportDocument();
      auto prefs = d["bookContext"]["effectiveReaderPreferences"];
      if (prefs["readerFontPointSize"]["value"].as<int>() != 14 ||
          prefs["lineHeightPercent"]["value"].as<int>() != 70 || prefs["wordSpacing"]["value"].as<int>() != 8 ||
          prefs["screenMarginHorizontal"]["value"].as<int>() != 150 ||
          prefs["orientation"]["value"].as<int>() != SETTINGS.orientation ||
          prefs["imageRendering"]["value"].as<int>() != SETTINGS.imageRendering ||
          prefs["embeddedStyle"]["value"].as<int>() != 1)
        fail("Legacy support normalization mismatch");
    }
    std::memcpy(legacy + 24, "PRIVATE_SUPPORT_SENTINEL_FONT", 29);
    writeRecord();
    {
      auto d = exportDocument();
      auto field = d["bookContext"]["effectiveReaderPreferences"]["readerFontPointSize"];
      if (!field["value"].isNull() || std::strcmp(field["status"], "unavailable_legacy_custom_font_size"))
        fail("Legacy custom font size misrepresented");
    }
    legacy[0] = 99;
    writeRecord();
    {
      auto d = exportDocument();
      if (std::strcmp(d["bookContext"]["status"], "invalid_record") ||
          !d["bookContext"]["effectiveReaderPreferences"].isNull())
        fail("Invalid support context misrepresented");
    }
    if (!Storage.remove(path.c_str())) fail("Support missing-record fixture failed");
    {
      auto d = exportDocument();
      if (std::strcmp(d["bookContext"]["status"], "inherited_no_record") ||
          std::strcmp(d["bookContext"]["effectiveReaderPreferences"]["readerFontPointSize"]["source"],
                      "global_default"))
        fail("Missing support record did not inherit");
    }
    if (!Storage.rmdir(cache.c_str())) fail("Support unavailable-cache fixture failed");
    {
      auto d = exportDocument();
      if (std::strcmp(d["bookContext"]["status"], "unavailable")) fail("Absent support cache misrepresented");
    }
  }

  void tickSupportExport() {
    if (scriptIndex < inputScript.size()) {
      runReaderInputScript();
      return;
    }
    inputScript.clear();
    scriptIndex = 0;
    switch (supportPhase++) {
      case 0: {
        {
          RenderLock lock;
          std::strcpy(SETTINGS.deviceName, "PRIVATE_SUPPORT_SENT");
          std::strcpy(SETTINGS.opdsServerUrl, "PRIVATE_SUPPORT_SENTINEL_URL");
          std::strcpy(SETTINGS.opdsUsername, "PRIVATE_SUPPORT_SENTINEL_USER");
          std::strcpy(SETTINGS.opdsPassword, "PRIVATE_SUPPORT_SENTINEL_PASSWORD");
          std::strcpy(SETTINGS.sdFontFamilyName, "PRIVATE_SUPPORT_SENTINEL_FONT");
          std::strcpy(SETTINGS.dictionarySdFontFamilyName, "PRIVATE_SUPPORT_SENTINEL_DICT");
          std::strcpy(SETTINGS.opdsDownloadFolder, "PRIVATE_SUPPORT_SENTINEL_FOLDER");
          std::strcpy(SETTINGS.nearbyReceiveFolder, "PRIVATE_SUPPORT_SENTINEL_NEARBY");
        }
        APP_STATE.openEpubPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
        const auto cache = Epub::cachePathForFilePath(APP_STATE.openEpubPath, "/.crosspoint");
        Storage.mkdir(cache.c_str());
        uint8_t record[157]{};  // Fixed v10 fixture; includes poisoned font names, no metadata parse.
        record[0] = 10;
        record[1] = 9;
        record[6] = 27;
        record[7] = 100;
        record[10] = 5;
        record[11] = 5;
        std::memcpy(record + 24, "PRIVATE_SUPPORT_SENTINEL_BOOK_FONT", 33);
        std::memcpy(record + 88, "PRIVATE_SUPPORT_SENTINEL_BOOK_DICT", 33);
        record[152] = 18;
        record[153] = 2;
        record[155] = 4;  // font point-size bit1, font name bit18.
        auto f = Storage.open((cache + "/reader_settings.bin").c_str(), O_WRONLY | O_CREAT | O_TRUNC);
        if (!f || f.write(record, sizeof(record)) != sizeof(record) || !f.sync()) fail("Support fixture write failed");
        f.close();
        for (const char* name : {"wifi.json", "opds.json", "koreader.json", "ttf-rendering.json"})
          Storage.writeFile((std::string("/.crosspoint/") + name).c_str(), "PRIVATE_SUPPORT_SENTINEL_CONFIG");
        activityManager.replaceActivity(std::make_unique<AboutActivity>(renderer, mappedInputManager));
        queueStep("Support About entry", SmokeStep::Start, 4);
        break;
      }
      case 1:
        supportOpenScope();
        break;
      case 2:  // Default selection cancels; it must never generate a file.
      {
        RenderLock lock;
        captureStatusBarScreen("support-scope");
      }
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("Support scope cancelled", 3));
        break;
      case 3:
        if (Storage.exists(SupportInfo::Path)) fail("Scope cancellation wrote export");
        supportOpenScope();
        break;
      case 4:
        supportSelectScope(1);
        break;
      case 5: {
        RenderLock lock;
        captureStatusBarScreen("support-confirmation");
      }
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Support confirmation cancelled", 4));
        inputScript.push_back(assertActivity("About"));
        break;
      case 6:
        if (Storage.exists(SupportInfo::Path)) fail("Confirmation cancellation wrote export");
        supportOpenScope();
        break;
      case 7:
        supportSelectScope(1);
        break;
      case 8:
        supportConfirmWrite();
        break;
      case 9: {
        RenderLock lock;
        captureStatusBarScreen("support-saved");
      }
        checkSupportExport(false);
        priorSupportExport = Storage.readFile(SupportInfo::Path).c_str();
        // A directory at the temp filename deterministically rejects the HAL write.
        if (!Storage.mkdir(SupportInfo::TempPath) || !Storage.writeFile("/crossink-support.json.tmp/blocker", "test"))
          fail("Support failure fixture failed");
        supportOpenScope();
        break;
      case 10:
        supportSelectScope(1);
        break;
      case 11:
        supportConfirmWrite();
        break;
      case 12: {
        RenderLock lock;
        captureStatusBarScreen("support-failed");
      }
        if (std::string(Storage.readFile(SupportInfo::Path).c_str()) != priorSupportExport)
          fail("Failed export destroyed prior file");
        if (!Storage.remove("/crossink-support.json.tmp/blocker") || !Storage.rmdir(SupportInfo::TempPath))
          fail("Support failure fixture cleanup failed");
        if (static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity())->simulatorExportStatus() !=
            StrId::STR_SUPPORT_FAILED)
          fail("Support failure was not shown");
        supportOpenScope();
        break;
      case 13:
        supportSelectScope(2);
        break;
      case 14:
        supportConfirmWrite();
        break;
      case 15:
        checkSupportExport(true);
        checkSupportLegacyAndMissingRecords();
        if (Storage.exists(SupportInfo::TempPath) || Storage.exists(SupportInfo::BackupPath))
          fail("Support transaction files remained");
        if (static_cast<AboutActivity*>(activityManager.simulatorCurrentActivity())->simulatorExportStatus() !=
            StrId::STR_SUPPORT_SAVED)
          fail("Support success was not shown");
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Support About exit", 4));
        break;
      case 16:
        LOG_INF("SMOKE",
                "Simulator smoke test passed: support export privacy, explicit scopes, cancellation, failure "
                "preservation and EPUB inheritance");
        std::_Exit(0);
    }
  }

  void tickFontBrowserReturn() {
    static unsigned phase = 0;
    const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY");
    if (!family) fail("Font browser return requires an SD font fixture");
    if (phase == 0) {
      if (!activityManager.isCurrentActivityNamed("WifiSelection")) return;
      if (sdFontSystem.registry().getFamilyCount() || sdFontSystem.resolveFontId(family, 12))
        fail("Minimal network boot eagerly loaded reader fonts");
      // Cancel the real network child, then leave Download Fonts through its
      // normal result/onExit path without installing or deleting anything.
      ActivityResult cancelled;
      cancelled.isCancelled = true;
      activityManager.simulatorCurrentActivity()->setResult(std::move(cancelled));
      activityManager.simulatorCurrentActivity()->finish();
      ++phase;
      return;
    }
    if (phase == 1) {
      if (!activityManager.isCurrentActivityNamed("Home")) return;
      if (std::strcmp(SETTINGS.sdFontFamilyName, family) != 0) fail("Font browser changed the saved selection");
      const int fontId = sdFontSystem.resolveFontId(family, SETTINGS.readerFontPointSize);
      if (!fontId || SETTINGS.getReaderFontId() != fontId) fail("Font browser return lost the SD font resolver");
      activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"));
      ++phase;
      return;
    }
    auto* reader = dynamic_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
    if (!reader) return;
    if (!EpubReaderCompletionSmokeTest::fontBrowserReturn(*reader, family)) return;
    {
      RenderLock lock;
      captureStatusBarScreen("font-browser-return");
    }
    LOG_INF("SMOKE", "Simulator smoke test passed: font browser return");
    std::_Exit(0);
  }

  void tickSleepScreenColors() {
    // A sleep transition must save/exit the outgoing reader without delivering
    // another input frame, including any stale hold exposed after capture stops.
    struct SleepInputProbe final : Activity {
      int& loops;
      bool& exited;
      SleepInputProbe(int& loops, bool& exited)
          : Activity("SleepInputProbe", ::renderer, mappedInputManager), loops(loops), exited(exited) {}
      void loop() override { ++loops; }
      void onExit() override { exited = true; }
    };
    int outgoingLoops = 0;
    bool outgoingExited = false;
    SETTINGS.sleepScreen = CrossPointSettings::OVERLAY;
    SETTINGS.quickResumeSleepScreen = CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_NEVER;
    activityManager.replaceActivity(std::make_unique<SleepInputProbe>(outgoingLoops, outgoingExited));
    activityManager.loop();
    activityManager.goToSleep();
    if (outgoingLoops || !outgoingExited || !activityManager.isCurrentActivityNamed("Sleep"))
      fail("Sleep dispatched outgoing input or skipped reader cleanup");

    // Observe the actual framebuffer at reader exit, while saves would still
    // be blocking on an SD card. Quick Resume should already be its final frame.
    struct SleepFeedbackProbe final : Activity {
      bool readerPage;
      uint64_t& frameAtPreparation;
      uint64_t& frameAtExit;
      SleepFeedbackProbe(bool readerPage, uint64_t& frameAtPreparation, uint64_t& frameAtExit)
          : Activity("SleepFeedbackProbe", ::renderer, mappedInputManager),
            readerPage(readerPage),
            frameAtPreparation(frameAtPreparation),
            frameAtExit(frameAtExit) {}
      void prepareForSleep() override {
        frameAtPreparation = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
        if (readerPage && SETTINGS.sleepScreen == CrossPointSettings::CUSTOM)
          captureStatusBarScreen("custom-before-plugins");
      }
      bool canSnapshotForSleepOverlay() const override { return readerPage; }
      void onExit() override {
        frameAtExit = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
        if (readerPage && SETTINGS.sleepScreen == CrossPointSettings::QUICK_RESUME)
          captureStatusBarScreen("quick-resume-at-exit");
        if (readerPage && SETTINGS.sleepScreen == CrossPointSettings::READING_STATS_SLEEP)
          captureStatusBarScreen("stats-popup-at-exit");
      }
    };
    SETTINGS.pluginsEnabled = 1;
    for (const bool readerPage : {false, true}) {
      APP_STATE.lastSleepFromReader = readerPage;
      for (int mode = 0; mode < CrossPointSettings::SLEEP_SCREEN_MODE_COUNT; ++mode) {
        SETTINGS.sleepScreen = mode;
        uint64_t frameAtPreparation = 0;
        uint64_t frameAtExit = 0;
        activityManager.replaceActivity(
            std::make_unique<SleepFeedbackProbe>(readerPage, frameAtPreparation, frameAtExit));
        activityManager.loop();
        uint64_t pageFrame;
        {
          RenderLock lock;
          renderer.clearScreen();
          renderer.drawText(UI_12_FONT_ID, 30, 40, "A page before sleep");
          pageFrame = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
        }
        activityManager.goToSleep();
        RenderLock lock;
        const auto finalFrame = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
        const bool quickResume = mode == CrossPointSettings::QUICK_RESUME;
        const bool overlay = mode == CrossPointSettings::OVERLAY;
        // Transient popups on retained screens restore their pixels in the draw buffer
        // immediately after refreshing the panel. Other screens keep the popup until final paint.
        const bool needsCleanBackdrop = overlay || (quickResume && !readerPage);
        if (!frameAtPreparation || !frameAtExit || (frameAtPreparation == pageFrame) != needsCleanBackdrop)
          fail("Wrong sleep feedback or damaged backdrop at plugin preparation");
        if (readerPage && quickResume && (frameAtPreparation != frameAtExit || finalFrame != frameAtExit))
          fail("Quick Resume must retain its first frame through reader exit");
        if (mode == CrossPointSettings::READING_STATS_SLEEP &&
            (frameAtPreparation != frameAtExit || finalFrame == frameAtExit))
          fail("Reading Stats must paint after reader saves");
        if (overlay && finalFrame != pageFrame) fail("Page Overlay retained the popup or lost its backdrop");
      }
    }

    SETTINGS.sleepScreen = CrossPointSettings::BLANK;
    if (!activityManager.goToSleep()) fail("Blank sleep frame was not reported as monochrome");
    RenderLock lock;
    SETTINGS.shortPwrBtn = CrossPointSettings::SLEEP;
    SETTINGS.longPwrBtn = CrossPointSettings::TOGGLE_DARK_MODE;
    mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Power);
    if (getPowerButtonAction() != CrossPointSettings::SLEEP) fail("Short Power selected the long-press action");
    mappedInputManager.simulatorClearInputFrame();
    SETTINGS.quickResumeSleepScreen = CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_NEVER;
    APP_STATE.openEpubPath.clear();
    APP_STATE.lastSleepFromReader = false;
    const char* captures = std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES");
    for (const bool inverted : {false, true}) {
      SETTINGS.screenInverted = inverted;
      for (const auto mode : {CrossPointSettings::OVERLAY, CrossPointSettings::QUICK_RESUME, CrossPointSettings::DARK,
                              CrossPointSettings::LIGHT, CrossPointSettings::BLANK}) {
        SETTINGS.sleepScreen = mode;
        display.setInverted(inverted);
        renderer.clearScreen();
        renderer.drawText(UI_12_FONT_ID, 30, 40, "Page Overlay");
        renderer.drawText(UI_12_FONT_ID, 30, 80, "Keep the current page colors.");
        SleepActivity sleep(renderer, mappedInputManager, false);
        sleep.onEnter();
        const bool retained = mode == CrossPointSettings::OVERLAY || mode == CrossPointSettings::QUICK_RESUME;
        if (!retained && !sleep.hasMonochromeFrame()) fail("Generated sleep screen lost monochrome classification");
        if (mode == CrossPointSettings::QUICK_RESUME && sleep.hasMonochromeFrame())
          fail("Quick Resume must not assume the retained page is monochrome");
        if (display.isInverted() != (retained && inverted)) fail("Sleep screen changed page colors");
        if (SETTINGS.screenInverted != inverted) fail("Sleep screen changed the Dark Mode preference");
        if (mode == CrossPointSettings::OVERLAY && renderer.isPixelBlack(10, 10))
          fail("Page Overlay changed the logical background");
        if (captures && mode == CrossPointSettings::OVERLAY) {
          std::filesystem::create_directories(captures);
          const auto path = std::filesystem::path(captures) / (inverted ? "overlay-dark.pgm" : "overlay-light.pgm");
          FILE* image = std::fopen(path.c_str(), "wb");
          if (!image) fail("Cannot open sleep screen capture");
          std::fprintf(image, "P5\n%d %d\n255\n", renderer.getScreenWidth(), renderer.getScreenHeight());
          for (int y = 0; y < renderer.getScreenHeight(); ++y)
            for (int x = 0; x < renderer.getScreenWidth(); ++x)
              std::fputc(renderer.isPixelBlack(x, y) != display.isInverted() ? 0 : 255, image);
          if (std::fclose(image) != 0) fail("Cannot save sleep screen capture");
        }
      }
    }
    SETTINGS.sleepScreen = CrossPointSettings::OVERLAY;
    SETTINGS.screenInverted = 1;
    if (!Storage.writeFile("/sleep.bmp", "invalid bitmap")) fail("Cannot create broken overlay fixture");
    SleepActivity fallback(renderer, mappedInputManager, false);
    fallback.onEnter();
    if (display.isInverted() || SETTINGS.screenInverted != 1)
      fail("Page Overlay fallback inverted the default sleep screen or changed Dark Mode");
    SETTINGS.quickResumeSleepScreen = CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT;
    SleepActivity timeout(renderer, mappedInputManager, false, {}, true);
    timeout.onEnter();
    if (!display.isInverted()) fail("Timed Quick Resume lost Dark Mode");
    if (timeout.hasMonochromeFrame()) fail("Timed Quick Resume must preserve unknown retained colors");
    LOG_INF("SMOKE", "Simulator smoke test passed: sleep screen colors and fallback");
    std::_Exit(0);
  }

  static void verifyButtonTimingSettings() {
    using B = MappedInputManager::Button;
    JsonDocument original;
    SETTINGS.toJson(original);
    JsonDocument legacy;
    SETTINGS.toJson(legacy);
    legacy.remove("longPressDurationMs");
    legacy.remove("doublePressThresholdMs");
    SETTINGS.longPressDurationMs = 250;
    SETTINGS.doublePressThresholdMs = 150;
    SETTINGS.fromJson(legacy.as<JsonVariantConst>());
    if (SETTINGS.longPressDurationMs || SETTINGS.doublePressThresholdMs ||
        SETTINGS.getReaderButtonLongPressDuration() != 600 || SETTINGS.getReaderBackLongPressDuration() != 1000 ||
        SETTINGS.getPowerButtonLongPressDuration() != 400 || SETTINGS.getDoublePressThreshold() != 220 ||
        SETTINGS.getHomeDoubleTapThreshold() != 300)
      fail("Legacy settings did not preserve the independent button timing defaults");
    legacy["longPressDurationMs"] = 251;
    legacy["doublePressThresholdMs"] = 65536;
    SETTINGS.fromJson(legacy.as<JsonVariantConst>());
    if (SETTINGS.longPressDurationMs || SETTINGS.doublePressThresholdMs) fail("Invalid timings were not rejected");
    SETTINGS.menuNavigation = CrossPointSettings::MENU_NAV_DIRECTIONAL;
    SETTINGS.orientation = CrossPointSettings::PORTRAIT;
    renderer.setOrientation(GfxRenderer::Portrait);
    activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
    activityManager.loop();
    const auto tap = [&](B button) {
      mappedInputManager.simulatorInjectPress(button);
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
      mappedInputManager.simulatorInjectRelease(button);
      activityManager.loop();
      mappedInputManager.simulatorClearInputFrame();
    };
    const auto system = buildSystemSettingsParentList(getSettingsList());
    const auto advancedRow = std::find_if(system.begin(), system.end(), [](const SettingInfo& row) {
      return row.action == SettingAction::SystemAdvanced;
    });
    if (advancedRow == system.end()) fail("Advanced settings missing");
    for (int i = 0; i < 3; ++i) tap(B::Confirm);
    for (int i = 0; i <= std::distance(system.begin(), advancedRow); ++i) tap(mappedInputManager.menuButton(B::Down));
    tap(B::Confirm);
    const auto advanced = buildSystemAdvancedSettingsList(getSettingsList());
    for (const bool isLong : {true, false}) {
      const auto field =
          isLong ? &CrossPointSettings::longPressDurationMs : &CrossPointSettings::doublePressThresholdMs;
      const auto range = isLong ? ButtonPressTiming::LONG : ButtonPressTiming::DOUBLE;
      const auto row =
          std::find_if(advanced.begin(), advanced.end(), [&](const SettingInfo& s) { return s.value16Ptr == field; });
      auto* settings = dynamic_cast<SettingsActivity*>(activityManager.simulatorCurrentActivity());
      if (!settings || settings->simulatorActiveSubmenu() != SettingAction::SystemAdvanced || row == advanced.end())
        fail("Timing slider missing from Advanced");
      const int wanted = static_cast<int>(std::distance(advanced.begin(), row)) + 1;
      for (size_t i = 0; settings->simulatorSelectedIndex() != wanted && i <= advanced.size(); ++i)
        tap(mappedInputManager.menuButton(B::Down));
      if (settings->simulatorSelectedIndex() != wanted) fail("Timing row not reachable");
      tap(B::Confirm);
      auto* slider = dynamic_cast<IntervalSelectionActivity*>(activityManager.simulatorCurrentActivity());
      if (!slider || SliderOrientationSmokeTest::value(*slider) != range.defaultIndex())
        fail("Wrong default timing notch");
      activityManager.requestUpdateAndWait();
      captureStatusBarScreen(isLong ? "long-press-duration-default" : "double-press-threshold-default");
      tap(B::Left);
      if (SliderOrientationSmokeTest::value(*slider) != range.defaultIndex() - 1)
        fail("Cannot select a shorter timing");
      const auto chosen = range.value(range.defaultIndex() - 1);
      tap(B::Confirm);
      if (SETTINGS.*field != chosen || !SETTINGS.loadFromFile() || SETTINGS.*field != chosen)
        fail("Timing slider did not save and reload");
      tap(B::Confirm);
      slider = dynamic_cast<IntervalSelectionActivity*>(activityManager.simulatorCurrentActivity());
      if (!slider || SliderOrientationSmokeTest::value(*slider) != range.index(chosen))
        fail("Timing slider did not reopen at saved value");
      tap(B::Right);
      tap(B::Back);
      if (SETTINGS.*field != chosen) fail("Cancelled timing slider modified preferences");
      tap(B::Confirm);
      tap(B::Right);
      tap(B::Confirm);
      if (SETTINGS.*field != 0) fail("Returning to Default did not restore original timings");
    }
    // Shorter and longer actual reader button thresholds, including release suppression.
    SETTINGS.sideButtonUpShort = CrossPointSettings::LIBRARY;
    SETTINGS.sideButtonUpLong = CrossPointSettings::FORCE_REFRESH;
    SETTINGS.sideButtonUpDouble = CrossPointSettings::IGNORE;
    mappedInputManager.setReaderMode(true);
    for (const uint16_t threshold : {uint16_t{250}, uint16_t{1200}}) {
      SETTINGS.longPressDurationMs = threshold;
      ReaderButtonShortcuts tracker;
      mappedInputManager.simulatorInjectPress(B::Up);
      if (tracker.update(mappedInputManager, 100).triggered) fail("Custom long action fired on press");
      mappedInputManager.simulatorClearInputFrame();
      if (tracker.update(mappedInputManager, 100 + threshold - 1).triggered) fail("Custom long action fired early");
      const auto held = tracker.update(mappedInputManager, 100 + threshold);
      if (!held.triggered || !held.longPress || held.action != CrossPointSettings::FORCE_REFRESH)
        fail("Custom long action did not fire at chosen duration");
      if (tracker.update(mappedInputManager, 100 + threshold + 100).triggered) fail("Custom long action repeated");
      mappedInputManager.simulatorInjectRelease(B::Up);
      if (tracker.update(mappedInputManager, 100 + threshold + 200).triggered) fail("Custom long release fired again");
      mappedInputManager.simulatorClearInputFrame();
    }
    SETTINGS.longPressDurationMs = 0;
    SETTINGS.sideButtonUpDouble = CrossPointSettings::SIDE_NEXT_CHAPTER;
    for (const uint16_t threshold : {uint16_t{150}, uint16_t{500}}) {
      SETTINGS.doublePressThresholdMs = threshold;
      ReaderButtonShortcuts tracker;
      const auto sideTap = [&](uint32_t now) {
        mappedInputManager.simulatorInjectPress(B::Up);
        if (tracker.update(mappedInputManager, now).triggered) fail("Custom double first press fired early");
        mappedInputManager.simulatorClearInputFrame();
        mappedInputManager.simulatorInjectRelease(B::Up);
        const auto result = tracker.update(mappedInputManager, now + 30);
        mappedInputManager.simulatorClearInputFrame();
        return result;
      };
      if (sideTap(1000).triggered || tracker.update(mappedInputManager, 1030 + threshold - 1).triggered)
        fail("Custom double window expired early");
      if (!tracker.update(mappedInputManager, 1030 + threshold).triggered) fail("Custom single deadline missed");
      if (sideTap(3000).triggered) fail("Custom first tap fired immediately");
      const auto second = sideTap(3030 + threshold - 1);
      if (!second.triggered || !second.doublePress || second.action != CrossPointSettings::SIDE_NEXT_CHAPTER)
        fail("Custom double threshold not applied to reader side button");
    }
    SETTINGS.fromJson(original.as<JsonVariantConst>());
    SETTINGS.saveToFile();
    mappedInputManager.setReaderMode(false);
    activityManager.goHome();
    activityManager.loop();
    LOG_INF("SMOKE",
            "Button timing sliders, persistence, defaults, min/max side shortcut timing and cancellation passed");
  }

  void tickDoublePress() {
    // Raw GPIO events from the runner expire on the following input frame,
    // including when main returns early after handling a shortcut.
    static bool initialized = false;
    static bool checkedImmediate = false;
    static bool checkedSingle = false;
    const auto now = millis();
    if (!initialized) {
      if (!activityManager.isHomeActivity()) return;
      verifyButtonTimingSettings();
      verifySideButtonMigrationAndInput();
      SETTINGS.shortPwrBtn = CrossPointSettings::LIBRARY;
      SETTINGS.doublePwrBtn = CrossPointSettings::IGNORE;
      SETTINGS.quickActionSlots[0] = CrossPointSettings::FORCE_REFRESH;
      initialized = true;
    }
    if (!checkedImmediate) {
      if (activityManager.isCurrentActivityNamed("Library")) {
        if (now >= 5200) fail("Single Power waited with no double-press shortcut");
        checkedImmediate = true;
        SETTINGS.doublePwrBtn = CrossPointSettings::QUICK_ACTIONS;
        SETTINGS.doublePressThresholdMs = 400;
        activityManager.goHome();
      } else if (now >= 5200) {
        fail("Single Power did not open Library promptly with double-press off");
      }
      return;
    }
    if (!checkedSingle) {
      if (activityManager.isCurrentActivityNamed("Library")) {
        if (now < 6480) fail("Single Power ran before the custom double-press window elapsed");
        checkedSingle = true;
        activityManager.goHome();
      } else if (now > 7400) {
        fail("Delayed Power press did not open Library");
      }
      return;
    }
    if (now < 8530) return;
    if (!activityManager.isHomeActivity()) fail("Power double ran the single shortcut");
    if (!activityManager.blocksGlobalInput()) {
      if (now > 9100) fail("Double Power did not open Quick Actions");
      return;
    }
    LOG_INF("SMOKE", "Simulator smoke test passed: power and side double-press shortcuts");
    std::_Exit(0);
  }

  void runBookLoadingFeedbackSmoke() {
    RenderLock lock;
    BookLoadingFeedback feedback;
    feedback.start();
    if (feedback.showIfPending(renderer)) fail("Book loading refreshed before the delay");
    delay(310);
    if (!feedback.showIfPending(renderer)) fail("Slow book open omitted loading feedback");
    captureStatusBarScreen("book-loading-delayed");
    if (feedback.showIfPending(renderer)) fail("Book loading feedback refreshed twice");
    const auto frameHash = []() {
      uint32_t hash = 2166136261U;
      for (int y = 0; y < renderer.getScreenHeight(); ++y) {
        for (int x = 0; x < renderer.getScreenWidth(); ++x) {
          hash = (hash ^ static_cast<uint32_t>(renderer.isPixelBlack(x, y))) * 16777619U;
        }
      }
      return hash;
    };
    for (const auto mode : {ReaderOpeningNotice::IndexingOnly, ReaderOpeningNotice::DelayedIndexing}) {
      feedback.start(mode);
      if (feedback.showCachedEpubLoading(renderer)) fail("Fast cached EPUB showed Loading");
      delay(310);
      if (!feedback.showCachedEpubLoading(renderer)) fail("Slow cached EPUB omitted Loading");
      const auto loadingFrame = frameHash();
      if (feedback.showCachedEpubLoading(renderer) || feedback.showIndexing(renderer) || frameHash() != loadingFrame)
        fail("Cached EPUB opening notice refreshed twice");
    }
    feedback.start(ReaderOpeningNotice::DelayedIndexing);
    feedback.showIndexing(renderer);  // May be deferred, but Indexing still owns feedback.
    delay(460);
    if (feedback.showCachedEpubLoading(renderer) || !feedback.showIndexing(renderer))
      fail("EPUB indexing did not own the opening notice");
    const auto originalOrientation = renderer.getOrientation();
    for (const auto orientation : {GfxRenderer::Portrait, GfxRenderer::LandscapeClockwise,
                                   GfxRenderer::PortraitInverted, GfxRenderer::LandscapeCounterClockwise}) {
      // EPUBs can wait for their layout check without painting Loading over Home.
      renderer.setOrientation(orientation);
      feedback.start(ReaderOpeningNotice::IndexingOnly);
      delay(310);
      const uint32_t beforeIndexing = frameHash();
      if (feedback.showIfPending(renderer) || frameHash() != beforeIndexing) fail("EPUB cache lookup painted Loading");
      feedback.showIndexing(renderer);
      char capture[48];
      snprintf(capture, sizeof(capture), "book-indexing-orientation-%d", static_cast<int>(orientation));
      captureStatusBarScreen(capture);
      const uint32_t actualFrame = frameHash();
      renderer.clearScreen();
      GUI.drawPopup(renderer, tr(STR_INDEXING));
      if (actualFrame != frameHash()) fail("Indexing retained pixels from the previous screen");
      if (feedback.showIfPending(renderer)) fail("Loading replaced Indexing");
    }
    renderer.setOrientation(originalOrientation);
    LOG_INF("SMOKE", "Simulator smoke test passed: delayed book loading and EPUB indexing");
    std::_Exit(0);
  }

  void tickImpl() {
    mappedInputManager.simulatorClearInputFrame();
    if (const auto* mode = std::getenv("CROSSINK_SIMULATOR_SMOKE_RECENTS")) {
      RenderLock lock;
      const auto& books = RECENT_BOOKS.getBooks();
      const size_t expected = std::strcmp(mode, "truncated") == 0 ? 2 : RecentBooksStore::MAX_RECENT_BOOKS;
      if (books.size() != expected) fail("Unexpected legacy Recents count");
      for (size_t i = 0; i < books.size(); ++i) {
        if (books[i].path.find("/legacy-" + std::to_string(i) + ".") != 0) fail("Legacy Recents order changed");
      }
      if (!EpubReaderCompletionSmokeTest::deferredRecents(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK")))
        fail("Deferred Recents update undid a finished-book removal or lost a restored book");
      LOG_INF("SMOKE", "Simulator smoke test passed: recent books");
      std::_Exit(0);
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK_LOADING")) runBookLoadingFeedbackSmoke();
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_DOUBLE_PRESS")) {
      tickDoublePress();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SLEEP_SCREEN_COLORS")) {
      tickSleepScreenColors();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_QUICK_LOCK_TOUCH_RECOVERY")) {
      // Drive the real main loop with timed raw Up + Down chords at 4, 6 and
      // 8 seconds via CROSSPOINT_SIM_INPUT_SCRIPT: lock, unlock, then recover.
      static bool initialized = false;
      static bool touchDisabled = false;
      if (!initialized) {
        if (!deviceUsesGlobalTouchscreenLock()) fail("Quick Lock recovery requires the Picco touch-lock policy");
        SETTINGS.sideButtonChordAction = static_cast<uint8_t>(ButtonShortcutController::ChordAction::QuickLock);
        SETTINGS.disableReaderTouchscreen = 0;
        initialized = true;
      }
      const auto now = millis();
      if (now >= 5000 && !touchDisabled) {
        SETTINGS.disableReaderTouchscreen = 1;
        touchDisabled = true;
      }
      if (now >= 7000 && now < 8000 && !SETTINGS.disableReaderTouchscreen)
        fail("Touch recovery took priority over the Quick Lock unlock chord");
      if (now >= 9000) {
        if (SETTINGS.disableReaderTouchscreen) fail("Touch recovery did not work after unlocking Quick Lock");
        LOG_INF("SMOKE", "Simulator smoke test passed: Quick Lock unlock precedes touch recovery");
        std::_Exit(0);
      }
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_PLUGINS")) {
      runPluginSmokeTestTick();
      return;
    }

    if (settleFrames > 0) {
      --settleFrames;
      if (settleFrames == 0 && activeStepName != nullptr) {
        renderCurrentStep(activeStepName);
        activeStepName = nullptr;
      }
      return;
    }

    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_BROWSER_RETURN")) {
      tickFontBrowserReturn();
      return;
    }

    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_HYPHENATION")) {
      tickHyphenation();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FILENAME_FONT")) {
      tickFilenameFont();
      return;
    }
    if (tickUpstreamFeatureSmokeTest()) return;
    if (tickAssetDownloadSmokeTest()) return;
    if (tickOpdsCatalogSmokeTest()) return;
    if (tickBookmarkListSmokeTest()) return;

    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SUPPORT_EXPORT")) {
      tickSupportExport();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CALIBRATION")) {
      tickCalibration();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RECEIVE_FOLDER")) {
      tickReceiveFolder();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_ABOUT")) {
      tickAbout();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RELEASE_NOTES")) {
      tickReleaseNotes();
      return;
    }
    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_RETURN")) {
      tickFileBrowserSyncReturn();
      return;
    }

    if (std::getenv("CROSSINK_SIMULATOR_SMOKE_HOME_KEY_NAVIGATION")) {
      tickHomeKeyNavigation();
      return;
    }

    switch (step) {
      case SmokeStep::Start:
        LOG_INF("SMOKE", "Starting simulator smoke test");
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RELAYOUT_WINDOW")) {
          RenderLock lock;
          const bool publisherFixture = std::getenv("CROSSINK_SIMULATOR_RELAYOUT_PUBLISHER") != nullptr;
          // The opener discovers the book's font faces when it builds book metadata.
          SETTINGS.embeddedStyle = publisherFixture;
          SETTINGS.publisherFonts = publisherFixture ? static_cast<uint8_t>(PublisherFonts::All) : 0;
          SETTINGS.indexingMethod = CrossPointSettings::INDEXING_FULL_SECTION;
          step = SmokeStep::Sleep;  // Seed a fully indexed prior layout; skip unrelated smoke scenarios.
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_READING_SPEED")) {
          RenderLock lock;
          SETTINGS.trackReadingStats = 1;
          SETTINGS.topReaderStatusBar.slots[ReaderStatusBarConfig::LEFT_FIRST] = ReaderStatusBarItem::SessionWpm;
          SETTINGS.bottomReaderStatusBar.slots[ReaderStatusBarConfig::LEFT_FIRST] = ReaderStatusBarItem::BookWpm;
          SETTINGS.uiTheme = CrossPointSettings::DASHBOARD;
          UITheme::getInstance().reload();
          step = SmokeStep::Sleep;
          break;
        }
#if CROSSINK_APP_CAP_TOUCH
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CLIPPING_SELECTION")) {
          step = SmokeStep::Sleep;  // Open the reader fixture without unrelated startup checks.
          break;
        }
#endif
        if (const char* scenario = std::getenv("CROSSINK_SIMULATOR_SMOKE_PARAGRAPH_DEFAULTS")) {
          const std::string_view mode{scenario};
          const bool useDefaults = mode == "fresh" || mode == "partial";
          const uint8_t expectedAlignment = useDefaults        ? CrossPointSettings::BOOK_STYLE
                                            : mode == "legacy" ? CrossPointSettings::RIGHT_ALIGN
                                            : mode == "binary" ? CrossPointSettings::CENTER_ALIGN
                                                               : CrossPointSettings::JUSTIFIED;
          const bool expectedExtraSpacing = !useDefaults;
          const auto spec = SETTINGS.readerRenderSpec(160, 200);
          if (spec.paragraphAlignment != expectedAlignment || spec.extraParagraphSpacing != expectedExtraSpacing) {
            fail("Unexpected paragraph layout after %s boot: alignment=%u extraSpacing=%u", scenario,
                 static_cast<unsigned>(spec.paragraphAlignment), static_cast<unsigned>(spec.extraParagraphSpacing));
          }
          if (!SETTINGS.saveToFile()) fail("Could not save paragraph settings");
          SETTINGS.paragraphAlignment = CrossPointSettings::LEFT_ALIGN;
          SETTINGS.extraParagraphSpacing = !expectedExtraSpacing;
          if (!SETTINGS.loadFromFile() || SETTINGS.paragraphAlignment != expectedAlignment ||
              static_cast<bool>(SETTINGS.extraParagraphSpacing) != expectedExtraSpacing) {
            fail("Paragraph settings did not survive the %s save/reload", scenario);
          }
          LOG_INF("SMOKE", "Reader paragraph defaults and saved choices passed (%s)", scenario);
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_DICTIONARY_HINTS")) {
          RenderLock lock;
          const auto capture = [&](const std::string& name) { captureStatusBarScreen(name.c_str()); };
          if (!ScreenCalibrationSmokeTest::dictionaryHints(lock, capture)) fail("Dictionary hint pixels changed");
          LOG_INF("SMOKE", "Simulator smoke test passed: dictionary hint backgrounds and stale labels");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_TOUCH_RECOVERY")) {
          verifyFrontlightTouchRecovery();
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_UNICODE_SPACES") ||
            std::getenv("CROSSINK_SIMULATOR_SMOKE_RULED_LINES")) {
          const char* book = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
          if (!book || !Storage.exists(book)) fail("Reader fixture is missing");
          if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RULED_LINES")) {
            SETTINGS.ruledLines = reopenedRuledLayout ? 1 : 0;
            if (!SETTINGS.saveToFile()) fail("Cannot save ruled line preference");
          }
          activityManager.goToReader(book, true);
          queueStep("Reader fixture", SmokeStep::Reader, 8);
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_READER_TOP_DRAWER")) {
          activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
          queueStep("Reader before top drawer", SmokeStep::Reader, 12);
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_HOME_SWIPE")) {
          buildHomeSwipeScript();
          step = SmokeStep::ReaderInput;
          break;
        }
        if (std::getenv("CROSSINK_KOSYNC_SETTINGS_UI")) {
          KOREADER_STORE.setCustomHeader(0, "CF-Access-Client-Id", "fixture-id");
          activityManager.replaceActivity(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInputManager));
          inputScript.clear();
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::Done;
          inputScript.push_back(render("Sync settings", 100));
          for (int i = 0; i < 3; ++i) addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
          addTap(MappedInputManager::Button::Confirm);
          inputScript.push_back(render("Sync server types", 200));
          step = SmokeStep::ReaderInput;
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_APP_NOTES")) {
          activityManager.replaceActivity(std::make_unique<EntryRenderSmokeActivity>(renderer, mappedInputManager));
          queueStep("Entry render isolation and short note", SmokeStep::Done, 8);
          break;
        }
        if (std::getenv("CROSSINK_READING_TEST_MENU") && Storage.exists("/expected-progress.json")) {
          const bool recovery = std::getenv("CROSSINK_READING_TEST_COLD") &&
                                !std::getenv("CROSSINK_READING_TEST_PERCENT_ONLY") &&
                                !std::getenv("CROSSINK_READING_TEST_REMOTE_CLIPPING");
          if (Storage.exists("/menu-network-checked")) {
            if (!activityManager.isCurrentActivityNamed("Library") || APP_STATE.pendingOverlayResume.valid())
              fail("Completed menu sync did not return to Library");
            // Sync Book reconciled the book, so the position kept for it is gone.
            if (std::getenv("CROSSINK_READING_TEST_MENU_KEPT") && !SyncParked::empty())
              fail("Sync Book left the book's kept position");
            if (std::getenv("CROSSINK_READING_TEST_COLD")) {
              const bool expected = recovery && !std::getenv("CROSSINK_READING_TEST_RECOVERY_CANCEL");
              if (writeProgressSnapshot("/read/unread.epub", "/unread-progress.json") != expected)
                fail("Unread-book recovery must save only after a valid, confirmed remote position");
            }
            LOG_INF("SMOKE", "Stats upload transport smoke passed");
            std::_Exit(0);
          }
          if (!Storage.writeFile("/menu-network-checked", "checked")) fail("Cannot mark menu sync reboot");
          const char* selectedBook =
              std::getenv("CROSSINK_READING_TEST_COLD") ? "/read/unread.epub" : "/read/first.epub";
          if (APP_STATE.openEpubPath != selectedBook || !activityManager.hasActivityNamed(KOReaderSyncActivity::NAME))
            fail("Book menu did not reboot into selected book sync");
          inputScript.clear();
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
          inputScript.push_back(render("Selected book combined sync", 100));
          if (recovery) {
            if (std::getenv("CROSSINK_READING_TEST_RECOVERY_CANCEL")) addTap(MappedInputManager::Button::Down);
            addTap(MappedInputManager::Button::Confirm);
            inputScript.push_back(render("Explicit remote progress recovery", 100));
          }
          step = SmokeStep::ReaderInput;
          break;
        }
        // Applying remote progress intentionally reboots into the reader. The
        // isolated fixture marks re-entry so this test cannot repeat uploads.
        if (std::getenv("CROSSINK_READING_TEST_CURRENT") && Storage.exists("/expected-progress.json")) {
          LOG_INF("SMOKE", "Stats upload transport smoke passed");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_STATS_TEST_READER_RESET")) {
          if (!ReaderMenuOrientationSmokeTest::resetCounters()) fail("Live reader reset lost its counter identity");
          LOG_INF("SMOKE", "EPUB and XTC live reader counter resets passed");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SYNC_DIAGNOSTICS_CAPTURES") || std::getenv("CROSSINK_PROGRESS_DISCOVERY_TEST"))
          verifySyncDiagnosticsScreens(renderer, mappedInputManager);
        verifyStatsUploadContract();
        if (prepareReadingUploadSmokeTest()) {
          WiFi.mode(WIFI_STA);
          WiFi.begin("reading-smoke");
          if (const char* matching = std::getenv("CROSSINK_READING_TEST_MATCHING")) {
            // Sync state keyed by Filename ids: a recorded book, a prepared
            // folder and a kept position, all dropped by a confirmed change.
            if (!SyncState::load().save()) fail("Cannot save sync state fixture");
            SyncScope scope;
            scope.path = "/read";
            scope.prepared = true;
            scope.cursor = 5;
            if (!SyncState::putScope(scope)) fail("Cannot prepare the sync scope fixture");
            if (!parkRemoteFixture("/read/first.epub") || SyncIds::generation() == 0)
              fail("Cannot record sync ids and a kept position");
            inputScript.clear();
            scriptIndex = 0;
            inputCompletionStep = SmokeStep::MatchingChangeDone;
            if (std::strcmp(matching, "web") == 0) {
              // The web settings page saves through the settings list (after its own warning).
              for (const auto& setting : getSettingsList())
                if (setting.key && std::strcmp(setting.key, "koMatchMethod") == 0)
                  setting.valueSetter(static_cast<uint8_t>(DocumentMatchMethod::BINARY));
              inputScript.push_back(render("Web Document Matching change", 2));
              step = SmokeStep::ReaderInput;
              break;
            }
            activityManager.replaceActivity(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInputManager));
            inputScript.push_back(render("Sync Server settings", 10));
            // Up wraps to Send Metadata, then Document Matching.
            addTap(mappedInputManager.menuButton(MappedInputManager::Button::Up));
            addTap(mappedInputManager.menuButton(MappedInputManager::Button::Up));
            addTap(MappedInputManager::Button::Confirm);
            inputScript.push_back(render("Document Matching warning", 10));
            inputScript.push_back(assertActivity("Confirmation"));
            // Cancel is selected first; Confirm is the second option.
            if (std::strcmp(matching, "confirm") == 0)
              addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
            addTap(MappedInputManager::Button::Confirm);
            inputScript.push_back(render("Sync Server after the warning", 10));
            inputScript.push_back(assertActivity("KOReaderSettings"));
            step = SmokeStep::ReaderInput;
            break;
          }
          if (const char* kept = std::getenv("CROSSINK_READING_TEST_OPEN_KEPT")) {
            // Another reader left first.epub further ahead (page 7 of 10 vs 2), or
            // well behind it.
            const bool prepared = std::strcmp(kept, "unprepared") != 0;
            const bool behind = std::strcmp(kept, "behind") == 0;
            if (!SyncState::load().save()) fail("Cannot save sync state fixture");
            SyncScope scope;
            scope.path = prepared ? "/read" : "/read-sibling";
            scope.prepared = true;
            if (!SyncState::putScope(scope)) fail("Cannot prepare the sync scope fixture");
            if (behind) {
              Epub book("/read/first.epub", "/.crosspoint");
              if (!EpubReaderUtils::saveProgress(book, 1, 0, 4)) fail("Cannot move the local position to chapter 2");
            }
            if (!parkRemoteFixture("/read/first.epub", behind ? 0.1f : 1.0f)) fail("Cannot keep a remote position");
            activityManager.goToReader("/read/first.epub");
            inputScript.clear();
            scriptIndex = 0;
            inputCompletionStep = SmokeStep::KeptPositionDone;
            inputScript.push_back(render("Reader with a kept position", 80));
            if (prepared && !behind) {
              inputScript.push_back(assertActivity("Confirmation"));
              // Stay here is selected first; Continue is the second option.
              if (std::strcmp(kept, "accept") == 0)
                addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
              addTap(MappedInputManager::Button::Confirm);
              inputScript.push_back(render("Reader after the kept position choice", 80));
            }
            inputScript.push_back(assertActivity("EpubReader"));
            step = SmokeStep::ReaderInput;
            break;
          }
          if (std::getenv("CROSSINK_READING_TEST_MENU")) {
            for (const auto* path : {"/read/first.epub", "/read/notes.txt", "/read/book.xtc"}) {
              const auto actions = BookActions::buildBookActionItems(path, true);
              const auto count = std::count_if(actions.begin(), actions.end(), [](const auto& item) {
                return item.action == FileBrowserAction::SyncProgress;
              });
              if (count != (std::string(path) == "/read/notes.txt" ? 0 : 1))
                fail("Book menu sync availability mismatch");
            }
            if (!WIFI_STORE.addCredential("reading-smoke", "")) fail("Cannot save test Wi-Fi");
            WIFI_STORE.setLastConnectedSsid("reading-smoke");
            APP_STATE.openEpubPath = "/read/sub/second.EPUB";
            if (!APP_STATE.saveToFile() || !KOREADER_STORE.saveToFile()) fail("Cannot save menu sync fixture");
            PendingOverlayResume resume;
            resume.origin = PendingOverlayOrigin::Library;
            resume.tab = 4;
            resume.pane = true;
            if (std::getenv("CROSSINK_READING_TEST_MENU_KEPT") && !parkRemoteFixture("/read/first.epub"))
              fail("Cannot keep a remote position");
            BookActions::syncProgress(
                renderer, mappedInputManager,
                std::getenv("CROSSINK_READING_TEST_COLD") ? "/read/unread.epub" : "/read/first.epub",
                std::move(resume));
            break;
          }
          const bool currentBook = std::getenv("CROSSINK_READING_TEST_CURRENT");
          if (currentBook)
            activityManager.replaceActivity(std::make_unique<KOReaderSyncActivity>(
                renderer, mappedInputManager, "/read/first.epub", DocumentMatchMethod::FILENAME, SETTINGS.orientation));
          else if (std::getenv("CROSSINK_READING_TEST_XTC_BOOK")) {
            // The real Library menu path: stats sync in place, then back to Library.
            PendingOverlayResume resume;
            resume.origin = PendingOverlayOrigin::Library;
            BookActions::syncProgress(renderer, mappedInputManager, "/read/sub/comic.xtc", std::move(resume));
            inputScript.clear();
            scriptIndex = 0;
            inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
            inputScript.push_back(render("XTC Sync Book result", 100));
            inputScript.push_back(assertActivity("StatsUpload"));
            addTap(MappedInputManager::Button::Back);
            inputScript.push_back(assertActivity("Library"));
            step = SmokeStep::ReaderInput;
            break;
          } else if (std::getenv("CROSSINK_READING_TEST_CLIPPINGS_ONLY")) {
            // Sync Clippings lists the clippings folder; no overall stats, stats, or progress.
            // Started as if from File Transfer opened inside a book: leaving reopens it.
            auto sync = std::make_unique<StatsUploadActivity>(renderer, mappedInputManager, std::string{},
                                                              StatsUploadActivity::Scope::Clippings, true);
            sync->setReturnToFileTransfer("/read/first.epub", false);
            activityManager.replaceActivity(std::move(sync));
            inputScript.clear();
            scriptIndex = 0;
            inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
            inputScript.push_back(render("Sync Clippings result", 100));
            inputScript.push_back(assertActivity("StatsUpload"));
            addTap(MappedInputManager::Button::Back);
            inputScript.push_back(render("Back to the book", 60));
            inputScript.push_back(assertActivity("EpubReader"));
            step = SmokeStep::ReaderInput;
            break;
          } else if (std::getenv("CROSSINK_READING_TEST_ALL")) {
            // Sync Books walks the Library index, not a folder.
            library::BuildStats stats;
            if (!library::buildLibraryIndex("/", stats)) fail("Cannot build Sync Books Library fixture");
            // An indexed book deleted afterwards is skipped, not a failure.
            if (!Storage.remove("/read-sibling/outside.epub")) fail("Cannot remove indexed fixture book");
            if (std::getenv("CROSSINK_READING_TEST_STATS_ENTRY")) {
              // Reading Stats asks first, closes, then Sync Reading Stats replaces the stack.
              activityManager.pushActivity(std::make_unique<StatsParentSmokeActivity>(renderer, mappedInputManager));
              inputScript.clear();
              scriptIndex = 0;
              inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
              inputScript.push_back(render("Reading stats before Sync Reading Stats", 5));
              addTap(MappedInputManager::Button::Confirm);
              inputScript.push_back(render("Sync Reading Stats confirmation", 5));
              inputScript.push_back(assertActivity("Confirmation"));
              addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
              addTap(MappedInputManager::Button::Confirm);
              inputScript.push_back(render("Sync Reading Stats from Reading Stats", 100));
              inputScript.push_back(assertActivity("StatsUpload"));
              addTap(MappedInputManager::Button::Back);
              inputScript.push_back(assertActivity("Home"));
              step = SmokeStep::ReaderInput;
              break;
            }
            activityManager.replaceActivity(std::make_unique<StatsUploadActivity>(renderer, mappedInputManager));
          } else {
            // Bulk sync screens follow the reader orientation setting.
            if (std::getenv("CROSSINK_READING_TEST_LANDSCAPE"))
              SETTINGS.orientation = CrossPointSettings::LANDSCAPE_CCW;
            activityManager.replaceActivity(
                std::make_unique<StatsUploadActivity>(renderer, mappedInputManager, "/read"));
          }
          inputScript.clear();
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
          if (currentBook) {
            inputScript.push_back(render("Current book combined sync", 40));
            step = SmokeStep::ReaderInput;
            break;
          }
          inputScript.push_back(render("Folder upload confirmation", 5));
          if (std::getenv("CROSSINK_READING_TEST_EXIT_HELD")) {
            // Smart sync with no prompts: holding Exit once the run starts stops it.
            addTap(MappedInputManager::Button::Confirm);
            inputScript.push_back(press(MappedInputManager::Button::Back));
            inputScript.push_back(render("Folder sync held Exit while running", 25));
            inputScript.push_back(release(MappedInputManager::Button::Back));
            inputScript.push_back(render("After held Exit", 5));
            inputScript.push_back(assertActivity("Home"));
            step = SmokeStep::ReaderInput;
            break;
          }
          if (!std::getenv("CROSSINK_READING_TEST_CANCEL")) {
            addTap(MappedInputManager::Button::Confirm);
            if (std::getenv("CROSSINK_READING_TEST_ASK")) {
              // Ask on conflicts: only first.epub's differing remote position asks, after
              // the run; second.EPUB has no remote position and uploads without asking.
              for (int book = 0; book < 1; ++book) {
                inputScript.push_back(render("Folder sync choice", 25));
                inputScript.push_back(assertActivity("KOReaderSync"));
                if (std::getenv("CROSSINK_READING_TEST_ASK_CANCEL")) break;
                if (std::getenv("CROSSINK_READING_TEST_ASK_SKIP")) {
                  // Skip book is one step up from the default.
                  addTap(MappedInputManager::Button::Up);
                  inputScript.push_back(render("Folder sync Skip book selected", 5));
                  addTap(MappedInputManager::Button::Confirm);
                  continue;
                }
                if (std::getenv("CROSSINK_READING_TEST_ASK_EXIT_HELD")) {
                  // Upload local while Exit is held: the upload checkpoint stops the batch.
                  addTap(MappedInputManager::Button::Down);
                  inputScript.push_back(press(MappedInputManager::Button::Back));
                  addTap(MappedInputManager::Button::Confirm);
                  inputScript.push_back(render("Folder sync held Exit", 25));
                  inputScript.push_back(release(MappedInputManager::Button::Back));
                  break;
                }
                addTap(MappedInputManager::Button::Confirm);
              }
            }
            inputScript.push_back(render("Folder upload result", 100));
            if (std::getenv("CROSSINK_READING_TEST_SKIP_FAILED") || std::getenv("CROSSINK_READING_TEST_ERROR")) {
              // Failed books never stop the run: it ends on the summary, which lists them.
              inputScript.push_back(assertActivity("StatsUpload"));
            }
          }
          if (std::getenv("CROSSINK_READING_TEST_DONE_TOUCH")) {
#if CROSSINK_APP_CAP_TOUCH
            if (!mappedInputManager.hasTouchHardware()) fail("Touch Back test requires a touch simulator");
            const auto area = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
            const int x = area.x + area.width / 2;
            const int y = area.y + area.height - 52;
            inputScript.push_back(touchDown(x, y));
            inputScript.push_back(touchRelease(x, y));
#else
            fail("Touch Back test requires a touch simulator");
#endif
          } else {
            addTap(std::getenv("CROSSINK_READING_TEST_DONE_CONFIRM") ? MappedInputManager::Button::Confirm
                                                                     : MappedInputManager::Button::Back);
          }
          inputScript.push_back(assertActivity("Home"));
          step = SmokeStep::ReaderInput;
          break;
        }
        if (std::getenv("CROSSINK_STATS_TEST_EMPTY_LIBRARY")) {
          library::BuildStats stats;
          if (!Storage.mkdir("/empty-stats-library") || !library::buildLibraryIndex("/empty-stats-library", stats) ||
              stats.books || stats.folders)
            fail("Cannot build empty Library fixture");
          SETTINGS.trackReadingStats = 1;
          WiFi.mode(WIFI_STA);
          WiFi.begin("stats-smoke");
          activityManager.replaceActivity(std::make_unique<StatsUploadActivity>(
              renderer, mappedInputManager, std::string{}, StatsUploadActivity::Scope::ReadingStats));
          inputScript.clear();
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
          inputScript.push_back(render("Empty Library stats upload confirmation", 5));
          addTap(MappedInputManager::Button::Confirm);
          inputScript.push_back(render("Empty Library stats upload result", 100));
          inputScript.push_back({ScriptActionType::CaptureMenuNavigation, MappedInputManager::Button::Down,
                                 "all-time-stats-result", 0, 0, 0});
          addTap(MappedInputManager::Button::Back);
          inputScript.push_back(assertActivity("Home"));
          step = SmokeStep::ReaderInput;
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CSS_SCOPE")) {
          verifyChapterStylesheets();
          LOG_INF("SMOKE", "Simulator smoke test passed: stylesheet scope");
          std::_Exit(0);
        }
#if CROSSINK_SCALABLE_FONTS
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_READER_FONT_LAYOUT")) {
          sdFontSystem.ensureRegistry();
          const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY");
          if (!family) fail("Reader Font layout requires a TTF family");
          std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", family);
          RenderLock lock;
          if (!ReaderDrawerLayoutSmokeTest::verify(
                  lock, [&](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
            fail("Reader Font rows overlapped navigation or became unreachable");
          LOG_INF("SMOKE", "Simulator smoke test passed: reader font layout");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_TEXT_DARKNESS")) {
          if (!ReaderDrawerLayoutSmokeTest::verifyTextDarkness(
                  [&](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
            fail("Text darkness persistence, menu or glyph comparison failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: text darkness");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CSS_TOGGLE")) {
          verifyCssToggle();
          verifyCssPartialRetry();
          LOG_INF("SMOKE", "Simulator smoke test passed: CSS toggle");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_PUBLISHER_FONTS")) {
          verifyPublisherFonts();
          LOG_INF("SMOKE", "Simulator smoke test passed: publisher fonts");
          std::_Exit(0);
        }
#endif
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_RECOVERY")) {
          // A catalog-only fixture: the detail allocation fails before the
          // deliberately invalid font bytes are opened.
          std::filesystem::create_directories("fs_/fonts/Recovery");
          if (!Storage.writeFile("/fonts/Recovery/Recovery_12.cpfont", "catalog fixture"))
            fail("Cannot create font recovery fixture");
          std::strcpy(SETTINGS.sdFontFamilyName, "Recovery");
          SETTINGS.legacySdFontSizeStep = UINT8_MAX;
          SETTINGS.readerFontPointSize = 12;
          int saves = 0;
          sdFontSystem.setSettingsPersistenceCallback([](void* ctx) { ++*static_cast<int*>(ctx); }, &saves);
          sdFontSystem.releaseForNetwork(renderer);
          // Model FontInstaller's direct catalog discovery and subsequent exit.
          sdFontSystem.registry().discover();
          sdFontSystem.releaseRegistry();
          if (sdFontSystem.registry().getFamilyCount() != 0) fail("Installer catalog survived release");
          sdFontSystem.ensureRegistry();
          const auto* summary = sdFontSystem.registry().findSummary("Recovery");
          if (!summary || !summary->files.empty()) fail("Recovery summary not lazy");
          const size_t available = ESP.getFreeHeap();
          if (available <= 4096) fail("Insufficient initial heap for recovery check");
          void* pressure = heap_caps_malloc(available - 4096, MALLOC_CAP_INTERNAL);
          if (!pressure) fail("Cannot inject font detail memory pressure");
          sdFontSystem.ensureLoaded(renderer);
          heap_caps_free(pressure);
          if (std::strcmp(SETTINGS.sdFontFamilyName, "Recovery") != 0 || saves != 0)
            fail("Temporary detail failure erased the reader selection");
          if (!summary->ensureDetails()) fail("Font details did not recover after memory pressure");
          sdFontSystem.ensureLoaded(renderer);
          if (std::strcmp(SETTINGS.sdFontFamilyName, "Recovery") != 0 || saves != 0)
            fail("Unreadable font file erased the reader selection");
          std::strcpy(SETTINGS.sdFontFamilyName, "Missing Recovery Family");
          sdFontSystem.ensureLoaded(renderer);
          if (SETTINGS.sdFontFamilyName[0] || saves != 1) fail("Truly missing family was not cleared");
          sdFontSystem.setSettingsPersistenceCallback(nullptr, nullptr);
          sdFontSystem.releaseRegistry();
          LOG_INF("SMOKE", "Simulator smoke test passed: font recovery");
          std::_Exit(0);
        }
#if CROSSINK_APP_CAP_TOUCH
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_CHAPTER_WRAP")) {
          RenderLock lock;
          if (!ReaderDrawerLayoutSmokeTest::verifyFrontlightChapterWrap(
                  lock, [](const std::string& name) { captureStatusBarScreen(name.c_str()); }))
            fail("Frontlight chapter wrapping failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: frontlight chapter wrap");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SETTINGS_TAB_SWIPES")) {
          RenderLock lock;
          if (!ReaderDrawerLayoutSmokeTest::verifySettingsTabSwipes(lock)) fail("Settings tab swipes failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: settings tab swipes");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SETTINGS_BACK")) {
          RenderLock lock;
          const auto capture = [](const std::string& name) { captureStatusBarScreen(name.c_str()); };
          if (!ReaderDrawerLayoutSmokeTest::verifySettingsBackZones(lock, capture)) fail("Settings back zone failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: settings back zones");
          std::_Exit(0);
        }
#endif
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_INTERVAL_LAYOUT")) {
          verifyIntervalLayout();
          LOG_INF("SMOKE", "Simulator smoke test passed: interval layout");
          std::_Exit(0);
        }
#if CROSSINK_APP_DEVICE_METALIO_PLUS
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SETTINGS_TABS")) {
          verifyMetalioSettingsTabs();
          LOG_INF("SMOKE", "Simulator smoke test passed: Metalio Settings categories");
          std::_Exit(0);
        }
#endif
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_PAGE_TURN_DIRECTIONS")) {
          verifyPageTurnHelpLayout();
          verifyPageTurnDirections();
          LOG_INF("SMOKE", "Simulator smoke test passed: page turn directions");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_MENU_ORIENTATION")) {
          verifyMenuOrientation();
          LOG_INF("SMOKE", "Simulator smoke test passed: menu orientation");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_GESTURE_SHORTCUTS")) {
          verifyGestureShortcutChanges();
          verifyReaderControlsSettings();
          verifyMixedPageGestures();
          verifySideButtonMigrationAndInput();
          LOG_INF("SMOKE", "Simulator smoke test passed: gesture shortcuts");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_CACHE_IDENTITY")) {
          verifyFontCacheIdentity();
          LOG_INF("SMOKE", "Simulator smoke test passed: font cache identity");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_C3_FONT_SIZES")) {
          verifyBitmapFontSizes();
          LOG_INF("SMOKE", "Simulator smoke test passed: bitmap font sizes");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_DICTIONARY_PAGING")) {
          RenderLock lock;
          const auto capture = [&](const std::string& name) { captureStatusBarScreen(name.c_str()); };
          if (!DictionaryPagingSmokeTest::run(lock, capture)) fail("Dictionary power-button paging failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: dictionary power-button paging");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_DICTIONARY")) verifyDictionaryElisions();
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CHAPTER_PERCENTAGE")) {
          RenderLock lock;
          const auto capture = [&](const std::string& name) { captureStatusBarScreen(name.c_str()); };
          if (!StatusBarFeatureSmokeTest::chapterPercentage(lock, capture)) fail("Chapter percentage controls failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: chapter percentage");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CENTERED_STATUS_BAR")) {
          RenderLock lock;
          const auto capture = [&](const std::string& name) { captureStatusBarScreen(name.c_str()); };
          if (!StatusBarFeatureSmokeTest::centeredBar(lock, capture)) fail("Centered status bar settings failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: centered status bar");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_BATTERY_ICON")) {
          RenderLock lock;
          verifyBatteryLevel();
          LOG_INF("SMOKE", "Simulator smoke test passed: battery icon");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_LIST_FOCUS")) {
          RenderLock lock;
          const auto capture = [&](const std::string& name) { captureStatusBarScreen(name.c_str()); };
          if (!StatusBarFeatureSmokeTest::listFocus(lock, capture, std::getenv("CROSSINK_SIMULATOR_LIST_NOTES")))
            fail("Status bar option list lost focus");
          LOG_INF("SMOKE", "Simulator smoke test passed: status bar list focus");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_FEATURE")) {
          verifyStatusBarFeature();
          LOG_INF("SMOKE", "Simulator smoke test passed: status bar feature");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BARS")) {
          verifyStatusBarSettings();
          SETTINGS.clockDateHasBeenSynced = true;
          SETTINGS.dateFormat = CrossPointSettings::DATE_FORMAT_YEAR_MONTH_DAY_NUMERIC;
          SETTINGS.dateSeparator = CrossPointSettings::DATE_SEPARATOR_HYPHEN;
          SETTINGS.displayStatusBar.slots = {ReaderStatusBarItem::Clock, ReaderStatusBarItem::Date,
                                             ReaderStatusBarItem::Battery};
          activityManager.replaceActivity(
              std::make_unique<StatusBarSettingsActivity>(renderer, mappedInputManager, false, false, true));
          queueStep("Display status bar editor", SmokeStep::StatusBarEditor, 4);
          break;
        }

        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_HOME_COVER_MENUS")) verifyHomeCoverMenus();

        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_HOME_THEMES")) {
          if (!mappedInputManager.hasHomeKey() || !mappedInputManager.hasTouchHardware())
            fail("Home theme regression requires the X4 Pro simulator");
          for (const char* path : {"/books/theme-first.txt", "/books/theme-second.txt"}) {
            if (!Storage.writeFile(path, "Home theme fixture")) fail("Cannot create Home theme fixture");
            RECENT_BOOKS.addOrUpdateBook(path, path, {}, {}, RecentBook::CoverState::Missing);
          }
          SETTINGS.uiTheme = CrossPointSettings::LYRA_CAROUSEL;
          SETTINGS.uiScale = CrossPointSettings::UI_SCALE_SMALL;
          UITheme::getInstance().reload();
          homeThemeBookPath = "/books/theme-first.txt";
          activityManager.replaceActivity(std::make_unique<HomeActivity>(
              renderer, mappedInputManager, HomeMenuItem::NONE, HalDisplay::FAST_REFRESH, homeThemeBookPath));
          queueStep("Initial carousel Home", SmokeStep::ThemeHome, 8);
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_LAYOUT")) {
          if (!mappedInputManager.hasHomeKey() || !mappedInputManager.hasTouchHardware())
            fail("Frontlight layout regression requires the X4 Pro simulator");
          activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
          queueStep("Frontlight layout reader", SmokeStep::FrontlightLayout, 12);
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CHARGE_PREPARATION")) {
          verifyChargePreparation();
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SD_DEBUG_LOG")) {
          verifySdDebugLog();
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_WIFI_POWER")) {
          verifyWifiTransmitPowerSettings();
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_IMAGE_DISPLAY")) {
          if (!ReaderDrawerLayoutSmokeTest::verifyImageDisplay(captureStatusBarScreen))
            fail("Combined image display settings, reader choices or persistence failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: combined image display settings and persistence");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_INDEXING_POLICY")) {
          verifyIndexingPolicy();
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_TILT_SETTINGS")) {
          verifyTiltPageTurnSettings();
          std::_Exit(0);
        }
        if (const auto* path = std::getenv("CROSSINK_SIMULATOR_SMOKE_IMAGE_ZOOM")) {
          using B = MappedInputManager::Button;
          SETTINGS.quickActionSlots[0] = CrossPointSettings::ZOOM_IMAGE;
          if (!EpubReaderCompletionSmokeTest::zoomPopupKeepsPage()) fail("Quick Actions lost the image");
          captureStatusBarScreen("zoom-popup");
          ButtonImageZoomActivity viewer(renderer, mappedInputManager, ImageBlock(path, "", 320, 480));
          viewer.onEnter();
          const auto show = [&](const char* name) {
            RenderLock lock;
            viewer.render(std::move(lock));
            captureStatusBarScreen(name);
          };
          const auto press = [&](B button) {
            mappedInputManager.simulatorInjectRelease(button);
            viewer.loop();
            mappedInputManager.simulatorClearInputFrame();
          };
          show("zoom-2");
          press(B::Right);
          press(B::Down);
          show("zoom-pan");
          press(B::Confirm);
          show("zoom-3");
          press(B::Confirm);
          show("zoom-4");
          press(B::Back);
          show("zoom-back");
          viewer.onExit();
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_ROTATE_SHORTCUTS")) {
          verifyRotateShortcutPickers();
          verifyUpDownShortcutAvailability();
          if (std::getenv("CROSSINK_SIMULATOR_SMOKE_ROTATE_WEB")) {
            // Serve the production page/API for an external browser round-trip check.
            WiFi.mode(WIFI_AP);
            auto server = std::make_unique<CrossPointWebServer>();
            server->begin();
            if (!server->isRunning()) fail("Shortcut web test server did not start");
            const auto started = millis();
            while (millis() - started < 240000) {
              server->handleClient();
              delay(5);
            }
            server->stop();
          }
          std::_Exit(0);
        }
        verifyStatusBarTextSizes();
        verifyLoadingPopupBackdrop();
        verifyCachedHomeProgressMigration();
        if (!CrossPointSettings::verifySleepTimeoutMigrationContract()) {
          fail("Sleep timeout migration contract failed");
        }
        if (!CrossPointSettings::verifySleepScreenMigrationContract()) {
          fail("Sleep screen migration contract failed");
        }
        if (!SimulatorHomeKeyInput::verifyTimingContract()) {
          fail("Simulator Home key timing contract failed");
        }
        verifyUpDownShortcutAvailability();
        verifySideButtonMigrationAndInput();
        verifyReaderControlsSettings();
        verifyStatusBarSettings();
        verifyMixedPageGestures();
#if CROSSINK_SCALABLE_FONTS
        verifyBlockFontSizes(sdFontSystem.ensureBuiltInReaderFont(renderer));
        if (const char* family = std::getenv("CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY")) {
          // Exercise the production registry, adapter, size cache, and dictionary
          // handoff before the normal reader navigation smoke sequence.
          sdFontSystem.ensureRegistry();
          sdFontSystem.releaseRegistry();
          sdFontSystem.ensureRegistry();
          for (const auto& summary : sdFontSystem.registry().getFamilies()) {
            if (!summary.files.empty()) fail("Font names eagerly loaded detail paths");
          }
          const auto* info = sdFontSystem.registry().findFamily(family);
          if (!info || !info->isScalable()) fail("TTF family not discovered: %s", family);
          const auto picker = buildFontFamilySetting(&sdFontSystem.registry());
          const std::string expectedLabel = std::string(family) + " (8-22pt)";
          const auto item = std::find(picker.enumStringValues.begin(), picker.enumStringValues.end(), expectedLabel);
          if (item == picker.enumStringValues.end()) fail("TTF family missing from picker: %s", family);
          picker.valueSetter(static_cast<uint8_t>(item - picker.enumStringValues.begin()));
          if (std::strcmp(SETTINGS.sdFontFamilyName, family) != 0) fail("TTF picker selected the wrong family");
          SETTINGS.readerFontPointSize = 12;
          sdFontSystem.ensureLoaded(renderer);
          const int original = SETTINGS.getReaderFontId();
          verifyBlockFontSizes(original);
          const TtfRenderProfile initialProfile = TTF_RENDER_PROFILES.profileFor(family);
          TtfRenderProfile nativeProfile = initialProfile;
          nativeProfile.hinting = 1;  // TtfRenderProfile: Native
          nativeProfile.interpreter = 0;
          if (!TTF_RENDER_PROFILES.setProfile(family, nativeProfile)) fail("TTF native profile was not persisted");
          if (!sdFontSystem.reloadActiveScalableFamily(renderer, family)) fail("TTF native profile reload failed");
          const int nativeId = SETTINGS.getReaderFontId();
          if (nativeId == original || nativeId == SETTINGS.getBuiltInReaderFontId())
            fail("TTF native profile did not replace the resident font identity");
          if (!TTF_RENDER_PROFILES.setProfile(family, initialProfile)) fail("TTF initial profile was not restored");
          if (!sdFontSystem.reloadActiveScalableFamily(renderer, family)) fail("TTF initial profile reload failed");
          if (SETTINGS.getReaderFontId() != original) fail("TTF profile round trip changed font identity");
          if (ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Resident TTF family incorrectly requests loading feedback");
          }
          sdFontSystem.releaseLoadedFont(renderer);
          if (!ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Released TTF family suppressed loading feedback");
          }
          sdFontSystem.ensureLoaded(renderer);
          if (ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Reloaded TTF family incorrectly requests loading feedback");
          }
          sdFontSystem.releaseRegistry();
          if (!ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Released TTF catalog suppressed loading feedback");
          }
          sdFontSystem.ensureRegistry();
          if (ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Reloaded TTF catalog incorrectly requests loading feedback");
          }
          sdFontSystem.markRegistryDirty();
          if (!ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Dirty TTF family suppressed loading feedback");
          }
          sdFontSystem.ensureLoaded(renderer);
          if (ReaderUtils::shouldShowFontPreviewLoading(family)) {
            fail("Reloaded dirty TTF family incorrectly requests loading feedback");
          }
          SETTINGS.readerFontPointSize = 22;
          sdFontSystem.releaseRegistry();
          if (ReaderUtils::changeReaderFontSizeWithFeedback(renderer, true, FontSizeStepMode::Clamp) ||
              SETTINGS.readerFontPointSize != 22)
            fail("Cold resize at maximum size did not remain clamped");
          SETTINGS.readerFontPointSize = 12;
          sdFontSystem.releaseRegistry();
          if (!ReaderUtils::changeReaderFontSizeWithFeedback(renderer, true, FontSizeStepMode::Clamp) ||
              SETTINGS.readerFontPointSize != 13)
            fail("Resize did not lazily reload indexed SD sizes");
          sdFontSystem.ensureLoaded(renderer);
          if (!ReaderUtils::changeReaderFontSizeWithFeedback(renderer, false, FontSizeStepMode::Clamp) ||
              SETTINGS.readerFontPointSize != 12)
            fail("Reverse resize did not use indexed sizes");
          sdFontSystem.ensureLoaded(renderer);
          if (original == SETTINGS.getBuiltInReaderFontId()) fail("TTF activation fell back");
          for (uint8_t points : {uint8_t(14), uint8_t(12)}) {
            SETTINGS.readerFontPointSize = points;
            sdFontSystem.ensureLoaded(renderer);
            if (SETTINGS.getReaderFontId() == SETTINGS.getBuiltInReaderFontId()) fail("TTF size activation failed");
          }
          if (SETTINGS.getReaderFontId() != original) fail("TTF size identity changed on reuse");
          if (std::getenv("CROSSINK_SIMULATOR_SMOKE_ISOLATED_FONTS")) {
            // A clean resize must use resident metadata, even with the cache temporarily unavailable.
            namespace fs = std::filesystem;
            fs::rename("fs_/.crosspoint/font-catalog.bin", "fs_/.crosspoint/font-catalog.saved");
            if (!ReaderUtils::changeReaderFontSizeWithFeedback(renderer, true, FontSizeStepMode::Clamp))
              fail("Clean resize failed");
            sdFontSystem.ensureLoaded(renderer);
            if (fs::exists("fs_/.crosspoint/font-catalog.bin")) fail("Clean resize reread/rebuilt the index");
            fs::rename("fs_/.crosspoint/font-catalog.saved", "fs_/.crosspoint/font-catalog.bin");
            if (!ReaderUtils::changeReaderFontSizeWithFeedback(renderer, false, FontSizeStepMode::Clamp))
              fail("Clean reverse resize failed");
            sdFontSystem.ensureLoaded(renderer);
          }
          const auto dictionary = sdFontSystem.activateDictionaryFont(renderer, family, 16);
          if (!dictionary.usingDictionaryFont) fail("TTF dictionary activation failed");
          if (sdFontSystem.restoreReaderFont(renderer) != original) fail("TTF reader restoration changed identity");
          // Cold dictionary activation has no persistent book-layout identity.
          // Restoring that same family must rebuild its normal reader identity.
          sdFontSystem.releaseLoadedFont(renderer);
          const auto temporaryDictionary = sdFontSystem.activateDictionaryFont(renderer, family, 12);
          if (!temporaryDictionary.usingDictionaryFont || temporaryDictionary.fontId == original)
            fail("Cold TTF dictionary did not use a temporary identity");
          const auto reusedDictionary = sdFontSystem.activateDictionaryFont(renderer, family, 12);
          if (reusedDictionary.fontId != temporaryDictionary.fontId)
            fail("Active TTF dictionary family was not reused");
          if (sdFontSystem.restoreReaderFont(renderer) != original)
            fail("Temporary dictionary identity escaped into reader restoration");
          sdFontSystem.releaseLoadedFont(renderer);
          if (!sdFontSystem.activateDictionaryFont(renderer, family, 12).usingDictionaryFont)
            fail("Cold TTF dictionary reload failed");
          sdFontSystem.ensureLoaded(renderer);
          if (SETTINGS.getReaderFontId() != original)
            fail("Reader ensureLoaded reused a temporary dictionary identity");
          sdFontSystem.releaseLoadedFont(renderer);
          sdFontSystem.ensureLoaded(renderer);
          if (SETTINGS.getReaderFontId() != original) fail("TTF reload changed identity");
          if (std::getenv("CROSSINK_SIMULATOR_SMOKE_ISOLATED_FONTS")) {
            namespace fs = std::filesystem;
            // The runner provides disposable copies; never mutate a user's SD tree.
            const auto* current = sdFontSystem.registry().findFamily(family);
            const std::string firstPath = "fs_" + current->files.front().path;
            fs::copy("fs_/fonts", "fs_/font-smoke-backup", fs::copy_options::recursive);
            sdFontSystem.releaseLoadedFont(renderer);
            // Budget failures must preserve selection, release partial faces,
            // and permit a subsequent valid load without stale renderer IDs.
            const auto originalBytes = fs::file_size(firstPath);
            fs::resize_file(firstPath, HalScalableFont::MaxFileBytes + 1);
            sdFontSystem.ensureLoaded(renderer);
            if (SETTINGS.getReaderFontId() != SETTINGS.getBuiltInReaderFontId() ||
                std::strcmp(SETTINGS.sdFontFamilyName, family) != 0)
              fail("Oversized TTF file did not preserve selection and fall back");
            fs::resize_file(firstPath, originalBytes);
            if (current->files.size() == 4) {
              for (const auto& face : current->files) fs::resize_file("fs_" + face.path, HalScalableFont::MaxFileBytes);
              sdFontSystem.ensureLoaded(renderer);
              if (SETTINGS.getReaderFontId() != SETTINGS.getBuiltInReaderFontId() ||
                  std::strcmp(SETTINGS.sdFontFamilyName, family) != 0)
                fail("Oversized TTF family did not preserve selection and fall back");
              for (const auto& face : current->files) {
                const fs::path target = "fs_" + face.path;
                const auto backup = fs::path("fs_/font-smoke-backup") / fs::relative(target, "fs_/fonts");
                fs::copy_file(backup, target, fs::copy_options::overwrite_existing);
              }
            }
            sdFontSystem.ensureLoaded(renderer);
            if (SETTINGS.getReaderFontId() != original) fail("TTF budget failure did not recover");
            sdFontSystem.releaseLoadedFont(renderer);
            {
              std::ofstream changed(firstPath, std::ios::binary | std::ios::app);
              changed.put('X');
            }
            sdFontSystem.markRegistryDirty();
            sdFontSystem.refreshIfDirty();  // A picker must not consume the active-font reload signal.
            sdFontSystem.ensureLoaded(renderer);
            if (SETTINGS.getReaderFontId() == original ||
                SETTINGS.getReaderFontId() == SETTINGS.getBuiltInReaderFontId())
              fail("TTF replacement did not change content identity");
            sdFontSystem.releaseLoadedFont(renderer);
            // Reproduce the source location without interpreting font metadata as a path.
            const fs::path sourceFolder = fs::path(firstPath).parent_path();
            const fs::path duplicateFolder = sourceFolder == fs::path("fs_/fonts")
                                                 ? fs::path("fs_/.fonts")
                                                 : fs::path("fs_/.fonts") / sourceFolder.filename();
            fs::create_directories(duplicateFolder);
            fs::copy_file(firstPath, duplicateFolder / "duplicate.ttf", fs::copy_options::overwrite_existing);
            constexpr const char* separateFamily = "TTF Smoke Separate Family";
            const fs::path separateFolder = fs::path("fs_/fonts") / separateFamily;
            fs::create_directories(separateFolder);
            fs::copy_file(firstPath, separateFolder / "same-metadata.ttf");
            sdFontSystem.markRegistryDirty();
            sdFontSystem.refreshIfDirty();
            if (!sdFontSystem.registry().findFamily(separateFamily)) fail("TTF folder name was ignored");
            FontInstaller installer(sdFontSystem.registry());
            if (installer.deleteFamily(family) != FontInstaller::Error::OK) fail("TTF family deletion failed");
            sdFontSystem.markRegistryDirty();
            sdFontSystem.ensureLoaded(renderer);
            sdFontSystem.refreshIfDirty();
            if (sdFontSystem.registry().findFamily(family) || SETTINGS.sdFontFamilyName[0])
              fail("Deleted TTF family reappeared from duplicate files");
            if (!sdFontSystem.registry().findFamily(separateFamily) ||
                !fs::exists(separateFolder / "same-metadata.ttf"))
              fail("Deleting TTF family removed a different folder with the same metadata");
            fs::remove_all("fs_/fonts");
            fs::rename("fs_/font-smoke-backup", "fs_/fonts");
            sdFontSystem.markRegistryDirty();
            std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", family);
            sdFontSystem.ensureLoaded(renderer);
            if (SETTINGS.getReaderFontId() != original) fail("Restored TTF content changed identity");
            LOG_INF("SMOKE", "TTF replacement, duplicate deletion and restoration passed");
          }
          LOG_INF("SMOKE", "TTF discovery, size reuse, dictionary and reload passed");
        }
#endif
        applyRequestedTheme();
        homeReaderReaderKind = 0;
        homeReaderCancelledMask = 0;
        homeReaderConfirmationAccepted = false;
        activityManager.replaceActivity(std::make_unique<HomeReaderSmokeActivity>(
            homeReaderSmokeReaderName(homeReaderReaderKind), true, renderer, mappedInputManager, true));
        queueStep("Home/Reader reader owner", SmokeStep::HomeReaderReader);
        break;

      case SmokeStep::HomeReaderReader:
        homeReaderSmokeReader = activityManager.simulatorCurrentActivity();
        if (!homeReaderSmokeReader || !homeReaderSmokeReader->isBookReaderActivity()) {
          fail("Home/Reader smoke reader did not become current");
        }
        homeReaderCancelledMask = 0;
        homeReaderSmokeReader->startActivityForResult(
            std::make_unique<HomeReaderSmokeActivity>("ReaderMenu", true, renderer, mappedInputManager),
            [this](const ActivityResult& result) {
              if (!result.isCancelled) fail("Home/Reader confirmed the first nested menu");
              homeReaderCancelledMask |= 1;
            });
        queueStep("Home/Reader nested menu", SmokeStep::HomeReaderNested);
        break;

      case SmokeStep::HomeReaderNested:
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<HomeReaderSmokeActivity>("NestedSettings", false, renderer, mappedInputManager),
            [this](const ActivityResult& result) {
              if (!result.isCancelled) fail("Home/Reader confirmed nested settings");
              homeReaderCancelledMask |= 2;
            });
        queueStep("Home/Reader destructive confirmation", SmokeStep::HomeReaderConfirmation);
        break;

      case SmokeStep::HomeReaderConfirmation:
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<HomeReaderSmokeActivity>("Confirmation", false, renderer, mappedInputManager),
            [this](const ActivityResult& result) {
              homeReaderConfirmationAccepted = !result.isCancelled;
              homeReaderCancelledMask |= 4;
            });
        queueStep("Home/Reader trigger", SmokeStep::HomeReaderTrigger);
        break;

      case SmokeStep::HomeReaderTrigger:
        if (!activityManager.handleShortcutAction(CrossPointSettings::HOME_READER) ||
            !activityManager.handleShortcutAction(CrossPointSettings::HOME_READER)) {
          fail("Repeated Home/Reader press was not consumed");
        }
        queueStep("Home/Reader unwound to reader", SmokeStep::HomeReaderUnwound);
        break;

      case SmokeStep::HomeReaderUnwound:
        if (activityManager.simulatorCurrentActivity() != homeReaderSmokeReader || homeReaderCancelledMask != 7 ||
            homeReaderConfirmationAccepted) {
          fail("Home/Reader did not cancel every nested screen back to the existing reader");
        }
        if (!activityManager.handleShortcutAction(CrossPointSettings::HOME_READER)) {
          fail("Home/Reader from the reader was not consumed");
        }
        queueStep("Home/Reader reader to Home", SmokeStep::HomeReaderReturnedHome);
        break;

      case SmokeStep::HomeReaderReturnedHome: {
        if (!activityManager.isHomeActivity()) fail("Home/Reader from the reader did not return Home");
        Activity* const homeBeforeNoOp = activityManager.simulatorCurrentActivity();
        if (!activityManager.handleShortcutAction(CrossPointSettings::HOME_READER) ||
            activityManager.simulatorCurrentActivity() != homeBeforeNoOp) {
          fail("Home/Reader was not a no-op on Home");
        }
        if (++homeReaderReaderKind < 3) {
          activityManager.replaceActivity(std::make_unique<HomeReaderSmokeActivity>(
              homeReaderSmokeReaderName(homeReaderReaderKind), true, renderer, mappedInputManager, true));
          queueStep("Home/Reader next reader type", SmokeStep::HomeReaderReader);
        } else {
          activityManager.simulatorCurrentActivity()->startActivityForResult(
              std::make_unique<HomeReaderSmokeActivity>("Settings", false, renderer, mappedInputManager),
              [](const ActivityResult&) {});
          queueStep("Home/Reader non-reader parent", SmokeStep::HomeReaderNonReaderParent);
        }
        break;
      }

      case SmokeStep::HomeReaderNonReaderParent:
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<HomeReaderSmokeActivity>("Browser", false, renderer, mappedInputManager),
            [](const ActivityResult&) {});
        queueStep("Home/Reader non-reader nested", SmokeStep::HomeReaderNonReaderNested);
        break;

      case SmokeStep::HomeReaderNonReaderNested:
        if (!activityManager.handleShortcutAction(CrossPointSettings::HOME_READER) ||
            !activityManager.handleShortcutAction(CrossPointSettings::HOME_READER)) {
          fail("Home/Reader outside a reader was not consumed");
        }
        queueStep("Home/Reader non-reader to Home", SmokeStep::HomeReaderNonReaderHome);
        break;

      case SmokeStep::HomeReaderNonReaderHome:
        if (!activityManager.isHomeActivity()) fail("Home/Reader from non-reader menus did not return Home");
        activityManager.replaceActivity(
            std::make_unique<HomeReaderSmokeActivity>("EpubReader", true, renderer, mappedInputManager, true));
        queueStep("Back/Home regression reader", SmokeStep::BackHomeReader);
        break;

      case SmokeStep::BackHomeReader:
        backHomeChildCancelled = false;
        activityManager.simulatorCurrentActivity()->startActivityForResult(
            std::make_unique<HomeReaderSmokeActivity>("ReaderMenu", false, renderer, mappedInputManager),
            [this](const ActivityResult& result) { backHomeChildCancelled = result.isCancelled; });
        queueStep("Back/Home nested menu", SmokeStep::BackHomeNested);
        break;

      case SmokeStep::BackHomeNested:
        if (!activityManager.handleShortcutAction(CrossPointSettings::BACK_HOME))
          fail("Back/Home did not handle nested reader menu");
        queueStep("Back/Home returned one level", SmokeStep::BackHomeReturnedReader);
        break;

      case SmokeStep::BackHomeReturnedReader:
        if (!activityManager.simulatorCurrentActivity()->isReaderActivity() || !backHomeChildCancelled) {
          fail("Back/Home no longer pops exactly one canceled nested activity");
        }
        if (!activityManager.handleShortcutAction(CrossPointSettings::BACK_HOME))
          fail("Back/Home did not return from the reader");
        queueStep("Back/Home returned Home", SmokeStep::BackHomeReturnedHome);
        break;

      case SmokeStep::BackHomeReturnedHome:
        if (!activityManager.isHomeActivity()) fail("Back/Home from the reader did not return Home");
        savedNavigationMenu = SETTINGS.longPressMenuAction;
        savedNavigationBack = SETTINGS.longPressBackAction;
        navigationLongPass = deviceUsesMetalioFrontButtons() ? 2 : 0;
        activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
        queueStep("Navigation long-press reader", SmokeStep::NavigationLongReader, 8);
        break;

      case SmokeStep::NavigationLongReader: {
        if (!activityManager.isCurrentActivityNamed("EpubReader")) fail("Navigation long-press reader did not open");
        const bool back = navigationLongPass >= 2;
        const bool homeReader = navigationLongPass % 2 != 0;
        SETTINGS.longPressMenuAction = back         ? CrossPointSettings::LONG_MENU_OFF
                                       : homeReader ? CrossPointSettings::LONG_MENU_HOME_READER
                                                    : CrossPointSettings::LONG_MENU_BACK_HOME;
        SETTINGS.longPressBackAction =
            back ? homeReader ? CrossPointSettings::LONG_MENU_HOME_READER : CrossPointSettings::LONG_MENU_BACK_HOME
                 : CrossPointSettings::LONG_MENU_OFF;
        mappedInputManager.simulatorInjectPress(back ? MappedInputManager::Button::Back
                                                     : MappedInputManager::Button::Confirm);
        navigationPressAt = millis();
        step = SmokeStep::NavigationLongHeld;
        break;
      }

      case SmokeStep::NavigationLongHeld:
        if (millis() - navigationPressAt < 1400) break;
        if (!activityManager.isHomeActivity())
          fail("Navigation hold did not return Home (pass %u)", navigationLongPass);
        navigationExpected = activityManager.simulatorCurrentActivity();
        mappedInputManager.simulatorInjectRelease(navigationLongPass >= 2 ? MappedInputManager::Button::Back
                                                                          : MappedInputManager::Button::Confirm);
        queueStep("Navigation release consumed", SmokeStep::NavigationLongReleased);
        break;

      case SmokeStep::NavigationLongReleased: {
        if (activityManager.simulatorCurrentActivity() != navigationExpected)
          fail("Navigation release leaked into the destination screen (pass %u)", navigationLongPass);
        if (++navigationLongPass < 4) {
          activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
          queueStep("Next navigation long-press", SmokeStep::NavigationLongReader, 8);
        } else {
          SETTINGS.longPressMenuAction = savedNavigationMenu;
          SETTINGS.longPressBackAction = savedNavigationBack;
          activityManager.replaceActivity(
              std::make_unique<NavigationPickerSmokeActivity>(renderer, mappedInputManager));
          queueStep("Navigation shortcut picker", SmokeStep::NavigationPicker);
        }
        break;
      }

      case SmokeStep::NavigationPicker:
        if (const char* path = std::getenv("CROSSINK_SIMULATOR_SMOKE_NAVIGATION_CAPTURE")) {
          FILE* image = std::fopen(path, "wb");
          if (!image) fail("Cannot create navigation picker capture");
          RenderLock lock;
          const int width = renderer.getScreenWidth();
          const int height = renderer.getScreenHeight();
          std::fprintf(image, "P5\n%d %d\n255\n", width, height);
          for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) std::fputc(renderer.isPixelBlack(x, y) ? 0 : 255, image);
          }
          std::fclose(image);
        }
        LOG_INF("SMOKE", "Navigation catalogs, persistence, nested menus, holds and releases passed");
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_NAVIGATION_ONLY")) {
          LOG_INF("SMOKE", "Simulator smoke test passed: navigation shortcuts");
          std::_Exit(0);
        }
        activityManager.goHome();
        queueStep("Home", SmokeStep::Home);
        break;

      case SmokeStep::Home:
        activityManager.goToFileBrowser("/books");
        queueStep("File Browser", SmokeStep::FileBrowser);
        break;

      case SmokeStep::FileBrowser:
#if CROSSINK_APP_CAP_TOUCH
        if (mappedInputManager.hasTouchHardware()) {
          buildFileBrowserInputScript();
          step = SmokeStep::ReaderInput;
          break;
        }
#endif
        prepareRecentLibrary();
        activityManager.goToLibrary();
        queueStep("Recent Library", SmokeStep::RecentLibrary);
        break;

      case SmokeStep::FileBrowserSettings:
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_SYNC")) {
          if (!mappedInputManager.hasHomeKey()) fail("Frontlight sync regression requires X4 Pro simulator");
          LOG_INF("SMOKE", "Frontlight sync: stats on/off menu and dispatch checks passed");
          step = SmokeStep::Done;
          break;
        }
        prepareRecentLibrary();
        activityManager.goToLibrary();
        queueStep("Recent Library", SmokeStep::RecentLibrary);
        break;

      case SmokeStep::RecentLibrary: {
        RenderLock lock;
        auto* activity = static_cast<LibraryActivity*>(activityManager.simulatorCurrentActivity());
        if (Storage.exists(library::libraryIndexPath()) || !library::libraryIndexNeedsRefresh())
          fail("Recently Opened built the missing Library index");
        RecentBook book;
        if (activity->simulatorRowCount() != 18 || !activity->simulatorReadBook(0, book) ||
            book.path != "/books/recent-smoke-19.txt")
          fail("Recent Library did not show bounded history in newest-first order");
        activity->simulatorSetView(4, false);
        if (!activity->simulatorReadBook(0, book) || book.path != "/books/recent-smoke-2.txt")
          fail("Recent Library did not reverse history");
        activity->simulatorSetView(4, true, "Author 19");
        if (activity->simulatorRowCount() != 1 || !activity->simulatorReadBook(0, book) ||
            book.path != "/books/recent-smoke-19.txt")
          fail("Recent Library author search failed");
        SETTINGS.libraryShowTxt = 0;
        activity->simulatorSetView(4, true);
        if (activity->simulatorRowCount() != 0) fail("Recent Library file filter failed");
        SETTINGS.libraryShowTxt = 1;
        SETTINGS.libraryUseMetadata = 0;
        activity->simulatorSetView(4, true, "recent-smoke-19");
        if (activity->simulatorRowCount() != 1 || !activity->simulatorReadBook(0, book) ||
            book.title != "recent-smoke-19" || !book.author.empty())
          fail("Recent Library filename display/search failed");
        SETTINGS.libraryUseMetadata = 1;
        // An unreadable index must also be irrelevant to a history refresh.
        if (!Storage.writeFile(library::libraryIndexPath(), "broken")) fail("Cannot write broken index fixture");
        activity->simulatorSetView(4, true);
        activity->simulatorRefresh();
        FsFile broken;
        if (!Storage.openFileForRead("SMOKE", library::libraryIndexPath(), broken)) fail("Missing broken index");
        const auto brokenSize = broken.size();
        broken.close();
        if (brokenSize != 6 || !library::libraryIndexNeedsRefresh() || activity->simulatorRowCount() != 18)
          fail("Recent Library refreshed the full index");
        activity->simulatorSetView(1, false);
        activity->simulatorSetView(4, true);
        if (activity->simulatorRowCount() != 18 || !activity->simulatorReadBook(0, book))
          fail("Recent Library stayed unavailable after a failed full scan");
        const char* epubPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
        if (epubPath) {
          const std::string cachePath = Epub(epubPath, "/.crosspoint").getCachePath();
          if (!Storage.exists(cachePath.c_str()) && !Storage.mkdir(cachePath.c_str()))
            fail("Cannot create completed-book cache");
          auto stats = BookReadingStats::load(cachePath);
          stats.isCompleted = true;
          if (!stats.save(cachePath)) fail("Cannot save completed-book fixture");
          RECENT_BOOKS.addOrUpdateBook(epubPath, "Completed smoke book", "", "");
          SETTINGS.libraryHideFinishedBooks = 1;
          activity->simulatorSetView(4, true);
          if (activity->simulatorRowCount() != 17) fail("Recent Library did not hide finished EPUB");
          SETTINGS.libraryHideFinishedBooks = 0;
          activity->simulatorSetView(4, true);
          if (activity->simulatorRowCount() != 18 || !activity->simulatorReadBook(0, book) || book.path != epubPath)
            fail("Recent Library did not restore finished EPUB");
          RECENT_BOOKS.removeByPath(epubPath);
          stats.isCompleted = false;
          if (!stats.save(cachePath)) fail("Cannot restore completed-book fixture");
        }
        for (int i = 0; i < 20; ++i) {
          const std::string path = "/books/recent-smoke-" + std::to_string(i) + ".txt";
          if (!Storage.remove(path.c_str())) fail("Cannot remove recent fixture");
        }
        activity->simulatorRefresh();
        if (activity->simulatorRowCount() != 0) fail("Recent Library did not prune missing books");
        // The builder deliberately retains an unreadable previous index. Remove
        // that fixture before checking a deferred build from a missing index.
        if (!Storage.remove(library::libraryIndexPath())) fail("Cannot remove broken index fixture");
        // Switching to a full-library sort must still build the deferred index.
        activity->simulatorSetView(1, false);
        if (library::libraryIndexNeedsRefresh() || activity->simulatorRowCount() == 0)
          fail("Full Library did not build its deferred index");
        SETTINGS.librarySortMethod = 1;
        SETTINGS.librarySortDescending = 0;
        LOG_INF("SMOKE",
                "Recent Library missing/corrupt index, 18-book limit, ordering, search, filters and completion passed");
        queueStep("Library", SmokeStep::Library);
        break;
      }

      case SmokeStep::Library: {
        // Rendering an error screen is not a successful Library smoke test.
        // The script supplies an isolated card with at least one EPUB.
        library::LibraryIndexFile shelf;
        const bool hasFixture = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK") != nullptr;
        const bool readable = shelf.open(library::libraryIndexPath());
        const bool populated = readable && (!hasFixture || shelf.bookCount() > 0);
        const uint16_t books = shelf.bookCount();
        shelf.close();
        if (!populated) fail("Library did not publish a readable populated index");
        constexpr char REFRESH_FIXTURE[] = "/books/library-refresh-smoke.txt";
        if (library::libraryIndexNeedsRefresh()) fail("Successful Library scan stayed dirty");
        if (libraryRefreshPass == 0) {
          libraryBaselineBooks = books;
          auto* libraryActivity = static_cast<LibraryActivity*>(activityManager.simulatorCurrentActivity());
          const int beforeSelection = libraryActivity->simulatorSelection();
          {
            RenderLock busyRender;
            mappedInputManager.simulatorClearInputFrame();
            mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Down);
            libraryActivity->loop();
            mappedInputManager.simulatorClearInputFrame();
            mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Up);
            libraryActivity->loop();
            if (libraryActivity->simulatorPendingInputs() != 2 ||
                libraryActivity->simulatorSelection() != beforeSelection)
              fail("Library did not buffer navigation while rendering");
#if CROSSINK_APP_CAP_TOUCH
            mappedInputManager.simulatorClearInputFrame();
            mappedInputManager.simulatorInjectTouchDown(200, 300);
            libraryActivity->loop();
            mappedInputManager.simulatorClearInputFrame();
            mappedInputManager.simulatorInjectTouchMove(200, 100);
            libraryActivity->loop();
            mappedInputManager.simulatorClearInputFrame();
            mappedInputManager.simulatorInjectTouchRelease(200, 100);
            libraryActivity->loop();
            if (libraryActivity->simulatorPendingInputs() != 5)
              fail("Library did not buffer touch press, cancellation and scroll");
#endif
          }
          mappedInputManager.simulatorClearInputFrame();
          while (libraryActivity->simulatorPendingInputs()) libraryActivity->loop();
          const int selectionBeforeOverflow = libraryActivity->simulatorSelection();
          {
            RenderLock busyRender;
            for (size_t i = 0; i <= LibraryInputBuffer::CAPACITY; ++i) {
              mappedInputManager.simulatorClearInputFrame();
              mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Down);
              libraryActivity->loop();
            }
            if (libraryActivity->simulatorPendingInputs() != 1)
              fail("Library overflow did not cancel the partial input sequence");
          }
          mappedInputManager.simulatorClearInputFrame();
          libraryActivity->loop();
          if (libraryActivity->simulatorSelection() != selectionBeforeOverflow)
            fail("Library replayed navigation after input overflow");
          LOG_INF("SMOKE", "Library input buffering during rendering and overflow passed");
          // Deliberately bypass invalidation to prove that a normal return visit
          // reuses the index instead of walking the card again.
          if (!Storage.writeFile(REFRESH_FIXTURE, "Library refresh smoke fixture"))
            fail("Cannot create Library fixture");
        } else if (libraryRefreshPass == 1) {
          if (books != libraryBaselineBooks) fail("Library rescanned an unchanged session");
          library::invalidateLibraryIndex();
        } else if (libraryRefreshPass == 2) {
          if (books != libraryBaselineBooks + 1) fail("Library missed an invalidated addition");
          if (!Storage.remove(REFRESH_FIXTURE)) fail("Cannot delete Library fixture");
          library::invalidateLibraryIndex();
        } else if (books != libraryBaselineBooks) {
          fail("Library missed an invalidated deletion");
        }
        if (libraryRefreshPass++ < 3) {
          activityManager.goToLibrary();
          queueStep("Library cache reuse and invalidation", SmokeStep::Library);
          break;
        }
        LOG_INF("SMOKE", "Library reuse, addition and deletion refresh passed");
        if (mappedInputManager.hasHomeKey()) {
          renderer.setOrientation(GfxRenderer::Orientation::LandscapeCounterClockwise);
        }
        KOREADER_STORE.setCredentials("smoke", "smoke-password");
        activityManager.replaceActivity(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInputManager));
        queueStep("Sync Settings", SmokeStep::StatsUploadEntry);
        break;
      }

      case SmokeStep::StatsUploadEntry:
        inputScript.clear();
        scriptIndex = 0;
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_SYNC_SERVER_CAPTURES")) {
          // Capture-only pass: top of the list, the scrolled sync groups, then a KOSync-only server.
          {
            RenderLock lock;
            captureStatusBarScreen("sync-server-1-top");
          }
          inputCompletionStep = SmokeStep::SyncServerCaptureBottom;
          for (int i = 0; i < 6; ++i) addTap(MappedInputManager::Button::Down);
          inputScript.push_back(render("Sync Server scrolled", 6));
          step = SmokeStep::ReaderInput;
          break;
        }
        inputCompletionStep = SmokeStep::StatsUploadReturn;
        // Sync actions live in File Transfer. With stats and clippings sync off,
        // Sync Books is the last Sync Server row, just above the Nearby rows that
        // end the list.
        activityManager.goToFileTransfer();
        inputScript.push_back(render("File Transfer", 10));
        inputScript.push_back(assertActivity("NetworkModeSelection"));
        for (int i = 0; i < nearbyFileTransferRows() + 1; ++i) {
          addTap(MappedInputManager::Button::Up);
          inputScript.push_back(render("File Transfer row up", 5));
        }
        inputScript.push_back(render("Sync Books selected", 5));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(assertActivity("StatsUpload"));
        inputScript.push_back(render("Sync Books confirmation", 10));
        addTap(MappedInputManager::Button::Back);  // Opening does not upload.
        inputScript.push_back(assertActivity("Home"));
        step = SmokeStep::ReaderInput;
        break;

      case SmokeStep::SyncServerCaptureBottom: {
        {
          RenderLock lock;
          captureStatusBarScreen("sync-server-2-what-to-sync");
        }
        KOREADER_STORE.setServerUrl("http://kosync.invalid");
        KOREADER_STORE.setServerSupport(SyncServerSupport::UNSUPPORTED);
        activityManager.requestUpdate();
        queueStep("Sync Server progress-only", SmokeStep::SyncServerCaptureUnsupported, 6);
        break;
      }

      case SmokeStep::SyncServerCaptureUnsupported: {
        {
          RenderLock lock;
          captureStatusBarScreen("sync-server-3-progress-only");
        }
        // Reading Stats "This Device" page offers Sync Reading Stats once the server accepts stats.
        GlobalReadingStats device;
        device.totalSessions = 12;
        device.totalReadingSeconds = 3456;
        activityManager.replaceActivity(std::make_unique<BookStatsActivity>(
            renderer, mappedInputManager, "Fixture", std::string{}, BookReadingStats{}, -1.0f, false, 0, device));
        queueStep("Reading stats sync action", SmokeStep::SyncServerCaptureStats, 6);
        break;
      }

      case SmokeStep::SyncServerCaptureStats: {
        {
          RenderLock lock;
          captureStatusBarScreen("sync-server-4-stats-page");
        }
        // File Transfer's Sync Server rows, with stats and clippings sync on.
        KOREADER_STORE.setServerUrl("");
        KOREADER_STORE.setSyncStats(true);
        KOREADER_STORE.setSyncClippings(true);
        SETTINGS.trackReadingStats = 1;
        activityManager.goToFileTransfer();
        inputScript.clear();
        scriptIndex = 0;
        inputCompletionStep = SmokeStep::SyncServerCaptureFileTransfer;
        inputScript.push_back(render("File Transfer", 10));
        // Sync Clippings sits just above the Nearby rows that end the list.
        for (int i = 0; i < nearbyFileTransferRows() + 1; ++i) {
          addTap(MappedInputManager::Button::Up);
          inputScript.push_back(render("File Transfer row up", 5));
        }
        inputScript.push_back(render("File Transfer Sync Server rows", 6));
        step = SmokeStep::ReaderInput;
        break;
      }

      case SmokeStep::SyncServerCaptureFileTransfer: {
        {
          RenderLock lock;
          captureStatusBarScreen("sync-server-5-file-transfer");
        }
        LOG_INF("SMOKE", "Simulator smoke test passed: Sync Server captures");
        std::_Exit(0);
      }

      case SmokeStep::StatsUploadEmptyDone:
        if (std::getenv("CROSSINK_READING_TEST_TWICE") && !secondSyncStarted) {
          // A later sync of the same card: the catch-up is done, so only books
          // changed since (marked pending) are sent.
          secondSyncStarted = true;
          LOG_INF("SMOKE", "Starting second sync");
          if (std::getenv("CROSSINK_READING_TEST_FEED")) {
            // Incremental Sync Folder: the first walk prepared /read, so this run
            // pulls the change feed and pushes only the book marked pending.
            if (std::getenv("CROSSINK_READING_TEST_PROGRESS_SNAPSHOT") &&
                !writeProgressSnapshot("/read/first.epub", "/progress-before-pull.json"))
              fail("Cannot read the progress slot before change-feed pull");
            if (!Storage.writeFile("/second-sync-started", "1")) fail("Cannot mark second sync");
            if (!SyncPending::mark("/read/sub/second.EPUB", SyncPending::PROGRESS_BIT))
              fail("Cannot mark book progress pending");
            // first.epub also gets a pulled change: its pending stats must survive the apply.
            if (!SyncPending::mark("/read/first.epub", SyncPending::STATS_BIT)) fail("Cannot mark book stats pending");
            if (std::getenv("CROSSINK_READING_TEST_PARKED")) {
              // A remote position parked for second.EPUB (further ahead): the push
              // must compare with it (Smart applies it) instead of uploading.
              if (!parkRemoteFixture("/read/sub/second.EPUB")) fail("Cannot park a remote position");
            }
            activityManager.replaceActivity(std::make_unique<StatsUploadActivity>(
                renderer, mappedInputManager, "/read", StatsUploadActivity::Scope::Folder, true));
            inputScript.clear();
            scriptIndex = 0;
            inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
            inputScript.push_back(render("Incremental sync result", 100));
            inputScript.push_back(assertActivity("StatsUpload"));
            step = SmokeStep::ReaderInput;
            break;
          }
          const bool clippingsOnly = std::getenv("CROSSINK_READING_TEST_CLIPPINGS_ONLY");
          if (clippingsOnly) {
            // Save a clipping the way the reader does; the store queues the book itself.
            if (!CLIPPINGS.loadForBook("/read/first.epub", "Fixture", "Writer", "epub") ||
                CLIPPINGS.addClipping(0, 3, 3, 10, 1, 3, 4, "Chapter", UINT16_MAX, "A later clipping", UINT16_MAX,
                                      1234) != ClippingStore::AddResult::Added)
              fail("Cannot add a clipping between syncs");
            CLIPPINGS.unload();
          } else if (const char* changed = std::getenv("CROSSINK_READING_TEST_MARK_PENDING")) {
            if (!SyncPending::mark(changed, SyncPending::STATS_BIT)) fail("Cannot mark book pending");
          }
          const auto scope =
              clippingsOnly ? StatsUploadActivity::Scope::Clippings : StatsUploadActivity::Scope::ReadingStats;
          activityManager.replaceActivity(
              std::make_unique<StatsUploadActivity>(renderer, mappedInputManager, std::string{}, scope, true));
          inputScript.clear();
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::StatsUploadEmptyDone;
          inputScript.push_back(render("Second sync result", 100));
          inputScript.push_back(assertActivity("StatsUpload"));
          step = SmokeStep::ReaderInput;
          break;
        }
        if (std::getenv("CROSSINK_READING_TEST_STATS_ENTRY") && !statsParentHandlerRan)
          fail("Reading Stats parent handler did not run before the sync replaced the stack");
        if (std::getenv("CROSSINK_READING_TEST_PROGRESS_SNAPSHOT") && !writeProgressSnapshot("/read/first.epub"))
          fail("Cannot read the winning saved progress slot");
        LOG_INF("SMOKE", "Stats upload transport smoke passed");
        std::_Exit(0);

      case SmokeStep::KeptPositionDone: {
        if (std::getenv("CROSSINK_READING_TEST_PROGRESS_SNAPSHOT") && !writeProgressSnapshot("/read/first.epub"))
          fail("Cannot read the winning saved progress slot");
        const bool prepared = std::strcmp(std::getenv("CROSSINK_READING_TEST_OPEN_KEPT"), "unprepared") != 0;
        // Offered (and settled either way) only inside a prepared scope.
        if (SyncParked::empty() != prepared) fail("Kept position not settled as expected");
        const char* kept = std::getenv("CROSSINK_READING_TEST_OPEN_KEPT");
        if (std::strcmp(kept, "decline") == 0 || std::strcmp(kept, "behind") == 0) {
          // Staying here, or being further along already, queues this reader's
          // position for the next sync.
          SyncPending::Cursor cursor;
          std::string path;
          uint8_t mask = 0;
          bool queued = false;
          if (!cursor.begin()) fail("Cannot read pending books");
          while (cursor.next(path, mask) == SyncPending::Cursor::Step::Entry)
            queued |= path == "/read/first.epub" && (mask & SyncPending::PROGRESS_BIT);
          if (!queued) fail("Declined kept position did not queue local progress");
        }
        LOG_INF("SMOKE", "Stats upload transport smoke passed");
        std::_Exit(0);
      }

      case SmokeStep::MatchingChangeDone: {
        const bool changed = std::strcmp(std::getenv("CROSSINK_READING_TEST_MATCHING"), "cancel") != 0;
        SyncScope scope;
        const bool prepared = SyncState::findScope("/read", scope) && scope.prepared && scope.cursor == 5;
        if ((KOREADER_STORE.getMatchMethod() == DocumentMatchMethod::BINARY) != changed)
          fail("Document Matching was not saved as chosen");
        // Changed: ids, kept positions and scope progress start over. Cancelled: untouched.
        if (SyncParked::empty() != changed || (SyncIds::generation() == 0) != changed || prepared == changed)
          fail("Sync state does not match the Document Matching choice");
        LOG_INF("SMOKE", "Stats upload transport smoke passed");
        std::_Exit(0);
      }

      case SmokeStep::StatsUploadReturn:
        KOREADER_STORE.setCredentials("", "");
        LOG_INF("SMOKE", "Sync Books entry and cancellation passed");
        activityManager.goToSettings();
        queueStep(mappedInputManager.hasHomeKey() ? "Settings landscape" : "Settings", SmokeStep::Settings);
        break;

      case SmokeStep::StatusBarEditor: {
        {
          RenderLock lock;
          captureStatusBarScreen("display-editor");
        }
        inputScript = {press(MappedInputManager::Button::Confirm), release(MappedInputManager::Button::Confirm),
                       render("Display status bar picker", 4)};
        scriptIndex = 0;
        inputCompletionStep = SmokeStep::StatusBarPicker;
        step = SmokeStep::ReaderInput;
        break;
      }
      case SmokeStep::StatusBarPicker: {
        RenderLock lock;
        captureStatusBarScreen("display-picker");
        for (const uint8_t theme : {CrossPointSettings::CLASSIC, CrossPointSettings::MINIMAL, CrossPointSettings::LYRA,
                                    CrossPointSettings::ROUNDEDRAFF, CrossPointSettings::DASHBOARD}) {
          SETTINGS.uiTheme = theme;
          UITheme::getInstance().reload();
          const auto& metrics = UITheme::getInstance().getMetrics();
          for (unsigned format = 0; format < CrossPointSettings::DATE_FORMAT_COUNT; ++format) {
            SETTINGS.dateFormat = format;
            renderer.clearScreen();
            GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                           tr(STR_SETTINGS_TITLE));
            const auto name = "header-" + std::to_string(theme) + "-date-" + std::to_string(format);
            captureStatusBarScreen(name.c_str());
          }
        }
        LOG_INF("SMOKE", "Simulator smoke test passed: status bar editor, picker and themed date headers");
        std::_Exit(0);
      }

      case SmokeStep::Settings:
        renderer.setOrientation(GfxRenderer::Orientation::Portrait);
        if (!mappedInputManager.hasTouchHardware()) {
          inputScript.clear();
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::SideButtons;
          const auto down = mappedInputManager.menuButton(MappedInputManager::Button::Down);
          const auto up = mappedInputManager.menuButton(MappedInputManager::Button::Up);
          const auto left = mappedInputManager.menuButton(MappedInputManager::Button::Left);
          const auto right = mappedInputManager.menuButton(MappedInputManager::Button::Right);
          addTap(right);
          inputScript.push_back(render("Settings Right selects Reader tab", 3));
          inputScript.push_back(assertSettingsNavigation(1, 0));
          addTap(down);
          inputScript.push_back(render("Settings Down selects first row", 3));
          inputScript.push_back(assertSettingsNavigation(1, 1));
          addTap(left);
          inputScript.push_back(render("Settings Left switches tabs while a row is focused", 3));
          inputScript.push_back(assertSettingsNavigation(0, 1));
          addTap(up);
          inputScript.push_back(render("Settings Up returns to tab band", 3));
          inputScript.push_back(assertSettingsNavigation(0, 0));
          addTap(right);  // Reader tab
          addTap(right);  // Controls tab
          const int controlsCount = static_cast<int>(buildControlsSettingsParentList(getSettingsList()).size());
          for (int i = 0; i < controlsCount; ++i) addTap(down);
          inputScript.push_back(render("Menu navigation last in Controls", 3));
          inputScript.push_back({ScriptActionType::CaptureMenuNavigation, down, "menu-navigation-controls", 0, 0, 0});
          addTap(MappedInputManager::Button::Confirm);
          inputScript.push_back(render("Menu navigation picker", 3));
          inputScript.push_back({ScriptActionType::CaptureMenuNavigation, down, "menu-navigation-picker", 0, 0, 0});
          addTap(MappedInputManager::Button::Right);
          inputScript.push_back(render("Legacy navigation note", 3));
          inputScript.push_back(
              {ScriptActionType::CaptureMenuNavigation, down, "menu-navigation-picker-legacy", 0, 0, 0});
          addTap(MappedInputManager::Button::Confirm);
          inputScript.push_back(render("Classic selected without moving the row", 3));
          inputScript.push_back(
              {ScriptActionType::AssertMenuNavigation, down, nullptr, 0, CrossPointSettings::MENU_NAV_CLASSIC, 0});
          inputScript.push_back(assertSettingsNavigation(2, controlsCount));
          addTap(MappedInputManager::Button::Right);
          inputScript.push_back(assertSettingsNavigation(2, 0));
          addTap(MappedInputManager::Button::Left);
          inputScript.push_back(assertSettingsNavigation(2, controlsCount));
          addTap(MappedInputManager::Button::Down);
          inputScript.push_back(assertSettingsNavigation(2, 0));
          addTap(MappedInputManager::Button::Up);
          inputScript.push_back(assertSettingsNavigation(2, controlsCount));
          addTap(MappedInputManager::Button::Right);
          inputScript.push_back(assertSettingsNavigation(2, 0));
          addTap(MappedInputManager::Button::Right);
          inputScript.push_back(assertSettingsNavigation(2, 1));
          inputScript.push_back(press(MappedInputManager::Button::Right));
          inputScript.push_back({ScriptActionType::WaitForSettingsCategory, down, nullptr, 0, 3, 0});
          inputScript.push_back(release(MappedInputManager::Button::Right));
          inputScript.push_back(assertSettingsNavigation(3, 1));
          inputScript.push_back(press(MappedInputManager::Button::Left));
          inputScript.push_back({ScriptActionType::WaitForSettingsCategory, down, nullptr, 0, 2, 0});
          inputScript.push_back(release(MappedInputManager::Button::Left));
          inputScript.push_back(assertSettingsNavigation(2, 1));
          addTap(MappedInputManager::Button::Left);  // Tab band.
          addTap(MappedInputManager::Button::Left);  // Wrap to Menu navigation.
          addTap(MappedInputManager::Button::Confirm);
          addTap(MappedInputManager::Button::Left);
          addTap(MappedInputManager::Button::Confirm);
          inputScript.push_back(render("Directional restored without moving the row", 3));
          inputScript.push_back(
              {ScriptActionType::AssertMenuNavigation, down, nullptr, 0, CrossPointSettings::MENU_NAV_DIRECTIONAL, 0});
          inputScript.push_back(assertSettingsNavigation(2, controlsCount));
          // Return to the Side Buttons submenu from the last row.
          const auto controls = buildControlsSettingsParentList(getSettingsList());
          const auto sideButtons = std::find_if(controls.begin(), controls.end(), [](const SettingInfo& setting) {
            return setting.action == SettingAction::ControlsSideButtons;
          });
          const int sideButtonsIndex = static_cast<int>(std::distance(controls.begin(), sideButtons));
          for (int i = sideButtonsIndex + 1; i < controlsCount; ++i) addTap(up);
          addTap(MappedInputManager::Button::Confirm);
          inputScript.push_back(render("Side Button Settings", 250));
          step = SmokeStep::ReaderInput;
          break;
        }
        [[fallthrough]];
      case SmokeStep::SideButtons:
        activityManager.replaceActivity(std::make_unique<EpubReaderDrawerActivity>(
            renderer, mappedInputManager, std::shared_ptr<Epub>{}, nullptr, 0.0f, 0, 0, false, false, false, false,
            false, false, false, false, true, true, 0, 0, 5, false));
        queueStep("Reader Menu", SmokeStep::ReaderMenu);
        break;

      case SmokeStep::ReaderMenu:
        activityManager.goToSleep();
        queueStep("Sleep", SmokeStep::Sleep);
        break;

      case SmokeStep::Sleep: {
        const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
        if (bookPath == nullptr || bookPath[0] == '\0') {
          LOG_INF("SMOKE", "Skipping Reader step; CROSSINK_SIMULATOR_SMOKE_BOOK is not set");
          step = SmokeStep::Reader;
          break;
        }
        if (!Storage.exists(bookPath)) {
          fail("Smoke test book is missing: %s", bookPath);
        }
        if (std::getenv("CROSSINK_SIMULATOR_RELAYOUT_EDGE_SWIPE")) {
          SETTINGS.orientation = CrossPointSettings::LANDSCAPE_CW;
        } else if (landscapeReaderRequested()) {
          SETTINGS.orientation = CrossPointSettings::LANDSCAPE_CCW;
          LOG_INF("SMOKE", "Opening smoke reader in landscape");
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_NEXT_CHAPTER_PREFETCH"))
          SETTINGS.indexingMethod = CrossPointSettings::INDEXING_INCREMENTAL;
        activityManager.goToReader(bookPath, true);
        queueStep("Reader", SmokeStep::Reader, 8);
        break;
      }

      case SmokeStep::Reader:
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RELAYOUT_WINDOW")) {
          if (!activityManager.isCurrentActivityNamed("EpubReader")) fail("Relayout window requires EPUB reader");
          const auto result = EpubReaderCompletionSmokeTest::relayoutWindow(
              *static_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity()));
          if (!result) break;
          if (!*result) fail("Preview navigation or exact-layout handoff failed");
          LOG_INF("SMOKE", "Simulator smoke test passed: EPUB relayout window");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_READING_SPEED")) {
          static uint32_t expected = 0;
          enum class SpeedSmoke { Read, OpenStatsFromHome, CheckHomeStats, VerifyPersistence, ReadAgain, CheckSleep };
          static auto speedStep = SpeedSmoke::Read;
          if (speedStep == SpeedSmoke::Read) {
            if (EpubReaderCompletionSmokeTest::readingSpeed(expected, captureStatusBarScreen)) {
              captureStatusBarScreen("estimated-reading-speed");
              speedStep = SpeedSmoke::OpenStatsFromHome;
              activityManager.goHome();
            }
          } else if (speedStep == SpeedSmoke::CheckHomeStats && activityManager.isCurrentActivityNamed("BookStats")) {
            const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
            if (!EpubReaderCompletionSmokeTest::homeReadingStatsMatches(bookPath, expected))
              fail("Reading Stats opened from Home did not use the Dashboard reading speed");
            if (activityManager.requestUpdateAndWait() != RequestUpdateResult::Rendered)
              fail("Reading Stats opened from Home did not render");
            captureStatusBarScreen("home-per-book-estimated-reading-speed");
            speedStep = SpeedSmoke::VerifyPersistence;
            activityManager.goHome();
          } else if (speedStep == SpeedSmoke::ReadAgain) {
            if (EpubReaderCompletionSmokeTest::readingSpeedAfterReopen(expected)) {
              activityManager.goToSleep();
              speedStep = SpeedSmoke::CheckSleep;
            }
          } else if (activityManager.isCurrentActivityNamed("Home") ||
                     (speedStep == SpeedSmoke::CheckSleep && activityManager.isCurrentActivityNamed("Sleep"))) {
            const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
            if (!bookPath) fail("Reading speed fixture has no book path");
            const auto cachePath = Epub::cachePathForFilePath(bookPath, "/.crosspoint");
            if (BookReadingStats::load(cachePath).readingSpeed.wordsPerMinute() != expected ||
                BookReadingStats::load(Epub::cachePathForFilePath("/other-book.epub", "/.crosspoint"))
                        .readingSpeed.wordsPerMinute() != 0)
              fail("Reading speed was not saved to the right book's stats");
            if (speedStep != SpeedSmoke::CheckSleep &&
                activityManager.requestUpdateAndWait() != RequestUpdateResult::Rendered)
              fail("Dashboard did not render the reading speed fixture");
            if (speedStep == SpeedSmoke::OpenStatsFromHome) {
              captureStatusBarScreen("dashboard-estimated-reading-speed");
              speedStep = SpeedSmoke::CheckHomeStats;
              EpubReaderCompletionSmokeTest::openHomeReadingStats();
              break;
            }
            if (speedStep == SpeedSmoke::VerifyPersistence) {
              speedStep = SpeedSmoke::ReadAgain;
              activityManager.goToReader(bookPath, true);
              break;
            }
            LOG_INF("SMOKE", "Simulator smoke test passed: cumulative EPUB reading speed after sleep (%lu WPM)",
                    static_cast<unsigned long>(expected));
            std::_Exit(0);
          }
          break;
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_NEXT_CHAPTER_PREFETCH")) {
          if (!activityManager.isCurrentActivityNamed("EpubReader")) fail("Chapter prefetch test requires EPUB reader");
          const auto result = EpubReaderCompletionSmokeTest::nextChapterPrefetch(
              *static_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity()));
          if (!result) break;
          if (!*result) fail("Next chapter prefetch did not yield to input and reuse a readable partial");
          LOG_INF("SMOKE", "Simulator smoke test passed: next chapter prefetch");
          std::_Exit(0);
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_READER_TOP_DRAWER")) {
          buildReaderTopDrawerScript();
          step = SmokeStep::ReaderInput;
          break;
        }
#if CROSSINK_APP_CAP_TOUCH
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_CLIPPING_SELECTION")) {
          if (ClippingSelectionSmokeTest::tick()) {
            LOG_INF("SMOKE", "Simulator smoke test passed: touch clipping actions");
            std::_Exit(0);
          }
          break;
        }
#endif
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_RULED_LINES")) {
          auto* reader = activityManager.simulatorCurrentActivity();
          if (!reader || !reader->isReaderActivity()) fail("Expected a reader page for ruled lines");
          static std::vector<uint8_t> rulePixels;
          static size_t clippingsBefore;
          if (!rulePixels.empty()) {
            RenderLock lock;
            if (CLIPPINGS.clippingCount() != clippingsBefore + 1) fail("Ruled page clipping was not saved");
            const auto* frame = renderer.getFrameBuffer();
            for (size_t i = 0; i < rulePixels.size(); ++i)
              if (frame[i] & rulePixels[i]) fail("Saved clipping erased ruled line pixels");
            captureStatusBarScreen("ruled-lines-after-clipping");
            LOG_INF("SMOKE", "Simulator smoke test passed: ruled lines after clipping");
            std::_Exit(0);
          }
          const auto fontRows = buildReaderFontSettingsList(getSettingsList());
          auto ruled = std::find_if(fontRows.begin(), fontRows.end(),
                                    [](const auto& row) { return row.nameId == StrId::STR_RULED_LINES; });
          if (ruled == fontRows.end() || ruled - fontRows.begin() < 2 ||
              (ruled - 1)->nameId != StrId::STR_GUIDE_READING || (ruled - 2)->nameId != StrId::STR_FOCUS_READING)
            fail("Expected Focus Reading, Guide Dots and Ruled Lines together in Font Options");
          if (!reopenedRuledLayout) {
            {
              RenderLock lock;
              captureStatusBarScreen("ruled-lines-0");
            }
            reopenedRuledLayout = true;
            activityManager.goHome();
            queueStep("Home before enabling ruled lines", SmokeStep::Start, 8);
            break;
          }
          size_t previousInk = 0;
          const auto position = reader->getScreenshotInfo();
          for (uint8_t level = 1; level <= 3; ++level) {
            {
              RenderLock lock;
              SETTINGS.ruledLines = level;
              if (!SETTINGS.saveToFile()) fail("Cannot save ruled lines");
              SETTINGS.ruledLines = 255;
              SETTINGS.loadFromFile();
              if (SETTINGS.ruledLines != level) fail("Ruled line setting did not persist");
            }
            if (reader->requestUpdateAndWait() != RequestUpdateResult::Rendered) fail("Reader redraw was rejected");
            RenderLock lock;
            const auto current = reader->getScreenshotInfo();
            if (current.currentPage != position.currentPage || current.totalPages != position.totalPages)
              fail("Changing ruled line shade changed pagination");
            size_t ink = 0;
            for (int y = 0; y < renderer.getScreenHeight(); ++y)
              for (int x = 0; x < renderer.getScreenWidth(); ++x) ink += renderer.isPixelBlack(x, y);
            if (ink <= previousInk) fail("Ruled line shade %u did not add ink", level);
            if (reader->isEpubReaderActivity()) {
              const auto* frame = renderer.getFrameBuffer();
              if (level == 1) rulePixels.assign(frame, frame + renderer.getBufferSize());
              if (level == 3) {
                // Track the extra dots between the light and dark shades on the same layout.
                for (size_t i = 0; i < rulePixels.size(); ++i) rulePixels[i] &= ~frame[i];
              }
            }
            previousInk = ink;
            captureStatusBarScreen(("ruled-lines-" + std::to_string(level)).c_str());
          }
          if (reader->isEpubReaderActivity()) {
            clippingsBefore = CLIPPINGS.clippingCount();
            if (!reader->handleShortcutAction(CrossPointSettings::CREATE_CLIPPING)) fail("Cannot start clipping");
            inputScript = {render("Select text on ruled page", 5), assertActivity("ClipSelection")};
            scriptIndex = 0;
            addTap(MappedInputManager::Button::Confirm);
            addTap(MappedInputManager::Button::Right);
            addTap(MappedInputManager::Button::Confirm);
            // Inspect the normal return from clipping without forcing an extra reader redraw.
            inputScript.push_back(assertActivity("EpubReader"));
            inputCompletionStep = SmokeStep::Reader;
            step = SmokeStep::ReaderInput;
            break;
          }
          LOG_INF("SMOKE", "Simulator smoke test passed: ruled lines");
          std::_Exit(0);
        }
        if (!activityManager.isCurrentActivityNamed("EpubReader")) fail("Completion test requires EPUB reader");
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_UNICODE_SPACES")) {
          RenderLock lock;
          captureStatusBarScreen("unicode-spaces-reader");
          LOG_INF("SMOKE", "Simulator smoke test passed: Unicode spaces and EPUB rendering");
          std::_Exit(0);
        }
#if !CROSSINK_SCALABLE_FONTS
        if (!EpubReaderCompletionSmokeTest::fontReload(
                *static_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity())))
          fail("Bitmap font reload lost live section or reading position");
#endif
        if (!EpubReaderCompletionSmokeTest::run(
                *static_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity()),
                captureStatusBarScreen)) {
          fail("EPUB completion shortcut regression");
        }
        queueStep("Completion shortcut returned Home", SmokeStep::CompletionReturnedHome);
        break;

      case SmokeStep::CompletionReturnedHome:
        if (!activityManager.isCurrentActivityNamed("Home")) fail("End-screen forward shortcut did not return Home");
        activityManager.goToReader(std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK"), true);
        queueStep("Reader after completion shortcuts", SmokeStep::CompletionReaderRestored, 8);
        break;

      case SmokeStep::CompletionReaderRestored:
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_LIFECYCLE")) {
          if (!EpubReaderCompletionSmokeTest::openStatusSettings(
                  *static_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity())))
            fail("Global status size repaginated reader or missing initial chapter");
          queueStep("Reader status settings", SmokeStep::StatusBarReaderSettings, 4);
          break;
        }
        verifyWakePowerReaderShortcut();
        buildReaderInputScript();
        step = SmokeStep::ReaderInput;
        break;

      case SmokeStep::StatusBarReaderSettings: {
        if (!activityManager.isCurrentActivityNamed("StatusBarSettings")) fail("Reader status settings did not open");
        static constexpr unsigned masks[] = {3, 1, 2, 0, 3, 0};
        {
          RenderLock lock;
          auto top = SETTINGS.topReaderStatusBar;
          auto bottom = SETTINGS.bottomReaderStatusBar;
          top.hidden = masks[statusBarReaderPass] & 1;
          bottom.hidden = masks[statusBarReaderPass] & 2;
          SETTINGS.setReaderStatusBar(ReaderStatusBarPosition::Top, top);
          SETTINGS.setReaderStatusBar(ReaderStatusBarPosition::Bottom, bottom);
          SETTINGS.saveToFile();
        }
        inputScript.clear();
        scriptIndex = 0;
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Reader after status edit", 16));
        inputScript.push_back(assertActivity("EpubReader"));
        inputCompletionStep = SmokeStep::StatusBarReaderReturned;
        step = SmokeStep::ReaderInput;
        break;
      }
      case SmokeStep::StatusBarReaderReturned: {
        auto& reader = *static_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
        if (!EpubReaderCompletionSmokeTest::statusSettingsReturned(reader)) fail("EPUB status reflow lost text anchor");
        {
          RenderLock lock;
          captureStatusBarScreen(("epub-status-return-" + std::to_string(statusBarReaderPass)).c_str());
        }
        if (++statusBarReaderPass < 6) {
          if (!EpubReaderCompletionSmokeTest::openStatusSettings(reader)) fail("Repeated reader status edit failed");
          queueStep("Repeated reader status settings", SmokeStep::StatusBarReaderSettings, 4);
        } else {
          if (!EpubReaderCompletionSmokeTest::turnDuringRelayout(reader, false) ||
              (mappedInputManager.hasTouchHardware() &&
               !EpubReaderCompletionSmokeTest::turnDuringRelayout(reader, true))) {
            fail("EPUB lost the first page turn during relayout");
          }
#if CROSSINK_APP_CAP_TOUCH
          if (mappedInputManager.hasTouchHardware() && !EpubReaderCompletionSmokeTest::deferFootnoteWhileBusy(reader)) {
            fail("EPUB treated a footnote tap during rendering as a page turn");
          }
#endif
          LOG_INF("SMOKE", "EPUB page turns queued during relayout passed");
          LOG_INF("SMOKE", "EPUB repeated hide/show, actual Settings return and text-anchor reflow passed");
          buildReaderInputScript();
          step = SmokeStep::ReaderInput;
        }
        break;
      }

      case SmokeStep::ReaderInput:
        runReaderInputScript();
        break;

      case SmokeStep::CarouselHome:
        verifyCarouselCacheReturn();
        break;

      case SmokeStep::FrontlightLayout: {
        // Both scales, all four orientations, and all eight themes, with and
        // without the reader progress row. Exercise both handle swipes and taps.
        if (frontlightLayoutPass == 256) {
          LOG_INF("SMOKE", "Frontlight layout: 256 layout and dismissal combinations passed");
          FrontlightPanelContext context;
          context.activeReaderBook = true;
          activityManager.pushActivity(
              std::make_unique<FrontlightPanelActivity>(renderer, mappedInputManager, std::move(context)));
          inputScript = {render("Frontlight before explicit Home", 4), homeTap(), render("Frontlight explicit Home", 8),
                         assertActivity("Home")};
          scriptIndex = 0;
          inputCompletionStep = SmokeStep::Done;
          step = SmokeStep::ReaderInput;
          break;
        }
        const unsigned layoutCase = frontlightLayoutPass % 128;
        {
          RenderLock lock;
          SETTINGS.uiScale =
              (layoutCase / 64) ? CrossPointSettings::UI_SCALE_LARGE : CrossPointSettings::UI_SCALE_SMALL;
          SETTINGS.uiTheme = (layoutCase / 8) % 8;
          renderer.setOrientation(static_cast<GfxRenderer::Orientation>((layoutCase / 2) % 4));
          UITheme::getInstance().reload();
        }
        FrontlightPanelContext context;
        context.activeReaderBook = frontlightLayoutPass % 2;
        if (context.activeReaderBook) {
          context.bookTitle = "Layout fixture";
          context.bookDetails.title = context.bookTitle;
          context.bookDetails.chapter = "Chapter Three: The Storm That Swallowed the Northern Coastline";
          context.bookDetails.chapterPage = 1;
          context.bookDetails.chapterPageCount = 10;
        }
        activityManager.pushActivity(
            std::make_unique<FrontlightPanelActivity>(renderer, mappedInputManager, std::move(context)));
        queueStep("Frontlight layout matrix", SmokeStep::FrontlightLayoutRendered, 4);
        break;
      }

      case SmokeStep::FrontlightLayoutRendered: {
#if CROSSINK_APP_CAP_TOUCH
        auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity());
        if (!panel) fail("Layout matrix expected frontlight drawer");
        const auto handle = panel->simulatorHandleRect();
        int top, right, bottom, left;
        renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
        if (handle.y < top || handle.bottom() > renderer.getScreenHeight() - bottom || handle.x < left ||
            handle.right() > renderer.getScreenWidth() - right || handle.height <= 0 ||
            panel->simulatorContentBottom > panel->simulatorActionBarTop) {
          fail("Frontlight controls overflow in layout matrix case %u", frontlightLayoutPass);
        }
        const bool portrait = !(renderer.getOrientation() == GfxRenderer::Orientation::LandscapeClockwise ||
                                renderer.getOrientation() == GfxRenderer::Orientation::LandscapeCounterClockwise);
        if (frontlightLayoutPass % 2 && portrait && !panel->simulatorShowsChapterLine()) {
          fail("Frontlight chapter line dropped in portrait layout matrix case %u", frontlightLayoutPass);
        }
        if (const char* outputDir = std::getenv("CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_CAPTURES")) {
          const auto path = std::filesystem::path(outputDir) / (std::to_string(frontlightLayoutPass) + ".pgm");
          FILE* image = std::fopen(path.c_str(), "wb");
          if (!image) fail("Cannot create frontlight layout capture");
          RenderLock lock;
          const int width = renderer.getScreenWidth();
          const int height = renderer.getScreenHeight();
          std::fprintf(image, "P5\n%d %d\n255\n", width, height);
          for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) std::fputc(renderer.isPixelBlack(x, y) ? 0 : 255, image);
          }
          std::fclose(image);
        }
        const int x = handle.x + handle.width / 2;
        const int y = handle.y + handle.height / 2;
        if (frontlightLayoutPass < 128) {
          const int endY = std::max(0, y - renderer.getScreenHeight() / 3);
          inputScript = {touchDown(x, y), touchMove(x, endY), touchRelease(x, endY),
                         render("Frontlight closed by handle swipe", 4), assertActivity("EpubReader")};
        } else {
          inputScript = {touchDown(x, y), touchRelease(x, y), render("Frontlight closed by visible handle", 4),
                         assertActivity("EpubReader")};
        }
        scriptIndex = 0;
        ++frontlightLayoutPass;
        inputCompletionStep = SmokeStep::FrontlightLayout;
        step = SmokeStep::ReaderInput;
#else
        fail("Frontlight layout regression requires the X4 Pro simulator");
#endif
        break;
      }

      case SmokeStep::ThemeHome: {
#if CROSSINK_APP_CAP_TOUCH
        if (activityManager.getCurrentBookPath() != homeThemeBookPath) fail("Theme switch lost the selected book");
        const int width = renderer.getScreenWidth();
        const int height = renderer.getScreenHeight();
        inputScript = {touchDown(width / 2, 8),
                       touchMove(width / 2, height / 4),
                       touchRelease(width / 2, height / 4),
                       render("Home frontlight drawer", 4),
                       assertActivity("FrontlightPanel"),
                       {ScriptActionType::OpenFrontlightSettings, MappedInputManager::Button::Back, nullptr, 0, 0, 0},
                       render("Home drawer Settings", 4),
                       assertActivity("Settings")};
        scriptIndex = 0;
        inputCompletionStep = SmokeStep::ThemeSettings;
        step = SmokeStep::ReaderInput;
#else
        fail("Home theme regression requires the X4 Pro simulator");
#endif
        break;
      }

      case SmokeStep::ThemeSettings: {
        static constexpr uint8_t themes[] = {CrossPointSettings::LYRA_3_COVERS, CrossPointSettings::DASHBOARD,
                                             CrossPointSettings::MINIMAL,       CrossPointSettings::COVER_GRID,
                                             CrossPointSettings::LYRA,          CrossPointSettings::CLASSIC,
                                             CrossPointSettings::ROUNDEDRAFF,   CrossPointSettings::LYRA_CAROUSEL,
                                             CrossPointSettings::LYRA_CAROUSEL, CrossPointSettings::LYRA_CAROUSEL};
        // Change the global values while the real Settings child is open, then
        // return through its real drawer callback. Compare with a fresh Home.
        {
          RenderLock lock;
          SETTINGS.uiTheme = themes[homeThemePass];
          if (homeThemePass == 8) SETTINGS.uiScale = CrossPointSettings::UI_SCALE_LARGE;
          if (homeThemePass == 9) SETTINGS.displayStatusBarTextSize = 2;
          UITheme::getInstance().reload();
        }
        inputScript = {press(MappedInputManager::Button::Back), release(MappedInputManager::Button::Back),
                       render("Home after drawer Settings", 8), assertActivity("Home")};
        scriptIndex = 0;
        inputCompletionStep = SmokeStep::ThemeReturned;
        step = SmokeStep::ReaderInput;
        break;
      }

      case SmokeStep::ThemeReturned: {
        if (activityManager.getCurrentBookPath() != homeThemeBookPath) fail("Theme switch lost the selected book");
        {
          RenderLock lock;
          homeThemeScreenHash = hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize());
          captureStatusBarScreen(("home-theme-size-pass-" + std::to_string(homeThemePass)).c_str());
        }
        activityManager.replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInputManager, HomeMenuItem::NONE,
                                                                       HalDisplay::FAST_REFRESH, homeThemeBookPath));
        queueStep("Fresh Home reference", SmokeStep::ThemeFresh, 8);
        break;
      }

      case SmokeStep::ThemeFresh: {
        {
          RenderLock lock;
          if (hashBytes(renderer.getFrameBuffer(), renderer.getBufferSize()) != homeThemeScreenHash)
            fail("Home after drawer theme change differs from fresh Home (pass %u)", homeThemePass);
        }
        LOG_INF("SMOKE", "Home theme/scale/status-size return matches fresh render (pass %u)", homeThemePass);
        if (++homeThemePass == 10) {
          LOG_INF("SMOKE", "Simulator smoke test passed");
          std::_Exit(0);
        }
        step = SmokeStep::ThemeHome;
        break;
      }

      case SmokeStep::Done:
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_APP_NOTES")) {
          RenderLock lock;
          captureStatusBarScreen("short-note-popup");
        }
        if (SETTINGS.uiTheme == CrossPointSettings::LYRA_CAROUSEL && carouselCachePass == 0 &&
            std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK")) {
          const RecentBook book = RECENT_BOOKS.getBooks().front();
          for (const char* path : {"/books/carousel-second.txt", "/books/carousel-third.txt"}) {
            if (!Storage.writeFile(path, "Carousel side cover fixture")) fail("Cannot create carousel fixture");
            RECENT_BOOKS.addOrUpdateBook(path, path, {}, {}, RecentBook::CoverState::Missing);
          }
          RECENT_BOOKS.addOrUpdateBook(book.path, book.title, book.author, book.coverBmpPath, book.coverState);
          SETTINGS.trackReadingStats = 1;
          activityManager.goHome();
          queueStep("Carousel return cache", SmokeStep::CarouselHome, 8);
          break;
        }
        LOG_INF("SMOKE", "Simulator smoke test passed");
        std::_Exit(0);
    }
  }

  static ScriptAction assertReaderMenu(const ReaderDrawerTab tab, const ReaderDrawerPane pane, const int selected) {
    return {ScriptActionType::AssertReaderMenu,
            MappedInputManager::Button::Back,
            nullptr,
            selected,
            static_cast<int>(tab),
            static_cast<int>(pane)};
  }

  static ScriptAction assertSettingsNavigation(const int category, const int selected) {
    return {
        ScriptActionType::AssertSettingsNavigation, MappedInputManager::Button::Back, nullptr, 0, category, selected};
  }

  static ScriptAction press(MappedInputManager::Button button) {
    return {ScriptActionType::Press, button, nullptr, 0, 0, 0};
  }

  static ScriptAction release(MappedInputManager::Button button) {
    return {ScriptActionType::Release, button, nullptr, 0, 0, 0};
  }

  static ScriptAction homeTap() {
    return {ScriptActionType::HomeTap, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction homeLongPress() {
    return {ScriptActionType::HomeLongPress, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction configureHomeButtonPowerLock() {
    return {ScriptActionType::ConfigureHomeButtonPowerLock, MappedInputManager::Button::Power, nullptr, 0, 0, 0};
  }

  static ScriptAction waitForPowerLongPress() {
    return {ScriptActionType::WaitForPowerLongPress, MappedInputManager::Button::Power, nullptr, 0, 0, 0};
  }

  static ScriptAction assertHomeButtonDisabled() {
    return {ScriptActionType::AssertHomeButtonDisabled, MappedInputManager::Button::Power, nullptr, 0, 0, 0};
  }

  static ScriptAction assertHomeButtonEnabled() {
    return {ScriptActionType::AssertHomeButtonEnabled, MappedInputManager::Button::Power, nullptr, 0, 0, 0};
  }

  static ScriptAction assertTouchscreenDisabled() {
    return {ScriptActionType::AssertTouchscreenDisabled, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction assertTouchscreenEnabled() {
    return {ScriptActionType::AssertTouchscreenEnabled, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction assertTtfProfileNative() {
    return {ScriptActionType::AssertTtfProfileNative, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction openSmokeBook() {
    return {ScriptActionType::OpenSmokeBook, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction disableReaderTouch() {
    return {ScriptActionType::DisableReaderTouch, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction enableReaderTouch() {
    return {ScriptActionType::EnableReaderTouch, MappedInputManager::Button::Back, nullptr, 0, 0, 0};
  }

  static ScriptAction render(const char* label, int framesToSettle = 3) {
    return {ScriptActionType::Render, MappedInputManager::Button::Back, label, framesToSettle, 0, 0};
  }

  static ScriptAction assertActivity(const char* name) {
    return {ScriptActionType::AssertActivity, MappedInputManager::Button::Back, name, 0, 0, 0};
  }

#if CROSSINK_APP_CAP_TOUCH
  static ScriptAction touchDown(const int x, const int y) {
    return {ScriptActionType::TouchDown, MappedInputManager::Button::Back, nullptr, 0, x, y};
  }
  static ScriptAction touchDrawerHandle(const bool tap = false) {
    return {ScriptActionType::TouchDrawerHandle, MappedInputManager::Button::Back, nullptr, 0, tap ? 1 : 0, 0};
  }
  static ScriptAction touchReaderDrawerAction(const int row) {
    return {ScriptActionType::TouchReaderDrawerAction, MappedInputManager::Button::Back, nullptr, 0, row, 0};
  }
  static ScriptAction touchFrontlightQuickAction(const int index) {
    return {ScriptActionType::TouchFrontlightQuickAction, MappedInputManager::Button::Back, nullptr, 0, index, 0};
  }
  static ScriptAction touchMove(const int x, const int y) {
    return {ScriptActionType::TouchMove, MappedInputManager::Button::Back, nullptr, 0, x, y};
  }
  static ScriptAction touchRelease(const int x, const int y) {
    return {ScriptActionType::TouchRelease, MappedInputManager::Button::Back, nullptr, 0, x, y};
  }
#endif

  void addTap(MappedInputManager::Button button) {
    inputScript.push_back(press(button));
    inputScript.push_back(release(button));
  }

  // File Transfer ends with Receive Nearby Book, plus Nearby Stats Sync when reading stats are tracked.
  static int nearbyFileTransferRows() { return SETTINGS.shouldTrackReadingStats() ? 2 : 1; }

  unsigned statusBarReaderPass = 0;

  void buildReaderTopDrawerScript() {
#if CROSSINK_APP_CAP_TOUCH
    if (!mappedInputManager.hasTouchHardware()) fail("Reader drawers require touch hardware");
    inputScript.clear();
    scriptIndex = 0;
    inputCompletionStep = SmokeStep::Done;
    const int width = renderer.getScreenWidth();
    const int height = renderer.getScreenHeight();
    const auto swipe = [&](const int startY, const int endY) {
      inputScript.push_back(touchDown(width / 2, startY));
      inputScript.push_back(touchMove(width / 2, endY));
      inputScript.push_back(touchRelease(width / 2, endY));
      inputScript.push_back(render("Reader drawer swipe", 4));
    };
    inputScript.push_back(assertActivity("EpubReader"));
    swipe(height / 3, height * 2 / 3);
    inputScript.push_back(assertActivity("FrontlightPanel"));
    inputScript.push_back(
        {ScriptActionType::CaptureMenuNavigation, MappedInputManager::Button::Down, "reader-top-drawer", 0, 0, 0});
    inputScript.push_back(touchDown(width / 2, height - 40));
    inputScript.push_back(touchRelease(width / 2, height - 40));
    inputScript.push_back(render("Reader after top drawer dismissal", 4));
    inputScript.push_back(assertActivity("EpubReader"));
    swipe(height * 2 / 3, height / 3);
    inputScript.push_back(assertActivity("EpubReaderDrawer"));
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader after bottom drawer dismissal", 4));
    inputScript.push_back(assertActivity("EpubReader"));
    swipe(height / 3, height * 2 / 3);
    inputScript.push_back(assertActivity("FrontlightPanel"));
    inputScript.push_back(
        {ScriptActionType::TouchReaderTopDrawerHome, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
    inputScript.push_back(render("Home from top drawer header", 8));
    inputScript.push_back(assertActivity("Home"));
#else
    fail("Reader drawers require a touch simulator");
#endif
  }

  void buildHomeSwipeScript() {
#if CROSSINK_APP_CAP_TOUCH
    if (!mappedInputManager.hasTouchHardware()) fail("Home swipe checks require a touch simulator");
    inputScript.clear();
    scriptIndex = 0;
    inputCompletionStep = SmokeStep::Done;
    const int width = renderer.getScreenWidth();
    const int height = renderer.getScreenHeight();
    const auto swipe = [&](int startY, int endY) {
      inputScript.push_back(touchDown(width / 2, startY));
      inputScript.push_back(touchMove(width / 2, endY));
      inputScript.push_back(touchRelease(width / 2, endY));
      inputScript.push_back(render("Home swipe result", 4));
    };
    // Back must win over row-reveal gestures, including in empty folders and pickers.
    if (!Storage.mkdir("/books/back-swipe/empty", true)) fail("Failed to create browser Back swipe fixture");
    const auto openBrowser = [&](const char* path, FileBrowserActivity::Mode mode) {
      inputScript.push_back({ScriptActionType::OpenBackSwipeBrowser, MappedInputManager::Button::Back, path, 0,
                             static_cast<int>(mode), 0});
      inputScript.push_back(render("Browser before back swipe", 4));
    };
    const auto checkBrowser = [&](const char* path, bool revealed = false) {
      inputScript.push_back(
          {ScriptActionType::AssertBackSwipeBrowser, MappedInputManager::Button::Back, path, 0, revealed ? 1 : 0, 0});
    };
    const auto horizontalSwipe = [&](int startX, int endX, int y) {
      inputScript.push_back(touchDown(startX, y));
      inputScript.push_back(touchMove(endX, y));
      inputScript.push_back(touchRelease(endX, y));
      inputScript.push_back(render("Browser after horizontal swipe", 4));
    };
    for (const auto mode : {FileBrowserActivity::Mode::Books, FileBrowserActivity::Mode::PickFirmware,
                            FileBrowserActivity::Mode::PickDirectory}) {
      openBrowser("/books/back-swipe/empty", mode);
      horizontalSwipe(8, width / 2, height / 2);
      checkBrowser("/books/back-swipe");
      horizontalSwipe(8, width / 2, height / 2);
      checkBrowser("/books");
      openBrowser("/", mode);
      horizontalSwipe(8, width / 2, height / 2);
      inputScript.push_back(assertActivity("Home"));
    }
    openBrowser("/books/back-swipe", FileBrowserActivity::Mode::Books);
    const int rowY = TouchHeaderBackButton::contentTop(renderer, mappedInputManager) +
                     UITheme::getInstance().getMetrics().verticalSpacing + 24;
    horizontalSwipe(width / 3, width * 3 / 4, rowY);
    checkBrowser("/books/back-swipe");  // Ordinary right swipe only closes a reveal.
    horizontalSwipe(width * 3 / 4, width / 3, rowY);
    checkBrowser("/books/back-swipe", true);
    horizontalSwipe(width / 3, width * 3 / 4, rowY);
    checkBrowser("/books/back-swipe");
    horizontalSwipe(width * 3 / 4, width / 3, rowY);
    checkBrowser("/books/back-swipe", true);
    horizontalSwipe(width / 8, width / 2, rowY);
    checkBrowser("/books");  // Edge Back navigates even while a delete action is revealed.
    const char* screens[] = {"Settings",     "FileBrowser",       "About",
                             "ReleaseNotes", "StatusBarSettings", "FileBrowserSettings"};
    for (int screen = 0; screen < 6; ++screen) {
      if (screen >= 4) {
        inputScript.push_back(
            {ScriptActionType::OpenHomeSwipeScreen, MappedInputManager::Button::Back, nullptr, 0, screen - 4, 0});
        inputScript.push_back(render("Nested settings parent", 4));
      }
      inputScript.push_back(
          {ScriptActionType::OpenHomeSwipeScreen, MappedInputManager::Button::Back, nullptr, 0, screen, 0});
      inputScript.push_back(render("Non-reader Home swipe screen", 4));
      inputScript.push_back(assertActivity(screens[screen]));
      swipe(height * 3 / 4, height / 3);
      inputScript.push_back(assertActivity(screens[screen]));
      swipe(height / 3, height * 3 / 4);
      inputScript.push_back(assertActivity(screens[screen]));
      swipe(height - 8, height * 2 / 3);
      // Release Notes reserves vertical swipes for paging, including its bottom actions.
      inputScript.push_back(assertActivity(screen == 3 ? "ReleaseNotes" : "Home"));
    }
    if (!Storage.writeFile("/books/home-swipe.txt", "TXT bottom-edge Home swipe regression.\n"))
      fail("Failed to write TXT Home swipe fixture");
    inputScript.push_back({ScriptActionType::OpenHomeSwipeScreen, MappedInputManager::Button::Back, nullptr, 0, 6, 0});
    inputScript.push_back(render("TXT before Home swipe regression", 12));
    inputScript.push_back(assertActivity("TxtReader"));
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("TXT without sharing popup", 4));
    inputScript.push_back(assertActivity("TxtReader"));
    swipe(height * 3 / 4, height / 3);
    inputScript.push_back(assertActivity("TxtReader"));
    swipe(height - 8, height * 2 / 3);
    inputScript.push_back(assertActivity("Home"));
    inputScript.push_back(openSmokeBook());
    inputScript.push_back(render("Reader before Home swipe regression", 12));
    inputScript.push_back(assertActivity("EpubReader"));
    swipe(height - 8, height * 2 / 3);
    inputScript.push_back(assertActivity("EpubReaderDrawer"));
#else
    fail("Home swipe checks require a touch simulator");
#endif
  }

  void buildReaderInputScript() {
    inputScript.clear();
    scriptIndex = 0;
    inputCompletionStep = SmokeStep::Done;

    int currentFontIndex = SETTINGS.fontFamily;
    std::vector<uint8_t> currentFontSizes(std::begin(BUILTIN_READER_FONT_SIZES), std::end(BUILTIN_READER_FONT_SIZES));
    if (SETTINGS.sdFontFamilyName[0] != '\0') {
      sdFontSystem.ensureRegistry();
      const auto& families = sdFontSystem.registry().getFamilies();
      for (size_t i = 0; i < families.size(); ++i) {
        if (families[i].name != SETTINGS.sdFontFamilyName) continue;
        currentFontIndex = CrossPointSettings::BUILTIN_FONT_COUNT + static_cast<int>(i);
        currentFontSizes = families[i].availableSizes();
        break;
      }
    }
    const auto sizeIt = std::find(currentFontSizes.begin(), currentFontSizes.end(), SETTINGS.readerFontPointSize);
    const int currentSizeIndex = sizeIt == currentFontSizes.end() ? 0 : std::distance(currentFontSizes.begin(), sizeIt);
    inputScript.push_back(
        {ScriptActionType::ConfigureChapterShortcuts, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
    addTap(MappedInputManager::Button::Power);
    inputScript.push_back(render("Select Chapter from short Power", 4));
    inputScript.push_back(
        {ScriptActionType::AssertActivity, MappedInputManager::Button::Back, "EpubReaderChapterSelection", 0, 0, 0});
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader after cancelling chapter selection", 4));
    inputScript.push_back(press(MappedInputManager::Button::Power));
    inputScript.push_back(waitForPowerLongPress());
    inputScript.push_back(render("Select Chapter from long Power", 4));
    inputScript.push_back(release(MappedInputManager::Button::Power));
    inputScript.push_back(render("Chapter selection after Power release", 4));
    inputScript.push_back(
        {ScriptActionType::AssertActivity, MappedInputManager::Button::Back, "EpubReaderChapterSelection", 0, 0, 0});
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader after long Power chapter shortcut", 4));
    if constexpr (!deviceUsesMetalioFrontButtons()) {
      inputScript.push_back(press(MappedInputManager::Button::Confirm));
      inputScript.push_back(
          {ScriptActionType::WaitForMenuLongPress, MappedInputManager::Button::Confirm, nullptr, 0, 0, 0});
      inputScript.push_back(render("Select Chapter from long Menu", 4));
      inputScript.push_back(release(MappedInputManager::Button::Confirm));
      inputScript.push_back(render("Chapter selection after Menu release", 4));
      inputScript.push_back(
          {ScriptActionType::AssertActivity, MappedInputManager::Button::Back, "EpubReaderChapterSelection", 0, 0, 0});
      addTap(MappedInputManager::Button::Back);
      inputScript.push_back(render("Reader after long Menu chapter shortcut", 4));
    }
    if (mappedInputManager.hasHomeKey()) {
      for (const auto action : {ScriptActionType::HomeTap, ScriptActionType::HomeLongPress}) {
        inputScript.push_back({action, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
        inputScript.push_back(
            {ScriptActionType::WaitForChapterSelection, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
        inputScript.push_back(render("Select Chapter from Home key", 8));
        inputScript.push_back(assertActivity("EpubReaderChapterSelection"));
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Reader after Home chapter shortcut", 4));
        inputScript.push_back(assertActivity("EpubReader"));
      }
      inputScript.push_back(
          {ScriptActionType::ConfigureChapterHomeDoubleTap, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
      inputScript.push_back({ScriptActionType::HomeTap, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
      inputScript.push_back({ScriptActionType::HomeTap, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
      inputScript.push_back(
          {ScriptActionType::WaitForChapterSelection, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
      inputScript.push_back(render("Select Chapter from Home double tap", 4));
      inputScript.push_back(assertActivity("EpubReaderChapterSelection"));
      addTap(MappedInputManager::Button::Back);
      inputScript.push_back(render("Reader after Home double tap chapter shortcut", 4));
      inputScript.push_back(assertActivity("EpubReader"));
    }
    inputScript.push_back(
        {ScriptActionType::ConfigureSearchShortcut, MappedInputManager::Button::Power, nullptr, 0, 0, 0});
    addTap(MappedInputManager::Button::Power);
    inputScript.push_back(render("Search Book from short Power", 4));
    inputScript.push_back(assertActivity("KeyboardEntry"));
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader after cancelling search", 4));
    inputScript.push_back(assertActivity("EpubReader"));
    inputScript.push_back(
        {ScriptActionType::RestoreChapterShortcuts, MappedInputManager::Button::Power, nullptr, 0, 0, 0});

    const int turns = pageTurnCount();
#if CROSSINK_APP_CAP_TOUCH
    if (mappedInputManager.hasTouch()) {
      const int width = renderer.getScreenWidth();
      const int height = renderer.getScreenHeight();
      if (width <= 0 || height <= 0) fail("Touch smoke test has invalid screen dimensions");
      LOG_INF("SMOKE", "Running touch reader input script with %d page turn(s)", turns);
      const int tabY = height - 28;
      for (int i = 0; i < turns; ++i) {
        inputScript.push_back(touchDown(width * 5 / 6, height / 2));
        inputScript.push_back(touchRelease(width * 5 / 6, height / 2));
        inputScript.push_back(render("Reader after touch page forward", 4));
      }

      // Exercise the TTF edit path that replaces the active scalable font IDs:
      // Auto -> Native, switch tabs, then return to the current page.
#if CROSSINK_SCALABLE_FONTS
      if (SETTINGS.sdFontFamilyName[0] != '\0' && sdFontSystem.isScalableFamily(SETTINGS.sdFontFamilyName)) {
        inputScript.push_back(touchDown(width / 2, height - 8));
        inputScript.push_back(touchMove(width / 2, height * 3 / 4));
        inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
        inputScript.push_back(render("Reader Menu opened for TTF Native transition", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(touchDown(width / (static_cast<int>(READER_DRAWER_TAB_COUNT) * 2), tabY));
        inputScript.push_back(touchRelease(width / (static_cast<int>(READER_DRAWER_TAB_COUNT) * 2), tabY));
        addTap(MappedInputManager::Button::Confirm);
        addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("TTF Rendering opened in reader drawer", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("TTF Hinting choices opened in reader drawer", 3));
        const int currentHinting = TTF_RENDER_PROFILES.profileFor(SETTINGS.sdFontFamilyName).hinting;
        inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::EnumOptions, currentHinting));
        const auto hintingDirection = mappedInputManager.menuButton(
            currentHinting > 1 ? MappedInputManager::Button::Up : MappedInputManager::Button::Down);
        for (int i = 0; i < std::abs(currentHinting - 1); ++i) addTap(hintingDirection);
        addTap(MappedInputManager::Button::Confirm);
        inputScript.push_back(render("TTF Native hinting selected", 4));
        inputScript.push_back(assertTtfProfileNative());
        inputScript.push_back(touchDown(width / 2, tabY));
        inputScript.push_back(touchRelease(width / 2, tabY));
        inputScript.push_back(render("Reader Menu tab changed after TTF Native selection", 5));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        addTap(MappedInputManager::Button::Back);
        inputScript.push_back(render("Reader restored after TTF Native selection", 10));
        inputScript.push_back(assertActivity("EpubReader"));
        addTap(MappedInputManager::Button::PageForward);
        inputScript.push_back(render("Reader page turn after TTF Native selection", 5));
      }
#endif

      if (mappedInputManager.hasHomeKey()) {
        // Reader long-Power actions fire at the hold threshold. Their release
        // must not reach main.cpp's global shortcut route and run the same
        // action again. Repeat the gesture to verify the consumed release does
        // not leave the next one latched.
        inputScript.push_back(configureHomeButtonPowerLock());
        inputScript.push_back(press(MappedInputManager::Button::Power));
        inputScript.push_back(waitForPowerLongPress());
        inputScript.push_back(assertHomeButtonDisabled());
        inputScript.push_back(release(MappedInputManager::Button::Power));
        inputScript.push_back(assertHomeButtonDisabled());
        inputScript.push_back(press(MappedInputManager::Button::Power));
        inputScript.push_back(waitForPowerLongPress());
        inputScript.push_back(assertHomeButtonEnabled());
        inputScript.push_back(release(MappedInputManager::Button::Power));
        inputScript.push_back(assertHomeButtonEnabled());

        // X4 Pro reserves the top-edge swipe for its frontlight overlay and
        // moves the reader menu to the bottom edge.
        inputScript.push_back(touchDown(width / 2, 8));
        inputScript.push_back(touchMove(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Frontlight Panel opened from touch gesture", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInputManager);
        inputScript.push_back(touchDown(header.x + header.width - 32, header.y + header.height / 2));
        inputScript.push_back(touchRelease(header.x + header.width - 32, header.y + header.height / 2));
        inputScript.push_back(render("Home opened by Frontlight Panel Home button", 4));
        inputScript.push_back(assertActivity("Home"));
        inputScript.push_back(openSmokeBook());
        inputScript.push_back(render("Reader reopened after Frontlight Panel Home button", 8));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(touchDown(width / 2, 8));
        inputScript.push_back(touchMove(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Frontlight Panel reopened after Home button", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        inputScript.push_back(touchDown(20, height / 3));
        inputScript.push_back(touchMove(20, 8));
        inputScript.push_back(touchRelease(20, 8));
        inputScript.push_back(render("Frontlight Panel remains open after in-drawer swipe up", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        // Use the rendered handle: its position follows the global status text size.
        inputScript.push_back(touchDrawerHandle());
        inputScript.push_back(touchMove(width / 2, 8));
        inputScript.push_back(touchRelease(width / 2, 8));
        inputScript.push_back(render("Reader restored after Frontlight Panel handle drag up", 4));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(touchDown(width / 2, 8));
        inputScript.push_back(touchMove(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Frontlight Panel reopened from touch gesture", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        // The fourth action-bar slot opens Global Settings through the real
        // FrontlightPanelActivity callback path.
        inputScript.push_back(touchFrontlightQuickAction(3));
        inputScript.push_back(render("Global Settings opened from Frontlight Panel", 4));
        inputScript.push_back(assertActivity("Settings"));
        inputScript.push_back(touchDown(width / 2, height * 3 / 4));
        inputScript.push_back(touchMove(width / 2, height / 2));
        inputScript.push_back(touchRelease(width / 2, height / 2));
        inputScript.push_back(render("Global Settings remains open after interior swipe up", 4));
        inputScript.push_back(assertActivity("Settings"));
        inputScript.push_back(touchDown(width / 2, height - 8));
        inputScript.push_back(touchMove(width / 2, height * 3 / 4));
        inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
        inputScript.push_back(render("Reader restored after Settings bottom-edge swipe", 4));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(touchDown(width / 2, 8));
        inputScript.push_back(touchMove(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Frontlight Panel reopened after Global Settings", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        inputScript.push_back(touchFrontlightQuickAction(1));
        inputScript.push_back(render("Sync dialog opened from Frontlight Panel", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        inputScript.push_back(touchDown(width / 2, height - 60));
        inputScript.push_back(touchRelease(width / 2, height - 60));
        inputScript.push_back(render("Reader restored after dismissing Frontlight sync dialog", 4));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(homeLongPress());
        inputScript.push_back(render("Reader Menu opened from simulated Home key hold", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(touchDown(width / 2, height / 2 + 24));
        inputScript.push_back(touchRelease(width / 2, height / 2 + 24));
        inputScript.push_back(render("Reader Font opened from touch reader menu", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(homeTap());
        inputScript.push_back(render("Reader Menu root restored by simulated Home key tap", 8));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(homeTap());
        inputScript.push_back(render("Reader restored by simulated Home key tap at drawer root", 8));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(homeLongPress());
        inputScript.push_back(render("Reader Menu reopened from simulated Home key hold", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(touchDown(width / 2, height * 3 / 4));
        inputScript.push_back(touchMove(width / 2, height - 8));
        inputScript.push_back(touchRelease(width / 2, height - 8));
        inputScript.push_back(render("Reader Menu remains open after in-drawer swipe down", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(touchDrawerHandle());
        inputScript.push_back(touchMove(width / 2, height - 8));
        inputScript.push_back(touchRelease(width / 2, height - 8));
        inputScript.push_back(render("Reader restored after Reader Menu handle drag down", 4));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(disableReaderTouch());
        inputScript.push_back(homeLongPress());
        inputScript.push_back(render("Reader Menu opened from Home key hold with touch disabled", 4));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
        inputScript.push_back(touchDown(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Reader restored after Home key menu with touch disabled", 4));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(homeTap());
        inputScript.push_back(render("Home opened from simulated Home key tap", 8));
        inputScript.push_back(assertActivity("Home"));
        inputScript.push_back(enableReaderTouch());
        inputScript.push_back(openSmokeBook());
        inputScript.push_back(render("Reader reopened after simulated Home key tap", 8));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(touchDown(width / 2, height - 8));
        inputScript.push_back(touchMove(width / 2, height * 3 / 4));
        inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
      } else {
        // Touch readers without a Home key use the same vertical gesture split:
        // swipe down opens reader details/actions and swipe up opens the bottom menu.
        inputScript.push_back(touchDown(width / 2, 8));
        inputScript.push_back(touchMove(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Reader details opened from touch gesture", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        inputScript.push_back({ScriptActionType::CaptureMenuNavigation, MappedInputManager::Button::Down,
                               "reader-details-drawer", 0, 0, 0});
        inputScript.push_back(touchDown(20, height / 3));
        inputScript.push_back(touchMove(20, 8));
        inputScript.push_back(touchRelease(20, 8));
        inputScript.push_back(render("Sticky Reader Details remains open after in-drawer swipe up", 4));
        inputScript.push_back(assertActivity("FrontlightPanel"));
        inputScript.push_back(touchDown(width / 2, height * 3 / 4));
        inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
        inputScript.push_back(render("Reader restored after Sticky details outside tap", 4));
        inputScript.push_back(assertActivity("EpubReader"));
        inputScript.push_back(touchDown(width / 2, height - 8));
        inputScript.push_back(touchMove(width / 2, height * 3 / 4));
        inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
      }
      inputScript.push_back(render("Reader Menu opened from touch gesture", 4));
      inputScript.push_back(assertActivity("EpubReaderDrawer"));

      const int fontTabX = width / (static_cast<int>(READER_DRAWER_TAB_COUNT) * 2);
      inputScript.push_back(touchDown(fontTabX, tabY));
      inputScript.push_back(touchRelease(fontTabX, tabY));
      addTap(MappedInputManager::Button::Confirm);
      inputScript.push_back(render("Touch Reader Font choices", 3));
      addTap(MappedInputManager::Button::Confirm);
      inputScript.push_back(render("Touch Font Family opens on current choice", 4));
      inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::FontFamily, currentFontIndex));
      addTap(MappedInputManager::Button::Back);
      addTap(mappedInputManager.menuButton(MappedInputManager::Button::Down));
      addTap(MappedInputManager::Button::Confirm);
      inputScript.push_back(render("Touch Font Size opens on current choice", 4));
      inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::EnumOptions, currentSizeIndex));
      addTap(MappedInputManager::Button::Back);
      addTap(MappedInputManager::Button::Back);

      // Touch every bottom-drawer tab slot, then dismiss from its handle.
      for (int tab = 0; tab < static_cast<int>(READER_DRAWER_TAB_COUNT); ++tab) {
        const int tabX = width * (tab * 2 + 1) / (static_cast<int>(READER_DRAWER_TAB_COUNT) * 2);
        inputScript.push_back(touchDown(tabX, tabY));
        inputScript.push_back(touchRelease(tabX, tabY));
        inputScript.push_back(render("Touch Reader Menu tab", 3));
        inputScript.push_back(assertActivity("EpubReaderDrawer"));
      }

      const int moreTabX = width / 2;
      inputScript.push_back(touchDown(moreTabX, tabY));
      inputScript.push_back(touchRelease(moreTabX, tabY));
      inputScript.push_back(render("Touch Reader Menu More tab", 3));
      inputScript.push_back(touchReaderDrawerAction(1));
      inputScript.push_back(render("Touch Reader Go to Percent pane", 4));
      inputScript.push_back(assertActivity("EpubReaderDrawer"));
      inputScript.push_back(touchReaderDrawerAction(-1));
      inputScript.push_back(render("Touch Reader More tab restored", 3));
      inputScript.push_back(touchReaderDrawerAction(2));
      inputScript.push_back(render("Touch Reader Auto Page Turn pane", 4));
      inputScript.push_back(assertActivity("EpubReaderDrawer"));
      inputScript.push_back(touchReaderDrawerAction(-1));
      inputScript.push_back(render("Touch Reader More tab restored", 3));
      inputScript.push_back(touchDown(width / 2, height * 3 / 4));
      inputScript.push_back(touchMove(width / 2, height - 8));
      inputScript.push_back(touchRelease(width / 2, height - 8));
      inputScript.push_back(render("Reader Menu remains open after in-drawer swipe down", 4));
      inputScript.push_back(assertActivity("EpubReaderDrawer"));
      inputScript.push_back(touchDrawerHandle(/*tap=*/true));
      inputScript.push_back(render("Reader restored after drawer handle tap", 4));
      inputScript.push_back(assertActivity("EpubReader"));

      inputScript.push_back(touchDown(width / 2, height - 8));
      inputScript.push_back(touchMove(width / 2, height * 3 / 4));
      inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
      inputScript.push_back(render("Reader Menu reopened for bottom-edge Home gesture", 4));
      inputScript.push_back(assertActivity("EpubReaderDrawer"));
      inputScript.push_back(touchDown(width / 2, height * 3 / 4));
      inputScript.push_back(touchMove(width / 2, height / 2 + 8));
      inputScript.push_back(touchRelease(width / 2, height / 2 + 8));
      inputScript.push_back(render("Reader Menu remains open after interior swipe up", 4));
      inputScript.push_back(assertActivity("EpubReaderDrawer"));
      inputScript.push_back(touchDown(width / 2, height - 8));
      inputScript.push_back(touchMove(width / 2, height * 3 / 4));
      inputScript.push_back(touchRelease(width / 2, height * 3 / 4));
      inputScript.push_back(render("Home opened from Reader Menu bottom-edge swipe", 6));
      inputScript.push_back(assertActivity("Home"));
      return;
    }
#endif
    const auto menuDown = mappedInputManager.menuButton(MappedInputManager::Button::Down);
    const auto menuLeft = mappedInputManager.menuButton(MappedInputManager::Button::Left);
    const auto menuRight = mappedInputManager.menuButton(MappedInputManager::Button::Right);
    for (int i = 0; i < turns; i++) {
      addTap(MappedInputManager::Button::PageForward);
      inputScript.push_back(render("Reader after page forward", 4));
    }

    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Reader Menu opened from EPUB", 4));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 0));
    // Change the shared setting through the real in-reader Controls screen.
    addTap(MappedInputManager::Button::Confirm);  // Location
    addTap(MappedInputManager::Button::Confirm);  // Settings
    addTap(menuDown);                             // Status Bar
    addTap(menuDown);                             // Controls
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("In-reader Controls opened", 5));
    inputScript.push_back(assertActivity("ControlsOptions"));
    const int controlsCount = static_cast<int>(buildControlsSettingsParentList(getSettingsList()).size());
    for (int i = 1; i < controlsCount; ++i) addTap(menuDown);
    inputScript.push_back(
        {ScriptActionType::CaptureMenuNavigation, menuDown, "menu-navigation-reader-controls", 0, 0, 0});
    addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Right);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(
        {ScriptActionType::AssertMenuNavigation, menuDown, nullptr, 0, CrossPointSettings::MENU_NAV_CLASSIC, 0});
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader menu after changing Controls", 5));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Settings, ReaderDrawerPane::Root, 1));
    for (int i = 0; i < 3; ++i) addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Right);
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 0));
    addTap(MappedInputManager::Button::Down);
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 1));
    addTap(MappedInputManager::Button::Left);
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 0));
    inputScript.push_back(render("Classic reader menu row navigation", 3));
    inputScript.push_back(
        {ScriptActionType::CaptureMenuNavigation, menuDown, "menu-navigation-reader-classic", 0, 0, 0});
    addTap(MappedInputManager::Button::Back);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Location, ReaderDrawerPane::Root, 0));
    // Restore the starting tab via Select, the classic tab-band control.
    for (int i = 0; i < 4; ++i) addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 0));
    addTap(MappedInputManager::Button::Confirm);  // Location
    addTap(MappedInputManager::Button::Confirm);  // Settings
    addTap(MappedInputManager::Button::Down);
    addTap(MappedInputManager::Button::Down);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("In-reader Controls reopened in Classic", 5));
    inputScript.push_back(assertActivity("ControlsOptions"));
    for (int i = 1; i < controlsCount; ++i) addTap(MappedInputManager::Button::Down);
    addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Left);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(
        {ScriptActionType::AssertMenuNavigation, menuDown, nullptr, 0, CrossPointSettings::MENU_NAV_DIRECTIONAL, 0});
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader menu after restoring Directional", 5));
    for (int i = 0; i < 3; ++i) addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 0));
    // Select retains its original tab-band behavior, including wraparound.
    for (const auto tab : {ReaderDrawerTab::Location, ReaderDrawerTab::Settings, ReaderDrawerTab::Font,
                           ReaderDrawerTab::Layout, ReaderDrawerTab::More}) {
      addTap(MappedInputManager::Button::Confirm);
      inputScript.push_back(render("Reader Menu Select advances tab", 3));
      inputScript.push_back(assertReaderMenu(tab, ReaderDrawerPane::Root, 0));
    }
    addTap(menuLeft);
    addTap(menuLeft);
    inputScript.push_back(render("Reader Menu Font tab reached with Left", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::Root, 0));
    addTap(menuLeft);
    inputScript.push_back(render("Reader Menu wraps left to Settings", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Settings, ReaderDrawerPane::Root, 0));
    addTap(menuRight);
    inputScript.push_back(render("Reader Menu wraps right to Font", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::Root, 0));

    addTap(menuDown);
    inputScript.push_back(render("Reader Menu first row focused", 3));
    addTap(menuDown);
    inputScript.push_back(render("Reader Menu Down moves row focus", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::Root, 1));
    const int lastFontRow = makeReaderDrawerCatalog({})[static_cast<size_t>(ReaderDrawerTab::Font)].count - 1;
    for (int row = 2; row <= lastFontRow; ++row) addTap(menuDown);
    inputScript.push_back(render("Reading aids in Font", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::Root, lastFontRow));
    inputScript.push_back({ScriptActionType::CaptureMenuNavigation, menuDown, "reader-font-reading-aids", 0, 0, 0});
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Ruled Lines choices", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::EnumOptions, 0));
    addTap(MappedInputManager::Button::Back);
    addTap(menuRight);
    inputScript.push_back(render("Reader Menu Right switches tab while a row is focused", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Layout, ReaderDrawerPane::Root, 0));
    addTap(menuLeft);
    addTap(menuDown);
    inputScript.push_back(render("Reader Menu first Font row focused again", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::Root, 0));

    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Reader Font opened from Reader Menu", 4));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::ReaderFont, 0));

    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Font Family opens on current choice", 4));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::FontFamily, currentFontIndex));
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader Font after closing Font Family", 3));

    addTap(menuDown);
    inputScript.push_back(render("Font Size selected", 3));

    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Font Size choices opened", 3));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Font, ReaderDrawerPane::EnumOptions, currentSizeIndex));

#if CROSSINK_APP_READER_SAMPLE_PREVIEW
    addTap(menuDown);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("C3 font size paragraph preview", 4));
#endif

    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader Font after closing Font Size", 4));

#if CROSSINK_APP_READER_SAMPLE_PREVIEW
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("C3 font family picker", 4));
    addTap(menuDown);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("C3 font family paragraph preview", 4));
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("C3 reader font restored", 3));
#endif

    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader Menu tab focus restored", 4));

#if CROSSINK_APP_READER_SAMPLE_PREVIEW
    addTap(menuDown);
    addTap(menuDown);
    addTap(menuDown);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("C3 spacing paragraph preview", 4));
    addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Down);
    inputScript.push_back(render("C3 line spacing adjusted", 4));
    addTap(MappedInputManager::Button::Back);
    addTap(menuDown);
    addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Down);
    inputScript.push_back(render("C3 word spacing adjusted", 4));
    addTap(MappedInputManager::Button::Back);
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("C3 font tab restored", 3));
#endif

    addTap(menuRight);
    inputScript.push_back(render("Reader Menu advanced to next tab", 4));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::Layout, ReaderDrawerPane::Root, 0));

#if CROSSINK_APP_READER_SAMPLE_PREVIEW
    addTap(menuDown);
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("C3 margin paragraph preview", 4));
    addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Down);
    inputScript.push_back(render("C3 vertical margin adjusted", 4));
    addTap(MappedInputManager::Button::Back);
    addTap(menuDown);
    addTap(MappedInputManager::Button::Confirm);
    addTap(MappedInputManager::Button::Down);
    inputScript.push_back(render("C3 horizontal margin adjusted", 4));
    addTap(MappedInputManager::Button::Back);
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("C3 layout tab restored", 3));
#endif

    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader after closing Reader Menu", 4));
    inputScript.push_back(assertActivity("EpubReader"));
    addTap(MappedInputManager::Button::Confirm);
    inputScript.push_back(render("Reader Menu reopened on More", 4));
    inputScript.push_back(assertReaderMenu(ReaderDrawerTab::More, ReaderDrawerPane::Root, 0));
    addTap(MappedInputManager::Button::Back);
    inputScript.push_back(render("Reader restored after checking default tab", 4));

    LOG_INF("SMOKE", "Running reader input script with %d page turn(s)", turns);
  }

#if CROSSINK_APP_CAP_TOUCH
  void buildFileBrowserInputScript() {
    inputScript.clear();
    scriptIndex = 0;
    inputCompletionStep = SmokeStep::FileBrowserSettings;

    if (mappedInputManager.hasHomeKey()) {
      const int width = renderer.getScreenWidth();
      const int height = renderer.getScreenHeight();
      inputScript.push_back(touchDown(width / 2, 8));
      inputScript.push_back(touchMove(width / 2, height / 4));
      inputScript.push_back(touchRelease(width / 2, height / 4));
      inputScript.push_back(render("Frontlight Panel opened outside Reader", 4));
      inputScript.push_back(assertActivity("FrontlightPanel"));
      inputScript.push_back(touchFrontlightQuickAction(4));
      inputScript.push_back(render("Reader touchscreen disabled from Frontlight Panel outside Reader", 4));
      inputScript.push_back(assertActivity("FrontlightPanel"));
      inputScript.push_back(touchDrawerHandle(/*tap=*/true));
      inputScript.push_back(render("File Browser restored after disabling reader touchscreen", 4));
      inputScript.push_back(assertActivity("FileBrowser"));
      inputScript.push_back(assertTouchscreenDisabled());
      inputScript.push_back(touchDown(width / 2, 8));
      inputScript.push_back(touchMove(width / 2, height / 4));
      inputScript.push_back(touchRelease(width / 2, height / 4));
      inputScript.push_back(render("Frontlight Panel reopened outside Reader", 4));
      inputScript.push_back(assertActivity("FrontlightPanel"));
      inputScript.push_back(touchFrontlightQuickAction(4));
      inputScript.push_back(render("Reader touchscreen enabled from Frontlight Panel outside Reader", 4));
      inputScript.push_back(assertActivity("FrontlightPanel"));
      inputScript.push_back(touchDrawerHandle(/*tap=*/true));
      inputScript.push_back(render("File Browser restored after enabling reader touchscreen", 4));
      inputScript.push_back(assertActivity("FileBrowser"));
      inputScript.push_back(assertTouchscreenEnabled());
      inputScript.push_back(
          {ScriptActionType::ClearFrontlightSyncBook, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
      inputScript.push_back(touchDown(width / 2, 8));
      inputScript.push_back(touchMove(width / 2, height / 4));
      inputScript.push_back(touchRelease(width / 2, height / 4));
      inputScript.push_back(render("Frontlight without last-read book", 4));
      inputScript.push_back({ScriptActionType::OpenFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
      inputScript.push_back(render("Unavailable transfer actions rendered", 4));
      inputScript.push_back(
          {ScriptActionType::CheckFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 1, 0});
      inputScript.push_back(press(MappedInputManager::Button::Confirm));
      inputScript.push_back(release(MappedInputManager::Button::Confirm));
      inputScript.push_back(render("Unavailable transfer action cannot activate", 4));
      inputScript.push_back(assertActivity("FrontlightPanel"));
      inputScript.push_back(press(MappedInputManager::Button::Back));
      inputScript.push_back(release(MappedInputManager::Button::Back));
      inputScript.push_back(render("File Browser restored after unavailable transfer", 4));
      inputScript.push_back(assertActivity("FileBrowser"));
      inputScript.push_back(
          {ScriptActionType::PrepareFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
      for (const bool statsEnabled : {true, false}) {
        inputScript.push_back(
            {statsEnabled ? ScriptActionType::EnableReadingStats : ScriptActionType::DisableReadingStats,
             MappedInputManager::Button::Back, nullptr, 0, 0, 0});
        inputScript.push_back(touchDown(width / 2, 8));
        inputScript.push_back(touchMove(width / 2, height / 4));
        inputScript.push_back(touchRelease(width / 2, height / 4));
        inputScript.push_back(render("Frontlight sync from File Browser", 4));
        inputScript.push_back(
            {ScriptActionType::OpenFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
        inputScript.push_back(render("Frontlight sync menu rendered", 4));
        inputScript.push_back(
            {ScriptActionType::CheckFrontlightSync, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
        inputScript.push_back(press(MappedInputManager::Button::Confirm));
        inputScript.push_back(release(MappedInputManager::Button::Confirm));
        inputScript.push_back(render("Frontlight sync opens account settings", 4));
        inputScript.push_back(assertActivity("KOReaderSettings"));
        inputScript.push_back(press(MappedInputManager::Button::Back));
        inputScript.push_back(release(MappedInputManager::Button::Back));
        inputScript.push_back(render("File Browser restored after sync settings", 4));
        inputScript.push_back(assertActivity("FileBrowser"));
      }
      inputScript.push_back({ScriptActionType::EnableReadingStats, MappedInputManager::Button::Back, nullptr, 0, 0, 0});
    }

    const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInputManager);
    const auto backLayout = TouchHeaderBackButton::layout(header);
    const int x = header.x + header.width - backLayout.iconRect.width / 2;
    const int y = backLayout.iconRect.y + backLayout.iconRect.height / 2;
    inputScript.push_back(touchDown(x, y));
    inputScript.push_back(touchRelease(x, y));
    inputScript.push_back(render("File Browser Settings opened from header shortcut", 4));
    inputScript.push_back(assertActivity("FileBrowserSettings"));
    const int rowY = header.y + header.height + 32;
    inputScript.push_back(touchDown(renderer.getScreenWidth() / 2, rowY));
    inputScript.push_back(touchRelease(renderer.getScreenWidth() / 2, rowY));
    inputScript.push_back(render("File Browser Settings toggle without row highlight", 4));
    inputScript.push_back(assertActivity("FileBrowserSettings"));
  }
#endif

  void runReaderInputScript() {
    if (scriptIndex >= inputScript.size()) {
      step = inputCompletionStep;
      return;
    }

    const auto& action = inputScript[scriptIndex++];
    switch (action.type) {
      case ScriptActionType::ClearFrontlightSyncBook:
        APP_STATE.openEpubPath.clear();
        break;
      case ScriptActionType::PrepareFrontlightSync: {
        const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
        if (!bookPath || !Storage.exists(bookPath)) fail("Frontlight sync fixture is missing");
        APP_STATE.openEpubPath = bookPath;
        break;
      }
      case ScriptActionType::DisableReadingStats:
        SETTINGS.trackReadingStats = 0;
        break;
      case ScriptActionType::EnableReadingStats:
        SETTINGS.trackReadingStats = 1;
        break;
      case ScriptActionType::OpenFrontlightSync: {
        auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity());
        if (!panel) fail("Expected frontlight drawer before opening sync menu");
        panel->simulatorActivateQuickAction(1);
        break;
      }
      case ScriptActionType::CheckFrontlightSync: {
        auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity());
        if (!panel) fail("Expected frontlight sync menu");
        const bool unavailable = action.x != 0;
        for (int index = 0; index < 3; ++index) {
          if (panel->simulatorSyncOptionDisabled(index) != unavailable)
            fail("Unexpected transfer availability outside reader");
          const auto row = panel->simulatorSyncOptionRect(index);
          // Sample inside the row background, away from its centered label and rounded corners.
          if (unavailable || index > 0) {
            for (int offset = 0; offset < 8; ++offset)
              if (renderer.isPixelBlack(row.x + row.width / 2 + offset, row.y + 4))
                fail("Unselected sync option is highlighted");
          }
        }
        if (const char* outputDir = std::getenv("CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_CAPTURES")) {
          const auto path = std::filesystem::path(outputDir) / (unavailable                  ? "sync-no-book.pgm"
                                                                : SETTINGS.trackReadingStats ? "sync-stats-on.pgm"
                                                                                             : "sync-stats-off.pgm");
          FILE* image = std::fopen(path.c_str(), "wb");
          if (!image) fail("Cannot create sync menu capture");
          RenderLock lock;
          const int width = renderer.getScreenWidth();
          const int height = renderer.getScreenHeight();
          std::fprintf(image, "P5\n%d %d\n255\n", width, height);
          for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) std::fputc(renderer.isPixelBlack(x, y) ? 0 : 255, image);
          std::fclose(image);
        }
        break;
      }
      case ScriptActionType::OpenFrontlightSettings: {
        auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity());
        if (!panel) fail("Expected frontlight drawer before opening Settings");
        panel->simulatorActivateQuickAction(3);
        break;
      }
      case ScriptActionType::Press:
        mappedInputManager.simulatorInjectPress(action.button);
        break;
      case ScriptActionType::Release:
        mappedInputManager.simulatorInjectRelease(action.button);
        break;
      case ScriptActionType::HomeTap:
        lastInjectedHomeAt = millis();
        simulatorHomeKeyInput.injectTap();
        break;
      case ScriptActionType::HomeLongPress:
        lastInjectedHomeAt = millis();
        simulatorHomeKeyInput.injectLongPress();
        break;
      case ScriptActionType::WaitForChapterSelection:
        if (!activityManager.isCurrentActivityNamed("EpubReaderChapterSelection")) {
          if (millis() - lastInjectedHomeAt > 1000) fail("Home shortcut did not open chapter selection");
          --scriptIndex;
        }
        break;
      case ScriptActionType::ConfigureChapterShortcuts:
        savedChapterShortcuts[0] = SETTINGS.shortPwrBtn;
        savedChapterShortcuts[1] = SETTINGS.longPwrBtn;
        savedChapterShortcuts[2] = SETTINGS.longPressMenuAction;
        savedChapterShortcuts[3] = SETTINGS.longPressBackAction;
        savedChapterShortcuts[4] = SETTINGS.homeButtonTapAction;
        savedChapterShortcuts[5] = SETTINGS.homeButtonLongPressAction;
        savedChapterShortcuts[6] = SETTINGS.homeButtonDoubleTapAction;
        SETTINGS.shortPwrBtn = CrossPointSettings::SELECT_CHAPTER;
        SETTINGS.longPwrBtn = CrossPointSettings::SELECT_CHAPTER;
        SETTINGS.longPressMenuAction = CrossPointSettings::LONG_MENU_SELECT_CHAPTER;
        SETTINGS.longPressBackAction = CrossPointSettings::LONG_MENU_OFF;
        SETTINGS.homeButtonTapAction = CrossPointSettings::SELECT_CHAPTER;
        SETTINGS.homeButtonLongPressAction = CrossPointSettings::SELECT_CHAPTER;
        SETTINGS.homeButtonDoubleTapAction = CrossPointSettings::IGNORE;
        break;
      case ScriptActionType::ConfigureChapterHomeDoubleTap:
        SETTINGS.homeButtonTapAction = CrossPointSettings::IGNORE;
        SETTINGS.homeButtonDoubleTapAction = CrossPointSettings::SELECT_CHAPTER;
        break;
      case ScriptActionType::ConfigureSearchShortcut:
        SETTINGS.shortPwrBtn = CrossPointSettings::SEARCH_BOOK;
        break;
      case ScriptActionType::RestoreChapterShortcuts:
        SETTINGS.shortPwrBtn = savedChapterShortcuts[0];
        SETTINGS.longPwrBtn = savedChapterShortcuts[1];
        SETTINGS.longPressMenuAction = savedChapterShortcuts[2];
        SETTINGS.longPressBackAction = savedChapterShortcuts[3];
        SETTINGS.homeButtonTapAction = savedChapterShortcuts[4];
        SETTINGS.homeButtonLongPressAction = savedChapterShortcuts[5];
        SETTINGS.homeButtonDoubleTapAction = savedChapterShortcuts[6];
        break;
      case ScriptActionType::WaitForMenuLongPress:
        if (mappedInputManager.getHeldTime() < 650) --scriptIndex;
        break;
      case ScriptActionType::ConfigureHomeButtonPowerLock:
        SETTINGS.homeButtonInReaderEnabled = 1;
        SETTINGS.shortPwrBtn = CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER;
        SETTINGS.longPwrBtn = CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER;
        break;
      case ScriptActionType::WaitForPowerLongPress:
        if (mappedInputManager.getHeldTime() < SETTINGS.getPowerButtonLongPressDuration()) {
          --scriptIndex;
        }
        break;
      case ScriptActionType::AssertHomeButtonDisabled:
        if (SETTINGS.homeButtonInReaderEnabled) fail("Long Power did not disable the Home button");
        break;
      case ScriptActionType::AssertHomeButtonEnabled:
        if (!SETTINGS.homeButtonInReaderEnabled) fail("Long Power did not enable the Home button");
        break;
      case ScriptActionType::AssertTouchscreenDisabled:
        if (!SETTINGS.disableReaderTouchscreen) fail("Expected reader touchscreen to be disabled");
        break;
      case ScriptActionType::AssertTouchscreenEnabled:
        if (SETTINGS.disableReaderTouchscreen) fail("Expected reader touchscreen to be enabled");
        break;
      case ScriptActionType::AssertTtfProfileNative:
#if CROSSINK_SCALABLE_FONTS
        if (TTF_RENDER_PROFILES.profileFor(SETTINGS.sdFontFamilyName).hinting != 1) {
          fail("Expected active TTF profile to use native hinting");
        }
#endif
        break;
      case ScriptActionType::OpenBackSwipeBrowser:
        activityManager.replaceActivity(std::make_unique<FileBrowserActivity>(
            renderer, mappedInputManager, action.label, static_cast<FileBrowserActivity::Mode>(action.x)));
        break;
      case ScriptActionType::AssertBackSwipeBrowser: {
        const auto* browser = dynamic_cast<FileBrowserActivity*>(activityManager.simulatorCurrentActivity());
        if (!browser || browser->simulatorFolderPath() != action.label ||
            browser->simulatorDeleteRevealed() != (action.x != 0) || browser->simulatorTouchActive())
          fail("Browser Back/reveal/press mismatch: expected %s, revealed=%d", action.label, action.x);
        RenderLock lock;
        captureStatusBarScreen(action.x ? "browser-delete-revealed" : "browser-back-restored");
        break;
      }
      case ScriptActionType::OpenHomeSwipeScreen:
        switch (action.x) {
          case 0:
            activityManager.replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager));
            break;
          case 1:
            activityManager.replaceActivity(
                std::make_unique<FileBrowserActivity>(renderer, mappedInputManager, "/books"));
            break;
          case 2:
            activityManager.replaceActivity(std::make_unique<AboutActivity>(renderer, mappedInputManager));
            break;
          case 3:
            activityManager.replaceActivity(std::make_unique<ReleaseNotesActivity>(
                renderer, mappedInputManager, ReleaseNotesActivity::Mode::FromSettings));
            break;
          case 4:
            activityManager.pushActivity(std::make_unique<StatusBarSettingsActivity>(renderer, mappedInputManager));
            break;
          case 5:
            activityManager.pushActivity(std::make_unique<SettingsActivity>(renderer, mappedInputManager, false, true,
                                                                            SettingsActivity::View::FileBrowser));
            break;
          case 6:
            activityManager.goToReader("/books/home-swipe.txt", true);
            break;
        }
        break;
      case ScriptActionType::OpenSmokeBook: {
        const char* bookPath = std::getenv("CROSSINK_SIMULATOR_SMOKE_BOOK");
        if (bookPath == nullptr || bookPath[0] == '\0') fail("Smoke test book path is missing");
        activityManager.goToReader(bookPath, true);
        break;
      }
      case ScriptActionType::DisableReaderTouch:
        SETTINGS.disableReaderTouchscreen = true;
        break;
      case ScriptActionType::EnableReaderTouch:
        SETTINGS.disableReaderTouchscreen = false;
        break;
      case ScriptActionType::TouchDown:
#if CROSSINK_APP_CAP_TOUCH
        mappedInputManager.simulatorInjectTouchDown(action.x, action.y);
#endif
        break;
      case ScriptActionType::TouchDrawerHandle: {
#if CROSSINK_APP_CAP_TOUCH
        const auto touchHandle = [&](const auto& handle) {
          if (handle.width <= 0 || handle.height <= 0) fail("Drawer handle has no published target");
          const int x = handle.x + handle.width / 2;
          const int y = handle.y + handle.height / 2;
          mappedInputManager.simulatorInjectTouchDown(x, y);
          if (action.x) inputScript.insert(inputScript.begin() + scriptIndex, touchRelease(x, y));
        };
        if (auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity())) {
          touchHandle(panel->simulatorHandleRect());
        } else if (auto* drawer = dynamic_cast<EpubReaderDrawerActivity*>(activityManager.simulatorCurrentActivity())) {
          touchHandle(drawer->simulatorHandleRect());
        } else {
          fail("No visible drawer handle for touch gesture");
        }
#endif
        break;
      }
      case ScriptActionType::TouchReaderDrawerAction:
#if CROSSINK_APP_CAP_TOUCH
        if (auto* drawer = dynamic_cast<EpubReaderDrawerActivity*>(activityManager.simulatorCurrentActivity())) {
          const auto hit = drawer->simulatorActionRect(action.x);
          if (hit.width <= 0 || hit.height <= 0) fail("Reader drawer action has no published target");
          const int x = hit.x + hit.width / 2;
          const int y = hit.y + hit.height / 2;
          mappedInputManager.simulatorInjectTouchDown(x, y);
          inputScript.insert(inputScript.begin() + scriptIndex, touchRelease(x, y));
        } else {
          fail("No reader drawer for its touch action");
        }
#endif
        break;
      case ScriptActionType::TouchReaderTopDrawerHome:
#if CROSSINK_APP_CAP_TOUCH
        if (auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity())) {
          const auto hit = panel->simulatorHomeButtonRect();
          mappedInputManager.simulatorInjectTouchDown(hit.x + hit.width / 2, hit.y + hit.height / 2);
          inputScript.insert(inputScript.begin() + scriptIndex,
                             touchRelease(hit.x + hit.width / 2, hit.y + hit.height / 2));
        } else {
          fail("No reader top drawer for Home action");
        }
#endif
        break;
      case ScriptActionType::TouchFrontlightQuickAction:
#if CROSSINK_APP_CAP_TOUCH
        if (auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity())) {
          const auto hit = panel->simulatorQuickActionRect(action.x);
          if (hit.width <= 0 || hit.height <= 0) fail("Frontlight quick action has no published target");
          mappedInputManager.simulatorInjectTouchDown(hit.x + hit.width / 2, hit.y + hit.height / 2);
          // Queue the matching release before the next existing render step.
          inputScript.insert(inputScript.begin() + scriptIndex,
                             touchRelease(hit.x + hit.width / 2, hit.y + hit.height / 2));
        } else {
          fail("No Frontlight Panel for quick action");
        }
#endif
        break;
      case ScriptActionType::TouchMove:
#if CROSSINK_APP_CAP_TOUCH
        mappedInputManager.simulatorInjectTouchMove(action.x, action.y);
#endif
        break;
      case ScriptActionType::TouchRelease:
#if CROSSINK_APP_CAP_TOUCH
        mappedInputManager.simulatorInjectTouchRelease(action.x, action.y);
#endif
        break;
      case ScriptActionType::AssertReaderMenu: {
        if (!activityManager.isCurrentActivityNamed("EpubReaderDrawer"))
          fail("Expected reader menu for navigation assertion");
        const auto* drawer = static_cast<EpubReaderDrawerActivity*>(activityManager.simulatorCurrentActivity());
        const auto& state = drawer->simulatorState();
        if ((state.pane == ReaderDrawerPane::FontFamily || state.pane == ReaderDrawerPane::EnumOptions) &&
            !drawer->simulatorFocusedRowVisible())
          fail("Reader picker current choice is not highlighted and visible");
        if (static_cast<int>(state.tab) != action.x || static_cast<int>(state.pane) != action.y ||
            state.selectedIndex != action.settleFrames)
          fail("Reader menu navigation mismatch: tab=%d pane=%d row=%d, expected %d/%d/%d", static_cast<int>(state.tab),
               static_cast<int>(state.pane), state.selectedIndex, action.x, action.y, action.settleFrames);
        break;
      }
      case ScriptActionType::AssertSettingsNavigation: {
        if (!activityManager.isCurrentActivityNamed("Settings")) fail("Expected settings for navigation assertion");
        const auto* settings = static_cast<SettingsActivity*>(activityManager.simulatorCurrentActivity());
        if (settings->simulatorCategoryIndex() != action.x || settings->simulatorSelectedIndex() != action.y)
          fail("Settings navigation mismatch: category=%d row=%d, expected %d/%d", settings->simulatorCategoryIndex(),
               settings->simulatorSelectedIndex(), action.x, action.y);
        break;
      }
      case ScriptActionType::AssertMenuNavigation: {
        RenderLock lock;
        if (SETTINGS.menuNavigation != action.x) fail("Menu navigation selection failed");
        SETTINGS.menuNavigation = 255;
        if (!SETTINGS.loadFromFile() || SETTINGS.menuNavigation != action.x)
          fail("Menu navigation did not survive reloading saved settings");
        break;
      }
      case ScriptActionType::WaitForSettingsCategory: {
        const auto* settings = dynamic_cast<SettingsActivity*>(activityManager.simulatorCurrentActivity());
        if (!settings) fail("Expected Settings during classic hold");
        if (settings->simulatorCategoryIndex() != action.x) --scriptIndex;
        break;
      }
      case ScriptActionType::CaptureMenuNavigation: {
        RenderLock lock;
        captureStatusBarScreen(action.label);
        break;
      }
      case ScriptActionType::WaitForNavigationHold:
        if (mappedInputManager.getHeldTime() < 650) --scriptIndex;
        break;
      case ScriptActionType::AssertAboutTopIndex: {
        const auto* about = dynamic_cast<AboutActivity*>(activityManager.simulatorCurrentActivity());
        if (!about || about->simulatorTopIndex() != action.x)
          fail("About button moved to row %d, expected %d", about ? about->simulatorTopIndex() : -1, action.x);
        break;
      }
      case ScriptActionType::AssertActivity:
        if (!activityManager.isCurrentActivityNamed(action.label)) fail("Expected current activity: %s", action.label);
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_READER_TOP_DRAWER")) {
          if (auto* panel = dynamic_cast<FrontlightPanelActivity*>(activityManager.simulatorCurrentActivity())) {
            if (panel->simulatorShowsReaderDetails() == Frontlight.present())
              fail("Reader top drawer did not match frontlight capability");
          }
        }
        if (std::getenv("CROSSINK_SIMULATOR_SMOKE_HOME_SWIPE")) {
          RenderLock lock;
          captureStatusBarScreen(action.label);
        }
        break;
      case ScriptActionType::Render:
        queueStep(action.label, SmokeStep::ReaderInput, action.settleFrames);
        break;
    }
  }
};

SimulatorSmokeTest smokeTest;

}  // namespace

void runSimulatorSmokeTestTick() { smokeTest.tick(); }

bool simulatorInterceptNetworkRestart(const uint32_t target, const uint32_t payload) {
  if (!capturedNetworkRestart.armed) return false;
  ++capturedNetworkRestart.count;
  capturedNetworkRestart.target = target;
  capturedNetworkRestart.payload = payload;
  LOG_INF("SMOKE", "Captured network restart target=%u payload=%u", target, payload);
  return true;
}

// Every scenario except the release notes one starts with What's New already dismissed so it cannot cover Home.
void prepareSimulatorSmokeState() {
  // Smoke tests and scripted-input harnesses (scripts/test_*.py) expect to drive Home directly.
  const bool harness = std::getenv("CROSSINK_SIMULATOR_SMOKE_TEST") || std::getenv("CROSSPOINT_SIM_INPUT_SCRIPT");
  if (harness && !std::getenv("CROSSINK_SIMULATOR_SMOKE_RELEASE_NOTES"))
    APP_STATE.releaseNotesSeen = RELEASE_NOTES_REVISION;
}

#endif
