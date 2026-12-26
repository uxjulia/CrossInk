#include "EpubReaderActivity.h"
#if CROSSINK_EPUB_PRERENDER
#include "TextPagePrerender.h"
#endif

#include <Arduino.h>
#include <BidiUtils.h>
#include <BookKey.h>
#include <ComplexShaper.h>

#if !CROSSINK_SCALABLE_FONTS
#include <DropCapStrikeCache.h>
#endif
#include <Epub/Page.h>
#include <Epub/PageCountEstimator.h>
#include <Epub/PreparedEpubLayout.h>
#include <Epub/SpineSizeLookup.h>
#include <Epub/blocks/TextBlock.h>
#include <Epub/css/CssCacheSource.h>
#include <Epub/css/CssParser.h>
#include <Epub/hyphenation/Hyphenator.h>
#include <FontCacheManager.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <ZipFile.h>
#if CROSSINK_SCALABLE_FONTS
#include <HalScalableFont.h>
#endif
#include <I18n.h>
#ifndef SIMULATOR
#include <InputWake.h>
#endif
#include <Logging.h>
#include <Memory.h>
#include <MemoryBudget.h>
#include <OwnedFileSwap.h>
#include <Utf8.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

#include "../settings/DictionarySelectActivity.h"
#include "../settings/KOReaderSettingsActivity.h"
#include "AutoPageTurnInterval.h"
#include "BookFontSystem.h"
#include "BookSearchActivity.h"
#include "BookSearchSelection.h"
#include "BookStatsActivity.h"
#include "BookStatsTracking.h"
#include "ButtonImageZoomActivity.h"
#include "ClipAdvanceCollector.h"
#include "ClipSelectionActivity.h"
#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DeviceCapabilities.h"
#include "DictionaryWordSelectActivity.h"
#include "EpubGrayscale.h"
#include "EpubReaderBookmarkListActivity.h"
#include "EpubReaderChapterSelectionActivity.h"
#include "EpubReaderClippingListActivity.h"
#include "EpubReaderDrawerActivity.h"
#include "EpubReaderFootnoteSelectActivity.h"
#include "EpubReaderFootnotesActivity.h"
#include "EpubReaderPercentSelectionActivity.h"
#include "EpubReaderUtils.h"
#include "EpubReflowCheckpoint.h"
#include "GlobalActions.h"
#include "HapticFeedback.h"
#include "HyphenationPackStore.h"
#include "ImageZoomActivity.h"
#include "KOReaderCredentialStore.h"
#include "KOReaderSyncActivity.h"
#include "LookedUpWordsActivity.h"
#include "MappedInputManager.h"
#include "NearbyBookPositionSyncActivity.h"
#include "PageWordGeometry.h"
#include "ProgressMapper.h"
#include "QrDisplayActivity.h"
#include "QuickActions.h"
#include "ReaderFontLoading.h"
#include "ReaderRefreshScope.h"
#include "ReaderRuling.h"
#include "ReaderUtils.h"
#include "ReadingPace.h"
#include "ReadingSessionStats.h"
#include "RecentBooksStore.h"
#include "SdCardFont.h"
#include "SdCardFontSystem.h"
#include "SearchText.h"
#include "SilentRestart.h"
#include "WordRef.h"
#include "activities/home/RecentBookProgress.h"
#include "activities/reader/ControlsOptionsActivity.h"
#include "activities/settings/HyphenationManagerActivity.h"
#include "activities/settings/StatusBarSettingsActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/IntervalSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "clippings/ClippingHighlightGeometry.h"
#include "clippings/ClippingMatchTracker.h"
#include "clippings/ClippingTextMatcher.h"
#include "clippings/ClippingsManager.h"
#include "components/TouchRegistry.h"
#include "components/UITheme.h"
#if CROSSINK_APP_CAP_TOUCH
#include "components/TouchHeaderBackButton.h"
#endif
#include "fontIds.h"
#include "sync/BookSyncFile.h"
#include "util/BookCacheUtils.h"
#include "util/BookMoveUtils.h"
#include "util/Dictionary.h"
#include "util/EpubDisplayProgress.h"
#include "util/ScreenshotUtil.h"

namespace {
// The caller owns RenderLock. The main-loop idle hook cannot acquire it while
// a foreground reader build is running (CrossPoint #4524). Call only between
// parser/build steps, after their storage locks have been released.
void idleReaderDisplayDuringBuild() {
#if FREEINK_DEVICE_EEGO_A4
  display.controllerIdle();
#endif
}

constexpr unsigned long READER_LONG_PRESS_MS = 1000;
// pagesPerRefresh now comes from SETTINGS.getRefreshFrequency()
constexpr uint16_t DEFAULT_AUTO_PAGE_TURN_INTERVAL_S = 30;
constexpr uint16_t MIN_AUTO_PAGE_TURN_INTERVAL_S = autoPageTurnInterval::MIN_SECONDS;
constexpr uint16_t MAX_AUTO_PAGE_TURN_INTERVAL_S = autoPageTurnInterval::MAX_SECONDS;
constexpr int MAX_PAGE_LOAD_RETRIES = 3;
constexpr uint8_t LEGACY_READER_SETTINGS_FILE_VERSION = 1;
constexpr uint8_t PRE_WORD_SPACING_READER_SETTINGS_FILE_VERSION = 2;
constexpr uint8_t PRE_INDEXING_METHOD_READER_SETTINGS_FILE_VERSION = 3;
constexpr uint8_t PRE_DICTIONARY_FONT_READER_SETTINGS_FILE_VERSION = 4;
constexpr uint8_t PRE_POINT_SIZE_READER_SETTINGS_FILE_VERSION = 5;
constexpr uint8_t PRE_DICTIONARY_FONT_SIZE_READER_SETTINGS_FILE_VERSION = 6;
constexpr uint8_t PRE_SPLIT_SCREEN_MARGIN_READER_SETTINGS_FILE_VERSION = 7;
constexpr uint8_t PRE_GLOBAL_DARK_MODE_READER_SETTINGS_FILE_VERSION = 8;
constexpr uint8_t PRE_FIELD_OVERRIDES_READER_SETTINGS_FILE_VERSION = 9;
constexpr uint8_t PRE_IMAGE_GRAYSCALE_READER_SETTINGS_FILE_VERSION = 10;
constexpr uint8_t PRE_CHARACTER_SPACING_READER_SETTINGS_FILE_VERSION = 11;
constexpr uint8_t PRE_PUBLISHER_FONTS_READER_SETTINGS_FILE_VERSION = 12;
constexpr uint8_t PRE_TEXT_DARKNESS_READER_SETTINGS_FILE_VERSION = 13;
constexpr uint8_t PRE_TWO_TONE_AA_READER_SETTINGS_FILE_VERSION = 14;
constexpr uint8_t PRE_RULED_LINES_READER_SETTINGS_FILE_VERSION = 15;
constexpr uint8_t PRE_WORD_HOLD_ACTION_READER_SETTINGS_FILE_VERSION = 16;
constexpr uint8_t PRE_AUTO_FIT_READER_SETTINGS_FILE_VERSION = 17;
constexpr uint8_t READER_SETTINGS_FILE_VERSION = 18;
constexpr uint8_t READER_SETTINGS_FLAG_CUSTOM = 1 << 0;
constexpr uint8_t READER_SETTINGS_FLAG_AUTO_PAGE_TURN = 1 << 1;
constexpr uint8_t READER_SETTINGS_FLAG_RENDER_MODE = 1 << 2;
constexpr uint8_t READER_SETTINGS_FLAG_DICTIONARY_FONT = 1 << 3;
constexpr uint8_t READER_SETTINGS_FLAG_SAFE_MODE = 1 << 4;
constexpr char READER_SETTINGS_FILE_NAME[] = "/reader_settings.bin";
constexpr unsigned long RENDER_MODE_TOAST_MS = 1500UL;
constexpr unsigned long MIN_MANUAL_PAGE_TURN_GAP_MS = 200UL;
// Shared dwell time for the transient bookmark/completed/tilt confirmations.
constexpr unsigned long TRANSIENT_FEEDBACK_MS = 1000UL;
constexpr unsigned long IDLE_SD_FONT_PREWARM_DELAY_MS = 400UL;
constexpr unsigned long IDLE_CHAPTER_START_MS = 800UL;
constexpr unsigned long IDLE_CHAPTER_SLICE_GAP_MS = 150UL;
constexpr uint16_t NEXT_CHAPTER_PREFETCH_PAGES = 3;

bool readerInputWakePending() {
#ifndef SIMULATOR
  return InputWake::hasPendingEdge() || InputWake::hasPendingButtons();
#else
  // The simulator injects input via MappedInputManager rather than hardware IRQs.
  return false;
#endif
}

constexpr uint32_t IDLE_SD_FONT_PREWARM_MIN_FREE = 64U * 1024U;
constexpr uint32_t IDLE_SD_FONT_PREWARM_MIN_MAX_ALLOC = 40U * 1024U;
constexpr unsigned long MIN_READING_STATS_PAGE_MS = 2000UL;
constexpr uint32_t MIN_READING_PACE_SAMPLE_SECONDS = 2;
constexpr uint16_t FOOTNOTE_PREVIEW_MAX_PAGES = 3;
#if CROSSINK_APP_CAP_TOUCH
constexpr int TOUCH_FOOTNOTE_TARGET_SIZE = 48;
#endif
constexpr uint8_t PUBLISHER_PAGE_NUMBER_LEFT_MARGIN_MIN = 15;
constexpr int PUBLISHER_PAGE_NUMBER_X = 5;

int publisherPageNumberX(const GfxRenderer& renderer) {
#if (defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO) || \
    (defined(FREEINK_DEVICE_X4CLASSIC) && FREEINK_DEVICE_X4CLASSIC)
  if (renderer.getOrientation() == GfxRenderer::Orientation::LandscapeCounterClockwise) {
    return PUBLISHER_PAGE_NUMBER_X + 5;
  }
#endif

  return PUBLISHER_PAGE_NUMBER_X;
}

uint32_t pagesCentipages(const float pages) {
  if (pages <= 0.0f) {
    return 0;
  }
  if (pages >= static_cast<float>(UINT32_MAX) / 100.0f) {
    return UINT32_MAX;
  }
  return static_cast<uint32_t>(pages * 100.0f + 0.5f);
}

std::string confirmationHeading(const StrId actionLabelId) {
  return std::string(tr(STR_CONFIRM)) + ": " + std::string(I18N.get(actionLabelId));
}

EpubRenderMode normalizeRenderMode(const uint8_t rawMode) {
  return isValidEpubRenderMode(rawMode) ? static_cast<EpubRenderMode>(rawMode) : EpubRenderMode::CrossInkDefault;
}

uint8_t normalizeRenderModeRaw(const uint8_t rawMode) { return static_cast<uint8_t>(normalizeRenderMode(rawMode)); }

void getSyncPageAnchors(const Section& section, const int page, std::optional<uint16_t>& paragraphIndex,
                        std::optional<uint16_t>& listItemIndex) {
  if (page < 0 || page >= section.pageCount) {
    return;
  }

  const uint16_t sourcePage = static_cast<uint16_t>(page);
  if (const auto pIdx = section.getParagraphIndexForPage(sourcePage)) {
    paragraphIndex = *pIdx;
  }
  if (const auto liIdx = section.getListItemIndexForPage(sourcePage); liIdx.has_value() && *liIdx > 0) {
    listItemIndex = *liIdx;
  }
}

uint64_t hashFootnotePreviewAnchor(const std::string& anchor) {
  uint64_t hash = 1469598103934665603ULL;
  for (const char c : anchor) {
    hash ^= static_cast<uint8_t>(c);
    hash *= 1099511628211ULL;
  }
  return hash;
}

const char* labelForRenderModeToast(const EpubRenderMode renderMode) {
  switch (renderMode) {
    case EpubRenderMode::Balanced:
      return tr(STR_BALANCED_MODE);
    case EpubRenderMode::Light:
      return tr(STR_LIGHT_MODE);
    case EpubRenderMode::CrossInkDefault:
    default:
      return "";
  }
}

std::array<EpubRenderMode, 3> fallbackModesForSelection(const EpubRenderMode selectedMode, uint8_t& count) {
  switch (selectedMode) {
    case EpubRenderMode::Balanced:
      count = 2;
      return {EpubRenderMode::Balanced, EpubRenderMode::Light, EpubRenderMode::Light};
    case EpubRenderMode::Light:
      count = 1;
      return {EpubRenderMode::Light, EpubRenderMode::Light, EpubRenderMode::Light};
    case EpubRenderMode::CrossInkDefault:
    default:
      count = 3;
      return {EpubRenderMode::CrossInkDefault, EpubRenderMode::Balanced, EpubRenderMode::Light};
  }
}

struct SectionBuildProfile {
  EpubRenderMode renderMode;
  bool embeddedStyle;
  bool focusReadingEnabled;
  bool guideReadingEnabled;
  const char* label;
  bool safeMode;
};

const char* sectionBuildLabelForRenderMode(const EpubRenderMode renderMode) {
  switch (renderMode) {
    case EpubRenderMode::Balanced:
      return "balanced";
    case EpubRenderMode::Light:
      return "light";
    case EpubRenderMode::CrossInkDefault:
    default:
      return "primary";
  }
}

SectionBuildProfile buildProfileForRenderMode(const EpubRenderMode renderMode) {
  return SectionBuildProfile{renderMode,
                             SETTINGS.embeddedStyle != 0,
                             SETTINGS.focusReadingEnabled != 0,
                             SETTINGS.guideReadingEnabled != 0,
                             sectionBuildLabelForRenderMode(renderMode),
                             false};
}

bool shouldAttemptSafeModeFallback() {
  return SETTINGS.embeddedStyle != 0 || SETTINGS.focusReadingEnabled != 0 || SETTINGS.guideReadingEnabled != 0;
}

SectionBuildProfile safeModeBuildProfile() {
  return SectionBuildProfile{EpubRenderMode::Light, false, false, false, "safe", true};
}

struct SectionBuildAttempt {
  bool succeeded;
  bool lowMemory;
};

struct SectionFallbackResult {
  bool succeeded = false;
  bool lastAttemptLowMemory = false;
  bool usedSafeMode = false;
};

template <typename BuildFn, typename BeforeRetryFn>
SectionFallbackResult runSectionBuildFallbacks(const EpubRenderMode selectedMode, const bool allowSafeMode,
                                               BuildFn& build, BeforeRetryFn& beforeRetry,
                                               const SectionBuildAttempt* initialAttempt = nullptr) {
  SectionFallbackResult result;
  uint8_t fallbackCount = 0;
  const auto fallbackModes = fallbackModesForSelection(selectedMode, fallbackCount);
  uint8_t firstModeIndex = 0;
  if (initialAttempt) {
    result.succeeded = initialAttempt->succeeded;
    result.lastAttemptLowMemory = initialAttempt->lowMemory;
    firstModeIndex = 1;
  }
  for (uint8_t i = firstModeIndex; i < fallbackCount && !result.succeeded; ++i) {
    const SectionBuildProfile profile = buildProfileForRenderMode(fallbackModes[i]);
    if (i > 0) {
      if (!result.lastAttemptLowMemory) break;
      beforeRetry(profile);
    }
    const SectionBuildAttempt attempt = build(profile);
    result.succeeded = attempt.succeeded;
    result.lastAttemptLowMemory = attempt.lowMemory;
  }

  if (!result.succeeded && result.lastAttemptLowMemory && allowSafeMode) {
    const SectionBuildProfile profile = safeModeBuildProfile();
    beforeRetry(profile);
    const SectionBuildAttempt attempt = build(profile);
    result.succeeded = attempt.succeeded;
    result.lastAttemptLowMemory = attempt.lowMemory;
    result.usedSafeMode = attempt.succeeded;
  }
  return result;
}

ReaderRenderSpec readerRenderSpecForProfile(const int fontId, const uint16_t viewportWidth,
                                            const uint16_t viewportHeight, const SectionBuildProfile& profile) {
  ReaderRenderSpec spec = SETTINGS.readerRenderSpec(viewportWidth, viewportHeight, profile.renderMode);
  spec.fontId = fontId;
  spec.embeddedStyle = profile.embeddedStyle;
  if (!spec.embeddedStyle) spec.publisherFonts = PublisherFonts::Off;
#if CROSSINK_SCALABLE_FONTS
  if (spec.publisherFonts != PublisherFonts::Off) spec.publisherFontSignature = bookFontSystem.signature();
#endif
  spec.focusReadingEnabled = profile.focusReadingEnabled;
  spec.guideReadingEnabled = profile.guideReadingEnabled;
  return spec;
}

// Section loads the linked styles for each chapter in document order. Only
// font selection needs the separate whole-book stylesheet cache.
bool needsFontCss(bool embedded, EpubRenderMode mode, const char* sdFamily, uint8_t publisherFonts) {
  if (!embedded || mode == EpubRenderMode::Light) return false;
#if CROSSINK_SCALABLE_FONTS
  if (publisherFonts != static_cast<uint8_t>(PublisherFonts::Off)) return true;
#else
  (void)publisherFonts;
#endif
  return sdFamily[0] != 0;
}

void ensureReaderSdFontLoaded(GfxRenderer& renderer, Epub* epub) {
  if (epub &&
      needsFontCss(SETTINGS.embeddedStyle, normalizeRenderMode(SETTINGS.epubRenderMode), SETTINGS.sdFontFamilyName,
                   SETTINGS.publisherFonts) &&
      !epub->ensureCssCache()) {
    LOG_ERR("READER", "Could not prepare requested embedded styles");
  }
  const auto* css = epub ? epub->getCssParser() : nullptr;
  const auto renderMode = normalizeRenderMode(SETTINGS.epubRenderMode);
  const bool useCssSizes = SETTINGS.embeddedStyle && renderMode != EpubRenderMode::Light;
  if (epub && useCssSizes) epub->ensureBodyTextScale();
  sdFontSystem.setContentSizeScales(
      css && useCssSizes && SETTINGS.sdFontFamilyName[0]
          ? css->contentFontSizeScales(EpubBodyTextSize::size(epub->bodyTextScale(renderMode)))
          : std::array<uint16_t, 2>{512, 192});
  sdFontSystem.ensureLoaded(renderer);
  // S3 scalable faces are already kept in PSRAM. Keep their small catalog while
  // reading too, so opening Font Size does not rescan the SD card. Bitmap/C3
  // paths retain the previous heap-headroom behavior.
#if CROSSINK_SCALABLE_FONTS
  if (sdFontSystem.hasResidentScalableFamily(SETTINGS.sdFontFamilyName)) return;
#endif
  sdFontSystem.releaseRegistry();
}

void applySafeModeReaderSettings() {
  SETTINGS.epubRenderMode = static_cast<uint8_t>(EpubRenderMode::Light);
  SETTINGS.embeddedStyle = 0;
  SETTINGS.focusReadingEnabled = 0;
  SETTINGS.guideReadingEnabled = 0;
}

bool hasEmSpacePrefix(const char* text) {
  return text && static_cast<unsigned char>(text[0]) == 0xE2 && static_cast<unsigned char>(text[1]) == 0x80 &&
         static_cast<unsigned char>(text[2]) == 0x83;
}

bool hasEmSpacePrefix(const std::string& text) { return text.size() >= 3 && hasEmSpacePrefix(text.c_str()); }

bool hasVisibleWordText(const char* text) {
  const char* cursor = text + (hasEmSpacePrefix(text) ? 3 : 0);
  while (*cursor) {
    if (*cursor != ' ' && *cursor != '\t' && *cursor != '\r' && *cursor != '\n') return true;
    cursor++;
  }
  return false;
}

bool hasVisibleWordText(const std::string& text) { return hasVisibleWordText(text.c_str()); }

struct ClippingPageMatch {
  uint32_t sourceStart = UINT32_MAX;
  uint32_t sourceEnd = UINT32_MAX;
  uint16_t startWord = 0;
  uint16_t endWord = 0;
  uint16_t tableSelection = UINT16_MAX;
  bool startsAtClipStart = false;
  bool reachesClipEnd = false;
};

bool isUtf8SpaceAt(const char* cursor, size_t& advance) {
  const auto c = static_cast<unsigned char>(cursor[0]);
  if (c == 0xC2 && cursor[1] != '\0' && static_cast<unsigned char>(cursor[1]) == 0xA0) {
    advance = 2;
    return true;
  }
  if (c == 0xE2 && cursor[1] != '\0' && cursor[2] != '\0' && static_cast<unsigned char>(cursor[1]) == 0x80) {
    const auto c2 = static_cast<unsigned char>(cursor[2]);
    if (c2 == 0x83 || c2 == 0xAF) {
      advance = 3;
      return true;
    }
  }
  return false;
}

bool nextClipToken(const char*& cursor, const char*& tokenStart, size_t& tokenLen) {
  while (*cursor != '\0') {
    size_t advance = 0;
    if (std::isspace(static_cast<unsigned char>(*cursor)) || isUtf8SpaceAt(cursor, advance)) {
      cursor += advance > 0 ? advance : 1;
      continue;
    }
    break;
  }
  if (*cursor == '\0') {
    tokenStart = nullptr;
    tokenLen = 0;
    return false;
  }

  tokenStart = cursor;
  while (*cursor != '\0') {
    size_t advance = 0;
    if (std::isspace(static_cast<unsigned char>(*cursor)) || isUtf8SpaceAt(cursor, advance)) {
      break;
    }
    cursor++;
  }
  tokenLen = static_cast<size_t>(cursor - tokenStart);
  return true;
}

uint16_t countClipTokens(const std::string& text) {
  uint16_t count = 0;
  const char* cursor = text.c_str();
  const char* token = nullptr;
  size_t len = 0;
  while (nextClipToken(cursor, token, len) && count < UINT16_MAX) {
    count++;
  }
  return count;
}

bool advanceClipCursorToToken(const std::string& text, const uint16_t targetIndex, const char*& cursor,
                              const char*& tokenStart, size_t& tokenLen) {
  cursor = text.c_str();
  uint16_t index = 0;
  while (nextClipToken(cursor, tokenStart, tokenLen)) {
    if (index == targetIndex) {
      return true;
    }
    index++;
  }
  tokenStart = nullptr;
  tokenLen = 0;
  return false;
}

ClippingTextMatcher::TokenFragmentResult matchPageWordToToken(const TextBlock& block, const uint16_t wordIndex,
                                                              const char* token, const size_t tokenLen,
                                                              const size_t tokenOffset = 0) {
  const char* word = block.wordText(wordIndex);
  const char* visibleWord = word + (hasEmSpacePrefix(word) ? 3 : 0);
  return ClippingTextMatcher::matchTokenFragmentWithLength(visibleWord, block.wordEndsWithInsertedHyphen(wordIndex),
                                                           token, tokenLen, tokenOffset);
}

template <typename Pages, typename Callback>
bool forEachPageTextLine(const Pages& page, Callback&& callback) {
  using CallbackType = std::remove_reference_t<Callback>;
  return page.forEachTextLine(
      [](const PageTextLine& line, void* context) { return (*static_cast<CallbackType*>(context))(line); }, &callback);
}

template <typename Pages, typename Callback>
bool forEachVisiblePageWord(const Pages& page, Callback&& callback) {
  uint16_t wordIndex = 0;
  return forEachPageTextLine(page, [&](const PageTextLine& line) {
    const auto& block = *line.block;
    const uint16_t count = block.wordCount();
    for (uint16_t i = 0; i < count; ++i) {
      const char* word = block.wordText(i);
      const char* visibleWord = word + (hasEmSpacePrefix(word) ? 3 : 0);
      bool hasVisibleText = false;
      for (const char* p = visibleWord; *p != '\0'; ++p) {
        if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
          hasVisibleText = true;
          break;
        }
      }
      if (!hasVisibleText) continue;

      if (!callback(wordIndex, line, block, i)) {
        return false;
      }
      wordIndex++;
    }
    return true;
  });
}

template <typename Pages>
bool matchClipRunFromPageWord(const Pages& page, const std::string& clippingText, const uint16_t startPageWord,
                              const uint16_t startClipToken, const uint16_t minPartialMatch,
                              const uint8_t expectedTableColumn, ClippingPageMatch& match,
                              const bool allowShortBoundary = false) {
  const char* cursor = nullptr;
  const char* token = nullptr;
  size_t tokenLen = 0;
  if (!advanceClipCursorToToken(clippingText, startClipToken, cursor, token, tokenLen)) {
    return false;
  }

  uint16_t matchedTokens = 0;
  uint16_t lastWord = startPageWord;
  size_t tokenOffset = 0;
  bool reachedClipEnd = false;
  bool stoppedByMismatch = false;
  uint16_t tableSelection = UINT16_MAX;
  const bool tableColumnOnly = expectedTableColumn != UINT8_MAX;

  forEachVisiblePageWord(
      page, [&](const uint16_t wordIndex, const PageTextLine& line, const TextBlock& block, const size_t i) {
        if (wordIndex < startPageWord) {
          return true;
        }
        if (tableColumnOnly && wordIndex == startPageWord) {
          tableSelection = line.tableSelection;
          if (!ClippingHighlightGeometry::matchesTableColumn(
                  expectedTableColumn, static_cast<uint8_t>(tableSelection % TableFragmentRow::MAX_SERIALIZED_CELLS),
                  TableFragmentRow::MAX_SERIALIZED_CELLS)) {
            return false;
          }
        }
        if (tableColumnOnly && !ClippingHighlightGeometry::matchesTableSelection(tableSelection, line.tableSelection)) {
          return true;
        }

        const auto fragmentResult = matchPageWordToToken(block, static_cast<uint16_t>(i), token, tokenLen, tokenOffset);
        if (fragmentResult.match == ClippingTextMatcher::TokenFragmentMatch::MISMATCH) {
          stoppedByMismatch = true;
          return false;
        }

        lastWord = wordIndex;
        if (fragmentResult.match == ClippingTextMatcher::TokenFragmentMatch::CONTINUES_TOKEN) {
          tokenOffset += fragmentResult.tokenBytes;
          return true;
        }

        matchedTokens++;
        tokenOffset = 0;
        if (!nextClipToken(cursor, token, tokenLen)) {
          reachedClipEnd = true;
          return false;
        }
        return true;
      });

  if (matchedTokens == 0) {
    return false;
  }

  if (stoppedByMismatch) {
    return false;
  }

  if (!ClippingTextMatcher::isReliableRun(startClipToken, reachedClipEnd, matchedTokens, minPartialMatch) &&
      !(allowShortBoundary && (startClipToken == 0 || startPageWord == 0))) {
    return false;
  }

  match.startWord = startPageWord;
  match.endWord = lastWord;
  match.tableSelection = tableSelection;
  match.startsAtClipStart = startClipToken == 0;
  match.reachesClipEnd = reachedClipEnd;
  return true;
}

template <typename Pages>
bool findClippingTextInPages(const Pages& page, const std::string& clippingText, ClippingPageMatch& match,
                             bool* uniqueMatch = nullptr, const uint8_t expectedTableColumn = UINT8_MAX,
                             const bool allowShortBoundary = false, const uint16_t requiredBoundary = UINT16_MAX) {
  if (clippingText.empty()) return false;

  const uint16_t tokenCount = countClipTokens(clippingText);
  if (tokenCount == 0) return false;
  const uint16_t minPartialMatch = std::min<uint16_t>(tokenCount, 3);
  const bool tableColumnOnly = expectedTableColumn != UINT8_MAX;

  ClippingMatchTracker matches;

  forEachVisiblePageWord(
      page, [&](const uint16_t wordIndex, const PageTextLine& line, const TextBlock& block, const size_t i) {
        if (tableColumnOnly && (!ClippingHighlightGeometry::isTableColumnCandidate(line.tableSelection) ||
                                line.tableSelection % TableFragmentRow::MAX_SERIALIZED_CELLS != expectedTableColumn)) {
          return true;
        }
        const char* cursor = clippingText.c_str();
        const char* token = nullptr;
        size_t tokenLen = 0;
        uint16_t tokenIndex = 0;
        while (nextClipToken(cursor, token, tokenLen)) {
          if (tokenIndex >= tokenCount) {
            break;
          }
          ClippingPageMatch candidate;
          if (matchPageWordToToken(block, static_cast<uint16_t>(i), token, tokenLen).match !=
                  ClippingTextMatcher::TokenFragmentMatch::MISMATCH &&
              matchClipRunFromPageWord(page, clippingText, wordIndex, tokenIndex, minPartialMatch, expectedTableColumn,
                                       candidate, allowShortBoundary) &&
              (requiredBoundary == UINT16_MAX ||
               (candidate.startWord < requiredBoundary && candidate.endWord >= requiredBoundary))) {
            if (matches.record(candidate.startWord, candidate.endWord)) {
              match = candidate;
            }
            if (!uniqueMatch || !matches.unique()) {
              return false;
            }
          }
          tokenIndex++;
        }
        return true;
      });

  if (uniqueMatch) {
    *uniqueMatch = matches.unique();
  }
  return matches.found();
}

uint16_t countVisiblePageWords(const Page& page) {
  uint16_t count = 0;
  forEachVisiblePageWord(page, [&](const uint16_t, const PageTextLine&, const TextBlock&, const size_t) {
    if (count == UINT16_MAX) return false;
    count++;
    return true;
  });
  return count;
}

// A view over two already-loaded pages; words are visited without copying text.
struct AdjacentClippingPages {
  const Page& first;
  const Page& second;

  bool forEachTextLine(bool (*callback)(const PageTextLine&, void*), void* context) const {
    return first.forEachTextLine(callback, context) && second.forEachTextLine(callback, context);
  }
};

bool findClippingTextOnPage(Section& section, const Page& page, const std::string& clippingText,
                            ClippingPageMatch& match, bool* uniqueMatch = nullptr,
                            const uint8_t expectedTableColumn = UINT8_MAX) {
  if (findClippingTextInPages(page, clippingText, match, uniqueMatch, expectedTableColumn)) return true;

  // Only read a neighbor if this page has an otherwise plausible short fragment.
  // A coincidental trailing "and" must agree with text across the page break.
  ClippingPageMatch shortMatch;
  if (!findClippingTextInPages(page, clippingText, shortMatch, nullptr, expectedTableColumn, true)) return false;

  const uint16_t currentWordCount = countVisiblePageWords(page);
  if (currentWordCount == 0) return false;
  for (const int direction : {1, -1}) {
    const int neighborIndex = section.currentPage + direction;
    if (neighborIndex < 0 || neighborIndex >= section.pageCount) continue;
    // Keep at most one temporary neighboring page, and release it on each attempt.
    // loadPage scopes its reader or reuses the build handle; currentPage is unchanged.
    auto neighbor = section.loadPage(neighborIndex);
    if (!neighbor) {
      LOG_ERR("CLIP", "Could not verify clipping across page %d", neighborIndex);
      continue;
    }
    const bool nextPage = direction > 0;
    const uint16_t boundary = nextPage ? currentWordCount : countVisiblePageWords(*neighbor);
    if (boundary == 0) continue;
    const AdjacentClippingPages pages{nextPage ? page : *neighbor, nextPage ? *neighbor : page};
    if (!findClippingTextInPages(pages, clippingText, match, uniqueMatch, expectedTableColumn, false, boundary)) {
      continue;
    }
    if (nextPage) {
      match.endWord = currentWordCount - 1;
      match.reachesClipEnd = false;
    } else {
      match.startWord = 0;
      match.endWord -= boundary;
      match.startsAtClipStart = false;
    }
    return true;
  }
  return false;
}

bool findClippingStoredRangeOnPage(const Page& page, const Clipping& clipping, const uint16_t currentPage,
                                   const uint16_t currentPageCount, ClippingPageMatch& match) {
  if (clipping.wordCount == 0 || clipping.pageCount == 0 || currentPageCount == 0 || currentPage >= currentPageCount) {
    return false;
  }
  if (clipping.startPage > clipping.endPage || currentPage < clipping.startPage || currentPage > clipping.endPage) {
    return false;
  }

  const uint16_t pageWordCount = countVisiblePageWords(page);
  if (pageWordCount == 0) return false;

  uint16_t startWord = 0;
  uint16_t endWord = static_cast<uint16_t>(pageWordCount - 1);
  if (currentPage == clipping.startPage) {
    if (clipping.startWordIndex >= pageWordCount) return false;
    startWord = clipping.startWordIndex;
  }
  if (currentPage == clipping.endPage) {
    if (clipping.endWordIndex >= pageWordCount) return false;
    endWord = clipping.endWordIndex;
  }
  if (startWord > endWord) return false;

  match.startWord = startWord;
  match.endWord = endWord;
  match.tableSelection = clipping.tableSelection;
  return true;
}

bool findClippingSourceRangeOnPage(const Page& page, const Clipping& clipping, ClippingPageMatch& match) {
  if (!clippingHasSourceRange(clipping)) return false;
  bool found = false;
  forEachVisiblePageWord(page, [&](const uint16_t, const PageTextLine&, const TextBlock& block, const size_t i) {
    const auto source = block.wordSourceRange(i);
    found = source.valid() && source.start < clipping.sourceEnd && source.end > clipping.sourceStart;
    return !found;
  });
  if (found) {
    match.sourceStart = clipping.sourceStart;
    match.sourceEnd = clipping.sourceEnd;
  }
  return found;
}

void cacheClippingSourceRangeOnPage(const Page& page, const size_t index, const Clipping& clipping,
                                    const uint16_t currentPage, const ClippingPageMatch& match) {
  if (clippingHasSourceRange(clipping) || clippingSourceRangeBlocked(clipping) ||
      (currentPage != clipping.startPage && currentPage != clipping.endPage))
    return;
  uint32_t start = UINT32_MAX, end = 0;
  bool complete = true;
  std::string_view prefix, suffix;
  forEachVisiblePageWord(
      page, [&](const uint16_t word, const PageTextLine& line, const TextBlock& block, const size_t i) {
        if (word < match.startWord || word > match.endWord ||
            !ClippingHighlightGeometry::matchesTableSelection(match.tableSelection, line.tableSelection))
          return true;
        const auto source = block.wordSourceRange(i);
        if (source.known() && !source.valid()) return true;
        if (!source.valid()) {
          complete = false;
          return false;
        }
        const char* text = block.wordText(i);
        size_t length = block.wordTextLen(i);
        if (hasEmSpacePrefix(text)) {
          text += 3;
          length -= 3;
        }
        if (block.wordEndsWithInsertedHyphen(i) && length && text[length - 1] == '-') --length;
        if (source.start < start) {
          start = source.start;
          prefix = std::string_view(text, length);
        }
        if (source.end > end) {
          end = source.end;
          suffix = std::string_view(text, length);
        }
        return true;
      });
  if (complete && start < end) {
    bool edgesMatch = false;
    if (!CLIPPINGS.clippingTextMatchesEdges(clipping, currentPage == clipping.startPage ? prefix : std::string_view{},
                                            currentPage == clipping.endPage ? suffix : std::string_view{}, edgesMatch))
      return;
    if (!edgesMatch) {
      CLIPPINGS.cacheSourceRange(index, UINT32_MAX, 0);
      return;
    }
    CLIPPINGS.cacheSourceRange(index, currentPage == clipping.startPage ? start : UINT32_MAX,
                               currentPage == clipping.endPage ? end : UINT32_MAX);
  }
}

uint16_t clampSectionPage(const uint32_t page, const uint16_t pageCount) {
  if (pageCount == 0) return 0;
  return static_cast<uint16_t>(std::min<uint32_t>(page, pageCount - 1));
}

uint16_t pageFromStoredProgress(const float progress, const uint16_t pageCount) {
  if (pageCount == 0 || progress <= 0.0f) return 0;
  if (progress >= 1.0f) return static_cast<uint16_t>(pageCount - 1);
  return clampSectionPage(static_cast<uint32_t>(progress * static_cast<float>(pageCount) + 0.001f), pageCount);
}

uint16_t approximateRelayoutPage(const Clipping& clipping, const uint16_t currentPageCount) {
  if (currentPageCount == 0) return 0;
  if (clipping.pageCount <= 1) return 0;

  const uint32_t oldLastPage = static_cast<uint32_t>(clipping.pageCount - 1);
  const uint32_t newLastPage = static_cast<uint32_t>(currentPageCount - 1);
  const uint32_t scaledPage =
      (static_cast<uint32_t>(clipping.startPage) * newLastPage + oldLastPage / 2U) / oldLastPage;
  return clampSectionPage(scaledPage, currentPageCount);
}

uint16_t resolveParagraphJumpPage(const Section& section, const uint16_t paragraphIndex, const uint16_t fallbackPage) {
  if (section.pageCount == 0 || paragraphIndex == UINT16_MAX) return fallbackPage;

  const uint16_t pageCount = static_cast<uint16_t>(section.pageCount);
  const uint16_t clampedFallback = clampSectionPage(fallbackPage, pageCount);
  const auto paragraphPage = section.getPageForParagraphIndex(paragraphIndex);
  if (!paragraphPage.has_value()) return clampedFallback;

  const uint16_t startPage = clampSectionPage(*paragraphPage, pageCount);
  if (clampedFallback < startPage) return startPage;

  if (paragraphIndex < UINT16_MAX - 1) {
    const auto nextParagraphPage = section.getPageForParagraphIndex(static_cast<uint16_t>(paragraphIndex + 1));
    if (nextParagraphPage.has_value() && *nextParagraphPage > startPage && clampedFallback >= *nextParagraphPage) {
      return static_cast<uint16_t>(*nextParagraphPage - 1);
    }
  }

  return clampedFallback;
}

uint8_t tableColumnForSelection(const uint16_t tableSelection) {
  return tableSelection == UINT16_MAX ? UINT8_MAX
                                      : static_cast<uint8_t>(tableSelection % TableFragmentRow::MAX_SERIALIZED_CELLS);
}

bool pageContainsClippingText(Section& section, const std::string& clippingText, const uint16_t page,
                              const uint8_t expectedTableColumn = UINT8_MAX) {
  section.currentPage = page;
  auto loadedPage = section.loadPage(page);
  if (!loadedPage) return false;

  ClippingPageMatch match;
  return findClippingTextOnPage(section, *loadedPage, clippingText, match, nullptr, expectedTableColumn);
}

bool findClippingPageNear(Section& section, const std::string& clippingText, const uint16_t center,
                          const uint16_t radius, uint16_t& outPage, const uint8_t expectedTableColumn = UINT8_MAX) {
  if (section.pageCount == 0) return false;

  const uint16_t pageCount = static_cast<uint16_t>(section.pageCount);
  const uint16_t clampedCenter = clampSectionPage(center, pageCount);
  if (pageContainsClippingText(section, clippingText, clampedCenter, expectedTableColumn)) {
    outPage = clampedCenter;
    return true;
  }

  for (uint16_t distance = 1; distance <= radius; ++distance) {
    if (clampedCenter >= distance) {
      const uint16_t before = static_cast<uint16_t>(clampedCenter - distance);
      if (pageContainsClippingText(section, clippingText, before, expectedTableColumn)) {
        outPage = before;
        return true;
      }
    }
    const uint32_t after = static_cast<uint32_t>(clampedCenter) + distance;
    if (after < pageCount &&
        pageContainsClippingText(section, clippingText, static_cast<uint16_t>(after), expectedTableColumn)) {
      outPage = static_cast<uint16_t>(after);
      return true;
    }
  }
  return false;
}

uint16_t resolveClippingJumpPage(Section& section, const Clipping& clipping, const std::string& clippingText,
                                 const uint16_t fallbackPage) {
  if (clippingHasSourceRange(clipping)) {
    const uint16_t center = approximateRelayoutPage(clipping, section.pageCount);
    // Source positions are separate from the older visible-text progress LUT.
    // Verify nearby pages by their actual word ranges, never by repeated text.
    for (int distance = 0; distance <= 8; ++distance) {
      for (const int direction : {-1, 1}) {
        if (distance == 0 && direction == 1) continue;
        const int candidate = static_cast<int>(center) + direction * distance;
        if (candidate < 0 || candidate >= section.pageCount) continue;
        auto page = section.loadPage(candidate);
        ClippingPageMatch match;
        if (page && findClippingSourceRangeOnPage(*page, clipping, match)) return candidate;
      }
    }
    return fallbackPage;
  }
  constexpr uint16_t SEARCH_RADIUS = 8;
  if (section.pageCount == 0) return fallbackPage;

  const uint16_t pageCount = static_cast<uint16_t>(section.pageCount);
  const uint8_t expectedTableColumn = tableColumnForSelection(clipping.tableSelection);
  uint16_t resolvedPage = clampSectionPage(fallbackPage, pageCount);
  const uint16_t approximatePage = approximateRelayoutPage(clipping, pageCount);
  if (!clippingText.empty() &&
      findClippingPageNear(section, clippingText, approximatePage, SEARCH_RADIUS, resolvedPage, expectedTableColumn)) {
    return resolvedPage;
  }

  if (clipping.paragraphIndex != UINT16_MAX) {
    const auto paragraphPage = section.getPageForParagraphIndex(clipping.paragraphIndex);
    if (paragraphPage.has_value() && !clippingText.empty() &&
        findClippingPageNear(section, clippingText, clampSectionPage(*paragraphPage, pageCount), SEARCH_RADIUS,
                             resolvedPage, expectedTableColumn)) {
      return resolvedPage;
    }
  }

  if (!clippingText.empty()) {
    findClippingPageNear(section, clippingText, resolvedPage, SEARCH_RADIUS, resolvedPage, expectedTableColumn);
  }
  return resolvedPage;
}

// Keep only hashes for a query and its two neighbors on each side. Each
// bit represents one matching prefix ending at the current visible word.
std::optional<uint16_t> findSearchMatchOnPage(const Page& page, const std::vector<std::string>& tokens,
                                              const uint16_t context[4], int& bestScore, int maxScore) {
  constexpr size_t maxWords = (BookTextScanner::SNIPPET_BYTES + 1) / 2;
  const size_t count = tokens.size();
  if (!count || count > maxWords) return std::nullopt;
  uint16_t hashes[maxWords + 4] = {};
  uint64_t prefixes = 0;
  unsigned pending = 0;
  std::optional<uint16_t> best;
  size_t index = 0;
  std::string word;
  const auto advance = [&](uint16_t hash) {
    hashes[index % std::size(hashes)] = hash;
    if (pending & 4) {
      const size_t start = index - count - 1;
      const auto agrees = [&](size_t slot, size_t pos) {
        return context[slot] && hashes[pos % std::size(hashes)] == context[slot];
      };
      const int score = (start >= 2 && agrees(0, start - 2)) + (start >= 1 && agrees(1, start - 1)) +
                        agrees(2, index - 1) + agrees(3, index);
      if (score > bestScore) {
        bestScore = score;
        best = static_cast<uint16_t>(start);
      }
    }
    pending = (pending & 3) << 1;
    ++index;
  };
  forEachVisiblePageWord(page, [&](uint16_t, const PageTextLine&, const TextBlock& block, size_t i) {
    const char* text = block.wordText(static_cast<uint16_t>(i));
    SearchText::normalizeWord(text + (hasEmSpacePrefix(text) ? 3 : 0), word);
    uint64_t candidates = (prefixes << 1) | 1;
    prefixes = 0;
    for (size_t k = 0; candidates && k < count; ++k, candidates >>= 1) {
      if ((candidates & 1) && SearchText::wordMatchesWildcard(word, tokens[k])) prefixes |= uint64_t{1} << k;
    }
    if (prefixes & (uint64_t{1} << (count - 1))) pending |= 1;
    advance(SearchText::wordHash(word));
    return bestScore < maxScore;
  });
  advance(0);
  advance(0);
  return best;
}

// Mirrors findClippingPageNear's alternating-outward scan: a search hit only gives an
// approximate paragraph (like a clipping with no cached source range), so every page in
// the window is checked by text instead of assuming the paragraph-resolved page is exact.
bool findSearchHighlightPageNear(Section& section, const std::vector<std::string>& queryTokens,
                                 const uint16_t context[4], const uint16_t center, const uint16_t radius,
                                 uint16_t& outPage, uint16_t& startWord) {
  if (section.pageCount == 0 || queryTokens.empty()) return false;
  const uint16_t pageCount = static_cast<uint16_t>(section.pageCount);
  const uint16_t clampedCenter = clampSectionPage(center, pageCount);
  int bestScore = -1;
  const int maxScore = std::count_if(context, context + 4, [](uint16_t hash) { return hash != 0; });
  // Closer pages win ties. Stop as soon as every available neighbor agrees.
  const auto consider = [&](uint16_t candidate) {
    auto page = section.loadPage(candidate);
    if (!page) return;
    if (auto match = findSearchMatchOnPage(*page, queryTokens, context, bestScore, maxScore)) {
      startWord = *match;
      outPage = candidate;
    }
  };
  consider(clampedCenter);
  for (uint16_t distance = 1; distance <= radius && bestScore < maxScore; ++distance) {
    if (clampedCenter >= distance) consider(clampedCenter - distance);
    if (bestScore < maxScore && clampedCenter + distance < pageCount) consider(clampedCenter + distance);
  }
  return bestScore >= 0;
}

ToastRect computeToastRect(const GfxRenderer& renderer, const char* msg) {
  constexpr int toastPadX = 20;
  constexpr int toastPadY = 12;
  const int msgW = renderer.getTextWidth(UI_10_FONT_ID, msg);
  const int msgH = renderer.getLineHeight(UI_10_FONT_ID);
  const int toastW = msgW + toastPadX * 2;
  const int toastH = msgH + toastPadY * 2;
  const int toastX = (renderer.getScreenWidth() - toastW) / 2;
  const int toastY = (renderer.getScreenHeight() - toastH) / 2;
  return {toastX, toastY, toastW, toastH};
}

void drawToastBuffer(const GfxRenderer& renderer, const char* msg) {
  constexpr int toastPadX = 20;
  constexpr int toastPadY = 12;
  const bool toastBackgroundBlack = ReaderUtils::readerForegroundBlack();
  const ToastRect toast = computeToastRect(renderer, msg);
  renderer.fillRect(toast.x, toast.y, toast.w, toast.h, toastBackgroundBlack);
  renderer.drawRect(toast.x, toast.y, toast.w, toast.h, !toastBackgroundBlack);
  renderer.drawText(UI_10_FONT_ID, toast.x + toastPadX, toast.y + toastPadY, msg, !toastBackgroundBlack);
}

void drawToast(const GfxRenderer& renderer, const char* msg) {
  drawToastBuffer(renderer, msg);
  renderer.displayBuffer();
}

void drawPublisherPageMarkers(const GfxRenderer& renderer, const Page& page, const int contentTop,
                              const int contentBottom, const bool foregroundBlack = true) {
  if (!SETTINGS.publisherPageNumbers || page.publisherPageMarkers.empty()) {
    return;
  }

  const int lineHeight = renderer.getLineHeight(SMALL_FONT_ID);
  const int lineStep = std::max(1, lineHeight - 2);
  const int availableHeight = contentBottom - contentTop;
  if (availableHeight <= lineHeight) {
    return;
  }

  for (const auto& marker : page.publisherPageMarkers) {
    const char* label = marker.label;
    if (!label || label[0] == '\0') {
      continue;
    }

    bool hasNonAscii = false;
    int labelLen = 0;
    int maxCharWidth = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(label); *p != '\0'; p++) {
      if (*p >= 0x80) {
        hasNonAscii = true;
        break;
      }
      if (*p <= ' ') {
        continue;
      }
      const char ch[2] = {static_cast<char>(*p), '\0'};
      maxCharWidth = std::max(maxCharWidth, renderer.getTextWidth(SMALL_FONT_ID, ch));
      labelLen++;
    }

    if (labelLen == 0) {
      continue;
    }

    const int x = publisherPageNumberX(renderer);
    if (hasNonAscii) {
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, label);
      const int maxY = contentBottom - lineHeight;
      const int y = maxY < contentTop ? contentTop : std::min(std::max(contentTop + marker.yPos, contentTop), maxY);
      renderer.drawTextRotated90CW(SMALL_FONT_ID, x, y + textWidth, label, foregroundBlack);
      continue;
    }

    const int markerHeight = lineHeight + (labelLen - 1) * lineStep;
    int y = contentTop + marker.yPos - lineHeight / 2;
    const int maxY = contentBottom - markerHeight;
    y = maxY < contentTop ? contentTop : std::min(std::max(y, contentTop), maxY);

    int row = 0;
    for (const char* p = label; *p != '\0'; p++) {
      if (static_cast<unsigned char>(*p) <= ' ') {
        continue;
      }
      const char ch[2] = {*p, '\0'};
      const int charWidth = renderer.getTextWidth(SMALL_FONT_ID, ch);
      renderer.drawText(SMALL_FONT_ID, x + (maxCharWidth - charWidth) / 2, y + row * lineStep, ch, foregroundBlack);
      row++;
    }
  }
}

uint8_t effectiveReaderLeftMargin() {
  return SETTINGS.publisherPageNumbers
             ? std::max<uint8_t>(SETTINGS.screenMarginHorizontal, PUBLISHER_PAGE_NUMBER_LEFT_MARGIN_MIN)
             : SETTINGS.screenMarginHorizontal;
}

struct ReaderViewportLayout {
  int marginTop;
  int marginRight;
  int marginBottom;
  int marginLeft;
  uint16_t viewportWidth;
  uint16_t viewportHeight;
};

#if !CROSSINK_APP_CAP_TOUCH
// Extra clearance beyond the calibrated bezel, ordered top/right/bottom/left.
// The native hints follow the physical buttons, not the logical reading edge.
std::array<int, 4> footnoteButtonHintInsets(const GfxRenderer& renderer, const Rect& safe) {
  const Rect base = UITheme::getInstance().getScreenSafeArea(renderer, false, false);
  return {safe.y - base.y, base.x + base.width - (safe.x + safe.width), base.y + base.height - (safe.y + safe.height),
          safe.x - base.x};
}
#endif

ReaderViewportLayout computeReaderViewportLayout(GfxRenderer& renderer, const bool automaticPageTurnActive,
                                                 const bool showFootnoteHeader = false) {
  ReaderViewportLayout layout{};
  renderer.getOrientedViewableTRBL(&layout.marginTop, &layout.marginRight, &layout.marginBottom, &layout.marginLeft);
  layout.marginLeft += effectiveReaderLeftMargin();
  layout.marginRight += SETTINGS.screenMarginHorizontal;

  const int topStatusBarReservedHeight = ReaderUtils::getTopStatusBarReservedHeight(renderer);
  if (topStatusBarReservedHeight > 0) {
    layout.marginTop += std::max(static_cast<int>(SETTINGS.screenMarginVertical),
                                 topStatusBarReservedHeight + ReaderUtils::TOP_STATUS_BAR_TEXT_PADDING);
  } else {
    layout.marginTop += SETTINGS.screenMarginVertical;
  }

#if CROSSINK_APP_CAP_TOUCH
  if (showFootnoteHeader) {
    const Rect header = TouchHeaderBackButton::compactHeaderRect(renderer);
    layout.marginTop =
        std::max(layout.marginTop, header.y + header.height + static_cast<int>(SETTINGS.screenMarginVertical));
  }
#else
  if (showFootnoteHeader) {
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    const auto reserve = footnoteButtonHintInsets(renderer, safe);
    layout.marginTop += reserve[0];
    layout.marginRight += reserve[1];
    layout.marginBottom += reserve[2];
    layout.marginLeft += reserve[3];
  }
#endif

  layout.marginBottom += ReaderUtils::getReaderFooterReservedHeight(renderer, automaticPageTurnActive);

  layout.viewportWidth = renderer.getScreenWidth() - layout.marginLeft - layout.marginRight;
  layout.viewportHeight = renderer.getScreenHeight() - layout.marginTop - layout.marginBottom;
  return layout;
}

bool releaseReaderSdFontCachesForLowMemory(const GfxRenderer& renderer, const char* tag, const char* reason,
                                           bool textLayout = false) {
  const int fontId = SETTINGS.getReaderFontId();
  if (!renderer.isSdCardFont(fontId)) {
    return false;
  }

#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  const auto before = MemoryBudget::snapshot();
#endif
  bool released = renderer.releaseSdCardFontBitmapsForLowMemory(fontId);
  if (!textLayout || !MemoryBudget::hasHeap(MemoryBudget::snapshot(), MemoryBudget::EPUB_TEXT_LAYOUT_MIN_FREE,
                                            MemoryBudget::EPUB_TEXT_LAYOUT_MIN_MAX_ALLOC)) {
    released = renderer.releaseSdCardFontForLowMemory(fontId) || released;
  }
  if (!released) return false;
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  const auto after = MemoryBudget::snapshot();
  LOG_DBG(tag, "Released SD font caches after %s: free=%u->%u maxAlloc=%u->%u", reason, before.freeHeap, after.freeHeap,
          before.maxAllocHeap, after.maxAllocHeap);
#endif
  return true;
}

int clampPercent(int percent) {
  if (percent < 0) {
    return 0;
  }
  if (percent > 100) {
    return 100;
  }
  return percent;
}

float clampPercent(float percent) {
  if (percent < 0.0f) {
    return 0.0f;
  }
  if (percent > 100.0f) {
    return 100.0f;
  }
  return percent;
}

bool isSnippetWhitespace(const char* word) {
  if (!word || *word == '\0') return true;
  for (const char* cursor = word; *cursor != '\0'; ++cursor) {
    if (*cursor != ' ' && *cursor != '\r' && *cursor != '\n' && *cursor != '\t') {
      return false;
    }
  }
  return true;
}

void buildBookmarkSnippet(const Page& page, char* out, const size_t outSize) {
  if (!out || outSize == 0) return;
  out[0] = '\0';
  size_t len = 0;

  for (const auto& el : page.elements) {
    if (el->getTag() != TAG_PageLine) continue;
    const auto& line = static_cast<const PageLine&>(*el);
    if (!line.getBlock()) continue;
    const auto& block = *line.getBlock();
    for (uint16_t i = 0; i < block.wordCount(); ++i) {
      const char* word = block.wordText(i);
      if (isSnippetWhitespace(word)) continue;
      const size_t separatorLen = len > 0 ? 1 : 0;
      const size_t wordLen = std::strlen(word);
      if (len + separatorLen + wordLen >= outSize) return;
      if (separatorLen > 0) out[len++] = ' ';
      memcpy(out + len, word, wordLen);
      len += wordLen;
      out[len] = '\0';
    }
  }
}

uint16_t clampAutoPageTurnIntervalSeconds(const uint16_t seconds) {
  return std::clamp(seconds, MIN_AUTO_PAGE_TURN_INTERVAL_S, MAX_AUTO_PAGE_TURN_INTERVAL_S);
}

bool readExact(FsFile& file, void* data, const size_t size) { return file.read(data, size) == static_cast<int>(size); }

bool writeExact(FsFile& file, const void* data, const size_t size) { return file.write(data, size) == size; }

bool readU8(FsFile& file, uint8_t& value) { return readExact(file, &value, sizeof(value)); }

bool writeU8(FsFile& file, const uint8_t value) { return writeExact(file, &value, sizeof(value)); }

bool readU16(FsFile& file, uint16_t& value) {
  uint8_t data[2] = {};
  if (!readExact(file, data, sizeof(data))) return false;
  value = static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8);
  return true;
}

bool writeU16(FsFile& file, const uint16_t value) {
  const uint8_t data[2] = {static_cast<uint8_t>(value & 0xFF), static_cast<uint8_t>((value >> 8) & 0xFF)};
  return writeExact(file, data, sizeof(data));
}

bool readU32(FsFile& file, uint32_t& value) {
  uint8_t data[4] = {};
  if (!readExact(file, data, sizeof(data))) return false;
  value = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
          (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
  return true;
}

bool writeU32(FsFile& file, const uint32_t value) {
  const uint8_t data[4] = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8),
                           static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 24)};
  return writeExact(file, data, sizeof(data));
}

void captureReaderSettings(EpubReaderActivity::ReaderSettingsSnapshot& out) {
  out.fontFamily = SETTINGS.fontFamily;
  out.readerFontPointSize = SETTINGS.readerFontPointSize;
  out.lineHeightPercent = SETTINGS.lineHeightPercent;
  out.wordSpacing = SETTINGS.wordSpacing;
  out.characterSpacing = SETTINGS.characterSpacing;
  out.orientation = SETTINGS.orientation;
  out.screenMarginVertical = SETTINGS.screenMarginVertical;
  out.screenMarginHorizontal = SETTINGS.screenMarginHorizontal;
  out.publisherPageNumbers = SETTINGS.publisherPageNumbers;
  out.paragraphAlignment = SETTINGS.paragraphAlignment;
  out.embeddedStyle = SETTINGS.embeddedStyle;
  out.publisherFonts = SETTINGS.publisherFonts;
  out.hyphenationEnabled = SETTINGS.hyphenationEnabled;
  out.textAntiAliasing = SETTINGS.textAntiAliasing;
  out.twoToneTextAA = SETTINGS.twoToneTextAA;
  out.textDarkness = SETTINGS.textDarkness;
  out.ruledLines = SETTINGS.ruledLines;
  out.epubAutoFitLineSpacing = SETTINGS.epubAutoFitLineSpacing;
  out.imageRendering = SETTINGS.imageRendering;
  out.imageGrayscale = SETTINGS.imageGrayscale;
  out.extraParagraphSpacing = SETTINGS.extraParagraphSpacing;
  out.paragraphIndentation = SETTINGS.paragraphIndentation;
  out.focusReadingEnabled = SETTINGS.focusReadingEnabled;
  out.guideReadingEnabled = SETTINGS.guideReadingEnabled;
  out.epubRenderMode = normalizeRenderModeRaw(SETTINGS.epubRenderMode);
  out.indexingMethod = CrossPointSettings::normalizeIndexingMethod(SETTINGS.indexingMethod);
  std::strncpy(out.sdFontFamilyName, SETTINGS.sdFontFamilyName, sizeof(out.sdFontFamilyName) - 1);
  out.sdFontFamilyName[sizeof(out.sdFontFamilyName) - 1] = '\0';
}

void applyReaderSettings(const EpubReaderActivity::ReaderSettingsSnapshot& in) {
  SETTINGS.fontFamily = in.fontFamily < CrossPointSettings::BUILTIN_FONT_COUNT ? in.fontFamily : SETTINGS.fontFamily;
  std::strncpy(SETTINGS.sdFontFamilyName, in.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName) - 1);
  SETTINGS.sdFontFamilyName[sizeof(SETTINGS.sdFontFamilyName) - 1] = '\0';
  if (in.readerFontPointSize < CrossPointSettings::MIN_READER_FONT_POINT_SIZE) {
    if (in.sdFontFamilyName[0] != '\0') {
      SETTINGS.readerFontPointSize = sdFontSystem.resolveLegacySizeStep(in.sdFontFamilyName, in.readerFontPointSize);
    } else {
      SETTINGS.readerFontPointSize = CrossPointSettings::getReaderFontPointSize(
          static_cast<CrossPointSettings::FONT_SIZE>(in.readerFontPointSize));
    }
  } else {
    SETTINGS.readerFontPointSize = in.readerFontPointSize;
  }
  SETTINGS.lineHeightPercent = CrossPointSettings::clampedLineHeightPercent(in.lineHeightPercent);
  SETTINGS.wordSpacing = std::min<uint8_t>(in.wordSpacing, CrossPointSettings::MAX_WORD_SPACING);
  SETTINGS.characterSpacing = std::min<uint8_t>(in.characterSpacing, CrossPointSettings::MAX_CHARACTER_SPACING);
  SETTINGS.orientation = in.orientation < CrossPointSettings::ORIENTATION_COUNT ? in.orientation : SETTINGS.orientation;
  SETTINGS.screenMarginVertical = std::clamp<uint8_t>(in.screenMarginVertical, CrossPointSettings::MIN_SCREEN_MARGIN,
                                                      CrossPointSettings::MAX_SCREEN_MARGIN);
  SETTINGS.screenMarginHorizontal = std::clamp<uint8_t>(
      in.screenMarginHorizontal, CrossPointSettings::MIN_SCREEN_MARGIN, CrossPointSettings::MAX_SCREEN_MARGIN);
  SETTINGS.publisherPageNumbers = in.publisherPageNumbers ? 1 : 0;
  SETTINGS.paragraphAlignment = in.paragraphAlignment < CrossPointSettings::PARAGRAPH_ALIGNMENT_COUNT
                                    ? in.paragraphAlignment
                                    : SETTINGS.paragraphAlignment;
  SETTINGS.embeddedStyle = in.embeddedStyle ? 1 : 0;
  SETTINGS.publisherFonts = in.publisherFonts <= static_cast<uint8_t>(PublisherFonts::All) ? in.publisherFonts : 0;
  SETTINGS.hyphenationEnabled = in.hyphenationEnabled ? 1 : 0;
  SETTINGS.textAntiAliasing = in.textAntiAliasing ? 1 : 0;
  SETTINGS.twoToneTextAA = in.twoToneTextAA != 0;
  SETTINGS.textDarkness = in.textDarkness <= 2 ? in.textDarkness : 0;
  SETTINGS.ruledLines = in.ruledLines <= 3 ? in.ruledLines : 0;
  SETTINGS.epubAutoFitLineSpacing = in.epubAutoFitLineSpacing != 0;
  SETTINGS.imageRendering =
      in.imageRendering < CrossPointSettings::IMAGE_RENDERING_COUNT ? in.imageRendering : SETTINGS.imageRendering;
  SETTINGS.imageGrayscale = in.imageGrayscale ? 1 : 0;
  SETTINGS.extraParagraphSpacing = in.extraParagraphSpacing ? 1 : 0;
  SETTINGS.paragraphIndentation = in.paragraphIndentation <= 7 ? in.paragraphIndentation : 0;
  SETTINGS.focusReadingEnabled = in.focusReadingEnabled ? 1 : 0;
  SETTINGS.guideReadingEnabled = in.guideReadingEnabled ? 1 : 0;
  SETTINGS.epubRenderMode = normalizeRenderModeRaw(in.epubRenderMode);
  SETTINGS.indexingMethod = CrossPointSettings::normalizeIndexingMethod(in.indexingMethod);
}

using ReaderSettingsSnapshot = EpubReaderActivity::ReaderSettingsSnapshot;
constexpr std::array<uint8_t ReaderSettingsSnapshot::*, 25> READER_SETTING_FIELDS = {
    &ReaderSettingsSnapshot::fontFamily,
    &ReaderSettingsSnapshot::readerFontPointSize,
    &ReaderSettingsSnapshot::lineHeightPercent,
    &ReaderSettingsSnapshot::wordSpacing,
    &ReaderSettingsSnapshot::orientation,
    &ReaderSettingsSnapshot::screenMarginVertical,
    &ReaderSettingsSnapshot::screenMarginHorizontal,
    &ReaderSettingsSnapshot::publisherPageNumbers,
    &ReaderSettingsSnapshot::paragraphAlignment,
    &ReaderSettingsSnapshot::embeddedStyle,
    &ReaderSettingsSnapshot::hyphenationEnabled,
    &ReaderSettingsSnapshot::textAntiAliasing,
    &ReaderSettingsSnapshot::imageRendering,
    &ReaderSettingsSnapshot::extraParagraphSpacing,
    &ReaderSettingsSnapshot::paragraphIndentation,
    &ReaderSettingsSnapshot::focusReadingEnabled,
    &ReaderSettingsSnapshot::guideReadingEnabled,
    &ReaderSettingsSnapshot::indexingMethod,
    &ReaderSettingsSnapshot::imageGrayscale,
    &ReaderSettingsSnapshot::characterSpacing,
    &ReaderSettingsSnapshot::publisherFonts,
    &ReaderSettingsSnapshot::textDarkness,
    &ReaderSettingsSnapshot::twoToneTextAA,
    &ReaderSettingsSnapshot::ruledLines,
    &ReaderSettingsSnapshot::epubAutoFitLineSpacing,
};
// Preserve the existing SD-family bit when appending the new field.
constexpr uint32_t SD_FONT_FAMILY_OVERRIDE = 1U << 19;
constexpr uint32_t CHARACTER_SPACING_OVERRIDE = 1U << 20;
constexpr uint32_t PUBLISHER_FONTS_OVERRIDE = 1U << 21;
constexpr uint32_t TEXT_DARKNESS_OVERRIDE = 1U << 22;
constexpr uint32_t TWO_TONE_TEXT_AA_OVERRIDE = 1U << 23;
constexpr uint32_t RULED_LINES_OVERRIDE = 1U << 24;
constexpr uint32_t AUTO_FIT_LINE_SPACING_OVERRIDE = 1U << 25;
constexpr uint32_t ALL_READER_SETTING_OVERRIDES = (AUTO_FIT_LINE_SPACING_OVERRIDE << 1) - 1;
constexpr uint32_t readerSettingBit(size_t index) { return 1U << (index < 19 ? index : index + 1); }
constexpr uint32_t READER_FONT_OVERRIDES = (1U << 0) | (1U << 1) | SD_FONT_FAMILY_OVERRIDE;
constexpr uint32_t INDEXING_METHOD_OVERRIDE = readerSettingBit(17);
static_assert(READER_SETTING_FIELDS[17] == &ReaderSettingsSnapshot::indexingMethod);
constexpr uint32_t IMAGE_GRAYSCALE_OVERRIDE = 1U << 18;
// Text AA and image grayscale change drawing, not saved line/page layout.
constexpr uint32_t READER_LAYOUT_SETTING_OVERRIDES =
    ALL_READER_SETTING_OVERRIDES &
    ~((1U << 11) | IMAGE_GRAYSCALE_OVERRIDE | TEXT_DARKNESS_OVERRIDE | TWO_TONE_TEXT_AA_OVERRIDE);
constexpr uint32_t SAFE_MODE_SETTING_OVERRIDES = (1U << 9) | (1U << 15) | (1U << 16);

uint32_t changedReaderSettingsMask(const ReaderSettingsSnapshot& current, const ReaderSettingsSnapshot& global) {
  uint32_t mask = 0;
  for (size_t i = 0; i < READER_SETTING_FIELDS.size(); ++i) {
    const auto field = READER_SETTING_FIELDS[i];
    if (current.*field != global.*field) mask |= readerSettingBit(i);
  }
  if (std::strcmp(current.sdFontFamilyName, global.sdFontFamilyName) != 0) mask |= SD_FONT_FAMILY_OVERRIDE;
  return mask;
}

void applyReaderSettingsOverrides(ReaderSettingsSnapshot& target, const ReaderSettingsSnapshot& book,
                                  const uint32_t mask) {
  for (size_t i = 0; i < READER_SETTING_FIELDS.size(); ++i) {
    if (mask & readerSettingBit(i)) {
      const auto field = READER_SETTING_FIELDS[i];
      target.*field = book.*field;
    }
  }
  if (mask & SD_FONT_FAMILY_OVERRIDE) {
    std::memcpy(target.sdFontFamilyName, book.sdFontFamilyName, sizeof(target.sdFontFamilyName));
  }
}

using BookReaderSettingsData = EpubReaderActivity::BookReaderSettingsData;

bool readReaderSettingsSnapshot(FsFile& file, EpubReaderActivity::ReaderSettingsSnapshot& out,
                                const bool includesWordSpacing, const bool includesIndexingMethod,
                                const bool includesSplitScreenMargins, const bool includesLegacyReaderDarkMode) {
  if (!(readU8(file, out.fontFamily) && readU8(file, out.readerFontPointSize) && readU8(file, out.lineHeightPercent) &&
        (!includesWordSpacing || readU8(file, out.wordSpacing)) && readU8(file, out.orientation))) {
    return false;
  }

  uint8_t legacyScreenMargin = CrossPointSettings::MIN_SCREEN_MARGIN;
  const bool marginsRead = includesSplitScreenMargins
                               ? readU8(file, out.screenMarginVertical) && readU8(file, out.screenMarginHorizontal)
                               : readU8(file, legacyScreenMargin);
  if (!includesSplitScreenMargins) {
    out.screenMarginVertical = legacyScreenMargin;
    out.screenMarginHorizontal = legacyScreenMargin;
  }
  // Versions 2-8 wrote a per-book Dark Mode byte. Consume it to preserve
  // their remaining reader settings, but never let one book change the
  // global display inversion setting.
  uint8_t discardedLegacyReaderDarkMode = 0;
  if (!(marginsRead && readU8(file, out.publisherPageNumbers) && readU8(file, out.paragraphAlignment) &&
        readU8(file, out.embeddedStyle) && readU8(file, out.hyphenationEnabled) && readU8(file, out.textAntiAliasing) &&
        (!includesLegacyReaderDarkMode || readU8(file, discardedLegacyReaderDarkMode)) &&
        readU8(file, out.imageRendering) && readU8(file, out.extraParagraphSpacing) &&
        readU8(file, out.paragraphIndentation) && readU8(file, out.focusReadingEnabled) &&
        readU8(file, out.guideReadingEnabled))) {
    return false;
  }
  if (!readU8(file, out.epubRenderMode)) {
    return false;
  }
  out.epubRenderMode = normalizeRenderModeRaw(out.epubRenderMode);
  if (includesIndexingMethod && !readU8(file, out.indexingMethod)) {
    return false;
  }
  return readExact(file, out.sdFontFamilyName, sizeof(out.sdFontFamilyName));
}

bool writeReaderSettingsSnapshot(FsFile& file, const EpubReaderActivity::ReaderSettingsSnapshot& in) {
  return writeU8(file, in.fontFamily) && writeU8(file, in.readerFontPointSize) && writeU8(file, in.lineHeightPercent) &&
         writeU8(file, std::min<uint8_t>(in.wordSpacing, CrossPointSettings::MAX_WORD_SPACING)) &&
         writeU8(file, in.orientation) && writeU8(file, in.screenMarginVertical) &&
         writeU8(file, in.screenMarginHorizontal) && writeU8(file, in.publisherPageNumbers) &&
         writeU8(file, in.paragraphAlignment) && writeU8(file, in.embeddedStyle) &&
         writeU8(file, in.hyphenationEnabled) && writeU8(file, in.textAntiAliasing) &&
         writeU8(file, in.imageRendering) && writeU8(file, in.extraParagraphSpacing) &&
         writeU8(file, in.paragraphIndentation) && writeU8(file, in.focusReadingEnabled) &&
         writeU8(file, in.guideReadingEnabled) && writeU8(file, normalizeRenderModeRaw(in.epubRenderMode)) &&
         writeU8(file, CrossPointSettings::normalizeIndexingMethod(in.indexingMethod)) &&
         writeExact(file, in.sdFontFamilyName, sizeof(in.sdFontFamilyName));
}

BookReaderSettingsData loadBookReaderSettingsFile(const std::string& cachePath,
                                                  EpubReaderActivity::BookSettingsReadStatus* status = nullptr) {
  using ReadStatus = EpubReaderActivity::BookSettingsReadStatus;
  if (status) *status = ReadStatus::Invalid;
  BookReaderSettingsData data;
  captureReaderSettings(data.readerSettings);
  std::strncpy(data.dictionarySdFontFamilyName, SETTINGS.dictionarySdFontFamilyName,
               sizeof(data.dictionarySdFontFamilyName) - 1);
  data.dictionarySdFontFamilyName[sizeof(data.dictionarySdFontFamilyName) - 1] = '\0';
  data.dictionaryFontPointSize = SETTINGS.dictionaryFontPointSize;

  const std::string path = cachePath + READER_SETTINGS_FILE_NAME;
  if (!OwnedFileSwap::recover(path)) return data;
  FsFile file;
  if (!Storage.openFileForRead("ERS", path, file)) {
    if (status && !Storage.exists(path.c_str())) *status = ReadStatus::Missing;
    return data;
  }

  uint8_t version = 0;
  if (!readU8(file, version)) {
    file.close();
    LOG_DBG("ERS", "Reader settings missing version, using defaults");
    return data;
  }

  if (version == LEGACY_READER_SETTINGS_FILE_VERSION) {
    uint16_t seconds = 0;
    const bool valid = readU16(file, seconds);
    if (valid && seconds != 0) {
      data.hasAutoPageTurnInterval = true;
      data.autoPageTurnSeconds = clampAutoPageTurnIntervalSeconds(seconds);
    }
    file.close();
    if (status) *status = valid ? ReadStatus::Loaded : ReadStatus::Invalid;
    return data;
  }

  if (version != PRE_WORD_SPACING_READER_SETTINGS_FILE_VERSION &&
      version != PRE_INDEXING_METHOD_READER_SETTINGS_FILE_VERSION &&
      version != PRE_DICTIONARY_FONT_READER_SETTINGS_FILE_VERSION &&
      version != PRE_POINT_SIZE_READER_SETTINGS_FILE_VERSION &&
      version != PRE_DICTIONARY_FONT_SIZE_READER_SETTINGS_FILE_VERSION &&
      version != PRE_SPLIT_SCREEN_MARGIN_READER_SETTINGS_FILE_VERSION &&
      version != PRE_GLOBAL_DARK_MODE_READER_SETTINGS_FILE_VERSION &&
      version != PRE_FIELD_OVERRIDES_READER_SETTINGS_FILE_VERSION &&
      version != PRE_IMAGE_GRAYSCALE_READER_SETTINGS_FILE_VERSION &&
      version != PRE_CHARACTER_SPACING_READER_SETTINGS_FILE_VERSION &&
      version != PRE_PUBLISHER_FONTS_READER_SETTINGS_FILE_VERSION &&
      version != PRE_TEXT_DARKNESS_READER_SETTINGS_FILE_VERSION &&
      version != PRE_TWO_TONE_AA_READER_SETTINGS_FILE_VERSION &&
      version != PRE_RULED_LINES_READER_SETTINGS_FILE_VERSION &&
      version != PRE_WORD_HOLD_ACTION_READER_SETTINGS_FILE_VERSION &&
      version != PRE_AUTO_FIT_READER_SETTINGS_FILE_VERSION && version != READER_SETTINGS_FILE_VERSION) {
    file.close();
    LOG_DBG("ERS", "Reader settings version mismatch, using defaults");
    return data;
  }

  uint8_t flags = 0;
  uint16_t seconds = 0;
  uint8_t renderMode = static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);
  EpubReaderActivity::ReaderSettingsSnapshot snapshot;
  // Version 2 books inherit the current global indexing method instead of
  // silently changing modes when their older custom settings are loaded.
  snapshot.indexingMethod = data.readerSettings.indexingMethod;
  bool ok = readU8(file, flags) && readU16(file, seconds);
  if (ok) {
    ok = readU8(file, renderMode);
  }
  if (ok) {
    ok = readReaderSettingsSnapshot(file, snapshot, version >= PRE_INDEXING_METHOD_READER_SETTINGS_FILE_VERSION,
                                    version >= PRE_DICTIONARY_FONT_READER_SETTINGS_FILE_VERSION,
                                    version >= PRE_GLOBAL_DARK_MODE_READER_SETTINGS_FILE_VERSION,
                                    version <= PRE_GLOBAL_DARK_MODE_READER_SETTINGS_FILE_VERSION);
  }
  if (ok && version >= PRE_POINT_SIZE_READER_SETTINGS_FILE_VERSION) {
    ok = readExact(file, data.dictionarySdFontFamilyName, sizeof(data.dictionarySdFontFamilyName));
  }
  if (ok && version >= PRE_SPLIT_SCREEN_MARGIN_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, data.dictionaryFontPointSize);
  }
  uint32_t overrideMask = 0;
  if (ok && version >= PRE_IMAGE_GRAYSCALE_READER_SETTINGS_FILE_VERSION) {
    const uint32_t validMask = version == PRE_IMAGE_GRAYSCALE_READER_SETTINGS_FILE_VERSION     ? (1U << 19) - 1
                               : version == PRE_CHARACTER_SPACING_READER_SETTINGS_FILE_VERSION ? (1U << 20) - 1
                               : version == PRE_PUBLISHER_FONTS_READER_SETTINGS_FILE_VERSION   ? (1U << 21) - 1
                               : version == PRE_TEXT_DARKNESS_READER_SETTINGS_FILE_VERSION     ? (1U << 22) - 1
                               : version == PRE_TWO_TONE_AA_READER_SETTINGS_FILE_VERSION       ? (1U << 23) - 1
                               : version == PRE_RULED_LINES_READER_SETTINGS_FILE_VERSION       ? (1U << 24) - 1
                               : version < READER_SETTINGS_FILE_VERSION ? AUTO_FIT_LINE_SPACING_OVERRIDE - 1
                                                                        : ALL_READER_SETTING_OVERRIDES;
    ok = readU32(file, overrideMask) && (overrideMask & ~validMask) == 0;
    if (version == PRE_IMAGE_GRAYSCALE_READER_SETTINGS_FILE_VERSION) {
      // Version 10 used bit 18 for the SD font; the added field moves it to bit 19.
      const bool hasSdFontOverride = (overrideMask & (1U << 18)) != 0;
      overrideMask &= ~(1U << 18);
      if (hasSdFontOverride) overrideMask |= SD_FONT_FAMILY_OVERRIDE;
    }
  }
  if (ok && version >= PRE_CHARACTER_SPACING_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.imageGrayscale);
  }
  if (ok && version >= PRE_PUBLISHER_FONTS_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.characterSpacing) &&
         snapshot.characterSpacing <= CrossPointSettings::MAX_CHARACTER_SPACING;
  }
  if (ok && version >= PRE_TEXT_DARKNESS_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.publisherFonts) && snapshot.publisherFonts <= static_cast<uint8_t>(PublisherFonts::All);
  }
  if (ok && version >= PRE_TWO_TONE_AA_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.textDarkness) && snapshot.textDarkness <= 2;
  }
  if (ok && version >= PRE_RULED_LINES_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.twoToneTextAA) && snapshot.twoToneTextAA <= 1;
  }
  if (ok && version >= PRE_WORD_HOLD_ACTION_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.ruledLines) && snapshot.ruledLines <= 3;
  }
  uint8_t wordHoldAction = CrossPointSettings::WORD_HOLD_USE_GLOBAL;
  if (ok && version >= PRE_AUTO_FIT_READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, wordHoldAction);
  }
  if (ok && version >= READER_SETTINGS_FILE_VERSION) {
    ok = readU8(file, snapshot.epubAutoFitLineSpacing) && snapshot.epubAutoFitLineSpacing <= 1;
  }
  file.close();
  if (!ok) {
    LOG_ERR("ERS", "Reader settings file is truncated, using defaults");
    return data;
  }

  if ((flags & READER_SETTINGS_FLAG_AUTO_PAGE_TURN) && seconds != 0) {
    data.hasAutoPageTurnInterval = true;
    data.autoPageTurnSeconds = clampAutoPageTurnIntervalSeconds(seconds);
  }
  if (flags & READER_SETTINGS_FLAG_CUSTOM) {
    // Older records owned the entire snapshot. New records only own the fields
    // the reader actually changed, so unrelated global defaults still apply.
    data.readerSettingsOverrideMask =
        version < PRE_IMAGE_GRAYSCALE_READER_SETTINGS_FILE_VERSION
            ? ALL_READER_SETTING_OVERRIDES &
                  ~(IMAGE_GRAYSCALE_OVERRIDE | CHARACTER_SPACING_OVERRIDE | PUBLISHER_FONTS_OVERRIDE |
                    TEXT_DARKNESS_OVERRIDE | TWO_TONE_TEXT_AA_OVERRIDE | RULED_LINES_OVERRIDE |
                    AUTO_FIT_LINE_SPACING_OVERRIDE)
            : overrideMask;
    if (!CrossPointSettings::fullSectionIndexingAvailable()) {
      data.readerSettingsOverrideMask &= ~INDEXING_METHOD_OVERRIDE;
    }
    snapshot.indexingMethod = CrossPointSettings::normalizeIndexingMethod(snapshot.indexingMethod);
    data.hasCustomReaderSettings = data.readerSettingsOverrideMask != 0;
    applyReaderSettingsOverrides(data.readerSettings, snapshot, data.readerSettingsOverrideMask);
  }
  data.hasSafeModeOverride = (flags & READER_SETTINGS_FLAG_SAFE_MODE) != 0;
  if (flags & READER_SETTINGS_FLAG_RENDER_MODE) {
    data.hasRenderModeOverride = true;
    data.renderMode = normalizeRenderModeRaw(renderMode);
  }
  if (flags & READER_SETTINGS_FLAG_DICTIONARY_FONT) {
    data.dictionarySdFontFamilyName[sizeof(data.dictionarySdFontFamilyName) - 1] = '\0';
    data.hasDictionaryFontOverride = data.dictionarySdFontFamilyName[0] != '\0';
  }
  if (!data.hasDictionaryFontOverride) {
    std::strncpy(data.dictionarySdFontFamilyName, SETTINGS.dictionarySdFontFamilyName,
                 sizeof(data.dictionarySdFontFamilyName) - 1);
    data.dictionarySdFontFamilyName[sizeof(data.dictionarySdFontFamilyName) - 1] = '\0';
    data.dictionaryFontPointSize = SETTINGS.dictionaryFontPointSize;
  }
  if (wordHoldAction <= CrossPointSettings::WORD_HOLD_ASK) data.wordHoldAction = wordHoldAction;
  if (status) *status = ReadStatus::Loaded;
  return data;
}

bool saveBookReaderSettingsFile(const std::string& cachePath, const BookReaderSettingsData& data) {
  const std::string path = cachePath + READER_SETTINGS_FILE_NAME;
  const std::string staged = path + ".tmp";
  if (!OwnedFileSwap::recover(path)) return false;
  FsFile file;
  if (!Storage.openFileForWrite("ERS", staged, file)) {
    LOG_ERR("ERS", "Could not open reader settings file for write");
    return false;
  }

  uint8_t flags = 0;
  if (data.readerSettingsOverrideMask != 0) flags |= READER_SETTINGS_FLAG_CUSTOM;
  if (data.hasSafeModeOverride) flags |= READER_SETTINGS_FLAG_SAFE_MODE;
  if (data.hasAutoPageTurnInterval) flags |= READER_SETTINGS_FLAG_AUTO_PAGE_TURN;
  if (data.hasRenderModeOverride) flags |= READER_SETTINGS_FLAG_RENDER_MODE;
  if (data.hasDictionaryFontOverride && data.dictionarySdFontFamilyName[0] != '\0') {
    flags |= READER_SETTINGS_FLAG_DICTIONARY_FONT;
  }
  const uint16_t clampedSeconds = clampAutoPageTurnIntervalSeconds(data.autoPageTurnSeconds);
  EpubReaderActivity::ReaderSettingsSnapshot normalizedReaderSettings = data.readerSettings;
  normalizedReaderSettings.epubRenderMode = normalizeRenderModeRaw(data.renderMode);
  // Keep the existing file version for books that do not use the new override.
  const bool hasWordHoldOverride = data.wordHoldAction <= CrossPointSettings::WORD_HOLD_ASK;
  const bool hasAutoFitOverride = (data.readerSettingsOverrideMask & AUTO_FIT_LINE_SPACING_OVERRIDE) != 0;
  const uint8_t version = hasAutoFitOverride    ? READER_SETTINGS_FILE_VERSION
                          : hasWordHoldOverride ? PRE_AUTO_FIT_READER_SETTINGS_FILE_VERSION
                                                : PRE_WORD_HOLD_ACTION_READER_SETTINGS_FILE_VERSION;
  const bool ok =
      writeU8(file, version) && writeU8(file, flags) && writeU16(file, clampedSeconds) &&
      writeU8(file, normalizeRenderModeRaw(data.renderMode)) &&
      writeReaderSettingsSnapshot(file, normalizedReaderSettings) &&
      writeExact(file, data.dictionarySdFontFamilyName, sizeof(data.dictionarySdFontFamilyName)) &&
      writeU8(file, data.dictionaryFontPointSize) &&
      writeU32(file, data.readerSettingsOverrideMask & ALL_READER_SETTING_OVERRIDES) &&
      writeU8(file, normalizedReaderSettings.imageGrayscale ? 1 : 0) &&
      writeU8(file, std::min<uint8_t>(normalizedReaderSettings.characterSpacing,
                                      CrossPointSettings::MAX_CHARACTER_SPACING)) &&
      writeU8(file, normalizedReaderSettings.publisherFonts) &&
      writeU8(file, normalizedReaderSettings.textDarkness <= 2 ? normalizedReaderSettings.textDarkness : 0) &&
      writeU8(file, normalizedReaderSettings.twoToneTextAA != 0) &&
      writeU8(file, normalizedReaderSettings.ruledLines <= 3 ? normalizedReaderSettings.ruledLines : 0) &&
      (!(hasWordHoldOverride || hasAutoFitOverride) ||
       writeU8(file, hasWordHoldOverride ? data.wordHoldAction : CrossPointSettings::WORD_HOLD_USE_GLOBAL)) &&
      (!hasAutoFitOverride || writeU8(file, normalizedReaderSettings.epubAutoFitLineSpacing != 0));
  const bool synced = ok && file.sync();
  const bool closed = file.close();
  if (!synced || !closed || !OwnedFileSwap::publish(path, staged)) {
    LOG_ERR("ERS", "Failed to save reader settings; previous settings retained for recovery");
    Storage.remove(staged.c_str());
    return false;
  }
  return true;
}

bool saveBookRenderModeForCache(const std::string& cachePath, const uint8_t renderMode) {
  BookReaderSettingsData data = loadBookReaderSettingsFile(cachePath);
  data.hasRenderModeOverride = true;
  data.renderMode = normalizeRenderModeRaw(renderMode);
  data.readerSettings.epubRenderMode = data.renderMode;
  return saveBookReaderSettingsFile(cachePath, data);
}

bool saveSafeModeReaderSettingsForCache(const std::string& cachePath) {
  BookReaderSettingsData data = loadBookReaderSettingsFile(cachePath);
  // Safe Mode only owns its reduced layout features. Keep every other field's
  // existing override mask so inherited fonts and margins can still change.
  data.hasSafeModeOverride = true;
  data.hasRenderModeOverride = true;
  data.renderMode = normalizeRenderModeRaw(SETTINGS.epubRenderMode);
  return saveBookReaderSettingsFile(cachePath, data);
}

class ScopedReaderSettingsRestore {
 public:
  ScopedReaderSettingsRestore() { captureReaderSettings(snapshot); }
  ~ScopedReaderSettingsRestore() { applyReaderSettings(snapshot); }

 private:
  EpubReaderActivity::ReaderSettingsSnapshot snapshot;
};

// SD card folder finished books are moved into. Single source of truth for the path.
constexpr char READ_FOLDER[] = "/Read";

// True if path is inside READ_FOLDER (starts with "<READ_FOLDER>/"). Non-allocating so
// it is cheap to call from loop(), and avoids reintroducing a separate "/Read/" literal.
bool isInReadFolder(const std::string& path) {
  constexpr size_t n = sizeof(READ_FOLDER) - 1;  // excludes NUL
  return path.size() > n && path.compare(0, n, READ_FOLDER) == 0 && path[n] == '/';
}

// Relocate a finished book into /Read/, then migrate path-keyed state such as
// cache files, bookmarks, recents, and resume path.
enum class FinishedBookMove { NotMoved, Moved, StateMigrationFailed };

FinishedBookMove moveFinishedBookToReadFolder(const std::string& srcPath, const std::string& dstPath,
                                              const std::string& oldCachePath, const std::string& title,
                                              const std::string& author) {
  LOG_INF("ERS", "Moving finished epub: %s -> %s", srcPath.c_str(), dstPath.c_str());
  if (!bookkey::moveFile(srcPath, dstPath)) {
    LOG_ERR("ERS", "Failed to move finished book to '/Read' folder");
    snprintf(APP_STATE.pendingAlertTitle, sizeof(APP_STATE.pendingAlertTitle), "%s", tr(STR_MOVE_TO_READ_FAILED_TITLE));
    snprintf(APP_STATE.pendingAlertBody, sizeof(APP_STATE.pendingAlertBody), tr(STR_MOVE_TO_READ_FAILED_BODY),
             title.c_str());
    APP_STATE.pendingAlertGoHomeOnBack.store(false, std::memory_order_relaxed);
    APP_STATE.hasPendingAlert.store(true, std::memory_order_release);
    return FinishedBookMove::NotMoved;
  }

  return BookMoveUtils::migrateMovedEpubState(srcPath, dstPath, oldCachePath, title, author,
                                              !SETTINGS.removeReadBooksFromRecents)
             ? FinishedBookMove::Moved
             : FinishedBookMove::StateMigrationFailed;
}

}  // namespace

bool EpubReaderActivity::needsBookCss(const BookReaderSettingsData& settings) {
  const auto& reader = settings.readerSettings;
  const auto mode =
      settings.hasRenderModeOverride ? normalizeRenderMode(settings.renderMode) : EpubRenderMode::CrossInkDefault;
  return !settings.hasSafeModeOverride &&
         needsFontCss(reader.embeddedStyle, mode, reader.sdFontFamilyName, reader.publisherFonts);
}

EpubReaderActivity::BookReaderSettingsData EpubReaderActivity::readBookReaderSettings(const Epub& epub) {
  return loadBookReaderSettingsFile(epub.getCachePath());
}

EpubReaderActivity::BookReaderSettingsData EpubReaderActivity::readBookReaderSettingsForSupport(
    const std::string& cachePath, BookSettingsReadStatus& status) {
  return loadBookReaderSettingsFile(cachePath, &status);
}

uint8_t EpubReaderActivity::loadBookRenderMode(const std::string& filePath) {
  Epub epub(filePath, "/.crosspoint");
  epub.setupCacheDir();
  return loadBookRenderMode(epub);
}

uint8_t EpubReaderActivity::loadBookRenderMode(const Epub& epub) {
  const BookReaderSettingsData data = loadBookReaderSettingsFile(epub.getCachePath());
  return data.hasRenderModeOverride ? normalizeRenderModeRaw(data.renderMode)
                                    : static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);
}

bool EpubReaderActivity::saveBookRenderMode(const std::string& filePath, const uint8_t renderMode) {
  Epub epub(filePath, "/.crosspoint");
  epub.setupCacheDir();
  return saveBookRenderModeForCache(epub.getCachePath(), renderMode);
}

bool EpubReaderActivity::resetBookReaderSettings(const std::string& filePath) {
  Epub epub(filePath, "/.crosspoint");
  const std::string settingsPath = epub.getCachePath() + READER_SETTINGS_FILE_NAME;
  if (!OwnedFileSwap::recover(settingsPath)) return false;
  if (!Storage.exists(settingsPath.c_str())) {
    return true;
  }
  if (!Storage.remove(settingsPath.c_str())) {
    LOG_ERR("ERS", "Failed to reset reader settings: %s", settingsPath.c_str());
    return false;
  }
  LOG_INF("ERS", "Reset reader settings: %s", settingsPath.c_str());
  return true;
}

bool EpubReaderActivity::isFinalDisplayPage() const {
  return epub && section && !activeFootnotePreview && pendingFootnotePreviewAnchor.empty() &&
         !pendingRelayoutReposition && section->getSpineIndex() == currentSpineIndex &&
         EpubDisplayProgress::isFinalPage(currentSpineIndex, epub->getSpineItemsCount(), section->currentPage,
                                          section->pageCount, !section->isBuilding() && !section->isPartial());
}

float EpubReaderActivity::getDisplayBookProgressPercent() const {
  if (!epub || !section || activeFootnotePreview) return 0.0f;
  if (isFinalDisplayPage()) return 100.0f;
  const float fraction = EpubDisplayProgress::pageEndFraction(section->currentPage, section->estimatedTotalPages());
  return epub->calculateProgress(currentSpineIndex, fraction) * 100.0f;
}

float EpubReaderActivity::getCurrentBookProgressPercent(float unavailable) const {
  const int totalPages = section ? section->estimatedTotalPages() : 0;
  if (activeFootnotePreview || !epub || !section || totalPages == 0 || epub->getBookSize() == 0) {
    return unavailable;
  }

  const float chapterProgress = static_cast<float>(section->currentPage) / static_cast<float>(totalPages);
  return epub->calculateProgress(currentSpineIndex, chapterProgress) * 100.0f;
}

void EpubReaderActivity::pauseReadingPaceTimer(const char* reason) {
  if (!activeFootnotePreview) {
    recordCurrentPageReadingTime(reason);
  }
  pageShownAtMs = 0UL;
  // The resumed timer covers only part of the page, but WPM counts all its words.
  armReadingPaceWarmup(reason);
}

void EpubReaderActivity::commitReadingStatsSession() {
  if (!statsTrackingActive) return;
  recordCurrentPageReadingTime("session_commit");
  readingSessionJournal.flush();
  commitReadingSession(stats, globalStats.get(), sessionReadingSeconds, &readingSessionDates);
  sessionReadingSeconds = 0;
  readingSessionDates.reset();
  statsCheckpointRevision = 0;
}

void EpubReaderActivity::finalizeReadingStatsOnExit() {
  syncStatsTrackingState();
  commitReadingStatsSession();
  if (!epub) return;
  const uint32_t previousEstimate = stats.estimatedTimeLeftSeconds;
  refreshCachedTimeLeftEstimate();
  if (statsTrackingActive || paceDirty || pendingStatsCommit || stats.estimatedTimeLeftSeconds != previousEstimate) {
    const bool bookSaved = stats.save(epub->getCachePath());
    const bool globalSaved = !(statsTrackingActive || pendingStatsCommit) || globalStats.get().save();
    if (bookSaved && globalSaved) {
      pendingSync.mark(epub->getPath(), SyncPending::STATS_BIT);
    } else {
      LOG_ERR("ERS", "Could not finish saving reading history on exit");
    }
  }
}

void EpubReaderActivity::syncStatsTrackingState() {
  const bool enabled = SETTINGS.shouldTrackReadingStats() && bookStatsEnabled;
  if (enabled == statsTrackingActive) return;
  std::optional<RenderLock> statsLock;
  if (!RenderLock::heldByCurrentTask()) statsLock.emplace(*this);
  if (statsTrackingActive && !enabled && epub) {
    commitReadingStatsSession();
    pendingStatsCommit = true;
    if (stats.save(epub->getCachePath()) && globalStats.get().save()) {
      pendingStatsCommit = false;
    }
  }
  statsTrackingActive = enabled;
  sessionReadingSpeed = {};
  sessionReadingSeconds = 0;
  statsCheckpointRevision = 0;
  dailyReadingSession.reset();
  readingSessionDates.reset();
  pageShownAtMs = section && !activeFootnotePreview ? millis() : 0UL;
  startDailyReadingInterval();
  armReadingPaceWarmup("stats_toggle");
}

void EpubReaderActivity::resumeReadingPaceTimer(const char*) {
  if (activeFootnotePreview) {
    pageShownAtMs = 0UL;
    return;
  }
  if ((relayoutWindow && relayoutWindow->presented && !relayoutWindow->readerMenuPaused) ||
      (section && section->pageCount > 0 && section->currentPage >= 0 && section->currentPage < section->pageCount)) {
    pageShownAtMs = millis();
    startDailyReadingInterval();
  } else {
    pageShownAtMs = 0UL;
  }
}

void EpubReaderActivity::onInputLockChanged(const bool locked) {
  if (locked) {
    clearPendingManualPageTurns();
    pauseReadingPaceTimer("quick_lock");
    // notifyInputLockChanged also visits stacked readers; only the visible
    // reader may prepare the frame main.cpp will paint the lock badge onto.
    if (activityManager.isCurrentActivity(this)) restoreStalePageBufferForInputLock();
  } else {
    resumeReadingPaceTimer("quick_lock");
  }
}

void EpubReaderActivity::onUserInput() {
  idleChapterWork.store(IdleChapterWork::None, std::memory_order_relaxed);
  cancelSilentPrefetchForInput();
  if (hasIndexingPsram) {
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (lock.ownsLock()) suspendNextChapterBuild();
  }
}

bool EpubReaderActivity::handleQuickLockUnlock(const QuickLockTrigger trigger) {
  if (trigger == QuickLockTrigger::LongMenu) {
    if (longPressMenuHandled) {
      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
          !mappedInput.isPressed(MappedInputManager::Button::Confirm)) {
        longPressMenuHandled = false;
      }
      return true;
    }
    if (SETTINGS.effectiveLongPressMenuAction() == CrossPointSettings::LONG_MENU_QUICK_LOCK &&
        mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
        mappedInput.getHeldTime() >= SETTINGS.getReaderButtonLongPressDuration()) {
      longPressMenuHandled = true;
      handleGlobalPowerButtonAction(CrossPointSettings::SHORT_PWRBTN::QUICK_LOCK, QuickLockTrigger::LongMenu);
      return true;
    }
    return false;
  }

  if (trigger == QuickLockTrigger::LongBack) {
    if (longPressBackHandled) {
      if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
          !mappedInput.isPressed(MappedInputManager::Button::Back)) {
        longPressBackHandled = false;
      }
      return true;
    }
    if (SETTINGS.longPressBackAction == CrossPointSettings::LONG_MENU_QUICK_LOCK &&
        mappedInput.isPressed(MappedInputManager::Button::Back) &&
        mappedInput.getHeldTime() >= SETTINGS.getReaderBackLongPressDuration()) {
      longPressBackHandled = true;
      mappedInput.suppressNextBackRelease();
      handleGlobalPowerButtonAction(CrossPointSettings::SHORT_PWRBTN::QUICK_LOCK, QuickLockTrigger::LongBack);
      return true;
    }
    return false;
  }

  return false;
}

void EpubReaderActivity::armReadingPaceWarmup(const char*) {
  paceSampleWarmupPending = true;
  readingSpeedWarmupPending = true;
  readingSpeedContinuation = false;
}

namespace {
ReadingSpeedPageWords countReadingSpeedWords(const Page& page, const bool continuesWord) {
  ReadingSpeedWordCounter counter(continuesWord);
  // Do not try to deduce prose pace from table-heavy or unsegmented-script
  // pages. The visitor reads the laid-out text only, with no SD or heap work.
  const bool complete = page.forEachTextLine(
      [](const PageTextLine& line, void* context) {
        if (line.isTableText) return false;
        auto& words = *static_cast<ReadingSpeedWordCounter*>(context);
        words.beginLine();
        const auto& block = *line.block;
        for (uint16_t i = 0; i < block.wordCount(); ++i) {
          if (block.wordHidden(i)) continue;
          const char* text = block.wordText(i);  // Includes the first letter on drop-cap pages.
          const auto* cursor = reinterpret_cast<const uint8_t*>(text);
          bool spaceOnly = *cursor != 0;
          while (*cursor) {
            const uint32_t cp = utf8NextCodepoint(&cursor);
            if (readingSpeedNeedsSegmentation(cp)) return false;
            spaceOnly &= cp <= ' ' || cp == 0x00A0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x202F || cp == 0x3000;
          }
          words.addToken((i > 0 && block.wordHasSpaceBefore(i)) || spaceOnly, utf8ContainsLookupCharacter(text),
                         block.wordEndsWithInsertedHyphen(i));
        }
        return true;
      },
      &counter);
  return complete ? counter.result() : ReadingSpeedPageWords{};
}
}  // namespace

bool EpubReaderActivity::forwardPageReadElapsed(uint32_t& seconds, const char*) const {
  seconds = 0;
  if (activeFootnotePreview || pageShownAtMs == 0UL) {
    return false;
  }

  const unsigned long elapsedMs = millis() - pageShownAtMs;
  if (elapsedMs < MIN_READING_STATS_PAGE_MS) {
    return false;
  }

  seconds = static_cast<uint32_t>(elapsedMs / 1000UL);
  return true;
}

bool EpubReaderActivity::currentPageReadingSecondsForStats(uint32_t& seconds, const char* source) const {
  seconds = 0;
  if (activeFootnotePreview || !statsTrackingActive || pageShownAtMs == 0UL) {
    return false;
  }

  return readingStatsIntervalSeconds(millis(), pageShownAtMs, SETTINGS.getReadingIdleTimeThresholdSeconds(), seconds);
}

void EpubReaderActivity::recordCurrentPageReadingTime(const char* source, const bool deferStorage) {
  // Shortcuts can reach this without a lock; rendering/page turns already hold it.
  std::optional<RenderLock> statsLock;
  if (!RenderLock::heldByCurrentTask()) statsLock.emplace(*this);
  // An unrendered turn must never overwrite the preceding accepted interval.
  flushDeferredReadingStats(!deferStorage);
  if (activeFootnotePreview) {
    pageShownAtMs = 0UL;
    return;
  }
  uint32_t seconds = 0;
  if (currentPageReadingSecondsForStats(seconds, source)) {
    sessionReadingSeconds = sessionReadingSeconds > UINT32_MAX - seconds ? UINT32_MAX : sessionReadingSeconds + seconds;
    ReadingStatsDateTime end;
    getCurrentLocalDailyReadingDateTime(end);
    readingSessionDates.accept(end, SETTINGS.clockUtcOffsetQ, seconds);
    deferredReadingStats = {end, seconds, SETTINGS.clockUtcOffsetQ};
    if (!deferStorage) flushDeferredReadingStats();
  }
  pageShownAtMs = 0UL;
}

void EpubReaderActivity::checkpointReadingStatsWhenIdle() {
  const uint32_t now = millis();
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock() || mappedInput.hasPendingActivity() || pendingManualPageTurns.hasPending() ||
      deferredReadingStats.seconds != 0) {
    statsSaveDelay.defer(now);
    return;
  }
  if (!statsSaveDelay.ready(now) || (pageShownAtMs != 0 && uint32_t(now - pageShownAtMs) < 1000)) return;
  statsSaveDelay.defer(now);  // Failed writes retry at most once per quiet second.
  if (!readingSessionJournal.checkpointIfDue()) LOG_ERR("SessionStats", "Reading session checkpoint deferred");
  // A captured press during the journal write gets priority over the next file.
  if (mappedInput.hasPendingActivity()) {
    statsSaveDelay.defer(millis());
    return;
  }
  if (epub && readingSessionJournal.revision() != statsCheckpointRevision &&
      saveReadingSessionCheckpoint(stats, globalStats.get(), sessionReadingSeconds, &readingSessionDates,
                                   epub->getCachePath())) {
    statsCheckpointRevision = readingSessionJournal.revision();
  }
  if (!DailyReadingStats::checkpointIfDue()) LOG_ERR("DailyStats", "Reading counters checkpoint deferred");
}

void EpubReaderActivity::flushDeferredReadingStats(const bool allowCheckpoint) {
  if (deferredReadingStats.seconds == 0) return;
  const auto interval = deferredReadingStats;
  deferredReadingStats = {};
  const unsigned long startedAt = millis();
  if (epub && !readingSessionJournal.accept(epub->getPath().c_str(), interval.end, interval.utcOffset, interval.seconds,
                                            allowCheckpoint)) {
    LOG_ERR("SessionStats", "Reading session checkpoint deferred");
  }
  if (allowCheckpoint && epub && readingSessionJournal.revision() != statsCheckpointRevision &&
      saveReadingSessionCheckpoint(stats, globalStats.get(), sessionReadingSeconds, &readingSessionDates,
                                   epub->getCachePath())) {
    statsCheckpointRevision = readingSessionJournal.revision();
  }
  if (!dailyReadingSession.accept(interval.end, interval.utcOffset, interval.seconds, sessionReadingSeconds,
                                  allowCheckpoint)) {
    LOG_ERR("DailyStats", "Cannot record accepted reading interval");
  }
  const unsigned long duration = millis() - startedAt;
  if (duration >= 20) LOG_DBG("SessionStats", "Reading stats storage took %lu ms", duration);
}

void EpubReaderActivity::recordForwardPagePaceSample(uint32_t seconds, const char* source) {
  if (paceSampleWarmupPending) {
    paceSampleWarmupPending = false;
    return;
  }

  if (seconds < MIN_READING_PACE_SAMPLE_SECONDS) {
    return;
  }

  const uint32_t maxReadingPaceSampleSeconds = SETTINGS.getReadingIdleTimeThresholdSeconds();
  if (seconds > maxReadingPaceSampleSeconds) {
    return;
  }

  if (sessionPaceSampleCount < UINT16_MAX && sessionPaceSampleSeconds <= UINT32_MAX - static_cast<uint32_t>(seconds)) {
    sessionPaceSampleSeconds += seconds;
    sessionPaceSampleCount++;
  }

  stats.recordForwardPageRead(seconds);
  const uint32_t paceMillis = ReadingPace::estimateMillis(sessionStartPaceMillis, sessionStartPaceSampleCount,
                                                          sessionPaceSampleSeconds, sessionPaceSampleCount);
  // Persist the same gradual estimate the status bar uses, including short sessions.
  if (paceMillis > 0) stats.setAverageForwardPageMillis(paceMillis);
  paceDirty = true;
}

bool EpubReaderActivity::getTimeLeftPaceSeconds(float& avgSeconds, const char*& source, uint16_t& sampleCount) const {
  const uint32_t millis = ReadingPace::estimateMillis(sessionStartPaceMillis, sessionStartPaceSampleCount,
                                                      sessionPaceSampleSeconds, sessionPaceSampleCount);
  avgSeconds = static_cast<float>(millis) / 1000.0f;
  sampleCount = sessionPaceSampleCount > 0 ? sessionPaceSampleCount : sessionStartPaceSampleCount;
  source = millis == 0 ? "none" : sessionPaceSampleCount == 0 ? "stored_pace" : "blended_session_pace";
  return millis > 0;
}

void EpubReaderActivity::refreshBookPageEstimate() {
  if (!epub || !section || activeFootnotePreview) return;
  const size_t previous = currentSpineIndex > 0 ? epub->getCumulativeSpineItemSize(currentSpineIndex - 1) : 0;
  const size_t cumulative = epub->getCumulativeSpineItemSize(currentSpineIndex);
  if (cumulative <= previous) return;
  bookPageEstimate.observe(currentSpineIndex, static_cast<uint32_t>(cumulative - previous),
                           section->estimatedTotalPages(), section->pageCount, section->currentPage,
                           !section->isBuilding() && !section->isPartial());
}

bool EpubReaderActivity::estimateRemainingTimeLeftPages(const bool bookEstimate, float& remainingPages) const {
  remainingPages = 0.0f;
  const int totalPages = section ? section->estimatedTotalPages() : 0;
  if (!epub || !section || totalPages == 0) {
    return false;
  }

  if (!bookEstimate) {
    int groupedCurrentPage = section->currentPage + 1;
    int groupedPageCount = totalPages;
    float groupedProgress = 0.0f;
    bool groupedEstimated = false;
    resolveChapterGroupPageProgress(groupedCurrentPage, groupedPageCount, groupedProgress, groupedEstimated);
    const int remainingChapterPages = groupedPageCount - groupedCurrentPage;
    if (remainingChapterPages <= 0) {
      return false;
    }
    remainingPages = static_cast<float>(remainingChapterPages);
  } else {
    const size_t bookSize = epub->getBookSize();
    if (bookSize == 0) {
      return false;
    }

    const size_t prevChapterSize = currentSpineIndex >= 1 ? epub->getCumulativeSpineItemSize(currentSpineIndex - 1) : 0;
    if (prevChapterSize >= bookSize) {
      return false;
    }
    if (currentSpineIndex == epub->getSpineItemsCount() - 1 && !section->isBuilding() && !section->isPartial()) {
      remainingPages = static_cast<float>(std::max(0, totalPages - section->currentPage));
    } else {
      remainingPages =
          bookPageEstimate.remainingPages(bookSize - prevChapterSize, section->currentPage, section->pageCount);
    }
  }

  return remainingPages > 0.0f;
}

void EpubReaderActivity::refreshStableTextProgress() {
  hasStableTextPosition = false;
  // Image placeholders insert alt text absent from the reference manifest.
  if (SETTINGS.imageRendering == CrossPointSettings::IMAGES_PLACEHOLDER || !epub || !section || activeFootnotePreview ||
      section->currentPage < 0 || !epub->hasStablePageNumbers()) {
    pendingStableReadSeconds = 0;
    return;
  }
  uint32_t textLength = 0;
  const auto offset = section->getReferenceTextOffsetForPage(section->currentPage, textLength);
  hasStableTextPosition = offset && epub->resolveReferenceTextProgress(currentSpineIndex, *offset, textLength,
                                                                       stableTextPosition, stableTextTotal);
  stableTextSpine = currentSpineIndex;
  stableTextPage = section->currentPage;
  if (pendingStableReadSeconds > 0 && hasStableTextPosition && currentSpineIndex == pendingStableReadSpine &&
      section->currentPage == pendingStableReadPage) {
    stableReadingPace.record(pendingStableReadSeconds, stableTextPosition - pendingStableReadStart);
  }
  pendingStableReadSeconds = 0;
}

bool EpubReaderActivity::estimateTimeLeftSeconds(const bool bookEstimate, uint32_t& seconds) const {
  seconds = 0;
  // Both distance and pace use the manifest's source units. Incremental layout,
  // font size and the number of screenfuls in a chapter cannot change this ETA.
  if (bookEstimate && hasStableTextPosition && !activeFootnotePreview && section &&
      stableTextSpine == currentSpineIndex && stableTextPage == section->currentPage) {
    if (stableReadingPace.estimate(stableTextTotal - stableTextPosition, seconds)) {
      lastBookTimeLeftSeconds = seconds;
      return true;
    }
    // Keep the previous estimate visible until the new text pace is ready.
    if (lastBookTimeLeftSeconds > 0) {
      seconds = lastBookTimeLeftSeconds;
      return true;
    }
  }
  float paceSeconds = 0;
  const char* paceSource = "none";
  uint16_t paceSampleCount = 0;
  float remainingPages = 0;
  const bool hasPace = getTimeLeftPaceSeconds(paceSeconds, paceSource, paceSampleCount);
  const bool hasChapterFallback =
      !bookEstimate && !activeFootnotePreview && lastChapterTimeLeftSpine == currentSpineIndex;
  const bool hasRemainingPages =
      (hasPace || hasChapterFallback) && estimateRemainingTimeLeftPages(bookEstimate, remainingPages);
  if (hasPace && hasRemainingPages) {
    const double estimate = static_cast<double>(remainingPages) * paceSeconds;
    seconds = estimate >= UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(estimate + 0.5);
  }
  if (bookEstimate) {
    if (seconds > 0)
      lastBookTimeLeftSeconds = seconds;
    else
      seconds = lastBookTimeLeftSeconds;
  } else if (seconds > 0) {
    lastChapterTimeLeftSeconds = seconds;
    lastChapterTimeLeftSpine = currentSpineIndex;
  } else if (hasChapterFallback && hasRemainingPages) {
    seconds = lastChapterTimeLeftSeconds;
  }
  return seconds > 0;
}

bool EpubReaderActivity::formatTimeLeftLabel(char* buf, const size_t len, const bool bookEstimate) const {
  if (!buf || len == 0) {
    return false;
  }
  uint32_t seconds = 0;
  if (estimateTimeLeftSeconds(bookEstimate, seconds)) {
    formatCompactReadingDuration(seconds, buf, len);
    return true;
  }

  // A first estimate can need more indexed pages as well as a reading pace.
  float remainingPages = 0.0f;
  if (!(bookEstimate && section && section->pageCount > 0) &&
      !estimateRemainingTimeLeftPages(bookEstimate, remainingPages)) {
    buf[0] = '\0';
    return false;
  }
  snprintf(buf, len, "%s", tr(STR_TIME_LEFT_CALCULATING));
  return true;
}

ReaderTimeLeftLabels EpubReaderActivity::getSummaryTimeLeft() const {
  ReaderTimeLeftLabels labels;
  if (activeFootnotePreview) return labels;
  const auto uses = [](const ReaderStatusBarItem item) {
    return SETTINGS.readerStatusBar(ReaderStatusBarPosition::Top).contains(item) ||
           SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom).contains(item);
  };
  if (uses(ReaderStatusBarItem::TimeLeftBook)) formatTimeLeftLabel(labels.book, sizeof(labels.book), true);
  if (uses(ReaderStatusBarItem::TimeLeftChapter)) formatTimeLeftLabel(labels.chapter, sizeof(labels.chapter), false);
  return labels;
}

void EpubReaderActivity::refreshCachedTimeLeftEstimate() {
  uint32_t seconds = 0;
  stats.estimatedTimeLeftSeconds = (!stats.isCompleted && estimateTimeLeftSeconds(true, seconds)) ? seconds : 0;
}

// The stats screen can edit dates/completion using a preview copy that includes
// current-session time, so keep live counters in memory and import only edits.
void EpubReaderActivity::applyBookStatsEditsFromDisk() {
  if (epub) {
    importBookStatsEdits(stats, BookReadingStats::load(epub->getCachePath()));
  }

  const GlobalReadingStats diskGlobalStats = GlobalReadingStats::load();
  globalStats.get().completedBooks = diskGlobalStats.completedBooks;
}

void EpubReaderActivity::handleBookStatsReturn(const bool returnToReaderMenu) {
  applyBookStatsEditsFromDisk();
  completionPromptShown = stats.isCompleted;
  if (stats.isCompleted && SETTINGS.moveFinishedToReadFolder && epub && !isInReadFolder(epub->getPath())) {
    pendingReadFolderMove = true;
  } else if (!stats.isCompleted) {
    pendingReadFolderMove = false;
  }
  resumeReadingPaceTimer("book_stats_return");
  // Sync Reading Stats from the stats screen replaces the reader right after this.
  if (returnToReaderMenu && !activityManager.hasDeferredReplace()) {
    openReaderMenu();
  } else {
    requestUpdate();
  }
}

void EpubReaderActivity::initializeCompletionPromptTrigger() {
  completionTriggerSpineIndex = -1;
  completionTriggerSpineProgress = 1.0f;
  completionPromptQueued = false;
  completionPromptShown = stats.isCompleted;
  completionTriggerSeenBelow = false;
  completionTriggerCrossed = false;
  lastAtOrPastCompletionTrigger = false;

  if (!epub) {
    return;
  }

  const size_t bookSize = epub->getBookSize();
  const int spineCount = epub->getSpineItemsCount();
  if (bookSize == 0 || spineCount <= 0) {
    return;
  }

  int locationSpineIndex = 0;
  float locationSpineProgress = 0.0f;
  if (epub->resolveLocationPercentToSpineProgress(99, locationSpineIndex, locationSpineProgress)) {
    completionTriggerSpineIndex = locationSpineIndex;
    completionTriggerSpineProgress = locationSpineProgress;
    return;
  }

  size_t targetSize = (bookSize / 100) * 99 + (bookSize % 100) * 99 / 100;
  if (targetSize >= bookSize) {
    targetSize = bookSize - 1;
  }

  const int targetSpineIndex =
      findSpineForSize(spineCount, targetSize, [this](int index) { return epub->getCumulativeSpineItemSize(index); });
  const size_t prevCumulative = targetSpineIndex > 0 ? epub->getCumulativeSpineItemSize(targetSpineIndex - 1) : 0;

  const size_t cumulative = epub->getCumulativeSpineItemSize(targetSpineIndex);
  const size_t spineSize = (cumulative > prevCumulative) ? (cumulative - prevCumulative) : 0;

  completionTriggerSpineIndex = targetSpineIndex;
  completionTriggerSpineProgress =
      (spineSize == 0) ? 0.0f : static_cast<float>(targetSize - prevCumulative) / static_cast<float>(spineSize);

  if (completionTriggerSpineProgress < 0.0f) {
    completionTriggerSpineProgress = 0.0f;
  } else if (completionTriggerSpineProgress > 1.0f) {
    completionTriggerSpineProgress = 1.0f;
  }
}

bool EpubReaderActivity::isAtOrPastCompletionTrigger() const {
  const int totalPages = section ? section->estimatedTotalPages() : 0;
  if (!epub || !section || totalPages == 0 || completionTriggerSpineIndex < 0) {
    return false;
  }

  if (currentSpineIndex > completionTriggerSpineIndex) {
    return true;
  }
  if (currentSpineIndex < completionTriggerSpineIndex) {
    return false;
  }

  const float chapterProgress = static_cast<float>(section->currentPage) / static_cast<float>(totalPages);
  return chapterProgress >= completionTriggerSpineProgress;
}

bool EpubReaderActivity::shouldQueueCompletionPromptOnChapterExit() const {
  if (completionPromptShown || completionPromptQueued || stats.isCompleted || activeFootnotePreview ||
      !pendingFootnotePreviewAnchor.empty() || !completionTriggerCrossed || !epub || !section ||
      section->pageCount == 0 || completionTriggerSpineIndex < 0 || section->isBuilding() || section->isPartial()) {
    return false;
  }

  if (currentSpineIndex != completionTriggerSpineIndex) {
    return false;
  }

  return section->currentPage >= section->pageCount - 1;
}

void EpubReaderActivity::queueCompletionPromptIfNeeded() {
  if (completionPromptShown || completionPromptQueued || stats.isCompleted || activeFootnotePreview ||
      !pendingFootnotePreviewAnchor.empty()) {
    return;
  }

  const bool atOrPastTrigger = isAtOrPastCompletionTrigger();

  if (!atOrPastTrigger) {
    completionTriggerSeenBelow = true;
  }

  if (completionTriggerSeenBelow && !lastAtOrPastCompletionTrigger && atOrPastTrigger) {
    completionTriggerCrossed = true;
  }

  lastAtOrPastCompletionTrigger = atOrPastTrigger;
}

void EpubReaderActivity::captureGlobalReaderSettings() {
  captureReaderSettings(globalReaderSettingsBeforeBook);
  restoreGlobalReaderSettingsOnExit = true;
}

void EpubReaderActivity::restoreGlobalReaderSettings() {
  if (!restoreGlobalReaderSettingsOnExit) {
    return;
  }
  // Home/sleep can discard the stack without the Settings result callback.
  // SETTINGS already contains the edited globals while the book is suspended.
  if (bookReaderSettingsSuspendedForGlobalEdit) {
    captureReaderSettings(globalReaderSettingsBeforeBook);
    bookReaderSettingsSuspendedForGlobalEdit = false;
  }
  applyReaderSettings(globalReaderSettingsBeforeBook);
  restoreGlobalReaderSettingsOnExit = false;
}

void EpubReaderActivity::loadBookReaderSettings() {
  bookHasCustomReaderSettings = false;
  bookHasAutoPageTurnInterval = false;
  lastAutoPageTurnIntervalSeconds = DEFAULT_AUTO_PAGE_TURN_INTERVAL_S;

  if (!epub) {
    return;
  }

  const auto& data = initialBookReaderSettings;
  bookHasCustomReaderSettings = data.hasCustomReaderSettings;
  bookHasAutoPageTurnInterval = data.hasAutoPageTurnInterval;
  bookHasRenderModeOverride = data.hasRenderModeOverride;
  lastAutoPageTurnIntervalSeconds =
      data.hasAutoPageTurnInterval ? data.autoPageTurnSeconds : DEFAULT_AUTO_PAGE_TURN_INTERVAL_S;
  if (data.hasCustomReaderSettings) {
    applyReaderSettings(data.readerSettings);
  }
  if (data.hasSafeModeOverride) {
    applySafeModeReaderSettings();
  }
  SETTINGS.epubRenderMode = data.hasRenderModeOverride ? normalizeRenderModeRaw(data.renderMode)
                                                       : static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);
  captureReaderSettings(initialBookReaderSettings.readerSettings);
}

bool EpubReaderActivity::saveCurrentBookReaderSettings() {
  if (!epub) {
    return false;
  }

  ReaderSettingsSnapshot currentSettings;
  captureReaderSettings(currentSettings);
  const uint32_t editedMask = changedReaderSettingsMask(currentSettings, initialBookReaderSettings.readerSettings);
  const bool renderModeEdited =
      currentSettings.epubRenderMode != initialBookReaderSettings.readerSettings.epubRenderMode;
  if (editedMask == 0 && !renderModeEdited) {
    return true;
  }

  if (section && section->isBuilding()) {
    // The incremental parser and section writer keep SD handles open. Release
    // them before reader_settings.bin is read/written; the build reopens both
    // lazily on its next chunk.
    section->releaseBuildFile();
  }

  BookReaderSettingsData data = loadBookReaderSettingsFile(epub->getCachePath());
  const bool keepSafeMode = initialBookReaderSettings.hasSafeModeOverride &&
                            (editedMask & SAFE_MODE_SETTING_OVERRIDES) == 0 && !renderModeEdited;
  const bool leavingSafeMode = initialBookReaderSettings.hasSafeModeOverride && !keepSafeMode;
  const uint32_t priorMask = data.readerSettingsOverrideMask;
  const ReaderSettingsSnapshot priorSettings = data.readerSettings;
  if (leavingSafeMode) {
    // Leaving Safe Mode restores its other temporary values from this book's
    // saved choices, or from global settings when the book does not own them.
    for (size_t i = 0; i < READER_SETTING_FIELDS.size(); ++i) {
      const uint32_t bit = 1U << i;
      if ((SAFE_MODE_SETTING_OVERRIDES & bit) && !(editedMask & bit)) {
        const auto field = READER_SETTING_FIELDS[i];
        currentSettings.*field = (priorMask & bit) ? priorSettings.*field : globalReaderSettingsBeforeBook.*field;
      }
    }
  }
  data.readerSettings = currentSettings;
  data.readerSettingsOverrideMask =
      (priorMask & ~editedMask) |
      (changedReaderSettingsMask(currentSettings, globalReaderSettingsBeforeBook) & editedMask);
  if (keepSafeMode) {
    // Save the underlying choices, not Safe Mode's temporary values.
    applyReaderSettingsOverrides(data.readerSettings, priorSettings, priorMask & SAFE_MODE_SETTING_OVERRIDES);
  }
  data.hasCustomReaderSettings = data.readerSettingsOverrideMask != 0;
  data.hasSafeModeOverride = keepSafeMode;
  data.hasAutoPageTurnInterval = bookHasAutoPageTurnInterval;
  data.autoPageTurnSeconds = lastAutoPageTurnIntervalSeconds;
  data.hasRenderModeOverride = currentSettings.epubRenderMode != static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);
  data.renderMode = currentSettings.epubRenderMode;
  if (!saveBookReaderSettingsFile(epub->getCachePath(), data)) return false;

  if (leavingSafeMode) {
    SETTINGS.embeddedStyle = currentSettings.embeddedStyle;
    SETTINGS.focusReadingEnabled = currentSettings.focusReadingEnabled;
    SETTINGS.guideReadingEnabled = currentSettings.guideReadingEnabled;
  }
  bookHasCustomReaderSettings = data.hasCustomReaderSettings;
  bookHasRenderModeOverride = data.hasRenderModeOverride;
  initialBookReaderSettings.hasAutoPageTurnInterval = bookHasAutoPageTurnInterval;
  initialBookReaderSettings.autoPageTurnSeconds = lastAutoPageTurnIntervalSeconds;
  initialBookReaderSettings.hasCustomReaderSettings = data.hasCustomReaderSettings;
  initialBookReaderSettings.readerSettingsOverrideMask = data.readerSettingsOverrideMask;
  initialBookReaderSettings.hasSafeModeOverride = data.hasSafeModeOverride;
  initialBookReaderSettings.hasRenderModeOverride = data.hasRenderModeOverride;
  initialBookReaderSettings.renderMode = data.renderMode;
  initialBookReaderSettings.readerSettings = currentSettings;
  return true;
}

bool EpubReaderActivity::promoteBookReaderSettingsToGlobal() {
  if (!epub || !restoreGlobalReaderSettingsOnExit || bookReaderSettingsSuspendedForGlobalEdit ||
      !saveCurrentBookReaderSettings()) {
    return false;
  }

  if (section && section->isBuilding()) section->releaseBuildFile();
  const auto& cachePath = epub->getCachePath();
  auto data = loadBookReaderSettingsFile(cachePath);
  if (!data.hasCustomReaderSettings) return false;

  // The saved mask selects the user's choices even when Safe Mode is active.
  const auto previousGlobals = globalReaderSettingsBeforeBook;
  applyReaderSettingsOverrides(globalReaderSettingsBeforeBook, data.readerSettings, data.readerSettingsOverrideMask);
  if (!saveGlobalSettingsPreservingBookOverrides()) {
    globalReaderSettingsBeforeBook = previousGlobals;
    return false;
  }

  // Clear the book's copy only after the defaults are safely on the SD card.
  // A failed cleanup leaves the original settings available for a retry.
  data.readerSettingsOverrideMask = 0;
  data.hasCustomReaderSettings = false;
  if (!saveBookReaderSettingsFile(cachePath, data)) return false;

  initialBookReaderSettings.readerSettingsOverrideMask = 0;
  initialBookReaderSettings.hasCustomReaderSettings = false;
  captureReaderSettings(initialBookReaderSettings.readerSettings);
  bookHasCustomReaderSettings = false;
  return true;
}

void EpubReaderActivity::saveDictionaryFontForBook(const char* familyName, const uint8_t pointSize) {
  if (!epub) return;

  if (section && section->isBuilding()) {
    section->releaseBuildFile();
  }

  BookReaderSettingsData data = loadBookReaderSettingsFile(epub->getCachePath());
  if (familyName && familyName[0] != '\0') {
    std::strncpy(data.dictionarySdFontFamilyName, familyName, sizeof(data.dictionarySdFontFamilyName) - 1);
    data.dictionarySdFontFamilyName[sizeof(data.dictionarySdFontFamilyName) - 1] = '\0';
    data.hasDictionaryFontOverride = true;
  } else {
    data.dictionarySdFontFamilyName[0] = '\0';
    data.hasDictionaryFontOverride = false;
    data.dictionaryFontPointSize = 0;
  }
  if (data.hasDictionaryFontOverride) data.dictionaryFontPointSize = pointSize;
  saveBookReaderSettingsFile(epub->getCachePath(), data);
}

void EpubReaderActivity::persistReaderSdFontSettings() {
  const uint32_t mask = initialBookReaderSettings.readerSettingsOverrideMask;
  bool globalChanged = false;
  if (!(mask & (1U << 1)) && globalReaderSettingsBeforeBook.readerFontPointSize != SETTINGS.readerFontPointSize) {
    globalReaderSettingsBeforeBook.readerFontPointSize = SETTINGS.readerFontPointSize;
    globalChanged = true;
  }
  if (!(mask & SD_FONT_FAMILY_OVERRIDE) &&
      std::strcmp(globalReaderSettingsBeforeBook.sdFontFamilyName, SETTINGS.sdFontFamilyName) != 0) {
    std::strncpy(globalReaderSettingsBeforeBook.sdFontFamilyName, SETTINGS.sdFontFamilyName,
                 sizeof(globalReaderSettingsBeforeBook.sdFontFamilyName) - 1);
    globalReaderSettingsBeforeBook.sdFontFamilyName[sizeof(globalReaderSettingsBeforeBook.sdFontFamilyName) - 1] = '\0';
    globalChanged = true;
  }
  if (globalChanged && !saveGlobalSettingsPreservingBookOverrides()) return;
  if (mask & READER_FONT_OVERRIDES) {
    saveCurrentBookReaderSettings();
  } else if (globalChanged) {
    captureReaderSettings(initialBookReaderSettings.readerSettings);
  }
}

bool EpubReaderActivity::saveGlobalSettingsPreservingBookOverrides() {
  if (!restoreGlobalReaderSettingsOnExit || bookReaderSettingsSuspendedForGlobalEdit) {
    return SETTINGS.saveToFile();
  }

  ReaderSettingsSnapshot activeReaderSettings;
  captureReaderSettings(activeReaderSettings);
  applyReaderSettings(globalReaderSettingsBeforeBook);
  const bool saved = SETTINGS.saveToFile();
  applyReaderSettings(activeReaderSettings);
  return saved;
}

bool EpubReaderActivity::beginGlobalSettingsEdit() {
  if (bookReaderSettingsSuspendedForGlobalEdit || !restoreGlobalReaderSettingsOnExit) {
    return false;
  }
  captureReaderSettings(suspendedBookReaderSettings);
  applyReaderSettings(globalReaderSettingsBeforeBook);
  bookReaderSettingsSuspendedForGlobalEdit = true;
  return true;
}

void EpubReaderActivity::endGlobalSettingsEdit() {
  uint32_t effectiveChanges = 0;
  const bool restoreBookFont = bookReaderSettingsSuspendedForGlobalEdit;
  if (restoreBookFont) {
    // Global Settings is editing SETTINGS while the book-specific reader values
    // are suspended. Retain every edited reader default before restoring this
    // book, otherwise the stale snapshot is written back on a later save or
    // when the reader exits.
    captureReaderSettings(globalReaderSettingsBeforeBook);
    // Only fields this book actually owns need the pre-edit snapshot restored,
    // so its own look survives an unrelated global edit. A book that just
    // inherits the global font has nothing of its own to protect there, and
    // restoring the whole snapshot would revert the edit the user just made
    // for the rest of this reading session. Render mode is tracked separately
    // (a build fallback can set it without hasCustomReaderSettings), so it is
    // restored on its own whenever this book owns it.
    ReaderSettingsSnapshot effectiveSettings = globalReaderSettingsBeforeBook;
    applyReaderSettingsOverrides(effectiveSettings, suspendedBookReaderSettings,
                                 initialBookReaderSettings.readerSettingsOverrideMask);
    applyReaderSettings(effectiveSettings);
    if (initialBookReaderSettings.hasSafeModeOverride) {
      applySafeModeReaderSettings();
    }
    if (bookHasRenderModeOverride) {
      SETTINGS.epubRenderMode = normalizeRenderModeRaw(suspendedBookReaderSettings.epubRenderMode);
    }
    captureReaderSettings(initialBookReaderSettings.readerSettings);
    effectiveChanges = changedReaderSettingsMask(initialBookReaderSettings.readerSettings, suspendedBookReaderSettings);
    if ((initialBookReaderSettings.readerSettings.ruledLines != 0) == (suspendedBookReaderSettings.ruledLines != 0))
      effectiveChanges &= ~RULED_LINES_OVERRIDE;
    bookReaderSettingsSuspendedForGlobalEdit = false;
  }

  RenderLock lock(*this);
  // The global font picker may have unloaded this book's SD font even when
  // its override kept the effective font setting unchanged.
  if (restoreBookFont) ensureReaderSdFontLoaded(renderer, epub.get());
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
  const ReaderViewportLayout layout = computeReaderViewportLayout(
      renderer, automaticPageTurnActive, activeFootnotePreview || !pendingFootnotePreviewAnchor.empty());
  // Reflow only when this book's effective layout changed. Its per-book fields
  // stay protected, while inherited global fields and status-bar space update.
  if (section && ((effectiveChanges & READER_LAYOUT_SETTING_OVERRIDES) || layout.viewportWidth != buildViewportWidth ||
                  layout.viewportHeight != buildViewportHeight)) {
    const bool statusBarOnly = !(effectiveChanges & READER_LAYOUT_SETTING_OVERRIDES) &&
                               layout.viewportWidth == buildViewportWidth && !activeFootnotePreview;
    if (statusBarOnly) {
      if (!pendingRelayoutReposition &&
          (statusBarRelayoutSpine != currentSpineIndex || statusBarRelayoutPage != section->currentPage))
        statusBarRelayoutOffset.reset();
      if (!statusBarRelayoutOffset)
        statusBarRelayoutOffset = section->getVisibleTextOffsetForPage(section->currentPage);
      statusBarRelayoutSpine = currentSpineIndex;
      statusBarRelayoutPage = section->currentPage;
    }
    prepareCurrentSectionForRelayout(statusBarOnly);
    section.reset();
  }
}

void EpubReaderActivity::flushDrawerSave() {
  if (pendingDrawerSave && saveCurrentBookReaderSettings()) pendingDrawerSave = false;
}

bool EpubReaderActivity::saveReaderOptionsForBook(void* ctx, const bool closingLayout) {
  if (!ctx) return false;
  auto& reader = *static_cast<EpubReaderActivity*>(ctx);
  // Safe Mode can restore other choices during the save. Resolve it
  // synchronously, as well as commands that immediately read the book file.
  if (closingLayout && reader.hasIndexingPsram && !reader.initialBookReaderSettings.hasSafeModeOverride) {
    reader.pendingDrawerSave = true;
  } else {
    reader.saveCurrentBookReaderSettings();
  }
  return reader.bookHasCustomReaderSettings;
}

void EpubReaderActivity::saveDictionaryFontForBookReader(void* ctx, const char* familyName, const uint8_t pointSize) {
  if (!ctx) return;
  static_cast<EpubReaderActivity*>(ctx)->saveDictionaryFontForBook(familyName, pointSize);
}

void EpubReaderActivity::persistReaderSdFontSettingsForBook(void* ctx) {
  if (!ctx) return;
  static_cast<EpubReaderActivity*>(ctx)->persistReaderSdFontSettings();
}

void EpubReaderActivity::saveGlobalSettingsForBookReader(void* ctx) {
  if (!ctx) {
    return;
  }
  static_cast<EpubReaderActivity*>(ctx)->saveGlobalSettingsPreservingBookOverrides();
}

void EpubReaderActivity::beginGlobalSettingsEditForBookReader(void* ctx) {
  if (!ctx) {
    return;
  }
  static_cast<EpubReaderActivity*>(ctx)->beginGlobalSettingsEdit();
}

void EpubReaderActivity::endGlobalSettingsEditForBookReader(void* ctx) {
  if (!ctx) {
    return;
  }
  static_cast<EpubReaderActivity*>(ctx)->endGlobalSettingsEdit();
}

bool EpubReaderActivity::usesMenuButtonOrientation() const {
  return quickActionsPopup.isActive() || (epub && currentSpineIndex >= epub->getSpineItemsCount() &&
                                          endOfBookMenuActive.load(std::memory_order_relaxed));
}

void EpubReaderActivity::onEnter() {
  Activity::onEnter();
  hasIndexingPsram = !CrossPointSettings::fullSectionIndexingAvailable();
  ComplexShaper::setDocumentLanguage(epub->getLanguage().c_str());
  pageLoadRetryCount = 0;
  sectionCacheRepair.reset();
  touchReaderDrawerState = initialReaderDrawerState(mappedInput.hasTouchHardware());

  MemoryBudget::logEpubHeapPools("reader enter");

  // epub is a required collaborator: ReaderActivity dereferences it before handing it
  // over, and onExit() unconditionally tears down the setup below. Returning early here
  // instead would leave reader mode and the bookmark/clipping stores unbalanced.
  captureGlobalReaderSettings();
  loadBookReaderSettings();
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
  epub->setupCacheDir();
  sdFontSystem.setSettingsPersistenceCallback(persistReaderSdFontSettingsForBook, this);
  ensureReaderSdFontLoaded(renderer, epub.get());
  ImageBlock::clearSessionRenderFailures();
  ImageBlock::setExtractor(
      epub.get(),
      [](void* context, const char* source, const char* destination) {
        return static_cast<Epub*>(context)->extractItemToFile(source, destination);
      },
      [](void* context, const char* source, const int width, const int height, const char* destination,
         Print* preview) {
        auto& book = *static_cast<Epub*>(context);
        book.prepareReaderImageIndex();
        return book.seedOptimizerImageCache(source, width, height, destination, preview);
      },
      [](void* context, const char* source, size_t& size) {
        return static_cast<Epub*>(context)->readItemToPsram(source, size);
      });

  // Activate reader-specific front button mapping (if configured).
  mappedInput.setReaderMode(true);

  BOOKMARKS.loadForBook(epub->getPath(), epub->getTitle(), epub->getAuthor(), "epub");
  CLIPPINGS.loadForBook(epub->getPath(), epub->getTitle(), epub->getAuthor(), "epub");

  uint16_t restartPageBuildSpine = UINT16_MAX;
  uint16_t restartPageBuildTarget = 0;
  bool resumeAutoPageTurnAfterRestart = false;
  const bool resumePageBuildAfterRestart = consumeSilentRestartReaderPageBuild(
      epub->getPath(), restartPageBuildSpine, restartPageBuildTarget, resumeAutoPageTurnAfterRestart);

  bool progressLoaded = false;
  if (APP_STATE.pendingBookmarkSpine != UINT16_MAX && APP_STATE.pendingBookmarkProgress >= 0.0f) {
    // Resume from a bookmark selected on the Home screen
    currentSpineIndex = APP_STATE.pendingBookmarkSpine;
    pendingSpineProgress = APP_STATE.pendingBookmarkProgress;
    pendingParagraphIndex = APP_STATE.pendingBookmarkParagraphIndex;
    pendingClippingIndex = APP_STATE.pendingClippingIndex;
    pendingPercentJump = true;
    cachedSpineIndex = currentSpineIndex;

    // Clear the pending jump
    APP_STATE.pendingBookmarkSpine = UINT16_MAX;
    APP_STATE.pendingBookmarkProgress = -1.0f;
    APP_STATE.pendingBookmarkParagraphIndex = UINT16_MAX;
    APP_STATE.pendingClippingIndex = UINT16_MAX;
    APP_STATE.saveToFile();
  } else {
    EpubReaderUtils::Progress progress;
    if (EpubReaderUtils::loadProgressForReader(*epub, progress)) {
      progressLoaded = true;
      currentSpineIndex = progress.spineIndex;
      nextPageNumber = progress.pageNumber;
      cachedSpineIndex = currentSpineIndex;
      if (progress.hasPageCount) {
        cachedChapterPageNumber = progress.pageNumber;
        cachedChapterTotalPageCount = progress.pageCount;
      }
      if (progress.hasVisibleTextOffset) {
        cachedVisibleTextOffset = progress.visibleTextOffset;
        // A content position may come from another device whose page count does not
        // match this layout.  Let the section builder resolve it before showing a page.
        pendingRelayoutReposition = true;
        pendingSavedPositionResume = progress.hasPageCount && !resumePageBuildAfterRestart;
      }
    }
  }
  // Only a first open follows the guide; a saved position in spine 0 is intentional.
  if (!progressLoaded && currentSpineIndex == 0 && !pendingPercentJump) {
    int textSpineIndex = epub->getSpineIndexForTextReference();
    if (textSpineIndex != 0) {
      currentSpineIndex = textSpineIndex;
    }
  }

  if (!progressLoaded && !pendingPercentJump) {
    const auto path = epub->getCachePath() + "/progress.bin";
    if (Storage.exists(path.c_str()) || Storage.exists((path + ".bak").c_str())) {
      progressSaveDebouncer.protectFallback(static_cast<uint32_t>(currentSpineIndex) << 16);
      LOG_ERR("ERS", "Existing saved position unreadable; preserving until the reader moves");
    }
  }

  if (resumePageBuildAfterRestart) {
    if (static_cast<int>(restartPageBuildSpine) < epub->getSpineItemsCount()) {
      currentSpineIndex = restartPageBuildSpine;
      nextPageNumber = restartPageBuildTarget;
      cachedSpineIndex = currentSpineIndex;
      pendingPageJump = restartPageBuildTarget;
      pendingPercentJump = false;
      pendingParagraphIndex = UINT16_MAX;
      pendingClippingIndex = UINT16_MAX;
      lowMemoryPartialRestartAttempted = true;
      LOG_INF("ERS", "Resuming low-memory partial build after silent restart: spine=%u target=%u",
              restartPageBuildSpine, restartPageBuildTarget);
      if (resumeAutoPageTurnAfterRestart) {
        const uint16_t seconds = getAutoPageTurnIntervalSeconds();
        lastPageTurnTime = millis();
        autoPageTurnDwell.noteTouch(lastPageTurnTime);
        pageTurnDuration = static_cast<unsigned long>(seconds) * 1000UL;
        automaticPageTurnActive = true;
        LOG_INF("ERS", "Restored Auto Page Turn after silent restart: interval=%u", seconds);
      }
    } else {
      LOG_ERR("ERS", "Ignoring invalid low-memory partial restart target: spine=%u target=%u", restartPageBuildSpine,
              restartPageBuildTarget);
    }
  }

  loadLinkStack();

  // Load reading stats and record session start time.
  // Session count and reading time are committed on exit, or when tracking is
  // turned off, once thresholds are met.
  stats = BookReadingStats::load(epub->getCachePath());
  lastBookTimeLeftSeconds = stats.isCompleted ? 0 : stats.estimatedTimeLeftSeconds;
  sessionStartPaceMillis = stats.averageForwardPageMillis();
  sessionStartPaceSampleCount = stats.paceSampleCount;
  bookStatsEnabled = BookStatsTracking::isBookEnabled(epub->getCachePath());
  statsTrackingActive = SETTINGS.shouldTrackReadingStats() && bookStatsEnabled;
  paceDirty = false;
  pendingStatsCommit = false;
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  const uint32_t cumulativeAvgSeconds =
      stats.totalPagesTurned > 0 ? stats.totalReadingSeconds / stats.totalPagesTurned : 0;
  LOG_DBG("ERS",
          "Reading stats loaded: totalReadingSeconds=%lu totalPagesTurned=%lu avg=%u samples=%u cumulativeAvg=%lu",
          static_cast<unsigned long>(stats.totalReadingSeconds), static_cast<unsigned long>(stats.totalPagesTurned),
          stats.avgSecondsPerForwardPage, stats.paceSampleCount, static_cast<unsigned long>(cumulativeAvgSeconds));
#endif
  armReadingPaceWarmup("reader_open");
  sessionReadingSpeed = {};
  sessionReadingSeconds = 0;
  statsCheckpointRevision = 0;
  dailyReadingSession.reset();
  readingSessionDates.reset();

  initializeCompletionPromptTrigger();

  // Save current epub as last opened epub and add to recent books
  APP_STATE.openEpubPath = epub->getPath();
  APP_STATE.saveToFile();
  // Like YACP's cached-reader wake, keep recent-book bookkeeping out of
  // the first paint. Flush it when idle or at reader exit, even on C3.
  recentBookUpdatePending = !skipRecentBookUpdateOnEntry;

  // Trigger first update
  requestUpdate();
}

void EpubReaderActivity::flushFirstOpenRecents() {
  if (!recentBookUpdatePending || !epub) return;
  recentBookUpdatePending = false;
  updateRecentBookEntry();
  LOG_INF("OPEN", "Flushed deferred EPUB recents");
}

bool EpubReaderActivity::removeRecentBookEntry() {
  // A pending first open also counts as an entry to restore if the reader pages back.
  const bool pending = recentBookUpdatePending;
  recentBookUpdatePending = false;
  return RECENT_BOOKS.removeByPath(epub->getPath()) || pending;
}

void EpubReaderActivity::updateRecentBookEntry() const {
  const RecentBook::CoverState coverState =
      epub->hasCoverImage() ? RecentBook::CoverState::Unknown : RecentBook::CoverState::Missing;
  RECENT_BOOKS.addOrUpdateBook(epub->getPath(), epub->getTitle(), epub->getAuthor(),
                               coverState == RecentBook::CoverState::Missing ? "" : epub->getThumbBmpPath(),
                               coverState);
}

void EpubReaderActivity::onExit() {
  drawerLayout.reset();
  flushDrawerSave();
  const std::optional<bool> previewSaved = relayoutWindow ? std::optional<bool>(saveReadingProgress()) : std::nullopt;
  readerButtonShortcuts.cancelDoublePresses();
  flushFirstOpenRecents();
  nextChapterBuild.reset();
  sdFontSystem.setContentSizeScales({512, 192});
  sdFontSystem.setSettingsPersistenceCallback(nullptr, nullptr);
  // Drop the scalable-family catalog retained during reading. The active font
  // and its PSRAM face lifetime remain managed by SdCardFontSystem.
  sdFontSystem.releaseRegistry();
  clearPendingManualPageTurns(/*requestRecoveryRedraw=*/false);
  mappedInput.setReaderTouchscreenOverride(false);

  // The image callbacks hold the Epub as a raw context pointer.
  ImageBlock::setExtractor(nullptr, nullptr, nullptr);
  releaseGrayscaleStripScratch(true);
  ImageBlock::releaseSessionPixelCache();

  // SD-font caches live in the renderer singleton and can fragment the Home heap.
  // Release every rebuildable cache, including fonts used before the current one.
  if (auto* fontCache = renderer.getFontCacheManager()) {
    fontCache->releaseSdFontCaches();
  }
  MemoryBudget::logEpubHeapPools("reader exit after caches");
  Activity::onExit();

  // Deactivate reader-specific front button mapping.
  mappedInput.setReaderMode(false);

  const bool progressSaved = previewSaved ? *previewSaved : saveReadingProgress();
  if (!progressSaved) {
    LOG_ERR("ERS", "Failed to flush debounced reader progress on exit");
  }
  if (sleepSyncBook && epub) {
    sleepSyncBook->path = epub->getPath();
    sleepSyncBook->progressSafe = progressSaved && !progressSaveDebouncer.hasUnreadableProgress();
  }
  pluginEvents.exit(getCurrentBookPath(), searchPreview ? searchOriginPercent : getScreenshotInfo().progressPercent);
  if (relayoutWindow) {
    // Sleep or Home can precede exact coverage. Commit only
    // already completed pages, never advance the parser here.
    auto& window = *relayoutWindow;
    if (window.presented && !window.restoredOverCache && window.exact && window.exact->isBuilding() &&
        window.exact->builtPagesCover(window.paintedOffset)) {
      window.exact->suspendBuild(true);
    }
    discardRelayoutWindow(false);
  }

  // Reset orientation back to portrait for the rest of the UI
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);

  APP_STATE.readerActivityLoadCount = 0;
  APP_STATE.saveToFile();

  // Complete an automatically moved book only when leaving the End-of-Book
  // screen. Paging back cancels the automatic move and must not mark it read.
  if (pendingReadFolderMove && epub && !stats.isCompleted) {
    const bool atEndOfBook = currentSpineIndex > 0 && currentSpineIndex >= epub->getSpineItemsCount();
    if (!atEndOfBook || !setBookCompleted(true)) {
      pendingReadFolderMove = false;
    }
  }

  finalizeReadingStatsOnExit();
  flushPendingSyncMark();  // before a Read-folder move below renames the entry

  BOOKMARKS.unload();
  CLIPPINGS.unload();
#if CROSSINK_SCALABLE_FONTS
  bookFontSystem.close();
#endif
  section.reset();
  ComplexShaper::releaseAll();
  ComplexShaper::setDocumentLanguage("");
  if (epub && !saveLinkStack()) {
    LOG_ERR("ERS", "Failed to save link return stack on exit");
  }

  if (pendingReadFolderMove && epub) {
    const std::string srcPath = epub->getPath();
    const std::string oldCachePath = epub->getCachePath();
    const std::string title = epub->getTitle();
    const std::string author = epub->getAuthor();
    const std::string dstPath = BookMoveUtils::buildReadFolderDestination(srcPath);
    epub.reset();  // release the Epub (and any open handles) before renaming on the SD card
    const auto moved = moveFinishedBookToReadFolder(srcPath, dstPath, oldCachePath, title, author);
    if (sleepSyncBook) {
      if (moved == FinishedBookMove::Moved) {
        sleepSyncBook->path = dstPath;
      } else if (moved == FinishedBookMove::StateMigrationFailed) {
        // The book moved but its synced state may still belong to the old
        // path. Do not send an incomplete snapshot from either path.
        *sleepSyncBook = {};
      }
    }
  } else {
    epub.reset();
  }

  restoreGlobalReaderSettings();
}

void EpubReaderActivity::openReaderMenu() {
  ReaderSettingsSnapshot beforeMenu;
  captureReaderSettings(beforeMenu);
  const auto beforeOrientation = SETTINGS.orientation;
  clearPendingManualPageTurns();
  int chapterPage = 0;
  int chapterPageCount = 0;
  bool chapterPageCountEstimated = false;
  int totalPages = 0;
  float bookProgress = 0.0f;
  std::optional<bool> currentPageBookmarked;
  uint32_t stableCurrentPage = 0;
  uint32_t stablePageCount = 0;
  bool isBookCompleted;
  bool previewActive = false;
  bool hasFootnotes = false;
  bool canZoomImage = false;
  uint16_t fittedSpacing = 0;
  // Only the button menu has a book header to show it in.
  const bool showChapterTitle = !mappedInput.hasTouchHardware();
  std::string chapterTitle;
  ReaderTimeLeftLabels timeLeft;
  {
    // Serialize EPUB metadata/file access with the render task.
    RenderLock lock(*this);
    flushDrawerSave();
    drawerLayout.reset();
    pauseRelayoutForReaderMenu();
    const bool reflowPaused = relayoutWindow && relayoutWindow->readerMenuPaused;
    previewActive = activeFootnotePreview;
    hasFootnotes = !previewActive && std::any_of(currentPageFootnotes.begin(), currentPageFootnotes.end(),
                                                 [this](const auto& link) { return !isNavigationLink(link.href); });
    const bool showingReflowPage = reflowPaused && relayoutWindow->presented;
    const bool showingSectionPage =
        section && lastPresentedSpine == currentSpineIndex && lastPresentedPage == section->currentPage;
    if (!previewActive && (showingReflowPage || showingSectionPage)) {
      fittedSpacing = lastPresentedFittedSpacing;
      // Use the actual visible page's existing zoom targets, not the chapter's image list.
#if CROSSINK_APP_CAP_TOUCH
      canZoomImage = !imageTargets.empty();
#else
      canZoomImage = largestImage != nullptr;
#endif
    }
    totalPages = section ? section->estimatedTotalPages() : reflowPaused ? cachedChapterTotalPageCount : 0;
    chapterPageCount = totalPages;
    chapterPage = section ? section->currentPage + 1 : reflowPaused ? cachedChapterPageNumber + 1 : 0;
    chapterPageCountEstimated = reflowPaused || (section && (section->isBuilding() || section->isPartial()));
    if (section && !previewActive) {
      float chapterProgress = 0.0f;
      resolveChapterGroupPageProgress(chapterPage, chapterPageCount, chapterProgress, chapterPageCountEstimated);
    }
    const int filePage = section ? section->currentPage : chapterPage - 1;
    const float sectionProgress =
        totalPages > 0 ? std::clamp(static_cast<float>(filePage) / totalPages, 0.0f, 1.0f) : 0.0f;
    // A reflow preview has no exact page yet. The toggle resolves it on selection.
    if (!reflowPaused) {
      currentPageBookmarked = !previewActive && BOOKMARKS.hasBookmarkForPage(static_cast<uint16_t>(currentSpineIndex),
                                                                             sectionProgress, std::max(1, totalPages));
    }
    if (!previewActive && epub) {
      stablePageCount = epub->getReferencePageCount();
      stableCurrentPage = stablePageCount > 0 ? 1 : 0;
      uint32_t resolvedPageCount = 0;
      epub->resolveReferencePage(currentSpineIndex, sectionProgress, stableCurrentPage, resolvedPageCount);
    }
    isBookCompleted = stats.isCompleted;
    const float displayedProgress = reflowPaused ? epub->calculateProgress(currentSpineIndex, sectionProgress) * 100.0f
                                                 : getDisplayBookProgressPercent();
    bookProgress = EpubDisplayProgress::percent(displayedProgress, !reflowPaused && isFinalDisplayPage(), 0);
    if (showChapterTitle && !previewActive) chapterTitle = currentChapterTitle();
    timeLeft = getSummaryTimeLeft();
  }
  pauseReadingPaceTimer("reader_menu");
  const BookReaderSettingsData bookSettings = loadBookReaderSettingsFile(epub->getCachePath());
  std::unique_ptr<EpubReaderPreviewModel> buttonPreviewModel;
#if CROSSINK_APP_READER_SAMPLE_PREVIEW
  // Owned for the menu lifetime: too large for the task stack, but under 3 KiB
  // instead of a captured book page plus its larger preview model.
  buttonPreviewModel = makeUniqueNoThrow<EpubReaderPreviewModel>();
  if (!buttonPreviewModel || !buttonPreviewModel->captureParagraph(READER_PREVIEW_PARAGRAPH)) {
    LOG_ERR("ERDM", "Could not prepare sample reader preview");
    buttonPreviewModel.reset();
  }
#endif
  auto menuActivity = makeUniqueNoThrow<EpubReaderDrawerActivity>(
      renderer, mappedInput, epub,
#if CROSSINK_APP_CAP_TOUCH
      touchReaderPreviewModel.get(),
#else
      nullptr,
#endif
      bookProgress, static_cast<uint32_t>(chapterPage), static_cast<uint32_t>(chapterPageCount),
      chapterPageCountEstimated, hasFootnotes, !previewActive && Dictionary::exists(epub->getCachePath().c_str()),
      !BOOKMARKS.getBookmarks().empty(), CLIPPINGS.hasClippings(), currentPageBookmarked, isBookCompleted,
      (SETTINGS.topReaderStatusBar.contains(ReaderStatusBarItem::TimeLeftBook) ||
       SETTINGS.topReaderStatusBar.contains(ReaderStatusBarItem::TimeLeftChapter) ||
       SETTINGS.bottomReaderStatusBar.contains(ReaderStatusBarItem::TimeLeftBook) ||
       SETTINGS.bottomReaderStatusBar.contains(ReaderStatusBarItem::TimeLeftChapter)),
      SETTINGS.shouldTrackReadingStats(), bookStatsEnabled, stableCurrentPage, stablePageCount,
      bookHasAutoPageTurnInterval || automaticPageTurnActive ? getAutoPageTurnIntervalSeconds() : 0,
      automaticPageTurnActive, saveReaderOptionsForBook, this, saveGlobalSettingsForBookReader, this,
      beginGlobalSettingsEditForBookReader, this, endGlobalSettingsEditForBookReader, this,
      bookSettings.dictionarySdFontFamilyName, bookSettings.dictionaryFontPointSize,
      bookSettings.hasDictionaryFontOverride, saveDictionaryFontForBookReader, this, touchReaderDrawerState,
      std::move(buttonPreviewModel), bookHasCustomReaderSettings, !previewActive, canZoomImage);
  if (!menuActivity) {
    LOG_ERR("ERS", "Could not allocate reader drawer");
    finishRelayoutReaderMenu(false, false);
    resumeReadingPaceTimer("reader_menu_oom");
    requestUpdate();
    return;
  }
  menuActivity->setBookWordHoldAction(bookSettings.wordHoldAction, [](void* context, const uint8_t action) {
    auto& reader = *static_cast<EpubReaderActivity*>(context);
    if (reader.section && reader.section->isBuilding()) reader.section->releaseBuildFile();
    const auto& cachePath = reader.epub->getCachePath();
    auto data = loadBookReaderSettingsFile(cachePath);
    data.wordHoldAction = action;
    return saveBookReaderSettingsFile(cachePath, data);
  });
  if (hasIndexingPsram && !previewActive && !automaticPageTurnActive &&
      !initialBookReaderSettings.hasSafeModeOverride) {
    menuActivity->setLayoutPreparation(
        [](void* context, int fontId) { return static_cast<EpubReaderActivity*>(context)->stageDrawerLayout(fontId); },
        [](void* context) { return static_cast<EpubReaderActivity*>(context)->advanceDrawerLayout(); });
  }
  menuActivity->setFittedSpacing(fittedSpacing);
  menuActivity->setChapterTitle(std::move(chapterTitle));
  menuActivity->setTimeLeft(timeLeft);
#if CROSSINK_SCALABLE_FONTS
  menuActivity->setPublisherBodyFontProbe(
      [](void* context) -> uint32_t {
        auto* reader = static_cast<EpubReaderActivity*>(context);
        return reader->section && !reader->activeFootnotePreview ? reader->section->publisherBodyFontFamily() : 0;
      },
      this);
#endif
  startActivityForResult(std::move(menuActivity), [this, beforeMenu, beforeOrientation,
                                                   reflowPaused =
                                                       relayoutWindowActive.load()](const ActivityResult& result) {
#if !CROSSINK_APP_CAP_TOUCH
    const auto heapAfterMenu = MemoryBudget::snapshot();
    LOG_DBG("ERDM", "Button drawer returned: free=%u maxAlloc=%u", heapAfterMenu.freeHeap, heapAfterMenu.maxAllocHeap);
#endif
    const auto* dismissal = std::get_if<MenuResult>(&result.data);
    if (!result.isCancelled || !dismissal || dismissal->orientation != beforeOrientation) drawerLayout.reset();
    if (const auto* chapter = std::get_if<ChapterResult>(&result.data)) {
      finishRelayoutReaderMenu(true, false, /*jumping=*/true);
      touchReaderDrawerState = chapter->drawerState;
      applyOrientation(chapter->orientation);
      if (chapter->settingsChanged) {
        ensureReaderSdFontLoaded(renderer, epub.get());
        RenderLock lock(*this);
        prepareCurrentSectionForRelayout();
        section.reset();
      }
      {
        RenderLock lock(*this);
        clearFootnotePreviewState();
        currentSpineIndex = chapter->spineIndex;
        pendingAnchor = chapter->anchor;
        nextPageNumber = 0;
        section.reset();
      }
      armReadingPaceWarmup("chapter_jump");
      pauseReadingPaceTimer("chapter_jump");
      requestUpdate();
      return;
    }
    if (const auto* clipping = std::get_if<ClippingJumpResult>(&result.data)) {
      finishRelayoutReaderMenu(true, false, /*jumping=*/true);
      applyOrientation(clipping->orientation);
      if (clipping->settingsChanged) {
        ensureReaderSdFontLoaded(renderer, epub.get());
        RenderLock lock(*this);
        prepareCurrentSectionForRelayout();
        section.reset();  // Force re-layout with changed reader settings
      }
      handleClippingJump(*clipping);
      requestUpdate();
      return;
    }

    // Always apply orientation change even if the menu was cancelled
    const auto* menu = std::get_if<MenuResult>(&result.data);
    if (menu == nullptr) {
      finishRelayoutReaderMenu(false, false);
      resumeReadingPaceTimer("reader_menu_return");
      requestUpdate();
      return;
    }
    const bool changedLayout =
        menu->settingsChanged && hasReaderSettingsChange(menu->changeMask, ReaderSettingsChangeMask::Relayout);
    // Only a changed layout or an explicit command should leave the paused
    // window. A plain dismiss redraws the same page and resumes the parser.
    if (reflowPaused && !result.isCancelled && menu->action == static_cast<int>(EpubReaderMenuAction::GO_HOME)) {
      // Leave a paused preview intact for the exit checkpoint, even after a settings change.
      onGoHome();
      return;
    }
    if (!finishRelayoutReaderMenu(changedLayout || menu->orientation != beforeOrientation,
                                  !result.isCancelled && menu->action >= 0 &&
                                      menu->action != static_cast<int>(EpubReaderMenuAction::ZOOM_IMAGE))) {
      resumeReadingPaceTimer("reader_menu_reflow_failed");
      requestUpdate();
      return;
    }
    touchReaderDrawerState =
        menu->reopenDrawer ? menu->drawerState : initialReaderDrawerState(mappedInput.hasTouchHardware());
    applyOrientation(menu->orientation);
    if (changedLayout) {
      // Built-in faces need no second registry pass after the sample.
      if (!drawerLayout || SETTINGS.sdFontFamilyName[0] || SETTINGS.embeddedStyle != beforeMenu.embeddedStyle ||
          SETTINGS.publisherFonts != beforeMenu.publisherFonts ||
          SETTINGS.epubRenderMode != beforeMenu.epubRenderMode ||
          drawerLayout->spec.fontId != SETTINGS.getReaderFontId())
        ensureReaderSdFontLoaded(renderer, epub.get());
      RenderLock lock(*this);
      prepareCurrentSectionForRelayout(false, drawerLayout ? &drawerLayout->anchor : nullptr);
      ReaderSettingsSnapshot afterMenu;
      captureReaderSettings(afterMenu);
      constexpr uint32_t spacingFields = readerSettingBit(2) | readerSettingBit(3) | CHARACTER_SPACING_OVERRIDE;
      const uint32_t changes = changedReaderSettingsMask(afterMenu, beforeMenu);
      const int fontId = SETTINGS.getReaderFontId();
      retainRelayoutFontMetrics = pendingRelayoutReposition && hasIndexingPsram && changes != 0 &&
                                  (changes & ~spacingFields) == 0 &&
                                  afterMenu.epubRenderMode == beforeMenu.epubRenderMode &&
                                  activeSectionFontId == fontId && renderer.isSdCardFont(fontId);
      section.reset();  // Force re-layout with changed reader settings
    }
    resumeReadingPaceTimer("reader_menu_return");
    if (!result.isCancelled) {
      if (menu->action == static_cast<int>(EpubReaderMenuAction::GO_TO_PERCENT) && menu->drawerValue >= 0) {
        // The touch drawer's Percent pane reports centipercent (see EpubReaderDrawerActivity::percent).
        jumpToPercent(static_cast<float>(menu->drawerValue) / 100.0f);
        return;
      }
      if (menu->action == static_cast<int>(EpubReaderMenuAction::GO_TO_STABLE_PAGE) && menu->drawerPage > 0) {
        jumpToStablePage(menu->drawerPage);
        return;
      }
      if (menu->action == static_cast<int>(EpubReaderMenuAction::AUTO_PAGE_TURN) && menu->drawerValue >= 0) {
        setAutoPageTurnIntervalSeconds(static_cast<uint16_t>(menu->drawerValue));
        return;
      }
      const auto action = static_cast<EpubReaderMenuAction>(menu->action);
      const bool returnToReaderMenu = menu->reopenDrawer;
      if (action == EpubReaderMenuAction::SYNC || action == EpubReaderMenuAction::NEARBY_POSITION_SYNC ||
          action == EpubReaderMenuAction::SEND_NEARBY_BOOK) {
        PendingOverlayResume resume;
        resume.origin = PendingOverlayOrigin::Reader;
        resume.overlay = PendingOverlayType::ReaderDrawer;
        resume.tab = static_cast<uint8_t>(menu->drawerState.tab);
        resume.pane = static_cast<uint8_t>(menu->drawerState.pane);
        resume.selectedIndex = menu->drawerState.selectedIndex;
        resume.scrollPosition = menu->drawerState.pane == ReaderDrawerPane::Root
                                    ? menu->drawerState.rootTopIndex[static_cast<size_t>(menu->drawerState.tab)]
                                    : menu->drawerState.paneTopIndex;
        resume.bookPath = epub->getPath();
        onReaderMenuConfirm(action, returnToReaderMenu, &resume);
      } else {
        onReaderMenuConfirm(action, returnToReaderMenu);
      }
      if (menu->reopenDrawer &&
          (action == EpubReaderMenuAction::BOOKMARK_TOGGLE || action == EpubReaderMenuAction::TOGGLE_COMPLETED ||
           action == EpubReaderMenuAction::RESET_READING_PACE ||
           action == EpubReaderMenuAction::TOGGLE_BOOK_STATS_TRACKING)) {
        openReaderMenu();
      }
    }
  });
}

void EpubReaderActivity::showBuildPopup() {
  if (!buildPopupPending || !renderer.hasFrameBuffer()) return;
  // drawPopup() already refreshes the panel with a FAST waveform.
  const bool delayedFirstOpen = openingFeedback.defersFirstOpenWork();
  if (openingFeedback.showIndexing(renderer) || !delayedFirstOpen) pagesUntilFullRefresh = 1;
  buildPopupPending = false;
}

void EpubReaderActivity::invalidatePageBufferAfterBuild(const uint32_t loansBefore) {
  if (renderer.frameBufferLoanCount() == loansBefore) return;
  pageBufferStale.store(true, std::memory_order_relaxed);
  // This runs under RenderLock. Recompose in RAM before releasing it: global
  // badges, sleep overlays and dictionary selection can reuse the frame before
  // a deferred render is dispatched. The panel already holds this same page.
  if (restoreCurrentPageBufferAfterSilentIndex()) {
    pageBufferStale.store(false, std::memory_order_relaxed);
  } else {
    // A storage failure must not expose the returned white frame to overlays.
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    GUI.drawPopup(renderer, tr(STR_PAGE_LOAD_ERROR));
    requestUpdate();
  }
}

void EpubReaderActivity::restoreStalePageBufferForInputLock() {
  if (!pageBufferStale.load(std::memory_order_relaxed)) return;
  // Outside RenderLock: consume the pending recovery render before main.cpp
  // snapshots and refreshes the badge. A failed recovery already has an error
  // frame from invalidatePageBufferAfterBuild(), rather than blank storage.
  (void)requestUpdateAndWait();
  {
    RenderLock lock(*this);
    // A render can return after scheduling another SD/page-load retry. It may
    // have cleared the buffer without composing anything the badge can reuse.
    if (pageBufferStale.load(std::memory_order_relaxed)) {
      renderer.clearScreen(ReaderUtils::readerBackgroundColor());
      GUI.drawPopup(renderer, tr(STR_PAGE_LOAD_ERROR));
    }
  }
  pauseReadingPaceTimer("quick_lock");
}

bool EpubReaderActivity::renderQuickActionsPopup() {
  return !pageBufferStale.load(std::memory_order_relaxed) && quickActionsPopup.processRender(renderer, mappedInput);
}

bool EpubReaderActivity::backgroundBuildCanUsePageBuffer() const {
  // Drawers are child activities and suspend this loop. In-reader popups and
  // toast region restores paint in place and must retain their composed base.
  return !pageBufferStale.load(std::memory_order_relaxed) && !quickActionsPopup.isActive() && !pendingRenderModeToast &&
         !pendingSafeModeToast && !pendingFontDamagedToast;
}

bool EpubReaderActivity::backgroundSectionBuildHasHeap() {
  auto heap = MemoryBudget::snapshot();
  if (backgroundBuildMemoryGuard.shouldReclaim(heap)) {
    // Both callers hold RenderLock, between layout ticks. Drop only rebuildable
    // pixel/decompression caches and inactive SD fonts, never the active font's
    // advance tables, section/parser state, page buffer, or durable SD caches.
    const auto before = heap;
#if CROSSINK_EPUB_PRERENDER
    preparedPageData.reset();
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
    textHistory.clear();
#endif
#endif
    ImageBlock::releaseSessionPixelCache();
    if (auto* fontCache = renderer.getFontCacheManager()) {
      fontCache->releaseInactiveSdFontCaches(activeSectionFontId != 0 ? activeSectionFontId
                                                                      : SETTINGS.getReaderFontId());
    }
    heap = MemoryBudget::snapshot();
    LOG_DBG("ERS", "Background pressure reclaim: free=%u->%u maxAlloc=%u->%u", before.freeHeap, heap.freeHeap,
            before.maxAllocHeap, heap.maxAllocHeap);
  }
  if (BackgroundBuildMemoryGuard::hasHeap(heap)) {
    backgroundBuildPausedForLowMemory = false;
    return true;
  }

  if (!backgroundBuildPausedForLowMemory) {
    LOG_DBG("ERS", "Pausing background section build: low heap (free=%u, maxAlloc=%u, need %u/%u)", heap.freeHeap,
            heap.maxAllocHeap, MemoryBudget::EPUB_TEXT_LAYOUT_MIN_FREE, MemoryBudget::EPUB_TEXT_LAYOUT_MIN_MAX_ALLOC);
  }
  backgroundBuildPausedForLowMemory = true;
  return false;
}

void EpubReaderActivity::requestIdleChapterWork(const IdleChapterWork work) {
  idleChapterWork.store(work, std::memory_order_relaxed);
  // Keep status-strip painting and interactive preview turns on the display task.
  const bool exactReflow = work == IdleChapterWork::Relayout && relayoutWindow &&
                           !relayoutWindow->preview->isBuilding() && relayoutWindow->pendingPage < 0;
  const bool background =
      work == IdleChapterWork::PrepareNextChapter || work == IdleChapterWork::ContinueIndexing || exactReflow;
  activityManager.requestIdleRender(hasIndexingPsram && background);
}

void EpubReaderActivity::advanceBackgroundSectionBuild() {
  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock() || !section || !backgroundBuildCanUsePageBuffer()) return;
  if (chapterCountRefreshPending) {
    // The index has reached the end. Leave a gap for queued input or a page
    // render before the optional e-ink status update.
    if (!pendingManualPageTurns.hasPending() && !mappedInput.hasPendingActivity() &&
        activityManager.canUpdateBackdropInPlace() && millis() - lastIdleIndexMs >= IDLE_CHAPTER_SLICE_GAP_MS) {
      requestIdleChapterWork(IdleChapterWork::RefreshCount);
    }
    return;
  }
  if (mappedInput.hasPendingActivity()) return;

  const bool currentChapterComplete = !section->isBuilding() && !section->isPartial();
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
  // EPDiy presents grayscale synchronously. Use the reader's idle render task
  // after presentation so the main loop can keep sampling buttons and touch.
  if (idlePrerender && idlePrerenderFontsReady && currentChapterComplete && !nextChapterBuild &&
      !automaticPageTurnActive && !prerenderTurnDirection && !pendingManualPageTurns.hasPending() &&
      !readerInputWakePending() && millis() - lastIdleIndexMs >= 100 && lastPresentedSpine == currentSpineIndex &&
      lastPresentedPage == section->currentPage && millis() - lastRenderCompleteMs >= 100 &&
      activityManager.canUpdateBackdropInPlace()) {
    // A key release after a press-triggered turn may not request a redraw.
    backgroundBuildYieldForInput.store(false, std::memory_order_relaxed);
    requestIdleChapterWork(IdleChapterWork::PrerenderText);
    return;
  }
#endif
  const bool nearPartialEnd = section->currentPage + PARTIAL_REBUILD_START_MARGIN >= section->pageCount;
  const bool needsPages = section->isBuilding() ? sectionBuildNeedsFastTick() : section->isPartial() && nearPartialEnd;
  const bool yieldForInput = backgroundBuildYieldForInput.load(std::memory_order_relaxed);
  const bool backgroundIndexing =
      hasIndexingPsram && SETTINGS.indexingMethod == CrossPointSettings::INDEXING_INCREMENTAL;
  // If a relayout still needs more pages to restore the reading position,
  // advance it even with a turn waiting for that position.
  const bool turnQueued = pendingManualPageTurns.hasPending();
  const bool restoringPosition = turnQueued && section->isBuilding() && pendingRelayoutReposition;
  if (turnQueued && !restoringPosition) return;
  const bool idleSlice = !restoringPosition && (!needsPages || yieldForInput);
  if (idleSlice) {
    const unsigned long now = millis();
    // Use the idle render task only after the page and input have settled.
    if (homeCoverPending && currentChapterComplete && !activeFootnotePreview && !turnQueued && lastRenderCompleteMs &&
        now - lastRenderCompleteMs >= IDLE_CHAPTER_START_MS && !readerInputWakePending()) {
      homeCoverPending = false;
      const auto theme = static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme);
      // These layouts derive their own size or dither from the Home screen.
      if (theme != CrossPointSettings::MINIMAL && theme != CrossPointSettings::DASHBOARD &&
          theme != CrossPointSettings::LYRA_CAROUSEL && !UITheme::hasCoverGridHome() && epub->hasJpegCover()) {
        requestIdleChapterWork(IdleChapterWork::PrepareHomeCover);
        return;
      }
    }
    if (!backgroundIndexing || activeFootnotePreview || lastRenderCompleteMs == 0 ||
        now - lastRenderCompleteMs < IDLE_CHAPTER_START_MS || now - lastIdleIndexMs < IDLE_CHAPTER_SLICE_GAP_MS)
      return;
    // An ignored input edge may never request a render. After the quiet period it
    // is safe to resume paced work; urgent work still yields to a requested render.
  }
  if (!currentChapterComplete && !section->isBuilding() &&
      (buildViewportWidth == 0 || partialRebuildStartFailed || partialRebuildAbortedForLowMemory))
    return;
  if (!backgroundIndexing) {
    runBackgroundSectionBuildStep();
    return;
  }
  if (!activityManager.canUpdateBackdropInPlace()) return;

  if (!currentChapterComplete) {
    // Keep the parser and its final SD writes off the input loop.
    requestIdleChapterWork(idleSlice ? IdleChapterWork::ContinueIndexing : IdleChapterWork::BuildAhead);
    return;
  }
  if (!epub || section->pageCount == 0 || automaticPageTurnActive || completionPromptQueued ||
      readerInputWakePending() || lastPresentedSpine != currentSpineIndex ||
      lastPresentedPage != section->currentPage || (nextChapterBuildAttempted && !nextChapterBuild))
    return;
  requestIdleChapterWork(IdleChapterWork::PrepareNextChapter);
}

bool EpubReaderActivity::advanceNextChapterBuild() {
  // The foreground estimate already resolved the explicit group metadata. Keep
  // its bounds even when a completed sibling invalidates the cached totals.
  const bool grouped = chapterGroupEstimate.currentSpineIndex == currentSpineIndex;
  const int lastSpine = grouped ? chapterGroupEstimate.lastSpineIndex : currentSpineIndex;
  if (grouped && nextChapterSiblingSpine < 0) {
    nextChapterSiblingSpine = !chapterGroupEstimate.valid || chapterGroupEstimate.siblingEstimateUsed ||
                                      chapterGroupEstimate.unknownSiblingCount > 0
                                  ? chapterGroupEstimate.firstSpineIndex
                                  : lastSpine + 1;
    if (nextChapterSiblingSpine == currentSpineIndex) ++nextChapterSiblingSpine;
  }
  const bool completeSibling = grouped && nextChapterSiblingSpine <= lastSpine;
  const int nextSpine = completeSibling ? nextChapterSiblingSpine : lastSpine + 1;
  const auto finishCandidate = [&](const bool publishedComplete) {
    if (!completeSibling) {
      nextChapterBuildAttempted = true;
      return;
    }
    chapterSiblingCountChanged |= publishedComplete;
    ++nextChapterSiblingSpine;
    if (nextChapterSiblingSpine == currentSpineIndex) ++nextChapterSiblingSpine;
    if (nextChapterSiblingSpine > lastSpine && chapterSiblingCountChanged) {
      // Keep the old estimate readable until the whole group can be rescanned.
      chapterCountRefreshPending = true;
    }
  };
  if (nextSpine >= epub->getSpineItemsCount()) {
    nextChapterBuildAttempted = true;
    return false;
  }

  releaseGrayscaleStripScratch();
  const uint32_t loansBefore = renderer.frameBufferLoanCount();
  bool finished = false;
  if (!nextChapterBuild) {
    if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_FREE,
                               MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_MAX_ALLOC))
      return false;
    const auto profile = buildProfileForRenderMode(normalizeRenderMode(SETTINGS.epubRenderMode));
    auto next =
        makeUniqueNoThrow<Section>(epub, nextSpine, renderer, sectionCacheSuffixForRenderMode(profile.renderMode));
    if (!next) {
      LOG_ERR("ERS", "Failed to allocate incremental next-chapter builder: spine=%d", nextSpine);
      finishCandidate(false);
      return false;
    }
    const int fontId = completeSibling && activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
    const auto spec = readerRenderSpecForProfile(fontId, buildViewportWidth, buildViewportHeight, profile);
    bool layoutMismatch = false;
    if (next->loadSectionFile(spec, &layoutMismatch)) {
      if (!next->isPartial() || (!completeSibling && next->pageCount >= NEXT_CHAPTER_PREFETCH_PAGES)) {
        finishCandidate(false);
        return false;
      }
    } else if (!layoutMismatch && next->hasLayoutCache()) {
      // Preserve a cache when a read error leaves its compatibility uncertain.
      finishCandidate(false);
      return false;
    }
    SectionBuildOptions options{};
    options.deferAdvancePrewarm = true;
    options.streamFirstPage = completeSibling;  // Pace long XHTML extractions too.
    bool cancelled = false;
    options.shouldCancel = [](void*) { return readerInputWakePending(); };
    options.cancellationObserved = &cancelled;
    if (next->startBuild(spec, options)) {
      nextChapterBuild = std::move(next);
      nextChapterBuildReplacesLayout = layoutMismatch;
    } else if (!cancelled) {
      LOG_ERR("ERS", "Failed to start incremental next-chapter build: spine=%d", nextSpine);
      finishCandidate(false);
    }
  } else if (!BackgroundBuildMemoryGuard::hasHeap(MemoryBudget::snapshot())) {
    LOG_DBG("ERS", "Suspending incremental next-chapter build under memory pressure: spine=%d", nextSpine);
    nextChapterBuild.reset();
    finishCandidate(false);
  } else if (!nextChapterBuild->buildSomeMore(BACKGROUND_BUILD_PAGES_PER_TICK, /*singleParseStep=*/true)) {
    LOG_ERR("ERS", "Incremental next-chapter build failed: spine=%d", nextSpine);
    nextChapterBuild.reset();
    finishCandidate(false);
  } else if (nextChapterBuild->isBuildComplete() ||
             (!completeSibling && nextChapterBuild->pageCount >= NEXT_CHAPTER_PREFETCH_PAGES)) {
    finished = true;
    const bool complete = nextChapterBuild->isBuildComplete();
    nextChapterBuild->suspendBuild(nextChapterBuildReplacesLayout);
    LOG_DBG("ERS", "Idle %s ready: spine=%d pages=%u complete=%d", completeSibling ? "chapter sibling" : "next chapter",
            nextSpine, nextChapterBuild->pageCount, complete);
    nextChapterBuild.reset();
    finishCandidate(complete);
  }
  invalidatePageBufferAfterBuild(loansBefore);
  return finished || nextChapterBuild != nullptr;
}

void EpubReaderActivity::suspendNextChapterBuild() {
  if (!nextChapterBuild) return;
  nextChapterBuild.reset();  // Persist readable pages and close the parser's files before foreground work.
  nextChapterBuildAttempted = false;
}

// Called with RenderLock held. Yield to foreground rendering between steps.
bool EpubReaderActivity::runBackgroundSectionBuildStep() {
  releaseGrayscaleStripScratch();
  if (!backgroundSectionBuildHasHeap()) return false;
  const uint32_t loansBefore = renderer.frameBufferLoanCount();
  if (!section->isBuilding()) {
    const int fontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
    const auto profile = buildProfileForRenderMode(normalizeRenderMode(SETTINGS.epubRenderMode));
    SectionBuildOptions options{};
    options.deferAdvancePrewarm = hasIndexingPsram;
    partialRebuildStartFailed = !section->startBuild(
        readerRenderSpecForProfile(fontId, buildViewportWidth, buildViewportHeight, profile), options);
    invalidatePageBufferAfterBuild(loansBefore);
    if (partialRebuildStartFailed) {
      LOG_ERR("ERS", "Failed to start deferred partial extension build");
      sectionCacheRepair.markFailed(currentSpineIndex);
    }
    return !partialRebuildStartFailed;
  }

  const bool prewarmed = section->activeBuildHasCaughtReadablePages() &&
                         static_cast<int>(section->pageCount) > section->currentPage + 2 && section->prewarmSomeMore();
  // A page quota alone can still hold RenderLock across a huge hidden prefix or table.
  // Advance one parser buffer per loop so input and foreground rendering can run between steps.
  const bool built = prewarmed || section->buildSomeMore(BACKGROUND_BUILD_PAGES_PER_TICK, /*singleParseStep=*/true);
  invalidatePageBufferAfterBuild(loansBefore);
  if (!built) {
    LOG_ERR("ERS", "Background section build failed");
    if (section->lastBuildLayoutAbortedForLowMemory() && section->pageCount > 0) {
      partialRebuildAbortedForLowMemory = true;
    } else {
      sectionCacheRepair.markFailed(currentSpineIndex);
      section.reset();
      requestUpdate();
    }
  } else if (section->isBuildComplete()) {
    sectionCacheRepair.markCommitted(currentSpineIndex);
    LOG_DBG("ERS", "Background chapter complete: spine=%d pages=%u", currentSpineIndex, section->pageCount);
    if (applyDeferredReposition(false) || progressSaveRequiredAfterRelayout) {
      requestUpdate();
    } else if (section->currentPage >= 0 && section->currentPage < section->pageCount) {
      if (!queueProgressSave(currentSpineIndex, section->currentPage, section->pageCount)) {
        queueProgressSaveError();
      }
      // Without a grayscale window that preserves the page, its normal
      // redraw will show the final chapter count.
      chapterCountRefreshPending = !presentedPageUsesGrayscale || renderer.canUpdateGrayscaleWindow();
      lastIdleIndexMs = millis();
    }
  }
  return built;
}

void EpubReaderActivity::idlePrewarmNextPage() {
  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock() || nextChapterBuild) return;

#if CROSSINK_SCALABLE_FONTS
  const int ttfFontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
  if (auto* manager = renderer.getFontCacheManager(); manager && manager->isScalableFont(ttfFontId)) {
    idlePrewarmTtf(ttfFontId, *manager);
    return;
  }
#endif

  if (!section || section->isBuilding() || activeFootnotePreview || automaticPageTurnActive ||
      !renderer.hasFrameBuffer() || lastRenderCompleteMs == 0 ||
      (millis() - lastRenderCompleteMs) < IDLE_SD_FONT_PREWARM_DELAY_MS) {
    return;
  }

  const int renderFontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
  if (!renderer.isSdCardFont(renderFontId) ||
      (idlePrewarmSpine == currentSpineIndex && idlePrewarmPage == section->currentPage &&
       idlePrewarmFontId == renderFontId)) {
    return;
  }

  const int nextPage = section->currentPage + 1;
  if (nextPage >= section->pageCount) {
    return;
  }

  const auto heap = MemoryBudget::snapshot();
  if (!MemoryBudget::hasHeap(heap, IDLE_SD_FONT_PREWARM_MIN_FREE, IDLE_SD_FONT_PREWARM_MIN_MAX_ALLOC)) {
    return;
  }

  // The scan loads one serialized page and may grow persistent SD-font mini buffers. Keep it
  // behind both free-heap and contiguous-block gates, and run it once per visible page/font.
  idlePrewarmSpine = currentSpineIndex;
  idlePrewarmPage = section->currentPage;
  idlePrewarmFontId = renderFontId;

  auto page = section->loadPage(nextPage);
  if (!page) {
    LOG_DBG("ERS", "Idle SD font prewarm skipped: failed to load spine=%d page=%d", currentSpineIndex, nextPage);
    return;
  }

  auto* fcm = renderer.getFontCacheManager();
  if (!fcm) {
    LOG_DBG("ERS", "Idle SD font prewarm skipped: no font cache manager");
    return;
  }

  const unsigned long startedAt = millis();
  auto scope = fcm->createPrewarmScope();
  page->renderText(renderer, renderFontId, 0, 0);
  scope.endScanAndPrewarm();
  LOG_DBG("ERS", "Idle SD font prewarm: spine=%d page=%d in %lums", currentSpineIndex, nextPage, millis() - startedAt);
}

#if CROSSINK_SCALABLE_FONTS
void EpubReaderActivity::idlePrewarmTtf(const int fontId, FontCacheManager& manager) {
  // Called with RenderLock held after foreground input handling. No font/page
  // pointers in the job are borrowed across ticks; every render starts a new job.
  if (!idleTtfReady.load(std::memory_order_relaxed) || !section || section.get() != idleTtfSection ||
      !idleTtfLookahead.matches(currentSpineIndex, section->currentPage) || fontId != idleTtfFont ||
      section->isBuilding() || activeFootnotePreview || automaticPageTurnActive || !renderer.hasFrameBuffer() ||
      pageBufferStale.load(std::memory_order_relaxed))
    return;
  const int targetPage = idleTtfLookahead.targetPage(section->pageCount);
  if (targetPage < 0) return;

  struct Slice {
    EpubReaderActivity* reader;
    unsigned long started;
  } slice{this, millis()};
  const auto inputPending = [](void* context) {
    const auto* reader = static_cast<Slice*>(context)->reader;
    return readerInputWakePending() || reader->mappedInput.hasPendingActivity() ||
           !reader->idleTtfReady.load(std::memory_order_relaxed);
  };
  const auto shouldYield = [](void* context) {
    const auto& slice = *static_cast<Slice*>(context);
    return millis() - slice.started >= 8 || readerInputWakePending() ||
           slice.reader->mappedInput.hasPendingActivity() ||
           !slice.reader->idleTtfReady.load(std::memory_order_relaxed);
  };
  if (shouldYield(&slice)) return;
  const auto heap = MemoryBudget::snapshot();
  if (!MemoryBudget::hasHeap(heap, IDLE_SD_FONT_PREWARM_MIN_FREE, IDLE_SD_FONT_PREWARM_MIN_MAX_ALLOC)) return;

  if (idleTtfJob.count == 0) {
    // Reuse the existing bounded page loader once per lookahead page, release
    // its allocation before cold rasterization, and never retain its section.
    auto page = section->loadPage(targetPage);
    if (!page) {
      LOG_DBG("ERS", "Idle TTF lookahead stopped: page load failed");
      idleTtfReady.store(false, std::memory_order_relaxed);
      return;
    }
    // Even a slow cold page load must make progress. Scan once, then the time
    // budget prevents any raster work in this tick; input remains unconsumed.
    HalScalableFont::IdlePrewarmScope admission;
    auto scope = manager.createPrewarmScope(FontCacheManager::PreparationPolicy::IdleScalable);
    if (!page->renderText(renderer, fontId, 0, 0, true, inputPending, &slice)) return;
    scope.endScanForIdle(idleTtfJob);
  }
  const auto result = manager.prewarmIdleSlice(idleTtfJob, shouldYield, &slice, 16, inputPending);
  if (result == FontCacheManager::IdleResult::Failed) {
    LOG_DBG("ERS", "Idle TTF lookahead stopped: glyph preparation failed");
    idleTtfReady.store(false, std::memory_order_relaxed);
    idleTtfJob.reset();
  } else if (result == FontCacheManager::IdleResult::Complete) {
    LOG_DBG("ERS", "Idle TTF lookahead ready: spine=%d page=%d", idleTtfLookahead.spine(), targetPage);
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
    // Wait for the bounded, interruptible glyph job before drawing pixels.
    if (idlePrerender && targetPage == idlePrerender->page) idlePrerenderFontsReady = true;
#endif
    idleTtfLookahead.advance();
    idleTtfJob.reset();
  }
}
#endif

// One dismissal rule for every transient reader confirmation: it clears when its
// dwell time elapses or the reader presses a navigation button.
bool EpubReaderActivity::transientFeedbackDismissed(const unsigned long showTimeMs) const {
  if ((millis() - showTimeMs) >= TRANSIENT_FEEDBACK_MS) {
    return true;
  }
  return mappedInput.wasReleased(MappedInputManager::Button::Left) ||
         mappedInput.wasReleased(MappedInputManager::Button::Right) ||
         mappedInput.wasReleased(MappedInputManager::Button::Up) ||
         mappedInput.wasReleased(MappedInputManager::Button::Down);
}

bool EpubReaderActivity::checkHyphenationPack() {
  char code[3];
  {
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (!lock.ownsLock() || hyphenationPackChecked || !epub || pageShownAtMs == 0) return false;
    hyphenationPackChecked = true;
    if (!SETTINGS.hyphenationEnabled || !Hyphenator::primaryLanguageTag(epub->getLanguage(), code)) return false;
    const auto* language = findLanguageEntry(code);
    if (!language || language->hyphenator || HyphenationPackStore::isInstalled(code)) return false;
  }
  auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_HYPHENATION_PACKS),
                                                              tr(STR_HYPHENATION_MISSING), false, true);
  if (!confirmation) {
    LOG_ERR("HYPH", "OOM: missing pack prompt");
    return false;
  }
  {
    RenderLock lock(*this);
    pauseReadingPaceTimer("hyphenation_prompt");
  }
  startActivityForResult(std::move(confirmation), [this, wanted = std::string(code)](const ActivityResult& result) {
    if (result.isCancelled) {
      RenderLock lock(*this);
      resumeReadingPaceTimer("hyphenation_prompt_cancel");
      requestUpdate();
      return;
    }
    if (!saveProgressBeforeRestart()) {
      resumeReadingPaceTimer("restart_save_failed");
      requestUpdate();
      return;
    }
    if (auto manager = makeUniqueNoThrow<HyphenationManagerActivity>(renderer, mappedInput, wanted.c_str())) {
      startActivityForResult(std::move(manager), [this](const ActivityResult&) {
        RenderLock lock(*this);
        resumeReadingPaceTimer("hyphenation_manager_return");
        requestUpdate();
      });
    } else {
      LOG_ERR("HYPH", "OOM: hyphenation manager");
      RenderLock lock(*this);
      resumeReadingPaceTimer("hyphenation_manager_oom");
      requestUpdate();
    }
  });
  return true;
}

bool EpubReaderActivity::offerKeptPosition() {
  static constexpr float SAME_PROGRESS_EPSILON = 0.001f;  // as Sync Book: 0.1 percentage points
  float local = 0.0f;
  {
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (!lock.ownsLock() || !epub || !section || activeFootnotePreview || pageShownAtMs == 0) return false;
    local = getCurrentBookProgressPercent() / 100.0f;
  }
  keptOfferShown = true;
  const float remote = keptOffer->entry.percentage;
  if (remote - local <= SAME_PROGRESS_EPSILON) {
    // This reader is already there or further along: nothing to offer. When
    // ahead, queue its position so the next sync sends it.
    KeptPosition::resolve(epub->getPath(), *keptOffer, local - remote > SAME_PROGRESS_EPSILON);
    keptOffer.reset();
    return false;
  }

  char body[128];
  const char* device = keptOffer->entry.device[0] ? keptOffer->entry.device : tr(STR_SYNC_REMOTE_TITLE);
  snprintf(body, sizeof(body), tr(STR_KEPT_POSITION_FORMAT), static_cast<int>(remote * 100.0f + 0.5f), device);
  auto confirmation =
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_PROGRESS_FOUND), body, false, true);
  if (!confirmation) {
    // Kept for the next open or sync.
    LOG_ERR("ERS", "OOM: kept position prompt");
    keptOffer.reset();
    return false;
  }
  confirmation->setOptionLabels(StrId::STR_STAY_HERE, StrId::STR_CONTINUE);
  {
    RenderLock lock(*this);
    pauseReadingPaceTimer("kept_position_prompt");
  }
  startActivityForResult(std::move(confirmation), [this](const ActivityResult& result) {
    const auto offer = std::move(keptOffer);
    if (!offer || !epub) return;
    if (!result.isCancelled) {
      applyKeptPosition(*offer);
      return;
    }
    // Declined (Stay here, Back, or a tap outside): this reader's position wins.
    KeptPosition::resolve(epub->getPath(), *offer, true);
    RenderLock lock(*this);
    resumeReadingPaceTimer("kept_position_declined");
    requestUpdate();
  });
  return true;
}

void EpubReaderActivity::applyKeptPosition(const KeptPosition::Offer& offer) {
  clearPendingManualPageTurns(/*requestRecoveryRedraw=*/false);
  RenderLock lock(*this);
  resumeReadingPaceTimer("kept_position_applied");
  // Mapping reads section caches: free a still-building section's file first.
  if (section && section->isBuilding()) section->releaseBuildFile();
  const int localPages = section ? std::max(1, static_cast<int>(section->estimatedTotalPages())) : 1;
  const CrossPointPosition position =
      KOReaderSyncActivity::mapRemotePosition(epub, renderer, offer.entry.toProgress(offer.document),
                                              KOREADER_STORE.getMatchMethod(), currentSpineIndex, localPages);
  if (!position.valid || position.spineIndex < 0 || position.spineIndex >= epub->getSpineItemsCount()) {
    // Left kept: Sync Book reports why it can't be applied (re-optimize the EPUB).
    LOG_ERR("ERS", "Cannot map kept position for %s", epub->getPath().c_str());
    requestUpdate();
    return;
  }

  const int pageCount = std::max(position.totalPages, position.pageNumber + 1);
  const std::optional<uint32_t> visibleTextOffset =
      position.hasVisibleTextOffset ? std::optional<uint32_t>(position.visibleTextOffset) : std::nullopt;
  section.reset();
  if (EpubReaderUtils::saveProgress(*epub, position.spineIndex, position.pageNumber, pageCount, visibleTextOffset)) {
    if (progressSaveDebouncer.hasUnreadableProgress()) {
      // An exit before the first remote page is painted must not flush the
      // formerly observed fallback over this explicitly recovered position.
      progressSaveDebouncer = {};
      progressSaveDebouncer.markPersisted(
          (static_cast<uint32_t>(position.spineIndex) << 16) | static_cast<uint16_t>(position.pageNumber),
          static_cast<uint32_t>(pageCount));
    }
    RecentBookProgress::saveCachedEpubPercent(*epub, position.spineIndex, position.pageNumber, pageCount);
  } else {
    LOG_ERR("ERS", "Cannot save kept position; the reader saves it on the next page turn");
  }
  KeptPosition::resolve(epub->getPath(), offer, false);
  LOG_INF("ERS", "Applied kept position: spine=%d page=%d/%d", position.spineIndex, position.pageNumber, pageCount);

  // Reopen at the new position exactly as onEnter() resumes saved progress,
  // which is what Sync Book's apply-and-reopen does.
  clearFootnotePreviewState();
  pendingPercentJump = false;
  pendingPageJump.reset();
  pendingParagraphIndex = UINT16_MAX;
  pendingClippingIndex = UINT16_MAX;
  pendingAnchor.clear();
  currentSpineIndex = position.spineIndex;
  nextPageNumber = position.pageNumber;
  cachedSpineIndex = currentSpineIndex;
  cachedChapterPageNumber = position.pageNumber;
  cachedChapterTotalPageCount = pageCount;
  cachedVisibleTextOffset = visibleTextOffset;
  cachedPageParagraphIndex = UINT16_MAX;
  cachedPageParagraphOffset = 0;
  cachedPageParagraphSpan = 0;
  pendingSavedPositionResume = false;
  pendingRelayoutReposition = visibleTextOffset.has_value();
  armReadingPaceWarmup("kept_position");
  requestUpdate();
}

void EpubReaderActivity::flushPendingSyncMark() {
  if (!pendingSyncDue.exchange(false, std::memory_order_relaxed) || !epub) return;
  // Reading moves the position and, only with tracking on, the book's stats.
  pendingSync.mark(epub->getPath(),
                   SyncPending::PROGRESS_BIT | (statsTrackingActive ? SyncPending::STATS_BIT : uint8_t{0}));
}

void EpubReaderActivity::loop() {
  if (relayoutWindowActive.load(std::memory_order_acquire)) {
    loopRelayoutWindow();
    return;
  }
  if (relayoutWindowExit != RelayoutWindowExit::None) {
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (!lock.ownsLock()) return;
    if (relayoutWindowExitPendingPaint) return;
    const auto action = relayoutWindowExit;
    relayoutWindowExit = RelayoutWindowExit::None;
    lock.unlock();
    if (section && lastPresentedPage >= 0 &&
        (action == RelayoutWindowExit::NextPage || action == RelayoutWindowExit::PreviousPage))
      requestManualPageTurn(action == RelayoutWindowExit::NextPage, "reflow");
    return;
  }

  if ((openLookupPending || spineWarmupPending || recentBookUpdatePending) &&
      firstOpenPagePresented.load(std::memory_order_acquire) && !mappedInput.hasPendingActivity() &&
      !readerInputWakePending()) {
    RenderLock lock(*this, RenderLock::Mode::Try);
    // One job per quiet loop. Document matching can read the same EPUB as
    // the render task, so keep the render lock through the lookup.
    if (lock.ownsLock()) {
      if (openLookupPending) {
        openLookupPending = false;
        KeptPosition::Offer offer;
        if (KeptPosition::find(epub->getPath(), offer)) {
          keptOffer = makeUniqueNoThrow<KeptPosition::Offer>(std::move(offer));
          if (!keptOffer) LOG_ERR("ERS", "OOM: kept position offer");
        }
      } else if (recentBookUpdatePending) {
        flushFirstOpenRecents();
      } else if (pageShownAtMs && millis() - pageShownAtMs >= IDLE_CHAPTER_START_MS &&
                 !pendingManualPageTurns.hasPending()) {
        // An interrupted scan leaves the normal per-entry reads available.
        spineWarmupPending = false;
        epub->finishReaderOpen(readerInputWakePending);
      }
    }
  }
  if (mappedInput.hasPendingActivity() || RenderLock::peek()) statsSaveDelay.defer(millis());
  pluginEvents.pollWhenIdle(getCurrentBookPath());
  flushPendingSyncMark();
  if (keptOffer && !keptOfferShown && offerKeptPosition()) return;
  if (!hyphenationPackChecked && checkHyphenationPack()) return;
  syncStatsTrackingState();
  if (pendingTtfRenderRelayout && epub) {
    relayoutAfterTtfRenderChange();
    requestUpdate();
  }
  bool rawTouchInput = false;
#if CROSSINK_APP_CAP_TOUCH
  int touchDownX = 0;
  int touchDownY = 0;
  rawTouchInput = mappedInput.wasScreenTouchDown(touchDownX, touchDownY) || mappedInput.wasScreenTouchReleased();
  if (automaticPageTurnActive && mappedInput.hasTouch() &&
      (rawTouchInput || mappedInput.isScreenTouchHeld(touchDownX, touchDownY))) {
    autoPageTurnDwell.noteTouch(millis());
  }
#endif
  const bool rawReaderInput = mappedInput.wasAnyPressed() || mappedInput.wasAnyReleased() || rawTouchInput;
  if (rawReaderInput) {
    // This only cancels Full Section's optional next-chapter work. The input
    // itself remains available to the normal reader routing below.
    cancelSilentPrefetchForInput();
  }

  if (quickActionsPopup.isActive()) readerButtonShortcuts.cancelDoublePresses();
  if (quickActionsPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (!epub) {
    // Should never happen
    finish();
    return;
  }

#if CROSSINK_APP_CAP_TOUCH
  if (handlePinchFontResize()) {
    // A live two-finger gesture is reader input, so background indexing yields
    // just as it does for a page turn or normal tap.
    backgroundBuildYieldForInput.store(true, std::memory_order_relaxed);
    return;
  }
#endif

  const auto touch = ReaderUtils::detectTouchPageTurn(renderer, mappedInput,
                                                      epub && ReaderUtils::isRtlBookLanguage(epub->getLanguage()));
#if CROSSINK_APP_CAP_TOUCH
  if (automaticPageTurnActive && (touch.prev || touch.next || touch.tapped)) {
    autoPageTurnDwell.noteTouch(millis());
  }
  // The preview header can overlap the reader's top status-bar tap area.
  if (touch.tapped && handleFootnoteBackTap(touch.x, touch.y)) return;
  // The Contents preview is a navigation surface, not the open book's
  // reader/frontlight drawers. A swipe scrolls by one rendered page.
  if (contentsLinkPreview.load()) {
    const auto swipe = mappedInput.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
      requestManualPageTurn(swipe == MappedInputManager::SwipeDir::Up, "contents_scroll");
      return;
    }
  }

  if (SETTINGS.tapToHideStatusBar && touch.tapped &&
      (ReaderUtils::isBottomStatusBarTap(renderer, touch.y, bottomStatusBarTapHeight.load(std::memory_order_relaxed)) ||
       ReaderUtils::isTopStatusBarTap(renderer, touch.y, topStatusBarTapHeight.load(std::memory_order_relaxed)))) {
    statusBarVisible = !statusBarVisible;
    requestUpdate();
    return;
  }
#endif
  // A popup selection suppresses the Confirm release that follows its press.
  // Read it once: wasReleased() consumes that suppression, and a second read
  // in this loop would otherwise turn the same release into a reader-menu open.
  const bool confirmReleased = mappedInput.wasReleased(MappedInputManager::Button::Confirm);
  // Returning from status settings suppresses its Back release. Background
  // indexing and normal navigation can both inspect it in this loop, so keep
  // the first result instead of consuming the suppression twice.
  std::optional<bool> backRelease;
  const auto wasBackReleased = [&] {
    if (!backRelease) backRelease = mappedInput.wasReleased(MappedInputManager::Button::Back);
    return *backRelease;
  };
  const bool userInputPending = rawReaderInput || touch.tapped || touch.prev || touch.next;
  if (userInputPending) {
    lastIdleIndexMs = millis();
    idleChapterWork.store(IdleChapterWork::None, std::memory_order_relaxed);
    // Do not tear down the parser: suspending here would write a partial cache and
    // make the next build replay from page 0. Yield until the requested render starts.
    backgroundBuildYieldForInput.store(true, std::memory_order_relaxed);
  }

  // Preview owns navigation even while the render task is resolving a hit.
  // In particular, Back must never fall through to the build-cancel/Home path.
  if (searchPreview) {
    const bool up = mappedInput.wasReleased(MappedInputManager::Button::Up);
    const bool down = mappedInput.wasReleased(MappedInputManager::Button::Down);
    const bool left = mappedInput.wasReleased(MappedInputManager::Button::Left);
    const bool right = mappedInput.wasReleased(MappedInputManager::Button::Right);
    const bool held = mappedInput.getHeldTime() >= SETTINGS.getReaderButtonLongPressDuration();
    if (wasBackReleased() || (up && !held)) {
      openSearchResultsList();
    } else if (confirmReleased || (down && !held)) {
      RenderLock lock(*this);
      if (!pendingSearchHighlightResolve && section) {
        endSearchPreview();
        if (!saveProgress(currentSpineIndex, section->currentPage, section->estimatedTotalPages()))
          queueProgressSaveError();
        requestUpdate();
      }
    } else if (left || right || up || down || touch.prev || touch.next) {
      stepSearchResult(right || down || touch.next);
    }
    return;
  }

  if (goHomeAfterBuildCancel.load(std::memory_order_relaxed) && !RenderLock::peek()) {
    goHomeAfterBuildCancel.store(false, std::memory_order_relaxed);
    sectionBuildCancelRequested.store(false, std::memory_order_relaxed);
    onGoHome();
    return;
  }

  if (deferredFootnoteBackDepth > 0) {
    // A new explicit long Back shortcut keeps its ordinary priority.
    if (mappedInput.isPressed(MappedInputManager::Button::Back) &&
        mappedInput.getHeldTime() >= SETTINGS.getReaderBackLongPressDuration()) {
      deferredFootnoteBackDepth = 0;
    } else {
      if (restoreSavedPosition(deferredFootnoteBackDepth)) deferredFootnoteBackDepth = 0;
      return;
    }
  }

  if (RenderLock::peek() && !touch.prev && !touch.next && wasBackReleased() &&
      mappedInput.getHeldTime() < SETTINGS.getReaderBackLongPressDuration()) {
    const int depth = footnoteDepth.load(std::memory_order_relaxed);
    if (depth > 0 && !longPressBackHandled) {
      // The lock can be held by a redraw (e.g. after closing the drawer), not
      // just indexing. A note return should never turn into an exit to Home.
      deferredFootnoteBackDepth = depth;
      automaticPageTurnActive = false;
      return;
    }
    sectionBuildCancelRequested.store(true, std::memory_order_relaxed);
    goHomeAfterBuildCancel.store(true, std::memory_order_relaxed);
    automaticPageTurnActive = false;
    LOG_DBG("ERS", "Back requested while EPUB indexing is busy; cancelling build");
    return;
  }

  if (!userInputPending) advanceBackgroundSectionBuild();

  if (completionPromptQueued) {
    completionPromptQueued = false;
    completionPromptShown = true;
    pauseReadingPaceTimer("completion_prompt");
    startActivityForResult(
        std::make_unique<ConfirmationActivity>(renderer, mappedInput, std::string(tr(STR_MARK_FINISHED)) + "?",
                                               tr(STR_MARK_FINISHED_PROMPT_BODY)),
        [this](const ActivityResult& result) {
          resumeReadingPaceTimer("completion_prompt_return");
          if (!result.isCancelled) {
            setBookCompleted(true);
            showCompletedFeedback(true);
          }
          requestUpdate();
        });
    return;
  }

  if (pendingBookmarkFeedback && transientFeedbackDismissed(bookmarkFeedbackShowTime)) {
    pendingBookmarkFeedback = false;
    requestUpdate();
    return;
  }

  if (pendingCompletedFeedback && transientFeedbackDismissed(completedFeedbackShowTime)) {
    pendingCompletedFeedback = false;
    requestUpdate();
    return;
  }
  if (pendingTiltPageTurnFeedback && transientFeedbackDismissed(tiltPageTurnFeedbackShowTime)) {
    pendingTiltPageTurnFeedback = false;
    homeButtonInReaderFeedback = false;
    requestUpdate();
    return;
  }
  if ((pendingRenderModeToast || pendingSafeModeToast || pendingFontDamagedToast) &&
      (millis() - renderModeToastShowTime) >= RENDER_MODE_TOAST_MS) {
    bool toastRegionRestored = false;
    if (renderModeToastRegionSaved) {
      if (RenderLock::peek()) {
        return;
      }
      RenderLock lock(*this);
      toastRegionRestored = restoreRenderModeToastRegion();
    }
    pendingRenderModeToast = false;
    pendingSafeModeToast = false;
    pendingFontDamagedToast = false;
    if (!toastRegionRestored) {
      requestUpdate();
    }
    return;
  }

  // End-of-Book screen reached (currentSpineIndex == spine count) means the book is
  // finished. Two independent finished-book features key off this same condition.
  const bool atEndOfBook = currentSpineIndex > 0 && currentSpineIndex >= epub->getSpineItemsCount();
  if (atEndOfBook) {
    clearPendingManualPageTurns();
  }

  // Paged back into the book: release the end screen app and its theme tokens.
  if (!atEndOfBook && endOfBookOptions) {
    RenderLock lock(*this);
    endOfBookOptions.reset();
    endOfBookMenuActive.store(false, std::memory_order_relaxed);
  }

  // The render task is asynchronous. Prepare suggestions before an input can
  // leave the reader and move this EPUB into /Read/, while still allocating
  // this UI state only when the end screen is reached.
  if (atEndOfBook) {
    RenderLock lock(*this);
    if (!endOfBookOptions) {
      endOfBookOptions = makeUniqueNoThrow<EndOfBookOptions>(renderer);
      if (!endOfBookOptions) {
        LOG_ERR("ERS", "OOM: EndOfBookOptions (%u bytes)", static_cast<unsigned>(sizeof(EndOfBookOptions)));
      }
    }
    if (endOfBookOptions) {
      endOfBookOptions->loadOnce(epub->getPath());
      endOfBookMenuActive.store(endOfBookOptions->menuActive(), std::memory_order_relaxed);
      mappedInput.setMenuMode(endOfBookOptions->menuActive());
    }
  }

  // Drop this book from the Recent Books list; if the reader then pages back into the book,
  // re-add it. So removal only sticks if the reader leaves while still on the End-of-Book
  // screen. Acts only on the transition (guarded by recentsEntryRemoved), no per-frame writes.
  if (SETTINGS.removeReadBooksFromRecents) {
    if (atEndOfBook && !recentsEntryRemoved) {
      recentsEntryRemoved = removeRecentBookEntry();
    } else if (!atEndOfBook && recentsEntryRemoved) {
      updateRecentBookEntry();
      recentsEntryRemoved = false;
    }
  }

  // Arm the move here so any exit path relocates the book into /Read/.
  // setBookCompleted() also arms this when the user marks a book finished before
  // the End-of-Book screen.
  if (atEndOfBook) {
    pendingReadFolderMove = SETTINGS.moveFinishedToReadFolder && !isInReadFolder(epub->getPath());
  } else if (!stats.isCompleted) {
    pendingReadFolderMove = false;
  }

  // The suggestion menu owns Confirm/Back/navigation before automatic page
  // turning and reader shortcuts. This keeps a hold from placing a bookmark
  // or opening dictionary selection behind the menu.
  const bool endOfBookMenuOpen = atEndOfBook && endOfBookOptions && endOfBookOptions->menuActive();
  if (endOfBookMenuOpen) {
    longPressMenuHandled = false;
    lastPageTurnTime = millis();
    std::string openPath;
    switch (endOfBookOptions->handleMenuInput(mappedInput, confirmReleased, &openPath)) {
      case EndOfBookOptions::Action::OpenBook:
        activityManager.goToReader(openPath);
        return;
      case EndOfBookOptions::Action::GoHome:
        onGoHome();
        return;
      case EndOfBookOptions::Action::LastPage:
        currentSpineIndex = std::max(epub->getSpineItemsCount() - 1, 0);
        nextPageNumber = 0;
        pendingPageJump = std::numeric_limits<uint16_t>::max();
        requestUpdate();
        return;
      case EndOfBookOptions::Action::Redraw:
        requestUpdate();
        return;
      case EndOfBookOptions::Action::None:
        break;
    }
    // Do not execute a reader shortcut during the hold that will become
    // Confirm on release. The global dispatcher handles global actions.
    if (mappedInput.isPhysicalPressed(MappedInputManager::Button::Power) ||
        mappedInput.wasReleased(MappedInputManager::Button::Power)) {
      return;
    }
  }

#if CROSSINK_APP_CAP_TOUCH
  if (!atEndOfBook && replayDeferredFootnoteTap()) return;
#endif

  if (automaticPageTurnActive && !endOfBookMenuOpen) {
    if (confirmReleased || (!touch.prev && !touch.next && wasBackReleased()) ||
        ReaderUtils::isTouchMenuGesture(mappedInput)) {
      automaticPageTurnActive = false;
      // updates chapter title space to indicate page turn disabled
      requestUpdate();
      return;
    }
  }

#if CROSSINK_APP_CAP_TOUCH
  if (!atEndOfBook && touch.tapped) {
    if (handleTouchFootnoteLink(touch.x, touch.y)) return;
    // Tapping a gap between Contents links is not a page turn.
    if (contentsLinkPreview.load()) return;
  }
#endif

  // Long-press Confirm: execute the configured reader action without opening the menu.
  // The end-of-book menu receives the same input first and keeps this shortcut inert.
  if (!endOfBookMenuOpen && longPressMenuHandled) {
    if (confirmReleased || !mappedInput.isPressed(MappedInputManager::Button::Confirm)) {
      longPressMenuHandled = false;
    }
    return;
  }

  const auto longPressMenuAction =
      static_cast<CrossPointSettings::LONG_PRESS_MENU_ACTION>(SETTINGS.effectiveLongPressMenuAction());
  if (!endOfBookMenuOpen && confirmReleased) {
    if (longPressMenuAction != CrossPointSettings::LONG_MENU_OFF &&
        mappedInput.getHeldTime() >= SETTINGS.getReaderButtonLongPressDuration()) {
      if (longPressMenuAction == CrossPointSettings::LONG_MENU_LIBRARY ||
          ReaderUtils::isNavigationLongPressAction(longPressMenuAction))
        mappedInput.suppressNextConfirmRelease();
      executeReaderQuickAction(longPressMenuAction);
      return;
    }
  }

  if (!endOfBookMenuOpen && longPressMenuAction != CrossPointSettings::LONG_MENU_OFF &&
      mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
      mappedInput.getHeldTime() >= SETTINGS.getReaderButtonLongPressDuration()) {
    longPressMenuHandled = true;
    if (longPressMenuAction == CrossPointSettings::LONG_MENU_LIBRARY ||
        ReaderUtils::isNavigationLongPressAction(longPressMenuAction))
      mappedInput.suppressNextConfirmRelease();
    executeReaderQuickAction(longPressMenuAction);
    return;
  }

  if (!endOfBookMenuOpen && longPressMenuAction == CrossPointSettings::LONG_MENU_OFF &&
      (confirmReleased || mappedInput.isPressed(MappedInputManager::Button::Confirm)) &&
      mappedInput.getHeldTime() >= SETTINGS.getReaderButtonLongPressDuration()) {
    if (openImageZoom(true)) return;
  }

  // Enter reader menu activity.
  if (!endOfBookMenuOpen && (confirmReleased || ReaderUtils::isTouchMenuGesture(mappedInput))) {
    if (confirmReleased ? mappedInput.isCapacitiveFrontEdge(MappedInputManager::Button::Confirm, true)
                        : ReaderUtils::isTouchMenuGesture(mappedInput)) {
      haptic_feedback::touch(!confirmReleased && mappedInput.wasReaderMenuHold());
    }
    openReaderMenu();
  }

  if (!endOfBookMenuOpen && handleReaderLongPress()) {
    return;
  }

  if (longPressBackHandled) {
    if (wasBackReleased() || !mappedInput.isPressed(MappedInputManager::Button::Back)) {
      longPressBackHandled = false;
    }
    return;
  }

  if (!longPressBackHandled && mappedInput.isPressed(MappedInputManager::Button::Back) &&
      mappedInput.getHeldTime() >= SETTINGS.getReaderBackLongPressDuration()) {
    longPressBackHandled = true;
    const auto action = static_cast<CrossPointSettings::LONG_PRESS_MENU_ACTION>(SETTINGS.longPressBackAction);
    if (action == CrossPointSettings::LONG_MENU_CREATE_CLIPPING) {
      startClipSelection(nullptr, /*ignoreInitialBackRelease=*/true);
    } else {
      mappedInput.suppressNextBackRelease();
      executeReaderQuickAction(action, true, QuickLockTrigger::LongBack);
    }
    return;
  }

  // Short press BACK goes directly to home (or restores position if viewing footnote)
  if (!touch.prev && !touch.next && wasBackReleased() &&
      mappedInput.getHeldTime() < SETTINGS.getReaderBackLongPressDuration()) {
    const int depth = footnoteDepth.load(std::memory_order_relaxed);
    if (depth > 0) {
      if (!restoreSavedPosition(depth)) deferredFootnoteBackDepth = depth;
      return;
    }
    onGoHome();
    return;
  }

  const auto side = readerButtonShortcuts.update(mappedInput, mappedInput.buttonSampleTime());
  if (ReaderButtonShortcuts::shouldConsume(side, mappedInput)) {
    if (side.triggered)
      handleReaderButtonShortcut(side);
    else
      drainPendingManualPageTurn();
    return;
  }

  if (consumeLongPowerButtonRelease()) {
    return;
  }
  if (executeShortPowerButtonAction()) {
    return;
  }
  if (executeLongPowerButtonAction()) {
    // Reader long-press actions execute while Power is still held. Consume its
    // later release so the app-wide shortcut dispatcher cannot run it again.
    mappedInput.suppressNextPowerRelease();
    return;
  }

  auto [prevTriggered, nextTriggered, fromSideBtn, fromTilt] = ReaderUtils::detectPageTurn(mappedInput);
  prevTriggered = prevTriggered || touch.prev;
  nextTriggered = nextTriggered || touch.next;
  const bool powerReleased = mappedInput.wasReleased(MappedInputManager::Button::Power);
  const bool shortPowerTurn = SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::PAGE_TURN && powerReleased &&
                              mappedInput.getPowerHeldTime() < SETTINGS.getPowerButtonLongPressDuration();
  const bool shortPowerPrevious = SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE &&
                                  powerReleased &&
                                  mappedInput.getPowerHeldTime() < SETTINGS.getPowerButtonLongPressDuration();
  const bool releasedLongPowerTurn = SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::PAGE_TURN &&
                                     powerReleased &&
                                     mappedInput.getPowerHeldTime() >= SETTINGS.getPowerButtonLongPressDuration();
  const bool releasedLongPowerPrevious = SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE &&
                                         powerReleased &&
                                         mappedInput.getPowerHeldTime() >= SETTINGS.getPowerButtonLongPressDuration();
  bool heldLongPowerTurn = false;
  if (SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::PAGE_TURN && consumeLongPowerButtonHold()) {
    nextTriggered = true;
    fromSideBtn = false;
    fromTilt = false;
    heldLongPowerTurn = true;
  }
  if (SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE && consumeLongPowerButtonHold()) {
    prevTriggered = true;
    fromSideBtn = false;
    fromTilt = false;
    heldLongPowerTurn = true;
  }
  prevTriggered = prevTriggered || shortPowerPrevious || releasedLongPowerPrevious;
  if (!prevTriggered && !nextTriggered) {
    if (drainPendingManualPageTurn()) {
      return;
    }
    // Decide only after manual input and queued turns have had a chance to run.
    // A Metalio report can arrive after the main loop's last input sample.
    if (automaticPageTurnActive && !endOfBookMenuOpen && !userInputPending && !pendingManualPageTurns.hasPending()) {
      RenderLock lock(*this, RenderLock::Mode::Try);
      if (lock.ownsLock()) {
        if (!section) {
          requestUpdate();
          return;
        }
        const auto now = millis();
        if (autoPageTurnDwell.isDue(now, pageTurnDuration, lastPageTurnTime, lastRenderCompleteMs) &&
            !mappedInput.hasPendingActivity() && !readerInputWakePending()
#if CROSSINK_APP_CAP_TOUCH && !defined(SIMULATOR)
            && !(deviceUsesMetalioFrontButtons() && mappedInput.hasTouch() && gpio.touchContactPending())
#endif
        ) {
          pageTurn(lock, true, "auto");
          return;
        }
      }
    }
    checkpointReadingStatsWhenIdle();
    idlePrewarmNextPage();
    return;
  }

  if (fromTilt) backgroundBuildYieldForInput.store(true, std::memory_order_relaxed);
  if (nextTriggered) {
    // Tilt page turns do not produce a raw button or touch edge, but should
    // still win over optional next-chapter indexing.
    cancelSilentPrefetchForInput();
  }

  if (handleEndOfBookPageTurn(nextTriggered)) return;

  const bool fromTouch = prevTriggered ? touch.prev : touch.next;
  const bool fromBezel = mappedInput.isCapacitiveFrontEdge(
      prevTriggered ? MappedInputManager::Button::Left : MappedInputManager::Button::Right, true);
  const char* pageTurnSource = fromTouch     ? "touch"
                               : fromBezel   ? "front_touch"
                               : fromTilt    ? "tilt"
                               : fromSideBtn ? "side"
                                             : "front";
  if (shortPowerTurn || shortPowerPrevious || releasedLongPowerTurn || releasedLongPowerPrevious || heldLongPowerTurn) {
    pageTurnSource = "power";
  }
  requestManualPageTurn(!prevTriggered, pageTurnSource);
}

bool EpubReaderActivity::handleTwoFingerSwipeAction(const CrossPointSettings::TWO_FINGER_SWIPE_ACTION action) {
  if (!epub) return false;

  switch (action) {
    case CrossPointSettings::TWO_FINGER_SWIPE_ZOOM_IMAGE:
      openImageZoom();
      return true;
    case CrossPointSettings::TWO_FINGER_SWIPE_SELECT_CHAPTER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SELECT_CHAPTER);
      return true;
    case CrossPointSettings::TWO_FINGER_SWIPE_SEARCH_BOOK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SEARCH_BOOK);
      return true;
    case CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_FONT_SIZE:
      stepReaderFont(true, true);
      return true;
    case CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_FONT_SIZE:
      stepReaderFont(false, true);
      return true;
    case CrossPointSettings::TWO_FINGER_SWIPE_NEXT_CHAPTER:
    case CrossPointSettings::TWO_FINGER_SWIPE_PREVIOUS_CHAPTER: {
      const int direction = action == CrossPointSettings::TWO_FINGER_SWIPE_NEXT_CHAPTER ? 1 : -1;
      int firstSpineIndex = currentSpineIndex;
      int lastSpineIndex = currentSpineIndex;
      epub->resolveChapterGroupRange(currentSpineIndex, firstSpineIndex, lastSpineIndex);
      int targetSpine = direction > 0 ? lastSpineIndex + 1 : firstSpineIndex - 1;
      if (direction < 0 && targetSpine >= 0) {
        int previousChapterFirstSpineIndex = targetSpine;
        int previousChapterLastSpineIndex = targetSpine;
        epub->resolveChapterGroupRange(targetSpine, previousChapterFirstSpineIndex, previousChapterLastSpineIndex);
        targetSpine = previousChapterFirstSpineIndex;
      }
      if (activeFootnotePreview || targetSpine < 0 || targetSpine >= epub->getSpineItemsCount()) return true;
      clearPendingManualPageTurns();
      {
        RenderLock lock(*this);
        nextPageNumber = 0;
        currentSpineIndex = targetSpine;
        section.reset();
      }
      armReadingPaceWarmup("two_finger_chapter");
      requestUpdate();
      return true;
    }
    default:
      return false;
  }
}

// Translate an absolute percent into a spine index plus a normalized position
// within that spine so we can jump after the section is loaded.
void EpubReaderActivity::jumpToPercent(float percent) {
  pageLoadRetryCount = 0;
  if (!epub) {
    return;
  }

  clearPendingManualPageTurns();

  // BookMetadataCache uses a shared seek-based FsFile for spine metadata lookups.
  // Hold the render/file mutex for the full jump calculation so menu-driven jumps
  // cannot race render/status-bar reads of the same cache file.
  RenderLock lock(*this);

  const size_t bookSize = epub->getBookSize();
  if (bookSize == 0) {
    return;
  }

  // Normalize input to 0-100 to avoid invalid jumps.
  percent = clampPercent(percent);

  int locationSpineIndex = 0;
  float locationSpineProgress = 0.0f;
  if (epub->resolveLocationPercentToSpineProgress(percent, locationSpineIndex, locationSpineProgress)) {
    clearFootnotePreviewState();
    currentSpineIndex = locationSpineIndex;
    pendingSpineProgress = locationSpineProgress;
    nextPageNumber = 0;
    pendingPercentJump = true;
    section.reset();
    armReadingPaceWarmup("percent_jump");
    return;
  }

  // Convert percent into a byte-like absolute position across the spine sizes.
  // Not a hot path (one user action), so a double intermediate is simplest and has
  // far more precision than a byte offset into a book needs.
  size_t targetSize = static_cast<size_t>(static_cast<double>(bookSize) * static_cast<double>(percent) / 100.0);
  if (percent >= 100.0f) {
    // Ensure the final percent lands inside the last spine item.
    targetSize = bookSize - 1;
  }

  const int spineCount = epub->getSpineItemsCount();
  if (spineCount == 0) {
    return;
  }

  const int targetSpineIndex =
      findSpineForSize(spineCount, targetSize, [this](int index) { return epub->getCumulativeSpineItemSize(index); });
  const size_t prevCumulative = targetSpineIndex > 0 ? epub->getCumulativeSpineItemSize(targetSpineIndex - 1) : 0;

  const size_t cumulative = epub->getCumulativeSpineItemSize(targetSpineIndex);
  const size_t spineSize = (cumulative > prevCumulative) ? (cumulative - prevCumulative) : 0;
  // Store a normalized position within the spine so it can be applied once loaded.
  pendingSpineProgress =
      (spineSize == 0) ? 0.0f : static_cast<float>(targetSize - prevCumulative) / static_cast<float>(spineSize);
  if (pendingSpineProgress < 0.0f) {
    pendingSpineProgress = 0.0f;
  } else if (pendingSpineProgress > 1.0f) {
    pendingSpineProgress = 1.0f;
  }

  // Reset state so render() reloads and repositions on the target spine.
  clearFootnotePreviewState();
  currentSpineIndex = targetSpineIndex;
  nextPageNumber = 0;
  pendingPercentJump = true;
  section.reset();
  armReadingPaceWarmup("percent_jump");
}

void EpubReaderActivity::jumpToStablePage(const uint32_t page) {
  pageLoadRetryCount = 0;
  if (!epub) return;

  clearPendingManualPageTurns();
  RenderLock lock(*this);

  int targetSpineIndex = 0;
  float targetSpineProgress = 0.0f;
  uint32_t targetSpineUnitOffset = 0;
  uint32_t targetSpineUnitCount = 0;
  bool targetUsesCharacters = false;
  if (!epub->resolveReferencePageTarget(page, targetSpineIndex, targetSpineProgress, targetSpineUnitOffset,
                                        targetSpineUnitCount, targetUsesCharacters)) {
    LOG_ERR("ERS", "Could not resolve stable page %lu", static_cast<unsigned long>(page));
    return;
  }

  clearFootnotePreviewState();
  currentSpineIndex = targetSpineIndex;
  pendingSpineProgress = targetSpineProgress;
  pendingReferenceUnitOffset = targetSpineUnitOffset;
  pendingReferenceUnitCount = targetSpineUnitCount;
  pendingReferenceUnitsAreCharacters = targetUsesCharacters;
  pendingResolvedReferencePage.reset();
  nextPageNumber = 0;
  pendingPercentJump = true;
  section.reset();
  armReadingPaceWarmup("stable_page_jump");
}

void EpubReaderActivity::handleClippingJump(const ClippingJumpResult& clipping) {
  clearPendingManualPageTurns();
  RenderLock lock(*this);
  clearFootnotePreviewState();
  currentSpineIndex = clipping.spineIndex;
  pendingPageJump = clipping.page;
  pendingParagraphIndex = clipping.paragraphIndex;
  pendingClippingIndex = clipping.clippingIndex;
  section.reset();
  armReadingPaceWarmup("clipping_jump");
  pauseReadingPaceTimer("clipping_jump");
}

#if CROSSINK_APP_CAP_TOUCH
bool EpubReaderActivity::handlePinchFontResize() {
  if (!SETTINGS.pinchFontResizeEnabled || !mappedInput.supportsMultiTouch()) {
    resetPinchFontGesture();
    return false;
  }

  int x1 = 0;
  int y1 = 0;
  int x2 = 0;
  int y2 = 0;
  MappedInputManager::TwoFingerTouchStatus status;
  if (mappedInput.getTwoFingerTouch(x1, y1, x2, y2, &status)) {
    pinchFontGesture.update(x1, y1, x2, y2, status.firstId, status.secondId);
    return true;
  }

  const auto action = pinchFontGesture.endPair(status.reportedCount);
  if (action == ReaderPinchGesture::Action::None) return status.reportedCount >= 2;

  if (action == ReaderPinchGesture::Action::Increase) {
    mappedInput.suppressCurrentTouchContact();
    stepReaderFont(true, true);
  } else if (action == ReaderPinchGesture::Action::Decrease) {
    mappedInput.suppressCurrentTouchContact();
    stepReaderFont(false, true);
  }
  return true;
}

void EpubReaderActivity::resetPinchFontGesture() { pinchFontGesture.reset(); }
#endif

bool EpubReaderActivity::openImageZoom(bool automatic, int x, int y) {
  const bool pointed = x >= 0 && y >= 0;
  RenderLock lock(*this, pointed ? RenderLock::Mode::Try : RenderLock::Mode::Blocking);
  if (!lock.ownsLock()) return true;  // Retry the held touch after refresh.
  const ImageBlock* selected = nullptr;
#if CROSSINK_APP_CAP_TOUCH
  for (const auto& target : imageTargets) {
    if (pointed && (x < target.x || x >= target.x + target.image.getWidth() || y < target.y ||
                    y >= target.y + target.image.getHeight()))
      continue;
    if (!selected || target.image.getWidth() * target.image.getHeight() > selected->getWidth() * selected->getHeight())
      selected = &target.image;
    if (pointed) break;
  }
#else
  selected = largestImage.get();
#endif
  if (!selected || activeFootnotePreview ||
      (!relayoutWindowActive.load() &&
       (!section || lastPresentedSpine != currentSpineIndex || lastPresentedPage != section->currentPage))) {
    if (automatic) return false;
    drawToast(renderer, tr(STR_NO_IMAGE_ON_PAGE));
    lock.unlock();
    delay(900);
    requestUpdate();
    return true;
  }
  if (pointed) mappedInput.suppressCurrentTouchContact();
  std::unique_ptr<Activity> viewer;
#if CROSSINK_APP_CAP_TOUCH
  if (mappedInput.hasTouchHardware())
    viewer = makeUniqueNoThrow<ImageZoomActivity>(renderer, mappedInput, *selected);
  else
#endif
    viewer = makeUniqueNoThrow<ButtonImageZoomActivity>(renderer, mappedInput, *selected);
  if (!viewer) {
    LOG_ERR("ERS", "Could not allocate image viewer");
    GUI.drawPopup(renderer, tr(STR_MEMORY_ERROR));
    requestUpdate();
    return true;
  }
  lock.unlock();
  // A held shortcut must not also operate the viewer on release.
  using Button = MappedInputManager::Button;
  for (auto button : {Button::Back, Button::Confirm, Button::Left, Button::Right})
    if (mappedInput.isPressed(button)) mappedInput.suppressNextFrontRelease(button);
  for (auto button : {Button::Up, Button::Down})
    if (mappedInput.isPressed(button)) mappedInput.suppressNextSideRelease(button);
  if (mappedInput.isPressed(Button::Power)) suppressPowerShortcutRelease();
  pauseReadingPaceTimer("image_zoom");
  startActivityForResult(std::move(viewer), [this](const ActivityResult&) {
    resumeReadingPaceTimer("image_zoom_return");
    lastPageTurnTime = millis();
    pagesUntilFullRefresh = 1;
    requestUpdate();
  });
  return true;
}

bool EpubReaderActivity::handleTwoFingerRotation(const bool clockwise) {
  applyOrientation(ReaderUtils::rotatedOrientation(SETTINGS.orientation, clockwise));
  requestUpdate();
  return true;
}

bool EpubReaderActivity::handleReaderLongPress() {
  if (!mappedInput.hasTouch() || RenderLock::peek() || activeFootnotePreview || !epub) {
    return false;
  }

  int touchX = 0;
  int touchY = 0;
  unsigned long heldMs = 0;
  if (!mappedInput.isScreenTouchTapCandidate(touchX, touchY, heldMs)) {
    touchDictionaryLookupHandled = false;
    return false;
  }
  if (touchDictionaryLookupHandled || heldMs < READER_LONG_PRESS_MS) {
    return false;
  }

#if CROSSINK_APP_CAP_TOUCH
  if (openImageZoom(true, touchX, touchY)) return true;
#endif
  touchDictionaryLookupHandled = true;
  openWordSelect(/*framebufferContainsPage=*/true, touchX, touchY, /*autoLookupInitialWord=*/true);
  return true;
}

std::unique_ptr<Page> EpubReaderActivity::reloadDictionaryLookupPage(const int pageOffset) {
  if (!section || pageOffset < 0 || section->currentPage + pageOffset >= section->pageCount) return nullptr;
  // A Page is variable-sized and can reach tens of KB, so it must remain a
  // fallible heap object. It exists only while rebuilding the parent selection
  // or a rare full-screen modal background, then is released immediately.
  const int savedPage = section->currentPage;
  section->currentPage = savedPage + pageOffset;
  auto page = section->loadPageFromSectionFile();
  section->currentPage = savedPage;
  return page;
}

std::unique_ptr<Page> EpubReaderActivity::reloadDictionaryLookupPageCallback(void* context, const int pageOffset) {
  return static_cast<EpubReaderActivity*>(context)->reloadDictionaryLookupPage(pageOffset);
}

void EpubReaderActivity::openWordSelect(bool framebufferContainsPage, int initialTouchX, int initialTouchY,
                                        bool autoLookupInitialWord) {
  std::unique_ptr<Page> pageForLookup;
  ReaderViewportLayout layout{};
  std::string bookCachePath;
  std::string nextPageFirstWord;
  bool hasNextPageForLookup = false;

  {
    RenderLock lock(*this);
    framebufferContainsPage = framebufferContainsPage && !pageBufferStale.load(std::memory_order_relaxed);
    if (!section || !epub) {
      requestUpdate();
      return;
    }

    pageForLookup = section->loadPageFromSectionFile();
    if (!pageForLookup) {
      requestUpdate();
      return;
    }

    layout = computeReaderViewportLayout(renderer, automaticPageTurnActive);
    bookCachePath = epub->getCachePath();

    if (section->currentPage < section->pageCount - 1) {
      const int savedPage = section->currentPage;
      section->currentPage = savedPage + 1;
      auto nextPage = section->loadPageFromSectionFile();
      section->currentPage = savedPage;
      if (nextPage) {
        hasNextPageForLookup = true;
        const auto it = std::find_if(nextPage->elements.begin(), nextPage->elements.end(),
                                     [](const auto& element) { return element->getTag() == TAG_PageLine; });
        if (it != nextPage->elements.end()) {
          const auto* firstLine = static_cast<const PageLine*>(it->get());
          if (firstLine->getBlock() && !firstLine->getBlock()->isEmpty()) {
            nextPageFirstWord = firstLine->getBlock()->wordText(0);
          }
        }
      }
    }
  }

  pauseReadingPaceTimer("dictionary_lookup");
  const BookReaderSettingsData bookSettings = loadBookReaderSettingsFile(bookCachePath);
  // The activity outlives this call, so it must be heap-owned; make the fixed-size
  // object allocation fallible instead of aborting the firmware when memory is tight.
  auto wordSelect = makeUniqueNoThrow<DictionaryWordSelectActivity>(
      renderer, mappedInput, std::move(pageForLookup), layout.marginLeft, layout.marginTop, std::move(bookCachePath),
      std::move(nextPageFirstWord), hasNextPageForLookup, framebufferContainsPage, layout.marginBottom, initialTouchX,
      initialTouchY, autoLookupInitialWord, bookSettings.dictionarySdFontFamilyName,
      bookSettings.dictionaryFontPointSize, this, &EpubReaderActivity::reloadDictionaryLookupPageCallback,
      bookSettings.wordHoldAction == CrossPointSettings::WORD_HOLD_USE_GLOBAL ? SETTINGS.wordHoldAction
                                                                              : bookSettings.wordHoldAction);
  if (!wordSelect) {
    LOG_ERR("DICT", "OOM allocating DictionaryWordSelectActivity (%u bytes)",
            static_cast<unsigned>(sizeof(DictionaryWordSelectActivity)));
    resumeReadingPaceTimer("dictionary_lookup_alloc_failed");
    drawToast(renderer, tr(STR_MEMORY_ERROR));
    delay(1000);
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(wordSelect), [this](const ActivityResult& result) {
    if (const auto* request = std::get_if<DictionaryClippingRequest>(&result.data)) {
      resumeReadingPaceTimer("dictionary_lookup_to_clip");
      startClipSelection(request);
      return;
    }
    resumeReadingPaceTimer("dictionary_lookup_return");
    MemoryBudget::logHeapShape("dict.child_destroyed");
    // Dictionary lookup warms multiple SD-font styles and large definition glyph
    // sets. The child activity has been destroyed before this callback runs, so
    // release those renderer-owned caches before the reader rebuilds its page cache.
    releaseReaderSdFontCachesForLowMemory(renderer, "DICT", "dictionary lookup exit");
    MemoryBudget::logHeapShape("dict.after_font_release");
    pendingHeapShapeReaderRedrawStages.fetch_or(HEAP_SHAPE_REDRAW_DICT, std::memory_order_relaxed);
    requestUpdate();
  });
}

void EpubReaderActivity::onReaderMenuConfirm(EpubReaderMenuAction action, const bool returnToReaderMenu,
                                             const PendingOverlayResume* replacementResume) {
  switch (action) {
    case EpubReaderMenuAction::STATUS_BAR_SETTINGS: {
      auto statusBar = makeUniqueNoThrow<StatusBarSettingsActivity>(renderer, mappedInput, true,
                                                                    epub && epub->getReferencePageCount() > 0);
      if (!statusBar) {
        LOG_ERR("ERS", "Could not allocate status bar settings");
        requestUpdate();
        break;
      }
      beginGlobalSettingsEdit();
      startActivityForResult(std::move(statusBar), [this, returnToReaderMenu](const ActivityResult&) {
        saveGlobalSettingsPreservingBookOverrides();
        endGlobalSettingsEdit();
        if (returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
      });
      break;
    }
    case EpubReaderMenuAction::SEND_NEARBY_BOOK: {
      if (!epub) break;
      const int page = section ? section->currentPage : nextPageNumber;
      const int pageCount = section ? section->estimatedTotalPages() : cachedChapterTotalPageCount;
      if (!saveProgress(currentSpineIndex, page, pageCount)) {
        LOG_ERR("NBOOK", "Could not save EPUB progress before transfer");
        drawToast(renderer, tr(STR_SAVE_PROGRESS_FAILED));
        delay(1200);
        requestUpdate();
        break;
      }
      if (activityManager.goToNearbyBookSend(epub->getPath(), true) && replacementResume) {
        APP_STATE.setPendingOverlayResume(*replacementResume);
      }
      return;
    }
    case EpubReaderMenuAction::SELECT_CHAPTER: {
      int tocIndex = epub->getTocIndexForSpineIndex(currentSpineIndex);
      {
        RenderLock lock(*this);
        if (section)
          tocIndex = section->getTocIndexForPage(section->currentPage);
        else if (pendingRelayoutReposition && cachedSpineIndex == currentSpineIndex && cachedTocIndex >= 0)
          tocIndex = cachedTocIndex;
      }
      const std::string path = epub->getPath();
      auto chapterSelection =
          makeUniqueNoThrow<EpubReaderChapterSelectionActivity>(renderer, mappedInput, epub, path, tocIndex);
      if (!chapterSelection) {
        LOG_ERR("ERE", "OOM: chapter selection activity");
        requestUpdate();
        break;
      }
      pauseReadingPaceTimer("chapter_selection");
      startActivityForResult(std::move(chapterSelection), [this, returnToReaderMenu](const ActivityResult& result) {
        if (!result.isCancelled) {
          const auto& chapterResult = std::get<ChapterResult>(result.data);
          RenderLock lock(*this);

          clearFootnotePreviewState();
          currentSpineIndex = chapterResult.spineIndex;

          // If anchor is not empty, it will be used later to calculate the page number.
          pendingAnchor = chapterResult.anchor;

          // Otherwise page 0 will be used.
          nextPageNumber = 0;

          section.reset();
          armReadingPaceWarmup("chapter_jump");
          pauseReadingPaceTimer("chapter_jump");
        } else if (returnToReaderMenu) {
          openReaderMenu();
        } else {
          requestUpdate();
        }
      });
      break;
    }
    case EpubReaderMenuAction::FOOTNOTES: {
      openFootnoteSelect(returnToReaderMenu);
      break;
    }
    case EpubReaderMenuAction::GO_TO_PERCENT: {
      float bookProgress = 0.0f;
      {
        // Serialize EPUB metadata/file access with the render task.
        RenderLock lock(*this);
        bookProgress = getCurrentBookProgressPercent();
      }
      pauseReadingPaceTimer("percent_selection");
      startActivityForResult(std::make_unique<EpubReaderPercentSelectionActivity>(renderer, mappedInput, bookProgress),
                             [this, returnToReaderMenu](const ActivityResult& result) {
                               if (!result.isCancelled) {
                                 jumpToPercent(std::get<PercentResult>(result.data).percent);
                               } else if (returnToReaderMenu) {
                                 openReaderMenu();
                               } else {
                                 requestUpdate();
                               }
                             });
      break;
    }
    case EpubReaderMenuAction::GO_TO_STABLE_PAGE: {
      uint32_t page = 0;
      uint32_t count = 0;
      {
        RenderLock lock(*this);
        count = epub ? epub->getReferencePageCount() : 0;
        if (count > 0 && section) {
          const int total = section->estimatedTotalPages();
          const float progress = total > 0 ? static_cast<float>(section->currentPage) / total : 0.0f;
          epub->resolveReferencePage(currentSpineIndex, progress, page, count);
        }
      }
      auto selector = makeUniqueNoThrow<EpubReaderPercentSelectionActivity>(renderer, mappedInput, page, count);
      if (!selector) {
        LOG_ERR("ERS", "Could not allocate stable page selector");
        requestUpdate();
        break;
      }
      pauseReadingPaceTimer("stable_page_selection");
      startActivityForResult(std::move(selector), [this, returnToReaderMenu](const ActivityResult& result) {
        if (!result.isCancelled) {
          jumpToStablePage(std::get<PageResult>(result.data).page);
        } else if (returnToReaderMenu) {
          openReaderMenu();
        } else {
          requestUpdate();
        }
      });
      break;
    }
    case EpubReaderMenuAction::SEARCH_BOOK: {
      pauseReadingPaceTimer("book_search_query");
      auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_SEARCH), "",
                                                               BookTextScanner::MAX_QUERY_BYTES);
      if (!keyboard) {
        LOG_ERR("ERS", "OOM: search keyboard");
        resumeReadingPaceTimer("book_search_query_oom");
        requestUpdate();
        break;
      }
      startActivityForResult(std::move(keyboard), [this, returnToReaderMenu](const ActivityResult& result) {
        const std::string queryText = result.isCancelled ? std::string() : std::get<KeyboardResult>(result.data).text;
        if (queryText.empty()) {
          resumeReadingPaceTimer("book_search_query_cancel");
          if (returnToReaderMenu) {
            openReaderMenu();
          } else {
            requestUpdate();
          }
          return;
        }
        // This menu item always starts a fresh search; drop any list kept from an
        // earlier one so the new query can't be answered with stale results.
        {
          RenderLock lock(*this);
          if (section) section->releaseBuildFile();
          nextChapterBuild.reset();
          bookSearchSelection.releaseList();
          searchPreview = false;
        }
        auto search =
            makeUniqueNoThrow<BookSearchActivity>(renderer, mappedInput, epub, queryText, &bookSearchSelection);
        if (!search) {
          LOG_ERR("ERS", "OOM: book search activity");
          resumeReadingPaceTimer("book_search_oom");
          requestUpdate();
          return;
        }
        pauseReadingPaceTimer("book_search");
        startActivityForResult(std::move(search),
                               [this, returnToReaderMenu, queryText](const ActivityResult& searchResult) {
                                 if (!searchResult.isCancelled) {
                                   const auto& bm = std::get<BookmarkResult>(searchResult.data);
                                   searchHighlightQuery = queryText;
                                   captureSearchOrigin();
                                   jumpToSearchHit(bm);
                                   return;
                                 }
                                 resumeReadingPaceTimer("book_search_cancel");
                                 if (returnToReaderMenu) {
                                   openReaderMenu();
                                   return;
                                 }
                                 requestUpdate();
                               });
      });
      break;
    }
    case EpubReaderMenuAction::ZOOM_IMAGE:
      openImageZoom();
      break;
    case EpubReaderMenuAction::DISPLAY_QR: {
      if (section && section->currentPage >= 0 && section->currentPage < section->pageCount) {
        auto p = section->loadPage(section->currentPage);
        if (p) {
          std::string fullText;
          for (const auto& el : p->elements) {
            if (el->getTag() == TAG_PageLine) {
              const auto& line = static_cast<const PageLine&>(*el);
              if (line.getBlock()) {
                const auto& block = *line.getBlock();
                for (uint16_t i = 0; i < block.wordCount(); ++i) {
                  if (!fullText.empty()) fullText += " ";
                  fullText += block.wordText(i);
                }
              }
            }
          }
          if (!fullText.empty()) {
            pauseReadingPaceTimer("qr_display");
            startActivityForResult(std::make_unique<QrDisplayActivity>(renderer, mappedInput, fullText),
                                   [this, returnToReaderMenu](const ActivityResult&) {
                                     if (returnToReaderMenu)
                                       openReaderMenu();
                                     else
                                       requestUpdate();
                                   });
            break;
          }
        }
      }
      // If no text or page loading failed, just close menu
      requestUpdate();
      break;
    }
    case EpubReaderMenuAction::SAVE_CLIPPING: {
      startClipSelection();
      break;
    }
    case EpubReaderMenuAction::LOOKUP: {
      openWordSelect(/*framebufferContainsPage=*/false);
      break;
    }
    case EpubReaderMenuAction::LOOKUP_HISTORY: {
      pauseReadingPaceTimer("lookup_history");
      const BookReaderSettingsData bookSettings = loadBookReaderSettingsFile(epub->getCachePath());
      startActivityForResult(std::make_unique<LookedUpWordsActivity>(renderer, mappedInput, epub->getCachePath(),
                                                                     bookSettings.dictionarySdFontFamilyName,
                                                                     bookSettings.dictionaryFontPointSize),
                             [this, returnToReaderMenu](const ActivityResult&) {
                               resumeReadingPaceTimer("lookup_history_return");
                               if (returnToReaderMenu)
                                 openReaderMenu();
                               else
                                 requestUpdate();
                             });
      break;
    }
    case EpubReaderMenuAction::SET_BOOK_DICTIONARY: {
      pauseReadingPaceTimer("dictionary_select");
      startActivityForResult(std::make_unique<DictionarySelectActivity>(renderer, mappedInput, epub->getCachePath()),
                             [this, returnToReaderMenu](const ActivityResult&) {
                               resumeReadingPaceTimer("dictionary_select_return");
                               if (returnToReaderMenu)
                                 openReaderMenu();
                               else
                                 requestUpdate();
                             });
      break;
    }
    case EpubReaderMenuAction::GO_HOME: {
      onGoHome();
      return;
    }
    case EpubReaderMenuAction::DELETE_STATS: {
      if (!statsTrackingActive) break;
      pauseReadingPaceTimer("delete_stats_confirm");
      startActivityForResult(std::make_unique<ConfirmationActivity>(renderer, mappedInput,
                                                                    confirmationHeading(StrId::STR_DELETE_BOOK_STATS),
                                                                    epub ? epub->getTitle() : std::string{}),
                             [this, returnToReaderMenu](const ActivityResult& result) {
                               bool statsDeleted = false;
                               if (!result.isCancelled) {
                                 {
                                   RenderLock lock(*this);
                                   if (epub) {
                                     statsDeleted = BookReadingStats::remove(epub->getCachePath());
                                     if (statsDeleted) {
                                       resetCurrentBookStatsAfterDelete();
                                     }
                                   }
                                 }
                                 if (statsDeleted) {
                                   drawToast(renderer, tr(STR_BOOK_STATS_DELETED));
                                   delay(1000);
                                 } else {
                                   LOG_ERR("ERS", "Failed to delete book stats");
                                 }
                               }
                               resumeReadingPaceTimer("delete_stats_return");
                               if (result.isCancelled && returnToReaderMenu)
                                 openReaderMenu();
                               else
                                 requestUpdate();
                             });
      break;
    }
    case EpubReaderMenuAction::DELETE_CACHE: {
      pauseReadingPaceTimer("delete_cache_confirm");
      startActivityForResult(
          std::make_unique<ConfirmationActivity>(renderer, mappedInput, confirmationHeading(StrId::STR_DELETE_CACHE),
                                                 epub ? epub->getTitle() : std::string{}, false, true),
          [this, returnToReaderMenu](const ActivityResult& result) {
            if (result.isCancelled) {
              resumeReadingPaceTimer("delete_cache_cancel");
              if (returnToReaderMenu)
                openReaderMenu();
              else
                requestUpdate();
              return;
            }

            bool cacheDeleted = false;
            {
              RenderLock lock(*this);
              if (epub && section) {
                uint16_t backupSpine = currentSpineIndex;
                uint16_t backupPage = section->currentPage;
                const int backupPageCount = section->estimatedTotalPages();
                if (!saveProgress(backupSpine, backupPage, backupPageCount)) {
                  LOG_ERR("ERS", "Failed to save progress before cache clear");
                }
                stats.save(epub->getCachePath());
                section.reset();
                cacheDeleted = clearBookCachePreservingUserState(epub->getPath());
                epub->setupCacheDir();
                if (cacheDeleted) {
                  drawToast(renderer, tr(STR_BOOK_CACHE_DELETED));
                }
              }
            }
            if (cacheDeleted) {
              delay(1000);
            } else {
              LOG_ERR("ERS", "Failed to delete book cache");
            }
            onGoHome();
          });
      break;
    }
    case EpubReaderMenuAction::RESET_READING_PACE: {
      resetReadingPaceData();
      drawToast(renderer, tr(STR_READING_PACE_RESET));
      delay(1000);
      requestUpdate();
      break;
    }
    case EpubReaderMenuAction::RESET_BOOK_READER_SETTINGS: {
      pauseReadingPaceTimer("reset_reader_settings_confirm");
      auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(
          renderer, mappedInput, confirmationHeading(StrId::STR_RESET_BOOK_READER_SETTINGS),
          epub ? epub->getTitle() : std::string{}, false, true);
      if (!confirmation) {
        LOG_ERR("ERS", "Could not allocate reader settings reset confirmation");
        resumeReadingPaceTimer("reset_reader_settings_alloc_failed");
        if (returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
        break;
      }
      startActivityForResult(std::move(confirmation), [this, returnToReaderMenu](const ActivityResult& result) {
        if (result.isCancelled) {
          resumeReadingPaceTimer("reset_reader_settings_cancelled");
          if (returnToReaderMenu)
            openReaderMenu();
          else
            requestUpdate();
          return;
        }

        bool settingsReset = false;
        if (epub) {
          {
            RenderLock lock(*this);
            settingsReset = resetBookReaderSettings(epub->getPath());
            if (settingsReset) {
              if (section) prepareCurrentSectionForRelayout();
              applyReaderSettings(globalReaderSettingsBeforeBook);
              initialBookReaderSettings = ActiveBookReaderSettingsData{};
              loadBookReaderSettings();
              if (automaticPageTurnActive) {
                lastPageTurnTime = millis();
                pageTurnDuration = static_cast<unsigned long>(getAutoPageTurnIntervalSeconds()) * 1000UL;
              }
              ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
              section.reset();
            }
          }

          if (settingsReset) {
            ensureReaderSdFontLoaded(renderer, epub.get());
            drawToast(renderer, tr(STR_BOOK_READER_SETTINGS_RESET));
            delay(1000);
          } else {
            LOG_ERR("ERS", "Failed to reset reader settings for current book");
          }
        } else {
          LOG_ERR("ERS", "Could not reset reader settings without an open book");
        }
        resumeReadingPaceTimer("reset_reader_settings_return");
        if (!settingsReset && returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
      });
      break;
    }
    case EpubReaderMenuAction::SET_BOOK_READER_SETTINGS_AS_DEFAULT: {
      pauseReadingPaceTimer("promote_reader_settings_confirm");
      auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(
          renderer, mappedInput, tr(STR_SET_BOOK_READER_SETTINGS_AS_DEFAULT), "", false, true);
      if (!confirmation) {
        LOG_ERR("ERS", "Could not allocate reader defaults confirmation");
        resumeReadingPaceTimer("promote_reader_settings_alloc_failed");
        if (returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
        break;
      }
      startActivityForResult(std::move(confirmation), [this, returnToReaderMenu](const ActivityResult& result) {
        if (result.isCancelled) {
          resumeReadingPaceTimer("promote_reader_settings_cancelled");
          if (returnToReaderMenu)
            openReaderMenu();
          else
            requestUpdate();
          return;
        }

        bool saved;
        {
          RenderLock lock(*this);
          saved = promoteBookReaderSettingsToGlobal();
        }
        if (!saved) LOG_ERR("ERS", "Could not finish saving default reader settings");
        drawToast(renderer,
                  saved ? tr(STR_SAVED_AS_DEFAULT_READER_SETTINGS) : tr(STR_SAVE_DEFAULT_READER_SETTINGS_FAILED));
        delay(1000);
        resumeReadingPaceTimer("promote_reader_settings_return");
        if (!saved && returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
      });
      break;
    }
    case EpubReaderMenuAction::SCREENSHOT: {
      {
        RenderLock lock(*this);
        pendingScreenshot = true;
      }
      requestUpdate();
      break;
    }
    case EpubReaderMenuAction::READING_STATS: {
      if (!statsTrackingActive) break;
      // Include elapsed time from the current session in the display stats.
      BookReadingStats displayStats = stats;
      if (statsTrackingActive) {
        uint32_t currentPageSeconds = 0;
        displayStats.totalReadingSeconds = displayStats.totalReadingSeconds > UINT32_MAX - sessionReadingSeconds
                                               ? UINT32_MAX
                                               : displayStats.totalReadingSeconds + sessionReadingSeconds;
        if (currentPageReadingSecondsForStats(currentPageSeconds, "book_stats_preview")) {
          displayStats.totalReadingSeconds = displayStats.totalReadingSeconds > UINT32_MAX - currentPageSeconds
                                                 ? UINT32_MAX
                                                 : displayStats.totalReadingSeconds + currentPageSeconds;
        }
      }
      uint32_t estimatedTimeLeftSeconds = 0;
      const bool hasEstimatedTimeLeft = estimateTimeLeftSeconds(true, estimatedTimeLeftSeconds);
      displayStats.estimatedTimeLeftSeconds = hasEstimatedTimeLeft ? estimatedTimeLeftSeconds : 0;
      const bool hasSyncedStats = GlobalReadingStats::hasSyncedStats();
      const GlobalReadingStats displayAllDevicesStats =
          hasSyncedStats ? GlobalReadingStats::loadAggregated(globalStats.get()) : GlobalReadingStats{};
      pauseReadingPaceTimer("book_stats");
      auto statsActivity =
          hasSyncedStats
              ? std::make_unique<BookStatsActivity>(renderer, mappedInput, epub->getTitle(), epub->getCachePath(),
                                                    displayStats, getCurrentBookProgressPercent(), hasEstimatedTimeLeft,
                                                    estimatedTimeLeftSeconds, globalStats.get(), displayAllDevicesStats)
              : std::make_unique<BookStatsActivity>(renderer, mappedInput, epub->getTitle(), epub->getCachePath(),
                                                    displayStats, getCurrentBookProgressPercent(), hasEstimatedTimeLeft,
                                                    estimatedTimeLeftSeconds, globalStats.get());
      statsActivity->setSyncBookPath(epub->getPath());
      startActivityForResult(std::move(statsActivity), [this, returnToReaderMenu](const ActivityResult&) {
        handleBookStatsReturn(returnToReaderMenu);
      });
      break;
    }
    case EpubReaderMenuAction::TOGGLE_BOOK_STATS_TRACKING: {
      if (!epub || !SETTINGS.shouldTrackReadingStats()) break;
      const bool enabled = !bookStatsEnabled;
      if (!BookStatsTracking::setBookEnabled(epub->getCachePath(), enabled)) {
        const std::string error = std::string(tr(STR_TRACK_READING_STATS)) + " " + tr(STR_FAILED_LOWER);
        drawToast(renderer, error.c_str());
      }
      bookStatsEnabled = BookStatsTracking::isBookEnabled(epub->getCachePath());
      syncStatsTrackingState();
      requestUpdate();
      break;
    }
    case EpubReaderMenuAction::TOGGLE_COMPLETED: {
      const bool markCompleted = !stats.isCompleted;
      setBookCompleted(markCompleted);
      showCompletedFeedback(markCompleted);
      requestUpdate();
      break;
    }
    case EpubReaderMenuAction::SYNC: {
      if (!KOREADER_STORE.hasCredentials()) {
        pauseReadingPaceTimer("koreader_settings");
        if (const auto error = checkpointBeforeRestart()) {
          resumeReadingPaceTimer("restart_save_failed");
          pendingSyncSaveError.store(static_cast<uint32_t>(*error), std::memory_order_relaxed);
          requestUpdate();
          return;
        }
        startActivityForResult(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInput),
                               [this, returnToReaderMenu](const ActivityResult&) {
                                 resumeReadingPaceTimer("koreader_settings_return");
                                 saveGlobalSettingsPreservingBookOverrides();
                                 if (returnToReaderMenu)
                                   openReaderMenu();
                                 else
                                   requestUpdate();
                               });
      } else {
        // Network mode restarts without onExit(); keep the live reader if any checkpoint fails.
        if (const auto error = checkpointBeforeRestart()) {
          LOG_ERR("KOSync", "Aborting sync because the reader checkpoint failed");
          pendingSyncSaveError.store(static_cast<uint32_t>(*error), std::memory_order_relaxed);
          requestUpdate();
          return;
        }

        // ActivityManager owns this one-shot handoff across deferred reader teardown.
        auto restartActivity = makeUniqueNoThrow<KOReaderSyncActivity>(renderer, mappedInput, SETTINGS.orientation);
        if (!restartActivity) {
          LOG_ERR("KOSync", "OOM: restart handoff (free=%u maxAlloc=%u)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
          drawToast(renderer, tr(STR_KOREADER_SYNC_LOW_MEMORY));
          delay(1200);
          requestUpdate();
          break;
        }

        if (replacementResume) APP_STATE.setPendingOverlayResume(*replacementResume);
        pauseReadingPaceTimer("sync_progress");
        activityManager.replaceActivity(std::move(restartActivity));
      }
      break;
    }
    case EpubReaderMenuAction::NEARBY_POSITION_SYNC: {
      const int currentPage = section ? section->currentPage : nextPageNumber;
      const int totalPages = section ? section->estimatedTotalPages() : std::max(1, cachedChapterTotalPageCount);
      std::optional<uint16_t> paragraphIndex;
      std::optional<uint16_t> listItemIndex;
      if (section) {
        getSyncPageAnchors(*section, currentPage, paragraphIndex, listItemIndex);
      }

      CrossPointPosition localPos = {currentSpineIndex, currentPage, totalPages};
      if (section && currentPage >= 0 && currentPage < section->pageCount) {
        if (const auto offset = section->getVisibleTextOffsetForPage(static_cast<uint16_t>(currentPage))) {
          localPos.visibleTextOffset = *offset;
          localPos.hasVisibleTextOffset = true;
        }
      }
      if (paragraphIndex.has_value()) {
        localPos.paragraphIndex = *paragraphIndex;
        localPos.hasParagraphIndex = true;
      }
      if (listItemIndex.has_value()) {
        localPos.liIndex = *listItemIndex;
        localPos.hasLiIndex = true;
      }
      const DocumentMatchMethod matchMethod = KOREADER_STORE.getMatchMethod();
      const PositionCoordinateSpace coordinateSpace = matchMethod == DocumentMatchMethod::FILENAME
                                                          ? PositionCoordinateSpace::SourceDocument
                                                          : PositionCoordinateSpace::CurrentDocument;
      KOReaderPosition localKoPos = ProgressMapper::toKOReader(epub, localPos, coordinateSpace);
      if (!localKoPos.valid) {
        LOG_ERR("NBPS", "Cannot resolve nearby sync position (needs re-optimization=%d)",
                localKoPos.needsReoptimization);
        drawToast(renderer,
                  localKoPos.needsReoptimization ? tr(STR_SYNC_REOPTIMIZE_REQUIRED) : tr(STR_SYNC_FAILED_MSG));
        delay(1200);
        requestUpdate();
        break;
      }
      const int tocIdx = epub->getTocIndexForSpineIndex(currentSpineIndex);
      std::string localChapterName = (tocIdx >= 0) ? epub->getTocItem(tocIdx).title : "";
      const std::string savedEpubPath = epub->getPath();

      if (progressSaveDebouncer.preservesFallback((static_cast<uint32_t>(currentSpineIndex) << 16) |
                                                  static_cast<uint16_t>(currentPage)) ||
          !saveProgress(currentSpineIndex, currentPage, totalPages)) {
        LOG_ERR("NBPS", "Aborting nearby position sync because current progress could not be saved");
        queueProgressSaveError();
        requestUpdate();
        return;
      }

      LOG_DBG("NBPS", "Releasing section for nearby position sync (heap before: %u)", (unsigned)ESP.getFreeHeap());
      {
        RenderLock lock(*this);
        if (section) {
          nextPageNumber = section->currentPage;
        }
        section.reset();
      }
      LOG_DBG("NBPS", "Section released for nearby position sync (heap after: %u)", (unsigned)ESP.getFreeHeap());

      auto syncActivity = makeUniqueNoThrow<NearbyBookPositionSyncActivity>(
          renderer, mappedInput, epub, savedEpubPath, currentSpineIndex, currentPage, totalPages, std::move(localKoPos),
          std::move(localChapterName), matchMethod, paragraphIndex, listItemIndex);
      if (!syncActivity) {
        LOG_ERR("NBPS", "OOM opening nearby position sync");
        requestUpdate();
        break;
      }
      if (replacementResume) APP_STATE.setPendingOverlayResume(*replacementResume);
      pauseReadingPaceTimer("nearby_position_sync");
      activityManager.replaceActivity(std::move(syncActivity));
      break;
    }
    case EpubReaderMenuAction::BOOKMARK_TOGGLE: {
      const int bookmarkPageCount = section ? section->estimatedTotalPages() : 0;
      if (activeFootnotePreview || !section || bookmarkPageCount == 0 || section->pageCount == 0) break;
      const uint16_t spine = static_cast<uint16_t>(currentSpineIndex);
      const float progress = static_cast<float>(section->currentPage) / static_cast<float>(bookmarkPageCount);

      if (BOOKMARKS.hasBookmarkForPage(spine, progress, bookmarkPageCount)) {
        BOOKMARKS.removeBookmarkForPage(spine, progress, bookmarkPageCount);
        bookmarkFeedbackType = BookmarkFeedbackType::Removed;
      } else {
        const char* chapterTitle = nullptr;
        std::string titleStr;
        const int tocIndex = epub->getTocIndexForSpineIndex(currentSpineIndex);
        if (tocIndex != -1) {
          titleStr = epub->getTocItem(tocIndex).title;
          chapterTitle = titleStr.c_str();
        }
        uint16_t paragraphIndex = UINT16_MAX;
        if (const auto pIdx = section->getParagraphIndexForPage(static_cast<uint16_t>(section->currentPage))) {
          paragraphIndex = *pIdx;
        }
        char snippet[BOOKMARK_SNIPPET_MAX] = {};
        if (auto page = section->loadPage(section->currentPage)) {
          buildBookmarkSnippet(*page, snippet, sizeof(snippet));
        }
        const auto addResult =
            BOOKMARKS.addBookmark(spine, progress, bookmarkPageCount, chapterTitle, paragraphIndex, snippet);
        bookmarkFeedbackType = addResult == BookmarkStore::AddResult::Added ? BookmarkFeedbackType::Added
                               : addResult == BookmarkStore::AddResult::LimitReached
                                   ? BookmarkFeedbackType::LimitReached
                                   : BookmarkFeedbackType::Unavailable;
      }
      pendingBookmarkFeedback = true;
      bookmarkFeedbackShowTime = millis();
      requestUpdate();
      break;
    }
    case EpubReaderMenuAction::VIEW_BOOKMARKS: {
      auto bookmarkList = makeUniqueNoThrow<EpubReaderBookmarkListActivity>(renderer, mappedInput);
      if (!bookmarkList) {
        LOG_ERR("ERS", "OOM: bookmark list activity (%u bytes)",
                static_cast<unsigned>(sizeof(EpubReaderBookmarkListActivity)));
        requestUpdate();
        break;
      }
      pauseReadingPaceTimer("bookmark_list");
      startActivityForResult(std::move(bookmarkList), [this, returnToReaderMenu](const ActivityResult& result) {
        if (!result.isCancelled) {
          const auto& bm = std::get<BookmarkResult>(result.data);
          RenderLock lock(*this);
          clearFootnotePreviewState();
          if (section && currentSpineIndex == bm.spineIndex) {
            bool resolved = false;
            const uint16_t fallbackPage =
                pageFromStoredProgress(bm.progress, static_cast<uint16_t>(section->estimatedTotalPages()));
            if (bm.paragraphIndex != UINT16_MAX) {
              section->currentPage = resolveParagraphJumpPage(*section, bm.paragraphIndex, fallbackPage);
              resolved = true;
              LOG_DBG("ERS", "Resolved bookmark paragraph %u to page %d", bm.paragraphIndex, section->currentPage);
            }
            if (!resolved) {
              section->currentPage = fallbackPage;
            }
            nextPageNumber = section->currentPage;
            pendingPercentJump = false;
            pendingParagraphIndex = UINT16_MAX;
          } else {
            currentSpineIndex = bm.spineIndex;
            pendingSpineProgress = bm.progress;
            pendingParagraphIndex = bm.paragraphIndex;
            pendingPercentJump = true;
            section.reset();
          }
          armReadingPaceWarmup("bookmark_jump");
          pauseReadingPaceTimer("bookmark_jump");
        } else {
          resumeReadingPaceTimer("bookmark_list_cancel");
          if (returnToReaderMenu) {
            openReaderMenu();
            return;
          }
        }
        requestUpdate();
      });
      break;
    }
    case EpubReaderMenuAction::VIEW_CLIPPINGS: {
      pauseReadingPaceTimer("clipping_list");
      startActivityForResult(std::make_unique<EpubReaderClippingListActivity>(renderer, mappedInput),
                             [this, returnToReaderMenu](const ActivityResult& result) {
                               if (!result.isCancelled) {
                                 const auto& clipping = std::get<ClippingJumpResult>(result.data);
                                 handleClippingJump(clipping);
                               } else {
                                 resumeReadingPaceTimer("clipping_list_cancel");
                                 if (returnToReaderMenu) {
                                   openReaderMenu();
                                   return;
                                 }
                               }
                               requestUpdate();
                             });
      break;
    }
    case EpubReaderMenuAction::DELETE_BOOKMARKS: {
      pauseReadingPaceTimer("delete_bookmarks_confirm");
      startActivityForResult(
          std::make_unique<ConfirmationActivity>(renderer, mappedInput,
                                                 confirmationHeading(StrId::STR_DELETE_BOOKMARKS),
                                                 epub ? epub->getTitle() : std::string{}),
          [this, returnToReaderMenu](const ActivityResult& result) {
            if (!result.isCancelled) {
              BOOKMARKS.clearAll();
            }
            resumeReadingPaceTimer(result.isCancelled ? "delete_bookmarks_cancel" : "delete_bookmarks_return");
            if (result.isCancelled && returnToReaderMenu)
              openReaderMenu();
            else
              requestUpdate();
          });
      break;
    }
    case EpubReaderMenuAction::AUTO_PAGE_TURN:
      openAutoPageTurnIntervalPicker(false, returnToReaderMenu);
      break;
    case EpubReaderMenuAction::CONTROLS_OPTIONS: {
      auto controls = makeUniqueNoThrow<ControlsOptionsActivity>(renderer, mappedInput);
      if (!controls) {
        LOG_ERR("ERS", "Could not allocate controls settings");
        requestUpdate();
        break;
      }
      beginGlobalSettingsEdit();
      startActivityForResult(std::move(controls), [this, returnToReaderMenu](const ActivityResult&) {
        endGlobalSettingsEdit();
        if (returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
      });
      break;
    }
    case EpubReaderMenuAction::ROTATE_SCREEN:
    case EpubReaderMenuAction::READER_OPTIONS:
      break;
  }
}

std::unique_ptr<Activity> EpubReaderActivity::createFrontlightReadingStatsActivity() {
  if (!statsTrackingActive) return {};
  if (!epub) return {};

  BookReadingStats displayStats = stats;
  if (statsTrackingActive) {
    displayStats.totalReadingSeconds = displayStats.totalReadingSeconds > UINT32_MAX - sessionReadingSeconds
                                           ? UINT32_MAX
                                           : displayStats.totalReadingSeconds + sessionReadingSeconds;
    uint32_t currentPageSeconds = 0;
    if (currentPageReadingSecondsForStats(currentPageSeconds, "frontlight_stats_preview")) {
      displayStats.totalReadingSeconds = displayStats.totalReadingSeconds > UINT32_MAX - currentPageSeconds
                                             ? UINT32_MAX
                                             : displayStats.totalReadingSeconds + currentPageSeconds;
    }
  }

  uint32_t estimatedTimeLeftSeconds = 0;
  const bool hasEstimatedTimeLeft = estimateTimeLeftSeconds(true, estimatedTimeLeftSeconds);
  displayStats.estimatedTimeLeftSeconds = hasEstimatedTimeLeft ? estimatedTimeLeftSeconds : 0;
  const bool hasSyncedStats = GlobalReadingStats::hasSyncedStats();
  auto statsActivity =
      hasSyncedStats
          ? makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, epub->getTitle(), epub->getCachePath(),
                                                 displayStats, getCurrentBookProgressPercent(), hasEstimatedTimeLeft,
                                                 estimatedTimeLeftSeconds, globalStats.get(),
                                                 GlobalReadingStats::loadAggregated(globalStats.get()))
          : makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, epub->getTitle(), epub->getCachePath(),
                                                 displayStats, getCurrentBookProgressPercent(), hasEstimatedTimeLeft,
                                                 estimatedTimeLeftSeconds, globalStats.get());
  if (statsActivity) {
    statsActivity->setSyncBookPath(epub->getPath());
  }
  return statsActivity;
}

bool EpubReaderActivity::getFrontlightPanelBookDetails(FrontlightPanelBookDetails& details) {
  RenderLock lock(*this);
  if (!epub) return false;

  details.title = epub->getTitle();
  details.author = epub->getAuthor();
  // A footnote preview moves the spine to the notes file; don't title it as a chapter.
  details.chapterParent.clear();
  details.chapter = activeFootnotePreview ? std::string{} : currentChapterTitle(&details.chapterParent);
  details.progressPercent = clampPercent(
      static_cast<int>(EpubDisplayProgress::percent(getDisplayBookProgressPercent(), isFinalDisplayPage(), 0) + 0.5f));
  int chapterPage = section ? section->currentPage + 1 : 0;
  int chapterPageCount = section ? section->estimatedTotalPages() : 0;
  bool chapterPageCountEstimated = section && (section->isBuilding() || section->isPartial());
  if (section && !activeFootnotePreview) {
    float chapterProgress = 0.0f;
    resolveChapterGroupPageProgress(chapterPage, chapterPageCount, chapterProgress, chapterPageCountEstimated);
  }
  details.chapterPage = static_cast<uint32_t>(chapterPage);
  details.chapterPageCount = static_cast<uint32_t>(chapterPageCount);
  details.chapterPageCountEstimated = chapterPageCountEstimated;
  details.timeLeft = getSummaryTimeLeft();
  return true;
}

std::string EpubReaderActivity::currentChapterTitle(std::string* parentTitle) const {
  if (!epub) return {};
  int titleSpineIndex = currentSpineIndex;
  int groupLastSpineIndex = currentSpineIndex;
  epub->resolveChapterGroupRange(currentSpineIndex, titleSpineIndex, groupLastSpineIndex);
  const int tocIndex = epub->getTocIndexForSpineIndex(titleSpineIndex);
  if (tocIndex < 0 || tocIndex >= epub->getTocItemsCount()) return {};
  auto chapter = epub->getTocItem(tocIndex);
  if (parentTitle && !chapter.title.empty() && chapter.level > 0) {
    // TOC entries are stored in preorder. The first shallower entry is
    // the parent, not the previous sibling. Resolve the split group first
    // so that all continuation files use the same chapter and parent.
    for (int i = tocIndex - 1; i >= 0; --i) {
      auto entry = epub->getTocItem(i);
      if (entry.level >= chapter.level) continue;
      if (entry.title != chapter.title) *parentTitle = std::move(entry.title);
      break;
    }
  }
  return std::move(chapter.title);
}

void EpubReaderActivity::onFrontlightPanelOpened() {
  clearPendingManualPageTurns();
  pauseReadingPaceTimer("frontlight_panel");
  saveProgressBeforeRestart();
  globalStatsResetRevisionAtPanelOpen = GlobalReadingStats::localResetRevision();
  ttfRenderGenerationAtPanelOpen = sdFontSystem.scalableRenderOptionsGeneration();
}

void EpubReaderActivity::onFrontlightPanelClosed() {
  // Keep live counters: the drawer stats screen may have saved a preview that
  // already includes the pending session.
  if (epub) importBookStatsEdits(stats, BookReadingStats::load(epub->getCachePath()));
  refreshGlobalStatsAfterOverlay(globalStats.get(), globalStatsResetRevisionAtPanelOpen);
  // A shortcut can unwind the drawer without its result, so detect TTF reloads
  // directly instead of relying only on FrontlightPanelResult.
  if (sdFontSystem.scalableRenderOptionsGeneration() != ttfRenderGenerationAtPanelOpen) {
    pendingTtfRenderRelayout = true;
  }
  resumeReadingPaceTimer("frontlight_panel_return");
  requestUpdate();
}

void EpubReaderActivity::relayoutAfterTtfRenderChange() {
  pendingTtfRenderRelayout = false;
  clearPendingManualPageTurns();
  ensureReaderSdFontLoaded(renderer, epub.get());
  RenderLock lock(*this);
  prepareCurrentSectionForRelayout();
  section.reset();
}

bool EpubReaderActivity::handleFrontlightPanelResult(const FrontlightPanelResult& result) {
  if (!epub) return false;
  bool handled = false;
  if (result.ttfRenderingChanged || pendingTtfRenderRelayout) {
    relayoutAfterTtfRenderChange();
    handled = true;
  }
  if (result.action == FrontlightPanelAction::None) return handled;
  if (result.action != FrontlightPanelAction::SyncProgress &&
      result.action != FrontlightPanelAction::NearbyPositionSync &&
      result.action != FrontlightPanelAction::SendNearbyBook) {
    return false;
  }

  if (result.action == FrontlightPanelAction::SyncProgress) {
    if (!KOREADER_STORE.hasCredentials()) return startGlobalSyncProgress();
    // The reader handoff checkpoints progress and carries its orientation
    // through network boot without requesting that the Frontlight drawer reopen.
    onReaderMenuConfirm(EpubReaderMenuAction::SYNC, false);
    return true;
  }

  PendingOverlayResume resume;
  resume.origin = PendingOverlayOrigin::Reader;
  resume.overlay = PendingOverlayType::FrontlightDrawer;
  resume.selectedIndex = result.state.selectedAction;
  resume.bookPath = epub->getPath();
  if (result.action == FrontlightPanelAction::NearbyPositionSync) {
    onReaderMenuConfirm(EpubReaderMenuAction::NEARBY_POSITION_SYNC, false, &resume);
    return true;
  }
  if (!activityManager.goToNearbyBookSend(epub->getPath(), true)) return false;
  APP_STATE.setPendingOverlayResume(std::move(resume));
  return true;
}

bool EpubReaderActivity::handleExternalReaderMenuAction(const uint8_t action) {
  // READING_STATS: a sync started there returns to that screen.
  if (action != static_cast<uint8_t>(EpubReaderMenuAction::NEARBY_POSITION_SYNC) &&
      action != static_cast<uint8_t>(EpubReaderMenuAction::READING_STATS))
    return false;
  onReaderMenuConfirm(static_cast<EpubReaderMenuAction>(action));
  return true;
}

bool EpubReaderActivity::restorePendingOverlay(const PendingOverlayResume& resume) {
  if (!epub || resume.overlay != PendingOverlayType::ReaderDrawer || resume.bookPath != epub->getPath()) return false;
  touchReaderDrawerState.tab =
      static_cast<ReaderDrawerTab>(std::min<uint8_t>(resume.tab, static_cast<uint8_t>(ReaderDrawerTab::Count) - 1));
  touchReaderDrawerState.pane = static_cast<ReaderDrawerPane>(resume.pane);
  touchReaderDrawerState.selectedIndex = resume.selectedIndex;
  restoreReaderDrawerScroll(touchReaderDrawerState, resume.scrollPosition);
  openReaderMenu();
  return true;
}

void EpubReaderActivity::stepReaderFont(const bool larger, const bool clamp) {
  // Signal before waiting on the render lock. The preview can stop at
  // the next XML chunk instead of painting an already superseded size.
  fontStepPending.store(true);
  const bool changed = ReaderUtils::changeReaderFontSizeWithFeedback(
      renderer, larger, clamp ? FontSizeStepMode::Clamp : FontSizeStepMode::Wrap);
  const bool cancelled = !fontStepPending.exchange(false);
  if (changed)
    reindexCurrentSection();
  else if (cancelled)
    requestUpdate();  // Clamped at the size limit.
}

void EpubReaderActivity::reindexCurrentSection() {
  clearPendingManualPageTurns();
  const bool restorePreviewPosition = activeFootnotePreview;
  {
    RenderLock lock(*this);
    if (relayoutWindow) {
      relayoutWindowParagraph = relayoutWindow->preview->reflowBreak();
      discardRelayoutWindow(false);
    }
    // Saving releases the incremental parser's SD handle. Serialize that close
    // with parseStep() so the render task cannot read a just-closed HalFile.
    saveCurrentBookReaderSettings();
    ensureReaderSdFontLoaded(renderer, epub.get());
    if (!restorePreviewPosition) {
      prepareCurrentSectionForRelayout();
      if (!relayoutWindowParagraph) openingFeedback.showIndexing(renderer);
      section.reset();
      // The newly selected SD font can still hold glyph and advance-table caches from
      // the previous page. Release them before the relayout so the parser gets a
      // contiguous allocation window instead of reporting a memory failure as an
      // invalid book. The renderer reloads the active font lazily while parsing.
      releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "reader setting reindex", true);
    }
  }
  if (restorePreviewPosition) {
    restoreSavedPosition();
    return;
  }
  requestUpdate();
}

void EpubReaderActivity::openFileTransfer() {
  clearPendingManualPageTurns();
  pauseReadingPaceTimer("file_transfer");
  saveProgressBeforeRestart();

  activityManager.goToFileTransfer(epub ? epub->getPath() : std::string{});
}

void EpubReaderActivity::openAutoPageTurnIntervalPicker(const bool ignoreInitialConfirmRelease,
                                                        const bool returnToReaderMenu) {
  clearPendingManualPageTurns();
  pauseReadingPaceTimer("auto_turn_interval");
  startActivityForResult(
      std::make_unique<IntervalSelectionActivity>(
          renderer, mappedInput, "EpubReaderAutoPageTurnInterval", StrId::STR_AUTO_TURN_INTERVAL_SECONDS,
          autoPageTurnInterval::slotFor(
              bookHasAutoPageTurnInterval || automaticPageTurnActive ? getAutoPageTurnIntervalSeconds() : 0),
          0, autoPageTurnInterval::LAST_SLOT, 1, 5, StrId::STR_NONE_OPT, /*readerActivity=*/true,
          /*allowPowerAsConfirm=*/true, ignoreInitialConfirmRelease,
          /*showPercentValue=*/false, StrId::STR_NONE_OPT,
          /*overrideDisabledReaderTouchscreen=*/true,
          /*showTouchHeaderBackButton=*/false,
          [](const int slot, char* text, const size_t len) {
            const auto seconds = autoPageTurnInterval::secondsFor(slot);
            if (seconds == 0)
              snprintf(text, len, "%s", tr(STR_OFF));
            else
              snprintf(text, len, "%us", seconds);
          }),
      [this, returnToReaderMenu](const ActivityResult& result) {
        if (!result.isCancelled) {
          setAutoPageTurnIntervalSeconds(autoPageTurnInterval::secondsFor(std::get<IntervalResult>(result.data).value));
        } else {
          resumeReadingPaceTimer("auto_turn_interval_cancel");
        }
        if (returnToReaderMenu)
          openReaderMenu();
        else
          requestUpdate();
      });
}

void EpubReaderActivity::startClipSelection(const DictionaryClippingRequest* dictionaryRequest,
                                            const bool ignoreInitialBackRelease) {
  if (!section || !epub) {
    requestUpdate();
    return;
  }

  ReaderViewportLayout layout{};
  ClipWordStore wordStore;
  int readerFontId = 0;
  int startPage = 0;
  std::string bookTitle;
  std::string author;
  std::string chapterTitle;
  std::unique_ptr<ClipAdvanceCollector> advanceCollector;
  uint32_t clippingLayoutSignature = 0;

  MemoryBudget::logHeapShape("clip.before");

  {
    RenderLock lock(*this);
    if (!section || !epub) {
      requestUpdate();
      return;
    }

    clippingLayoutSignature = clippingWordLayoutSignature(section->layoutSignature());
    layout = computeReaderViewportLayout(renderer, automaticPageTurnActive);
    readerFontId = activeSectionFontId > 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
    startPage = section->currentPage;
    if (dictionaryRequest) {
      if (renderer.isSdCardFont(readerFontId)) {
        // Four 256-entry buckets (~4.2 KB plus reusable RTL strings) cannot fit
        // on the reader task stack. They live only while clipping pages are scanned.
        advanceCollector = makeUniqueNoThrow<ClipAdvanceCollector>();
        if (!advanceCollector) {
          LOG_ERR("CLIP", "OOM: clipping advance collector (%u bytes)",
                  static_cast<unsigned>(sizeof(ClipAdvanceCollector)));
          section->currentPage = startPage;
          drawToast(renderer, tr(STR_MEMORY_ERROR));
          requestUpdate();
          return;
        }
      }
      const int lineHeight = renderer.getLineHeight(readerFontId);
      const int pagesToLoad = std::min(3, section->pageCount - startPage);
      static constexpr size_t MAX_CLIP_SELECTION_WORDS = 240;
      static constexpr uint32_t CLIP_SELECTION_WORD_RESERVE_HEADROOM = 16U * 1024U;
      static constexpr size_t CLIP_SELECTION_INITIAL_TEXT_RESERVE = 4U * 1024U;
      // Page density varies with font size and layout. Keep the fixed memory cap,
      // but do not mistake the old 80-words-per-page reserve estimate for a limit.
      const size_t maxSelectableWords = pagesToLoad > 0 ? MAX_CLIP_SELECTION_WORDS : 0;
      const uint32_t wordReserveBytes = static_cast<uint32_t>(maxSelectableWords * sizeof(WordRef));
      const auto heapBeforeWords = MemoryBudget::snapshot();
      if (heapBeforeWords.maxAllocHeap < wordReserveBytes + CLIP_SELECTION_WORD_RESERVE_HEADROOM) {
        LOG_ERR("CLIP", "Low heap for clipping selection (%u free, %u max alloc, need block %u); skipping",
                heapBeforeWords.freeHeap, heapBeforeWords.maxAllocHeap,
                wordReserveBytes + CLIP_SELECTION_WORD_RESERVE_HEADROOM);
        section->currentPage = startPage;
        requestUpdate();
        return;
      }
      wordStore.words.reserve(maxSelectableWords);
      wordStore.textPool.reserve(CLIP_SELECTION_INITIAL_TEXT_RESERVE);
      bool wordLimitLogged = false;
      bool textPoolLimitLogged = false;
      bool textPoolFull = false;

      for (int pageIdx = 0; pageIdx < pagesToLoad; ++pageIdx) {
        if (textPoolFull) break;
        section->currentPage = startPage + pageIdx;
        auto page = section->loadPage(section->currentPage);
        if (!page) break;

        if (advanceCollector) {
          advanceCollector->prepare(*page, renderer, readerFontId);
          MemoryBudget::logHeapShape("clip.after_advance_batch");
        }

        // The pool keeps each word NUL-terminated, so estimate the page once
        // and grow once before collecting it instead of reallocating per word.
        // If the current page alone exceeds the selection cap, retain a bounded
        // window around its middle instead of the leading words. That keeps the
        // initial cursor aligned with button-driven dictionary selection.
        size_t pageTextBytes = 0;
        const size_t remainingWords = maxSelectableWords - wordStore.words.size();
        size_t pageSelectableWords = 0;
        forEachPageTextLine(*page, [&](const PageTextLine& line) {
          const auto& block = *line.block;
          for (uint16_t i = 0; i < block.wordCount(); ++i) {
            const char* wordText = block.wordText(i);
            if (!hasVisibleWordText(wordText)) continue;
            if (pageWordGeometry(renderer, readerFontId, line, block, i).width > 0) ++pageSelectableWords;
          }
          return true;
        });
        size_t firstWordToKeep = 0;
        size_t wordsToKeep = 0;
        if (dictionaryRequest) {
          // Dictionary requests name stable page-local word ordinals. Retain the
          // requested interval instead of the leading page words, so a dense
          // first page cannot evict a valid endpoint on the following page.
          const bool pageIsInRequestedRange =
              pageIdx >= dictionaryRequest->firstPageOffset && pageIdx <= dictionaryRequest->lastPageOffset;
          if (pageIsInRequestedRange) {
            firstWordToKeep =
                pageIdx == dictionaryRequest->firstPageOffset ? dictionaryRequest->firstPageWordOrdinal : 0;
            const size_t endWordExclusive = pageIdx == dictionaryRequest->lastPageOffset
                                                ? static_cast<size_t>(dictionaryRequest->lastPageWordOrdinal) + 1U
                                                : pageSelectableWords;
            if (firstWordToKeep < pageSelectableWords && firstWordToKeep < endWordExclusive) {
              const size_t requestedWords = std::min(endWordExclusive, pageSelectableWords) - firstWordToKeep;
              wordsToKeep = std::min(remainingWords, requestedWords);
            }
          }
        } else {
          firstWordToKeep =
              pageIdx == 0 && pageSelectableWords > remainingWords ? (pageSelectableWords - remainingWords) / 2 : 0;
          wordsToKeep = std::min(remainingWords, pageSelectableWords - firstWordToKeep);
        }
        size_t selectableWordIndex = 0;
        size_t estimatedWords = 0;
        forEachPageTextLine(*page, [&](const PageTextLine& line) {
          if (estimatedWords >= wordsToKeep) return false;
          const auto& block = *line.block;
          for (uint16_t i = 0; i < block.wordCount() && estimatedWords < wordsToKeep; ++i) {
            const char* wordText = block.wordText(i);
            if (!hasVisibleWordText(wordText)) continue;
            if (pageWordGeometry(renderer, readerFontId, line, block, i).width <= 0) continue;
            if (selectableWordIndex++ < firstWordToKeep) continue;

            const size_t wordBytes = strlen(wordText) + 1;
            if (wordBytes > ClipWordStore::MAX_TEXT_POOL_BYTES - pageTextBytes) {
              pageTextBytes = ClipWordStore::MAX_TEXT_POOL_BYTES;
              break;
            }
            pageTextBytes += wordBytes;
            estimatedWords++;
          }
          return estimatedWords < wordsToKeep;
        });
        const size_t remainingTextBytes = ClipWordStore::MAX_TEXT_POOL_BYTES - wordStore.textPool.size();
        wordStore.textPool.reserve(wordStore.textPool.size() + std::min(pageTextBytes, remainingTextBytes));

        size_t pageWordIndex = 0;
        forEachPageTextLine(*page, [&](const PageTextLine& line) {
          if (textPoolFull) return false;
          const auto& block = *line.block;
          const uint16_t count = block.wordCount();
          bool hasSpaceBefore = false;
          bool hasWordInBlock = false;
          const auto trackingJoinSlack =
              static_cast<uint8_t>((std::clamp<int>(block.getCharacterSpacing(), 0, 5) + 1) / 2);
          for (uint16_t i = 0; i < count; ++i) {
            const char* wordText = block.wordText(i);
            // The first word of a wrapped line can still have an authored preceding space.
            hasSpaceBefore |= block.wordHasSpaceBefore(i);
            if (!hasVisibleWordText(wordText)) {
              // Nonbreaking spaces are separate layout tokens, but cannot be selected.
              hasSpaceBefore |= *wordText != '\0';
              continue;
            }

            const auto textStyle = static_cast<EpdFontFamily::Style>(block.wordStyle(i) & ~EpdFontFamily::UNDERLINE);
            const PageWordGeometry geometry = pageWordGeometry(renderer, readerFontId, line, block, i);
            if (geometry.width <= 0) continue;
            const bool wordHasSpaceBefore = std::exchange(hasSpaceBefore, false);
            const bool followsWordInBlock = std::exchange(hasWordInBlock, true);
            const size_t wordIndexOnPage = pageWordIndex++;
            if (wordIndexOnPage < firstWordToKeep) continue;
            if (wordIndexOnPage >= firstWordToKeep + wordsToKeep) break;
            if (wordStore.words.size() >= maxSelectableWords) {
              if (!wordLimitLogged) {
                LOG_ERR("CLIP", "Selectable word cap hit (%u words); clipping range truncated",
                        static_cast<unsigned>(maxSelectableWords));
                wordLimitLogged = true;
              }
              break;
            }

            WordRef word;
            word.x = layout.marginLeft + line.xPos + geometry.xOffset;
            word.y = layout.marginTop + line.yPos;
            word.w = geometry.width;
            word.h = line.lineHeight > 0 ? line.lineHeight : lineHeight;
            word.pageIdx = pageIdx;
            word.pageWordIndex = static_cast<uint16_t>(wordIndexOnPage);
            word.tableSelection = line.tableSelection;
            const auto source = block.wordSourceRange(i);
            word.sourceStart = source.start;
            word.sourceEnd = source.end;
            if (!wordStore.appendText(word, wordText)) {
              if (!textPoolLimitLogged) {
                LOG_ERR("CLIP", "Selectable text pool reached its 64 KB limit; clipping range truncated");
                textPoolLimitLogged = true;
              }
              textPoolFull = true;
              break;
            }
            word.style = textStyle;
            word.endsWithInsertedHyphen = block.wordEndsWithInsertedHyphen(i);
            word.lineIsRtl = block.getBlockStyle().isRtl;
            word.hasSpaceBefore = wordHasSpaceBefore;
            word.followsWordInBlock = followsWordInBlock;
            word.trackingJoinSlack = trackingJoinSlack;
            wordStore.words.push_back(word);
          }
          return !textPoolFull && wordStore.words.size() < maxSelectableWords;
        });
        MemoryBudget::logHeapShape("clip.after_word_store");
      }

      section->currentPage = startPage;

      auto endsWithHyphen = [&wordStore](const WordRef& word) {
        const char* text = wordStore.text(word);
        return word.textLength > 0 && text[word.textLength - 1] == '-';
      };
      const int indentThreshold = renderer.getLineHeight(readerFontId) / 2;
      int previousLineFirstIdx = -1;
      for (int i = 0; i < static_cast<int>(wordStore.words.size()); ++i) {
        const bool newLine = i == 0 || wordStore.words[i].pageIdx != wordStore.words[i - 1].pageIdx ||
                             wordStore.words[i].y != wordStore.words[i - 1].y;
        if (!newLine) continue;

        const bool byEmSpace = hasEmSpacePrefix(wordStore.text(wordStore.words[i]));
        const bool byIndent = !byEmSpace && previousLineFirstIdx >= 0 &&
                              wordStore.words[i].x > wordStore.words[previousLineFirstIdx].x + indentThreshold &&
                              !endsWithHyphen(wordStore.words[i - 1]);
        if (byEmSpace || byIndent) {
          wordStore.words[i].paragraphStart = true;
        }
        previousLineFirstIdx = i;
      }
    }
    const int tocIndex = epub->getTocIndexForSpineIndex(currentSpineIndex);
    if (tocIndex >= 0) {
      chapterTitle = epub->getTocItem(tocIndex).title;
    }
    bookTitle = epub->getTitle();
    author = epub->getAuthor();
  }

  if (dictionaryRequest && wordStore.words.empty()) {
    LOG_ERR("CLIP", "No selectable words on current EPUB page");
    requestUpdate();
    return;
  }
  if (dictionaryRequest) {
    const auto hasRequestedWord = [&wordStore](const uint8_t pageOffset, const uint16_t wordOrdinal) {
      return std::any_of(wordStore.words.begin(), wordStore.words.end(),
                         [pageOffset, wordOrdinal](const WordRef& word) {
                           return word.pageIdx == pageOffset && word.pageWordIndex == wordOrdinal;
                         });
    };
    if (!hasRequestedWord(dictionaryRequest->firstPageOffset, dictionaryRequest->firstPageWordOrdinal) ||
        !hasRequestedWord(dictionaryRequest->lastPageOffset, dictionaryRequest->lastPageWordOrdinal)) {
      LOG_ERR("CLIP", "Dictionary clipping range exceeded selection storage (%u:%u..%u:%u)",
              static_cast<unsigned>(dictionaryRequest->firstPageOffset),
              static_cast<unsigned>(dictionaryRequest->firstPageWordOrdinal),
              static_cast<unsigned>(dictionaryRequest->lastPageOffset),
              static_cast<unsigned>(dictionaryRequest->lastPageWordOrdinal));
      drawToast(renderer, tr(STR_CLIPPING_FAILED));
      requestUpdate();
      return;
    }
  }

  advanceCollector.reset();
  pauseReadingPaceTimer("clip_selection");
  auto clipSelection = makeUniqueNoThrow<ClipSelectionActivity>(
      renderer, mappedInput, std::move(wordStore), readerFontId, *section, startPage, layout.marginTop,
      layout.marginLeft, dictionaryRequest, ignoreInitialBackRelease);
  if (!clipSelection) {
    LOG_ERR("CLIP", "OOM: failed to allocate clip selection activity");
    resumeReadingPaceTimer("clip_selection_alloc_failed");
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(clipSelection), [this, bookTitle = std::move(bookTitle), author = std::move(author),
                                                    chapterTitle = std::move(chapterTitle),
                                                    clippingLayoutSignature](const ActivityResult& result) {
    MemoryBudget::logHeapShape("clip.child_destroyed");
    const char* clippingFeedback = nullptr;
    bool saved = false;
    if (!result.isCancelled) {
      const auto& clip = std::get<ClippingResult>(result.data);
      if (clip.memoryError) {
        clippingFeedback = tr(STR_MEMORY_ERROR);
      } else if (!clip.text.empty()) {
        const size_t clippingIndex = CLIPPINGS.clippingCount();
        const auto addResult = CLIPPINGS.addClipping(
            static_cast<uint16_t>(currentSpineIndex), clip.sectionPage, clip.endSectionPage, clip.sectionPageCount,
            clip.startPageWordIndex, clip.endPageWordIndex, clip.wordCount, chapterTitle.c_str(), clip.paragraphIndex,
            clip.text, clip.tableSelection, clippingLayoutSignature, clip.sourceStart, clip.sourceEnd);
        bool exported = false;
        if (addResult == ClippingStore::AddResult::Added) {
          exported = ClippingsManager::saveClipping(bookTitle, author, chapterTitle,
                                                    static_cast<int>(clip.sectionPage) + 1, clip.text);
          if (!exported && !CLIPPINGS.removeClippingAt(clippingIndex)) {
            LOG_ERR("CLIP", "Failed to roll back clipping after export failure");
          }
        }
        saved = addResult == ClippingStore::AddResult::Added && exported;
        clippingFeedback = addResult == ClippingStore::AddResult::LimitReached ? tr(STR_CLIPPING_LIMIT_REACHED)
                           : saved                                             ? tr(STR_CLIPPING_SAVED)
                                                                               : tr(STR_CLIPPING_FAILED);
      }
    }
    resumeReadingPaceTimer("clip_selection_return");
    releaseReaderSdFontCachesForLowMemory(renderer, "CLIP", "clipping selection exit");
    MemoryBudget::logHeapShape("clip.after_font_release");
    pendingHeapShapeReaderRedrawStages.fetch_or(HEAP_SHAPE_REDRAW_CLIP, std::memory_order_relaxed);
    if (clippingFeedback) {
#if CROSSINK_APP_CAP_TOUCH
      if (saved && mappedInput.hasTouchHardware() && requestUpdateAndWait() != RequestUpdateResult::Rendered) {
        LOG_ERR("CLIP", "Could not render saved highlight before clipping toast");
      }
#endif
      {
        RenderLock lock(*this);
        drawToast(renderer, clippingFeedback);
      }
      delay(1000);
    }
    requestUpdate();
  });
}

void EpubReaderActivity::resetPageReadingPace() {
  const uint32_t retainedEstimate = stats.isCompleted ? 0 : lastBookTimeLeftSeconds;
  paceDirty = paceDirty || stats.paceSampleCount > 0 || stats.estimatedTimeLeftSeconds != retainedEstimate;
  stats.setAverageForwardPageMillis(0);
  stats.paceSampleCount = 0;
  stats.estimatedTimeLeftSeconds = retainedEstimate;
  sessionPaceSampleSeconds = 0;
  sessionPaceSampleCount = 0;
  sessionStartPaceMillis = 0;
  sessionStartPaceSampleCount = 0;
  armReadingPaceWarmup("reading_pace_reset");
}

void EpubReaderActivity::syncPageReadingPaceLayout(const uint16_t viewportWidth, const uint16_t viewportHeight) {
  auto spec = SETTINGS.readerRenderSpec(viewportWidth, viewportHeight, normalizeRenderMode(SETTINGS.epubRenderMode));
  if (paceImageRendering != spec.imageRendering) {
    // Reading or looking at images changes dwell time even for a text-based pace.
    stableReadingPace = {};
    pendingStableReadSeconds = 0;
    paceImageRendering = spec.imageRendering;
  }
  // Auto-fit moves lines within the page without changing the sampled page breaks.
  spec.autoFitLineSpacing = false;
  const uint32_t signature = readerRenderSpecSignature(spec);
  if (stats.paceLayoutSignature == signature) return;

  // A book can inherit layout changes made from Home while it was closed.
  bookPageEstimate = {};
  resetPageReadingPace();
  stats.paceLayoutSignature = signature;
}

void EpubReaderActivity::resetReadingPaceData() {
  stableReadingPace = {};
  lastBookTimeLeftSeconds = 0;
  lastChapterTimeLeftSpine = -1;
  pendingStableReadSeconds = 0;
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  const uint16_t oldAvg = stats.avgSecondsPerForwardPage;
  const uint16_t oldCount = stats.paceSampleCount;
#endif
  resetPageReadingPace();
  // Only an explicit reset clears per-book WPM. Layout changes reset the
  // page-based estimate but should keep the accumulated word and time samples.
  paceDirty = paceDirty || stats.readingSpeed.samples != 0;
  stats.readingSpeed = {};
  sessionReadingSpeed = {};
  if (epub) {
    epub->setupCacheDir();
    stats.save(epub->getCachePath());
  }
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  LOG_DBG("ERS", "Reading pace reset: avg=%u->%u samples=%u->%u totalReadingSeconds=%lu totalPagesTurned=%lu", oldAvg,
          stats.avgSecondsPerForwardPage, oldCount, stats.paceSampleCount,
          static_cast<unsigned long>(stats.totalReadingSeconds), static_cast<unsigned long>(stats.totalPagesTurned));
#endif
}

void EpubReaderActivity::resetCurrentBookStatsAfterDelete() {
  readingSessionJournal.flush();
  // remove() already published the new counter identity with the empty snapshot.
  const uint32_t paceLayoutSignature = stats.paceLayoutSignature;
  stats = epub ? BookReadingStats::load(epub->getCachePath()) : BookReadingStats{};
  stats.paceLayoutSignature = paceLayoutSignature;
  stableReadingPace = {};
  lastBookTimeLeftSeconds = 0;
  lastChapterTimeLeftSpine = -1;
  pendingStableReadSeconds = 0;
  sessionReadingSeconds = 0;
  statsCheckpointRevision = 0;
  dailyReadingSession.reset();
  sessionPaceSampleSeconds = 0;
  sessionPaceSampleCount = 0;
  sessionStartPaceMillis = 0;
  sessionStartPaceSampleCount = 0;
  pendingReadFolderMove = false;
  readingSessionDates.reset();
  sessionReadingSpeed = {};
  armReadingPaceWarmup("book_stats_delete");
  initializeCompletionPromptTrigger();
}

void EpubReaderActivity::executeReaderQuickAction(CrossPointSettings::LONG_PRESS_MENU_ACTION action,
                                                  const bool dictionaryLookupFramebufferContainsPage,
                                                  const QuickLockTrigger quickLockTrigger) {
  clearPendingManualPageTurns();
  if (ReaderUtils::dispatchNavigationLongPressAction(action)) return;
  switch (action) {
    case CrossPointSettings::LONG_MENU_SLEEP:
      enterDeepSleep();
      break;
    case CrossPointSettings::LONG_MENU_CHANGE_FONT: {
      const uint8_t pointSize = closestBuiltinReaderPointSize(SETTINGS.readerFontPointSize);
      SETTINGS.fontFamily = (SETTINGS.fontFamily + 1) % CrossPointSettings::FONT_FAMILY_COUNT;
      SETTINGS.sdFontFamilyName[0] = '\0';
      SETTINGS.readerFontPointSize = pointSize;
      reindexCurrentSection();
      break;
    }
    case CrossPointSettings::LONG_MENU_TOGGLE_GUIDE_DOTS:
      SETTINGS.guideReadingEnabled = !SETTINGS.guideReadingEnabled;
      reindexCurrentSection();
      break;
    case CrossPointSettings::LONG_MENU_TOGGLE_FOCUS:
      SETTINGS.focusReadingEnabled = !SETTINGS.focusReadingEnabled;
      reindexCurrentSection();
      break;
    case CrossPointSettings::LONG_MENU_TOGGLE_BOOKMARK:
      onReaderMenuConfirm(EpubReaderMenuAction::BOOKMARK_TOGGLE);
      break;
    case CrossPointSettings::LONG_MENU_REFRESH_SCREEN:
      prepareManualRefresh();
      requestUpdate();
      break;
    case CrossPointSettings::LONG_MENU_SYNC_PROGRESS:
      onReaderMenuConfirm(EpubReaderMenuAction::SYNC);
      break;
    case CrossPointSettings::LONG_MENU_MARK_FINISHED: {
      const bool newCompleted = !stats.isCompleted;
      setBookCompleted(newCompleted);
      showCompletedFeedback(newCompleted);
    }
      requestUpdate();
      break;
    case CrossPointSettings::LONG_MENU_READING_STATS:
      onReaderMenuConfirm(EpubReaderMenuAction::READING_STATS);
      break;
    case CrossPointSettings::LONG_MENU_SCREENSHOT:
      onReaderMenuConfirm(EpubReaderMenuAction::SCREENSHOT);
      break;
    case CrossPointSettings::LONG_MENU_CYCLE_PAGE_TURN:
      openAutoPageTurnIntervalPicker(mappedInput.isPressed(MappedInputManager::Button::Confirm));
      break;
    case CrossPointSettings::LONG_MENU_FILE_TRANSFER:
      openFileTransfer();
      break;
    case CrossPointSettings::LONG_MENU_CALIBRE_WIRELESS:
      if (!saveProgressBeforeRestart()) {
        resumeReadingPaceTimer("restart_save_failed");
        requestUpdate();
        break;
      }
      activityManager.goToCalibreWireless(epub ? epub->getPath() : "");
      break;
    case CrossPointSettings::LONG_MENU_JOIN_NETWORK:
      if (!saveProgressBeforeRestart()) {
        resumeReadingPaceTimer("restart_save_failed");
        requestUpdate();
        break;
      }
      activityManager.goToJoinNetworkFileTransfer(epub ? epub->getPath() : "");
      break;
    case CrossPointSettings::LONG_MENU_CREATE_HOTSPOT:
      if (!saveProgressBeforeRestart()) {
        resumeReadingPaceTimer("restart_save_failed");
        requestUpdate();
        break;
      }
      activityManager.goToHotspotFileTransfer(epub ? epub->getPath() : "");
      break;
    case CrossPointSettings::LONG_MENU_TOGGLE_TILT_PAGE_TURN:
      if (halTiltSensor.isAvailable()) {
        SETTINGS.tiltPageTurn = SETTINGS.tiltPageTurn == CrossPointSettings::TILT_OFF ? CrossPointSettings::TILT_ON
                                                                                      : CrossPointSettings::TILT_OFF;
        saveGlobalSettingsPreservingBookOverrides();
        halTiltSensor.clearPendingEvents();
        showTiltPageTurnFeedback(SETTINGS.tiltPageTurn != CrossPointSettings::TILT_OFF);
        requestUpdate();
      }
      break;
    case CrossPointSettings::LONG_MENU_TOGGLE_DARK_MODE: {
      {
        RenderLock lock(*this);
        SETTINGS.screenInverted = !SETTINGS.screenInverted;
        saveGlobalSettingsPreservingBookOverrides();
      }
      requestUpdate();
      break;
    }
    case CrossPointSettings::LONG_MENU_ZOOM_IMAGE:
      openImageZoom();
      break;
    case CrossPointSettings::LONG_MENU_FOOTNOTES:
      executeFootnoteQuickAction();
      break;
    case CrossPointSettings::LONG_MENU_FILE_BROWSER:
      activityManager.goToFileBrowser(epub ? epub->getPath() : "");
      break;
    case CrossPointSettings::LONG_MENU_ROTATE_CCW:
    case CrossPointSettings::LONG_MENU_ROTATE_CW:
      handleTwoFingerRotation(action == CrossPointSettings::LONG_MENU_ROTATE_CW);
      break;
    case CrossPointSettings::LONG_MENU_ROTATE_FLIP:
      applyOrientation(ReaderUtils::flippedOrientation(SETTINGS.orientation));
      requestUpdate();
      break;
    case CrossPointSettings::LONG_MENU_TOGGLE_PAGE_TURN_GESTURES:
      handleGlobalPowerButtonAction(CrossPointSettings::TOGGLE_PAGE_TURN_GESTURES);
      break;
    case CrossPointSettings::LONG_MENU_SELECT_CHAPTER:
    case CrossPointSettings::LONG_MENU_SEARCH_BOOK:
      if (epub) {
        if (action == CrossPointSettings::LONG_MENU_SEARCH_BOOK) {
          // Direct shortcuts skip the drawer's catch-up. Save the visible passage as the search return point.
          RenderLock lock(*this);
          if (activeFootnotePreview || !pendingFootnotePreviewAnchor.empty() || searchPreview) break;
          if (relayoutWindow && !resolveRelayoutWindowForSave()) {
            requestUpdate();
            break;
          }
        }
        mappedInput.suppressNextConfirmRelease();
        suppressPowerShortcutRelease();
        onReaderMenuConfirm(action == CrossPointSettings::LONG_MENU_SEARCH_BOOK ? EpubReaderMenuAction::SEARCH_BOOK
                                                                                : EpubReaderMenuAction::SELECT_CHAPTER);
      }
      break;
    case CrossPointSettings::LONG_MENU_LIBRARY:
      activityManager.goToLibrary();
      break;
    case CrossPointSettings::LONG_MENU_CREATE_CLIPPING:
      startClipSelection();
      break;
    case CrossPointSettings::LONG_MENU_LOOKUP_WORD:
      if (epub && Dictionary::exists(epub->getCachePath().c_str())) {
        openWordSelect(dictionaryLookupFramebufferContainsPage);
      } else {
        drawToast(renderer, tr(STR_DICT_NO_DICT_SET));
        delay(1000);
        requestUpdate();
      }
      break;
    case CrossPointSettings::LONG_MENU_QUICK_ACTIONS:
      openQuickActionsPopup();
      break;
    case CrossPointSettings::LONG_MENU_QUICK_LOCK:
      handleGlobalPowerButtonAction(CrossPointSettings::SHORT_PWRBTN::QUICK_LOCK, quickLockTrigger);
      break;
    case CrossPointSettings::LONG_MENU_OFF:
    default:
      break;
  }
}

bool EpubReaderActivity::handleShortcutAction(const uint8_t rawAction, const bool fromTouch) {
  const auto action = static_cast<CrossPointSettings::SHORT_PWRBTN>(rawAction);
  switch (action) {
    case CrossPointSettings::SHORT_PWRBTN::IGNORE:
      return true;
    case CrossPointSettings::SHORT_PWRBTN::PAGE_TURN:
      requestManualPageTurn(true, fromTouch ? "home_touch" : "shortcut");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE:
      requestManualPageTurn(false, fromTouch ? "home_touch" : "shortcut");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::NEARBY_POSITION_SYNC:
      onReaderMenuConfirm(EpubReaderMenuAction::NEARBY_POSITION_SYNC);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CCW:
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CW:
      return handleTwoFingerRotation(action == CrossPointSettings::SHORT_PWRBTN::ROTATE_CW);
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_FLIP:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_ROTATE_FLIP);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SELECT_CHAPTER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SELECT_CHAPTER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SEARCH_BOOK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SEARCH_BOOK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FONT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CHANGE_FONT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_GUIDE_DOTS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_GUIDE_DOTS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FOCUS_READING:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_FOCUS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_BOOKMARK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_BOOKMARK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SYNC_PROGRESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SYNC_PROGRESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::MARK_FINISHED:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_MARK_FINISHED);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::READING_STATS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_READING_STATS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SCREENSHOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SCREENSHOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CYCLE_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CYCLE_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_TRANSFER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_TRANSFER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CALIBRE_WIRELESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CALIBRE_WIRELESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::JOIN_NETWORK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_JOIN_NETWORK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_HOTSPOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_HOTSPOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TILT_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_TILT_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_DARK_MODE:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_DARK_MODE);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ZOOM_IMAGE:
      openImageZoom();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FOOTNOTES:
      executeFootnoteQuickAction();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_BROWSER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_CLIPPING:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_CLIPPING);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LOOKUP_WORD:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_LOOKUP_WORD);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER:
      toggleHomeButtonInReader();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS:
      openQuickActionsPopup();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::BACK_HOME:
    case CrossPointSettings::SHORT_PWRBTN::HOME_READER:
      return dispatchShortcutAction(action);
    case CrossPointSettings::SHORT_PWRBTN::LIBRARY:
      return handleGlobalPowerButtonAction(action);
    case CrossPointSettings::SHORT_PWRBTN::QUICK_LOCK:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FRONTLIGHT:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_PAGE_TURN_GESTURES:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TOUCHSCREEN:
      return handleGlobalPowerButtonAction(action);
    case CrossPointSettings::SHORT_PWRBTN::SLEEP:
    case CrossPointSettings::SHORT_PWRBTN::SLEEP_ONLY:
    case CrossPointSettings::SHORT_PWRBTN::WAKE_ONLY:
    case CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH:
    case CrossPointSettings::SHORT_PWRBTN::SHORT_PWRBTN_COUNT:
      return false;
  }
  return false;
}

bool EpubReaderActivity::handleShortcutAction(const CrossPointSettings::SHORT_PWRBTN action) {
  if (action == CrossPointSettings::SHORT_PWRBTN::HOME_READER || action == CrossPointSettings::SHORT_PWRBTN::BACK_HOME)
    return dispatchShortcutAction(action);
  switch (action) {
    case CrossPointSettings::SHORT_PWRBTN::PAGE_TURN:
      requestManualPageTurn(true, "shortcut");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE:
      requestManualPageTurn(false, "shortcut");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::NEARBY_POSITION_SYNC:
      onReaderMenuConfirm(EpubReaderMenuAction::NEARBY_POSITION_SYNC);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CCW:
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CW:
      return handleTwoFingerRotation(action == CrossPointSettings::SHORT_PWRBTN::ROTATE_CW);
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_FLIP:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_ROTATE_FLIP);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SELECT_CHAPTER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SELECT_CHAPTER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SEARCH_BOOK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SEARCH_BOOK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FONT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CHANGE_FONT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_GUIDE_DOTS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_GUIDE_DOTS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FOCUS_READING:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_FOCUS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_BOOKMARK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_BOOKMARK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SYNC_PROGRESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SYNC_PROGRESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::MARK_FINISHED:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_MARK_FINISHED);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::READING_STATS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_READING_STATS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SCREENSHOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SCREENSHOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CYCLE_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CYCLE_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_TRANSFER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_TRANSFER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TILT_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_TILT_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_DARK_MODE:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_DARK_MODE);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_BROWSER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CALIBRE_WIRELESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CALIBRE_WIRELESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::JOIN_NETWORK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_JOIN_NETWORK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_HOTSPOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_HOTSPOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_CLIPPING:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_CLIPPING);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LOOKUP_WORD:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_LOOKUP_WORD);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ZOOM_IMAGE:
      openImageZoom();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FOOTNOTES:
      executeFootnoteQuickAction();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER:
      toggleHomeButtonInReader();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS:
      openQuickActionsPopup();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LIBRARY:
      return handleGlobalPowerButtonAction(action);
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FRONTLIGHT:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_PAGE_TURN_GESTURES:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TOUCHSCREEN:
      return handleGlobalPowerButtonAction(action);
    default:
      return false;
  }
}

void EpubReaderActivity::openQuickActionsPopup() {
  clearPendingManualPageTurns();
  QuickActions::showConfiguredPopup(
      quickActionsPopup, [this] { requestUpdate(); },
      [this](const auto action) {
        mappedInput.setReaderTouchscreenOverride(false);
        if (action == CrossPointSettings::SHORT_PWRBTN::LOOKUP_WORD) {
          // The popup was the most recent render, so word selection must redraw
          // the reader page instead of reusing the popup framebuffer.
          executeReaderQuickAction(CrossPointSettings::LONG_MENU_LOOKUP_WORD,
                                   /*dictionaryLookupFramebufferContainsPage=*/false);
          return;
        }
        if (action == CrossPointSettings::SHORT_PWRBTN::SYNC_PROGRESS) {
          onReaderMenuConfirm(EpubReaderMenuAction::SYNC);
          return;
        }
        dispatchShortcutAction(action);
      },
      [this](const auto action) {
        if (action == CrossPointSettings::SEARCH_BOOK) return !activeFootnotePreview && !searchPreview;
        return action != CrossPointSettings::SHORT_PWRBTN::READING_STATS || statsTrackingActive;
      });
  if (quickActionsPopup.isActive()) {
    mappedInput.setReaderTouchscreenOverride(true);
    quickActionsPopup.setCancelCallback([this] { mappedInput.setReaderTouchscreenOverride(false); });
  }
}

void EpubReaderActivity::openFootnoteSelect(const bool returnToReaderMenu, const bool suppressInitialPowerRelease) {
  std::vector<FootnoteEntry> notes;
  std::string singleNoteHref;
  std::unique_ptr<Page> page;
  FootnoteLinkTargets targets{};
  ReaderViewportLayout layout{};
  const int fontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
  {
    RenderLock lock(*this);
    // Cached page links include ordinary cross-references. Keep chapter links
    // tappable, but don't offer them through the Footnotes shortcut or picker.
    std::array<uint8_t, EPUB_MAX_FOOTNOTES_PER_PAGE> noteIndices{};
    size_t noteCount = 0;
    for (size_t i = 0; i < currentPageFootnotes.size() && noteCount < noteIndices.size(); ++i) {
      if (!isNavigationLink(currentPageFootnotes[i].href)) noteIndices[noteCount++] = static_cast<uint8_t>(i);
    }
    if (noteCount == 0) return;
    if (noteCount == 1) {
      singleNoteHref = currentPageFootnotes[noteIndices[0]].href;
    } else {
      notes.reserve(noteCount);
      for (size_t i = 0; i < noteCount; ++i) notes.push_back(currentPageFootnotes[noteIndices[i]]);
    }

    if (!notes.empty() && section) {
      page = section->loadPageFromSectionFile();
      if (page) {
        layout = computeReaderViewportLayout(renderer, automaticPageTurnActive);
        targets = buildFootnoteLinkTargets(*page, notes, renderer, fontId, layout.marginTop, layout.marginLeft);
      }
    }
  }
  if (!singleNoteHref.empty()) {
    navigateToHref(singleNoteHref, true);
    requestUpdate();
    return;
  }
  if (notes.empty()) return;
  if (suppressInitialPowerRelease) suppressPowerShortcutRelease();

  pauseReadingPaceTimer("footnotes");
  const auto onResult = [this, returnToReaderMenu](const ActivityResult& result) {
    if (result.isCancelled) {
      if (returnToReaderMenu) {
        openReaderMenu();
      } else {
        resumeReadingPaceTimer("footnotes_cancel");
        requestUpdate();
      }
      return;
    }
    const auto* selected = std::get_if<FootnoteResult>(&result.data);
    if (selected) {
      navigateToHref(selected->href, true);
    } else {
      resumeReadingPaceTimer("footnotes_invalid_result");
    }
    requestUpdate();
  };

  bool allTargetsVisible = page && notes.size() <= targets.size();
  if (allTargetsVisible) {
    for (size_t i = 0; i < notes.size(); ++i) {
      if (targets[i].width <= 0 || targets[i].height <= 0) {
        allTargetsVisible = false;
        break;
      }
    }
  }
  if (allTargetsVisible) {
    page->footnotes.swap(notes);
    auto selector = makeUniqueNoThrow<EpubReaderFootnoteSelectActivity>(renderer, mappedInput, std::move(page), targets,
                                                                        fontId, layout.marginLeft, layout.marginTop);
    if (selector) {
      startActivityForResult(std::move(selector), onResult);
      return;
    }
    page->footnotes.swap(notes);
    LOG_ERR("FNS", "OOM allocating footnote selector; falling back to list");
  }

  // Older or malformed page records can lack a drawable link ID. Keep every
  // destination reachable through the existing list in that case.
  auto list = makeUniqueNoThrow<EpubReaderFootnotesActivity>(renderer, mappedInput, notes);
  if (list) {
    startActivityForResult(std::move(list), onResult);
  } else {
    LOG_ERR("FNS", "OOM allocating footnote fallback list");
    if (returnToReaderMenu) {
      openReaderMenu();
    } else {
      resumeReadingPaceTimer("footnotes_alloc_failed");
      requestUpdate();
    }
  }
}

void EpubReaderActivity::executeFootnoteQuickAction(const bool suppressInitialPowerRelease) {
  clearPendingManualPageTurns();
  if (footnoteDepth > 0 && SETTINGS.pwrBtnFootnoteBack) {
    restoreSavedPosition();
    return;
  }
  openFootnoteSelect(false, suppressInitialPowerRelease);
}

bool EpubReaderActivity::executeShortPowerButtonAction() {
  if (!mappedInput.wasReleased(MappedInputManager::Button::Power) ||
      mappedInput.getPowerHeldTime() >= SETTINGS.getPowerButtonLongPressDuration()) {
    return false;
  }

  switch (SETTINGS.shortPwrBtn) {
    case CrossPointSettings::SHORT_PWRBTN::NEARBY_POSITION_SYNC:
      onReaderMenuConfirm(EpubReaderMenuAction::NEARBY_POSITION_SYNC);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CCW:
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CW:
      return handleTwoFingerRotation(SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::ROTATE_CW);
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_FLIP:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_ROTATE_FLIP);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SELECT_CHAPTER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SELECT_CHAPTER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SEARCH_BOOK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SEARCH_BOOK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FONT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CHANGE_FONT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_GUIDE_DOTS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_GUIDE_DOTS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FOCUS_READING:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_FOCUS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_BOOKMARK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_BOOKMARK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SYNC_PROGRESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SYNC_PROGRESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::MARK_FINISHED:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_MARK_FINISHED);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::READING_STATS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_READING_STATS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SCREENSHOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SCREENSHOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CYCLE_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CYCLE_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_TRANSFER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_TRANSFER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CALIBRE_WIRELESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CALIBRE_WIRELESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::JOIN_NETWORK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_JOIN_NETWORK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_HOTSPOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_HOTSPOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TILT_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_TILT_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_DARK_MODE:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_DARK_MODE);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ZOOM_IMAGE:
      openImageZoom();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FOOTNOTES:
      executeFootnoteQuickAction();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_BROWSER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_CLIPPING:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_CLIPPING);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LOOKUP_WORD:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_LOOKUP_WORD);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER:
      toggleHomeButtonInReader();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS:
      openQuickActionsPopup();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LIBRARY:
      return handleGlobalPowerButtonAction(static_cast<CrossPointSettings::SHORT_PWRBTN>(SETTINGS.shortPwrBtn));
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FRONTLIGHT:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_PAGE_TURN_GESTURES:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TOUCHSCREEN:
      // The global dispatcher pauses briefly after wake, so retain the reader
      // fallback for that first release and use the configured short action.
      return handleGlobalPowerButtonAction(static_cast<CrossPointSettings::SHORT_PWRBTN>(SETTINGS.shortPwrBtn));
    default:
      return false;
  }
}

bool EpubReaderActivity::consumeLongPowerButtonRelease() {
  if (!longPowerButtonHandled) {
    return false;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Power) ||
      !mappedInput.isPressed(MappedInputManager::Button::Power)) {
    longPowerButtonHandled = false;
    return true;
  }

  return false;
}

bool EpubReaderActivity::consumeLongPowerButtonHold() {
  if (longPowerButtonHandled || !mappedInput.isPressed(MappedInputManager::Button::Power) ||
      mappedInput.getPowerHeldTime() < SETTINGS.getPowerButtonLongPressDuration()) {
    return false;
  }

  longPowerButtonHandled = true;
  return true;
}

bool EpubReaderActivity::executeLongPowerButtonAction() {
  if ((SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::PAGE_TURN ||
       SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE) ||
      !consumeLongPowerButtonHold()) {
    return false;
  }

  switch (SETTINGS.longPwrBtn) {
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CCW:
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_CW:
      return handleTwoFingerRotation(SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::ROTATE_CW);
    case CrossPointSettings::SHORT_PWRBTN::ROTATE_FLIP:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_ROTATE_FLIP);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SELECT_CHAPTER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SELECT_CHAPTER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SEARCH_BOOK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SEARCH_BOOK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FONT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CHANGE_FONT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_GUIDE_DOTS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_GUIDE_DOTS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FOCUS_READING:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_FOCUS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_BOOKMARK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_BOOKMARK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SYNC_PROGRESS:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SYNC_PROGRESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::NEARBY_POSITION_SYNC:
      mappedInput.suppressNextPowerConfirmRelease();
      onReaderMenuConfirm(EpubReaderMenuAction::NEARBY_POSITION_SYNC);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::MARK_FINISHED:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_MARK_FINISHED);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::READING_STATS:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_READING_STATS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::SCREENSHOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_SCREENSHOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CYCLE_PAGE_TURN:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CYCLE_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_TRANSFER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_TRANSFER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CALIBRE_WIRELESS:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CALIBRE_WIRELESS);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::JOIN_NETWORK:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_JOIN_NETWORK);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_HOTSPOT:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_HOTSPOT);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TILT_PAGE_TURN:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_TILT_PAGE_TURN);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_DARK_MODE:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_TOGGLE_DARK_MODE);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::ZOOM_IMAGE:
      openImageZoom();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FOOTNOTES:
      executeFootnoteQuickAction(/*suppressInitialPowerRelease=*/true);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER:
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_FILE_BROWSER);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_CLIPPING:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_CREATE_CLIPPING);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LOOKUP_WORD:
      mappedInput.suppressNextPowerConfirmRelease();
      executeReaderQuickAction(CrossPointSettings::LONG_MENU_LOOKUP_WORD);
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER:
      toggleHomeButtonInReader();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS:
      openQuickActionsPopup();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LIBRARY:
      return handleGlobalPowerButtonAction(static_cast<CrossPointSettings::SHORT_PWRBTN>(SETTINGS.longPwrBtn));
    default:
      return false;
  }
}

void EpubReaderActivity::suppressPowerShortcutRelease() {
  mappedInput.suppressNextPowerRelease();
  mappedInput.suppressNextPowerConfirmRelease();
}

bool EpubReaderActivity::setBookCompleted(bool isCompleted) {
  if (stats.isCompleted == isCompleted) {
    return true;
  }

  stats.setCompleted(isCompleted);
  if (isCompleted) {
    completionPromptShown = true;
    if (SETTINGS.removeReadBooksFromRecents) {
      removeRecentBookEntry();
    }
    if (SETTINGS.moveFinishedToReadFolder && !isInReadFolder(epub->getPath())) {
      pendingReadFolderMove = true;
    }
  } else {
    if (SETTINGS.removeReadBooksFromRecents) {
      updateRecentBookEntry();
    }
    recentsEntryRemoved = false;
    pendingReadFolderMove = false;
  }
  refreshCachedTimeLeftEstimate();
  if (!stats.save(epub->getCachePath())) return false;
  pendingSync.mark(epub->getPath(), SyncPending::STATS_BIT);
  BookSyncFile::onFinishedChanged(epub->getPath(), isCompleted);
  if (statsTrackingActive) {
    if (isCompleted) {
      globalStats.get().completedBooks++;
    } else if (globalStats.get().completedBooks > 0) {
      globalStats.get().completedBooks--;
    }
    globalStats.get().save();
  }
  return true;
}

void EpubReaderActivity::showCompletedFeedback(bool isCompleted) {
  completedFeedbackIsFinished = isCompleted;
  pendingCompletedFeedback = true;
  completedFeedbackShowTime = millis();
}

void EpubReaderActivity::showTiltPageTurnFeedback(bool enabled) {
  tiltPageTurnFeedbackEnabled = enabled;
  homeButtonInReaderFeedback = false;
  pendingTiltPageTurnFeedback = true;
  tiltPageTurnFeedbackShowTime = millis();
}

void EpubReaderActivity::toggleHomeButtonInReader() {
  if (!gpio.hasHomeKey()) return;
  SETTINGS.homeButtonInReaderEnabled = SETTINGS.homeButtonInReaderEnabled ? 0 : 1;
  if (!saveGlobalSettingsPreservingBookOverrides()) {
    LOG_ERR("ERS", "Failed to save Home button reader setting");
  }
  tiltPageTurnFeedbackEnabled = SETTINGS.homeButtonInReaderEnabled;
  homeButtonInReaderFeedback = true;
  pendingTiltPageTurnFeedback = true;
  tiltPageTurnFeedbackShowTime = millis();
  requestUpdate();
}

void EpubReaderActivity::showRenderModeToast(const uint8_t renderMode) {
  if (normalizeRenderMode(renderMode) == EpubRenderMode::CrossInkDefault) {
    return;
  }
  renderModeToastMode = normalizeRenderModeRaw(renderMode);
  pendingRenderModeToast = true;
  pendingSafeModeToast = false;
  renderModeToastShown = true;
  renderModeToastShowTime = millis();
}

void EpubReaderActivity::showSafeModeToast() {
  pendingSafeModeToast = true;
  pendingRenderModeToast = false;
  safeModeToastShown = true;
  renderModeToastShown = true;
  renderModeToastShowTime = millis();
}

bool EpubReaderActivity::storeRenderModeToastRegion(const char* msg) {
  renderModeToastRegionSaved = false;
  const ToastRect toast = computeToastRect(renderer, msg);
  const size_t needed = renderer.getRegionByteSize(toast.x, toast.y, toast.w, toast.h);
  if (needed == 0) {
    return false;
  }
  if (!renderModeToastRegionBuffer || renderModeToastRegionBufferSize < needed) {
    renderModeToastRegionBuffer = makeUniqueNoThrow<uint8_t[]>(needed);
    if (!renderModeToastRegionBuffer) {
      renderModeToastRegionBufferSize = 0;
      LOG_ERR("ERS", "OOM: render-mode toast region backup (%u bytes)", static_cast<unsigned>(needed));
      return false;
    }
    renderModeToastRegionBufferSize = needed;
  }
  if (!renderer.copyRegionToBuffer(toast.x, toast.y, toast.w, toast.h, renderModeToastRegionBuffer.get(),
                                   renderModeToastRegionBufferSize)) {
    return false;
  }
  renderModeToastRegion = toast;
  renderModeToastRegionSaved = true;
  return true;
}

void EpubReaderActivity::drawRenderModeToastBuffer(const char* msg) {
  storeRenderModeToastRegion(msg);
  drawToastBuffer(renderer, msg);
}

bool EpubReaderActivity::restoreRenderModeToastRegion() {
  if (!renderModeToastRegionSaved || !renderModeToastRegionBuffer) {
    return false;
  }
#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
  if (presentedPageUsesGrayscale && renderer.isDisplayInverted()) {
    renderModeToastRegionSaved = false;
    renderModeToastRegionBuffer.reset();
    renderModeToastRegionBufferSize = 0;
    return false;  // Repaint the page with grayscale, not just the BW baseline.
  }
#endif
  const bool restored = renderer.copyBufferToRegion(renderModeToastRegion.x, renderModeToastRegion.y,
                                                    renderModeToastRegion.w, renderModeToastRegion.h,
                                                    renderModeToastRegionBuffer.get(), renderModeToastRegionBufferSize);
  renderModeToastRegionSaved = false;
  renderModeToastRegionBuffer.reset();
  renderModeToastRegionBufferSize = 0;
  if (!restored) {
    return false;
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  return true;
}

void EpubReaderActivity::applyOrientation(const uint8_t orientation) {
  const auto targetOrientation = ReaderUtils::toRendererOrientation(orientation);
  const bool settingsChanged = SETTINGS.orientation != orientation;
  const bool rendererChanged = renderer.getOrientation() != targetOrientation;

  // No-op only when both the persisted setting and the live renderer already match.
  if (!settingsChanged && !rendererChanged) {
    return;
  }

  clearPendingManualPageTurns();

  {
    RenderLock lock(*this);

    // Preserve current reading position only when we need a live re-layout.
    if (rendererChanged && section) {
      prepareCurrentSectionForRelayout();
    }

    if (settingsChanged) {
      // Persist the selection for this book without changing global reader defaults.
      SETTINGS.orientation = orientation;
      saveCurrentBookReaderSettings();
    }

    if (rendererChanged) {
      // Update renderer orientation to match the new logical coordinate system.
      renderer.setOrientation(targetOrientation);

      // Reset section to force re-layout in the new orientation.
      section.reset();
    }
  }
}

uint16_t EpubReaderActivity::getAutoPageTurnIntervalSeconds() const {
  if (lastAutoPageTurnIntervalSeconds == 0) {
    return DEFAULT_AUTO_PAGE_TURN_INTERVAL_S;
  }
  return clampAutoPageTurnIntervalSeconds(lastAutoPageTurnIntervalSeconds);
}

void EpubReaderActivity::setAutoPageTurnIntervalSeconds(uint16_t seconds) {
  clearPendingManualPageTurns();
  if (seconds == 0) {
    automaticPageTurnActive = false;
    resumeReadingPaceTimer("auto_turn_off");
    requestUpdate();
    return;
  }

  seconds = clampAutoPageTurnIntervalSeconds(seconds);
  lastAutoPageTurnIntervalSeconds = seconds;
  bookHasAutoPageTurnInterval = true;
  if (epub) {
    BookReaderSettingsData data = loadBookReaderSettingsFile(epub->getCachePath());
    data.hasAutoPageTurnInterval = true;
    data.autoPageTurnSeconds = seconds;
    if (saveBookReaderSettingsFile(epub->getCachePath(), data)) {
      initialBookReaderSettings.hasAutoPageTurnInterval = true;
      initialBookReaderSettings.autoPageTurnSeconds = seconds;
    }
  }
  lastPageTurnTime = millis();
  autoPageTurnDwell.noteTouch(lastPageTurnTime);
  pageTurnDuration = static_cast<unsigned long>(seconds) * 1000UL;
  automaticPageTurnActive = true;

  // Reserve a text lane for the auto-turn label when the configured bottom bar has none.
  if (!ReaderUtils::bottomStatusBarHasTextLane()) {
    // Preserve current reading position so we can restore after reflow.
    RenderLock lock(*this);
    prepareCurrentSectionForRelayout();
    section.reset();
  }
}

bool EpubReaderActivity::handleEndOfBookPageTurn(const bool isForwardTurn) {
  if (!epub || currentSpineIndex <= 0 || currentSpineIndex < epub->getSpineItemsCount()) return false;

  RenderLock lock(*this);
  clearPendingManualPageTurns();
  // The suggestion menu owns navigation until it is dismissed.
  if (endOfBookOptions && endOfBookOptions->menuActive()) return true;

  if (isForwardTurn) {
    onGoHome();
  } else {
    currentSpineIndex = epub->getSpineItemsCount() - 1;
    nextPageNumber = 0;
    pendingPageJump = std::numeric_limits<uint16_t>::max();
#if CROSSINK_SCALABLE_FONTS
    idleTtfLookahead.noteTurn(false, currentSpineIndex, -1);
#endif
    requestUpdate();
  }
  return true;
}

void EpubReaderActivity::requestManualPageTurn(const bool isForwardTurn, const char* source) {
  if (handleEndOfBookPageTurn(isForwardTurn)) return;
  finishManualPageTurnBrakeIfReady();
  const ManualPageTurnRequest request{isForwardTurn, source};
  if (pendingManualPageTurns.dispatchedDirectionOpposes(isForwardTurn)) {
    // The previous turn has already changed the page but is still rendering.
    // Queue the reversal so it executes once the render lock is released.
    pendingManualPageTurns.queueReversalOfDispatched(request);
    queuedTurnRendering.cancelDeferred();
    return;
  }
  const auto enqueueManualTurn = [this, request]() {
    if (pendingManualPageTurns.enqueue(request) == ManualPageTurnQueue::EnqueueResult::Cancelled) {
      // A reversal needs a redraw only if the render task already committed to
      // deferring quality work for the page that has now become final again.
      if (queuedTurnRendering.cancelDeferred()) {
        requestUpdate();
      }
    }
  };
  if (pendingManualPageTurns.hasPending()) {
    enqueueManualTurn();
    return;
  }

  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock()) {
    enqueueManualTurn();
    return;
  }
  if (!section || (section->isBuilding() && pendingRelayoutReposition) ||
      (millis() - lastPageTurnTime) < MIN_MANUAL_PAGE_TURN_GAP_MS) {
    enqueueManualTurn();
    if (!section && activityManager.canUpdateBackdropInPlace()) requestUpdate();
    return;
  }

  pageTurn(lock, isForwardTurn, source);
}

bool EpubReaderActivity::drainPendingManualPageTurn() {
  finishManualPageTurnBrakeIfReady();
  if (!pendingManualPageTurns.hasPending() || (millis() - lastPageTurnTime) < MIN_MANUAL_PAGE_TURN_GAP_MS) {
    return false;
  }

  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock()) return false;
  if (!section) {
    // Keep the turn across a scheduled render, including SD retries. If the
    // last render ended with an error and no retry, discard the stale turn.
    if (activityManager.canUpdateBackdropInPlace()) clearPendingManualPageTurns(/*requestRecoveryRedraw=*/false);
    return false;
  }
  if (section->isBuilding() && pendingRelayoutReposition) return false;

  ManualPageTurnRequest request;
  if (!pendingManualPageTurns.takeNext(request)) return false;
  if (request.isForward) cancelSilentNextChapterPrefetchForForwardTurn();
  // This successor replaces the currently displayed page, so a prior deferred
  // quality pass no longer needs recovery.
  queuedTurnRendering.clear();
  pendingManualPageTurns.markDispatched(request);
  pageTurn(lock, request.isForward, request.source);
  return true;
}

void EpubReaderActivity::clearPendingManualPageTurns(const bool requestRecoveryRedraw) {
  pendingManualPageTurns.clear();
#if CROSSINK_APP_CAP_TOUCH
  deferredFootnoteTap.reset();
#endif
  if (queuedTurnRendering.cancelDeferred() && requestRecoveryRedraw) {
    requestUpdate();
  }
}

void EpubReaderActivity::finishManualPageTurnBrakeIfReady() {
  if (pendingManualPageTurns.hasDispatched() && !RenderLock::peek() &&
      (millis() - lastPageTurnTime) >= MIN_MANUAL_PAGE_TURN_GAP_MS) {
    pendingManualPageTurns.finishDispatched();
  }
}

void EpubReaderActivity::cancelSilentNextChapterPrefetchForForwardTurn() {
  if (!silentPrefetchBuildActive.load(std::memory_order_relaxed)) return;

  // The visible turn takes precedence over speculative next-chapter indexing.
  // The prefetch build sees this at its next parser checkpoint and leaves no
  // partial .bin behind.
  silentPrefetchCancelRequested.store(true, std::memory_order_relaxed);
  LOG_DBG("ERS", "Forward page turn requested while silent next-chapter indexing is busy; cancelling prefetch");
}

bool EpubReaderActivity::isAtBookStart() const {
  return !activeFootnotePreview && section && currentSpineIndex == 0 && section->currentPage == 0;
}

void EpubReaderActivity::pageTurn(RenderLock& lock, bool isForwardTurn, const char* source) {
  if (searchPreview) endSearchPreview();
  if (!activeFootnotePreview) statusBarRelayoutOffset.reset();
  if (!isForwardTurn && isAtBookStart()) {
    clearPendingManualPageTurns();
    return;
  }
  pageLoadRetryCount = 0;
  const bool manual = source && strcmp(source, "auto") != 0;
  const auto hapticInput =
      !manual ? haptic_feedback::PageInput::Automatic
      : (strcmp(source, "touch") == 0 || strcmp(source, "front_touch") == 0 || strcmp(source, "home_touch") == 0)
          ? haptic_feedback::PageInput::Touch
          : haptic_feedback::PageInput::Mechanical;
#if CROSSINK_EPUB_PRERENDER
  prerenderTurnDirection = 0;
#endif
  if (activeFootnotePreview) {
    const int oldPage = section ? section->currentPage : -1;
    if (isForwardTurn) {
      if (section && section->currentPage < section->pageCount - 1) {
        section->currentPage++;
      }
    } else {
      armReadingPaceWarmup("preview_back_page");
      if (section && section->currentPage > 0) {
        section->currentPage--;
      } else if (source && strcmp(source, "touch") == 0) {
        lock.unlock();
        restoreSavedPosition();
        return;
      }
    }
    if (section && section->currentPage != oldPage) haptic_feedback::pageTurn(hapticInput);
    lastPageTurnTime = millis();
    requestUpdate();
    return;
  }
  if (isForwardTurn) {
    refreshBookPageEstimate();
    const bool hadStablePosition =
        hasStableTextPosition && stableTextSpine == currentSpineIndex && stableTextPage == section->currentPage;
    const double stableStart = stableTextPosition;
    const bool paceWarmup = paceSampleWarmupPending;
    uint32_t forwardReadSeconds = 0;
    const bool shouldRecordForwardRead = forwardPageReadElapsed(forwardReadSeconds, source);
    const bool hasPresentedText =
        section && lastPresentedSpine == currentSpineIndex && lastPresentedPage == section->currentPage;
    if (statsTrackingActive && manual && hasPresentedText && shouldRecordForwardRead &&
        forwardReadSeconds >= MIN_READING_PACE_SAMPLE_SECONDS &&
        forwardReadSeconds <= SETTINGS.getReadingIdleTimeThresholdSeconds()) {
      // WPM includes chapter-ending pages. Its warm-up must not depend on
      // the page-based ETA accepting a sample from the same turn.
      if (!readingSpeedWarmupPending) {
        stats.readingSpeed.record(readingSpeedPageWords.words, forwardReadSeconds);
        sessionReadingSpeed.record(readingSpeedPageWords.words, forwardReadSeconds);
      }
      readingSpeedWarmupPending = false;
    }
    recordCurrentPageReadingTime(source, /*deferStorage=*/true);
    const bool exitingChapter =
        section && !section->isBuilding() && section->pageCount > 0 && section->currentPage >= section->pageCount - 1;
    readingSpeedContinuation = hasPresentedText && !exitingChapter && readingSpeedPageWords.endsWithInsertedHyphen;
    // Advance within the section while there are (or may still be) more pages: either a built
    // page ahead, or the section is still building (windowed), in which case more pages exist
    // beyond the current watermark and render()'s ensure-built pump will lay them out. Only when
    // the section is fully built AND we're on its last page do we move to the next spine -- using
    // the live pageCount alone would mistake the build watermark for the end of a giant spine.
    if (section->currentPage < section->pageCount - 1 || section->isBuilding() || section->isPartial()) {
      section->currentPage++;
#if CROSSINK_EPUB_PRERENDER
      prerenderTurnDirection = 1;
#endif
    } else {
      if (shouldQueueCompletionPromptOnChapterExit()) {
        clearPendingManualPageTurns();
        completionPromptQueued = true;
        requestUpdate();
        return;
      }

      nextPageNumber = 0;
      currentSpineIndex++;
      section.reset();
    }
    hasStableTextPosition = false;
    pendingStableReadSeconds = 0;
    if (hadStablePosition && shouldRecordForwardRead && !paceWarmup &&
        forwardReadSeconds >= MIN_READING_PACE_SAMPLE_SECONDS &&
        forwardReadSeconds <= SETTINGS.getReadingIdleTimeThresholdSeconds()) {
      pendingStableReadStart = stableStart;
      pendingStableReadSeconds = forwardReadSeconds;
      pendingStableReadSpine = currentSpineIndex;
      pendingStableReadPage = section ? section->currentPage : nextPageNumber;
    }
    pluginEvents.noteTurn(true);
    if (shouldRecordForwardRead) {
      if (!exitingChapter) {
        recordForwardPagePaceSample(forwardReadSeconds, source);
      }
      if (statsTrackingActive) {
        stats.totalPagesTurned++;
        globalStats.get().totalPagesTurned++;
      }
    }
  } else {
    recordCurrentPageReadingTime(source, /*deferStorage=*/true);
    pluginEvents.noteTurn(false);
    hasStableTextPosition = false;
    pendingStableReadSeconds = 0;
    armReadingPaceWarmup("back_page");
    if (section->currentPage > 0) {
      section->currentPage--;
#if CROSSINK_EPUB_PRERENDER
      prerenderTurnDirection = -1;
#endif
    } else if (currentSpineIndex > 0) {
      nextPageNumber = 0;
      pendingPageJump = std::numeric_limits<uint16_t>::max();
      currentSpineIndex--;
      section.reset();
    }
  }
  haptic_feedback::pageTurn(hapticInput);
#if CROSSINK_SCALABLE_FONTS
  idleTtfLookahead.noteTurn(isForwardTurn, currentSpineIndex, section ? section->currentPage : -1);
#endif
  lastPageTurnTime = millis();
  requestUpdate();
}

// TODO: Failure handling
void EpubReaderActivity::render(RenderLock&& lock) {
#if CROSSINK_EPUB_PRERENDER
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  idlePrerender.reset();
  if (!prerenderTurnDirection || !section) textHistory.clear();
#endif
  // Drop speculative data before a relayout, chapter change or other redraw.
  if (!prerenderTurnDirection || !section) {
    preparedPageData.reset();
    preparedTextPage.reset();
  }
#endif
  relayoutWindowExitPendingPaint = false;
  suspendNextChapterBuild();
  idleChapterWork.store(IdleChapterWork::None, std::memory_order_relaxed);
  chapterCountRefreshPending = false;
#if CROSSINK_SCALABLE_FONTS
  idleTtfReady.store(false, std::memory_order_relaxed);
  idleTtfJob.reset();
#endif
  // Also drain on error/end screens and early returns, while the render lock
  // still protects the session. Normal pages drain before starting their timer.
  struct FlushStatsOnReturn {
    EpubReaderActivity& reader;
    ~FlushStatsOnReturn() {
      reader.drawerLayout.reset();
      reader.flushDrawerSave();
      reader.flushDeferredReadingStats(false);
    }
  } flushStats{*this};

#if CROSSINK_SCALABLE_FONTS
  if (epub)
    bookFontSystem.ensure(
        *epub, renderer,
        SETTINGS.readerRenderSpec(0, 0, static_cast<EpubRenderMode>(SETTINGS.epubRenderMode)).publisherFonts !=
            PublisherFonts::Off);
#endif
  // The render task now owns the mutex requested by the input action. Background
  // indexing may resume only after this render releases it.
  backgroundBuildYieldForInput.store(false, std::memory_order_relaxed);
  if (!epub) {
    return;
  }
  // A dictionary swap can restore fewer optional SD sizes under low memory.
  // Its new identity invalidates disk caches; reconcile the live section too.
  // A registered built-in safe-mode fallback remains usable.
  if (section && activeSectionFontId && !renderer.getFontMap().count(activeSectionFontId)) {
    // The word picker no longer owns memory once its parent renders again.
    // Retry here under the render lock: a queued redraw can beat the return callback.
    sdFontSystem.retryReaderBitmapLayout(renderer, activeSectionFontId);
    if (!renderer.getFontMap().count(activeSectionFontId)) {
      LOG_INF("ERS", "Reader font set changed; rebuilding section at the current position");
      prepareCurrentSectionForRelayout();
      section.reset();
      activeSectionFontId = 0;
    }
  }
  if (renderQuickActionsPopup()) {
    return;
  }

  // Quick Actions overlays the current page. Keep its image targets until a new page is rendered.
  lastPresentedPage = -1;
  lastPresentedFittedSpacing = 0;
#if CROSSINK_APP_CAP_TOUCH
  ++footnoteTouchFrame;
  imageTargets.clear();
#else
  largestImage.reset();
#endif

  const auto showPendingSyncSaveError = [this]() {
    const auto error = pendingSyncSaveError.exchange(NO_PENDING_SAVE_ERROR, std::memory_order_relaxed);
    if (error == NO_PENDING_SAVE_ERROR) return;
    lastPresentedPage = -1;
    GUI.drawPopup(renderer, I18n::getInstance().get(static_cast<StrId>(error)));
  };

  const auto queueLowMemoryLayoutAlert = [this](const bool goHomeOnBack) {
    snprintf(APP_STATE.pendingAlertTitle, sizeof(APP_STATE.pendingAlertTitle), "%s", tr(STR_EPUB_LAYOUT_MEMORY_TITLE));
    snprintf(APP_STATE.pendingAlertBody, sizeof(APP_STATE.pendingAlertBody), "%s", tr(STR_EPUB_LAYOUT_MEMORY_BODY));
    APP_STATE.pendingAlertGoHomeOnBack.store(goHomeOnBack, std::memory_order_relaxed);
    APP_STATE.hasPendingAlert.store(true, std::memory_order_release);
  };

  const auto showLowMemoryLayoutError = [this, &queueLowMemoryLayoutAlert]() {
    openingFeedback.finish();
    queueLowMemoryLayoutAlert(true);
    GUI.drawPopup(renderer, tr(STR_EPUB_LAYOUT_MEMORY_TITLE));
  };

  // A section build failure (e.g. an invalid/corrupt EPUB that fails XML parsing) leaves the
  // "Indexing" popup on screen with no way forward. Surface an explicit error instead of hanging.
  // clearScreen first so the error popup doesn't overlay the stale "Indexing" popup.
  const auto showBuildError = [this]() {
    openingFeedback.finish();
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    GUI.drawPopup(renderer, tr(STR_INDEX_FAILED));
    pageBufferStale.store(false, std::memory_order_relaxed);
    automaticPageTurnActive = false;
  };

  const auto showPageLoadError = [this, &showPendingSyncSaveError]() {
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    openingFeedback.finish();
    renderer.drawCenteredText(UI_12_FONT_ID, ReaderUtils::messageCenterY(renderer), tr(STR_PAGE_LOAD_ERROR),
                              ReaderUtils::readerForegroundBlack(), EpdFontFamily::BOLD);
    renderStatusBar();
    renderer.displayBuffer();
    pageBufferStale.store(false, std::memory_order_relaxed);
    automaticPageTurnActive = false;
    showPendingSyncSaveError();
  };

  const auto showIndexingPopup = [this]() {
    // drawPopup() already refreshes the panel with a FAST waveform. A second
    // refresh of the identical frame cost ~0.55-0.7 s before every index build.
    const bool delayedFirstOpen = openingFeedback.defersFirstOpenWork();
    if (openingFeedback.showIndexing(renderer) || !delayedFirstOpen) pagesUntilFullRefresh = 1;
  };

  bool buildCancelledForBack = false;
  const auto cancelBuildForBack = [this, &buildCancelledForBack]() {
    if (!sectionBuildCancelRequested.load(std::memory_order_relaxed)) {
      return false;
    }
    if (section && section->isBuilding()) {
      section->suspendBuild();
      if (section->isPartial()) sectionCacheRepair.markCommitted(currentSpineIndex);
    }
    buildCancelledForBack = true;
    automaticPageTurnActive = false;
    LOG_DBG("ERS", "EPUB section build cancelled by Back");
    return true;
  };

  // A freshly restarted reader has a less fragmented heap than one that has just
  // built and displayed several pages. Try that once before changing layout modes;
  // the RTC token marks the resumed attempt so it proceeds through the fallbacks.
  const auto restartForLowMemoryLayout = [this](const int targetPage, const int savedPage, const int pageCount,
                                                const char* stage) {
    if (lowMemoryPartialRestartAttempted || targetPage < 0 || targetPage >= std::numeric_limits<uint16_t>::max() ||
        currentSpineIndex < 0 || currentSpineIndex > std::numeric_limits<uint16_t>::max()) {
      return false;
    }
    LOG_ERR("ERS", "Low heap during %s; silent restarting to retry page %d (spine=%d)", stage, targetPage,
            currentSpineIndex);
    if (!saveProgress(currentSpineIndex, std::max(0, savedPage), std::max(0, pageCount))) {
      LOG_ERR("ERS", "Skipping silent restart because progress save failed");
      return false;
    }
    if (!checkpointReadingStatsBeforeRestart()) {
      LOG_ERR("ERS", "Skipping silent restart because reading stats could not be saved");
      return false;
    }
    armSilentRestartReaderPageBuild(epub->getPath(), static_cast<uint16_t>(currentSpineIndex),
                                    static_cast<uint16_t>(targetPage), automaticPageTurnActive);
    lowMemoryPartialRestartAttempted = true;
    return silentRestartToReader();
  };

  // edge case handling for sub-zero spine index
  if (currentSpineIndex < 0) {
    currentSpineIndex = 0;
  }
  // based bounds of book, show end of book screen
  if (currentSpineIndex > epub->getSpineItemsCount()) {
    currentSpineIndex = epub->getSpineItemsCount();
  }
  sectionCacheRepair.resetForSpine(currentSpineIndex);
  if (sectionCacheRepair.hasFailed(currentSpineIndex)) {
    showPageLoadError();
    return;
  }

  // Show end of book screen
  if (currentSpineIndex == epub->getSpineItemsCount()) {
    if (!endOfBookOptions) {
      endOfBookOptions = makeUniqueNoThrow<EndOfBookOptions>(renderer);
      if (!endOfBookOptions) {
        LOG_ERR("ERS", "OOM: EndOfBookOptions (%u bytes)", static_cast<unsigned>(sizeof(EndOfBookOptions)));
      }
    }
    renderer.clearScreen();
    if (endOfBookOptions) {
      endOfBookOptions->loadOnce(epub->getPath());
      endOfBookMenuActive.store(endOfBookOptions->menuActive(), std::memory_order_relaxed);
      mappedInput.setMenuMode(endOfBookOptions->menuActive());
      endOfBookOptions->render(renderer, mappedInput);
    }
    openingFeedback.finish();
    renderer.displayBuffer();
    pageBufferStale.store(false, std::memory_order_relaxed);
    automaticPageTurnActive = false;
    showPendingSyncSaveError();
    return;
  }

  const ReaderViewportLayout layout = computeReaderViewportLayout(
      renderer, automaticPageTurnActive, activeFootnotePreview || !pendingFootnotePreviewAnchor.empty());
  const uint16_t viewportWidth = layout.viewportWidth;
  const uint16_t viewportHeight = layout.viewportHeight;
  buildViewportWidth = viewportWidth;
  buildViewportHeight = viewportHeight;

  if (relayoutWindow) {
    const auto mode = normalizeRenderMode(SETTINGS.epubRenderMode);
    const auto spec = readerRenderSpecForProfile(SETTINGS.getReaderFontId(), viewportWidth, viewportHeight,
                                                 buildProfileForRenderMode(mode));
    if (readerRenderSpecSignature(spec) == readerRenderSpecSignature(relayoutWindow->spec) && renderRelayoutWindow()) {
      showPendingSyncSaveError();
      return;
    }
    discardRelayoutWindow(false);
  }

  bool resumeUsingMatchingCache = false;
  if (!section) {
    if (!activeFootnotePreview && pendingFootnotePreviewAnchor.empty())
      syncPageReadingPaceLayout(viewportWidth, viewportHeight);
    preparedNextSpineIndex = -1;
    nextChapterBuildAttempted = false;
    nextChapterSiblingSpine = -1;
    chapterSiblingCountChanged = false;
    // Section loading/indexing can need a large contiguous block. Return the
    // render-only strip before starting that work.
    releaseGrayscaleStripScratch();
    const auto filepath = epub->getSpineItem(currentSpineIndex).href;
    LOG_DBG("ERS", "Loading file: %s, index: %d (free=%u, maxAlloc=%u)", filepath.c_str(), currentSpineIndex,
            ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    const int readerFontId = SETTINGS.getReaderFontId();
    const EpubRenderMode selectedRenderMode = normalizeRenderMode(SETTINGS.epubRenderMode);
    const bool fullSectionIndexing = SETTINGS.indexingMethod == CrossPointSettings::INDEXING_FULL_SECTION;
    EpubRenderMode usedRenderMode = selectedRenderMode;
    const bool buildingContentsPreview = contentsLinkPreview.load();
    const bool buildingFootnotePreview = buildingContentsPreview || !pendingFootnotePreviewAnchor.empty();
    const bool forceCacheRepair = sectionCacheRepair.shouldBypassCache(currentSpineIndex);
    bool loadedSection = false;
    bool layoutMismatch = false;
    bool safeModeBuildSucceeded = false;
    partialRebuildStartFailed = false;
    partialRebuildAbortedForLowMemory = false;
    auto loadSectionWithFont = [&](const int fontId, const EpubRenderMode renderMode) {
      if (forceCacheRepair) {
        // The section header can be valid while a page payload is permanently
        // damaged. Skip it and rebuild from the retained XHTML source.
        LOG_INF("ERS", "Rebuilding damaged section cache from XHTML (spine=%d)", currentSpineIndex);
        activeSectionFontId = fontId;
        usedRenderMode = renderMode;
        return false;
      }
      const std::string cacheSuffix =
          buildingContentsPreview   ? std::string(sectionCacheSuffixForRenderMode(renderMode)) + "_contents"
          : buildingFootnotePreview ? footnotePreviewCacheSuffix(renderMode, pendingFootnotePreviewAnchor)
                                    : std::string(sectionCacheSuffixForRenderMode(renderMode));
      section = makeUniqueNoThrow<Section>(epub, currentSpineIndex, renderer, cacheSuffix.c_str());
      if (!section) {
        LOG_ERR("ERS", "Failed to allocate section for spine %d (font=%d, free=%u, maxAlloc=%u)", currentSpineIndex,
                fontId, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
        return false;
      }
      const ReaderRenderSpec spec =
          readerRenderSpecForProfile(fontId, viewportWidth, viewportHeight, buildProfileForRenderMode(renderMode));
      if (!section->loadSectionFile(spec, &layoutMismatch)) {
        if (layoutMismatch && hasIndexingPsram && pendingSavedPositionResume && cachedVisibleTextOffset &&
            cachedSpineIndex == currentSpineIndex && cachedChapterPageNumber >= 4 && !fullSectionIndexing &&
            !firstOpenPagePresented.load(std::memory_order_acquire)) {
          relayoutWindowParagraph =
              section->resumeParagraph(cachedChapterPageNumber, *cachedVisibleTextOffset).value_or(0);
        }
        section.reset();
        return false;
      }
      activeSectionFontId = fontId;
      usedRenderMode = renderMode;
      return true;
    };

    loadedSection = loadSectionWithFont(readerFontId, selectedRenderMode);
    if (loadedSection && !buildingFootnotePreview && !pendingReferenceUnitOffset && !pendingPageJump) {
      const auto spec = readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight,
                                                   buildProfileForRenderMode(selectedRenderMode));
      if (section->claimShapingRecovery(spec, nextPageNumber)) {
        const auto resumeOffset = nextPageNumber >= 0 && nextPageNumber < section->pageCount
                                      ? section->getVisibleTextOffsetForPage(nextPageNumber)
                                      : std::nullopt;
        const std::string suffix(sectionCacheSuffixForRenderMode(selectedRenderMode));
        auto recovery = makeUniqueNoThrow<Section>(epub, currentSpineIndex, renderer, suffix.c_str());
        SectionBuildOptions options;
        options.expectedShapingRecovery = &section->shapingRecoveryTarget();
#if FREEINK_DEVICE_EEGO_A4
        options.onBuildCheckpoint = idleReaderDisplayDuringBuild;
#endif
        options.shouldCancel = [](void* context) {
          return (*static_cast<const decltype(cancelBuildForBack)*>(context))();
        };
        options.cancelContext = const_cast<void*>(static_cast<const void*>(&cancelBuildForBack));
        bool recovered = false;
        if (recovery) {
          GfxRenderer::FrameBufferLoan loan(renderer);
          recovered = recovery->createSectionFile(spec, [this] { showBuildPopup(); }, nullptr, nullptr, options);
        }
        if (buildCancelledForBack) {
          sectionBuildCancelRequested.store(false, std::memory_order_relaxed);
          return;
        }
        if (recovered) {
          LOG_INF("ERS", "Recovered complex-script shaping in section %d", currentSpineIndex);
          section = std::move(recovery);
          pendingSavedPositionResume = false;
          if (!pendingRelayoutReposition && !pendingPageJump && resumeOffset) {
            if (const auto page = section->getPageForVisibleTextOffset(*resumeOffset)) nextPageNumber = *page;
          }
        }
      }
    }
    if (loadedSection && pendingReferenceUnitOffset) {
      // A finalized cache knows where rendered pages start, but it does not retain
      // the source-unit mapping needed to resolve an exact stable-page target.
      // Rebuild this section with the reference target attached instead of treating
      // the source fraction as a rendered-page fraction.
      LOG_DBG("ERS", "Rebuilding cached section %d to resolve stable-page target", currentSpineIndex);
      section.reset();
      loadedSection = false;
    }
    if (loadedSection && !pendingRelayoutReposition) {
      cachedChapterTotalPageCount = 0;
    }
    const bool partialCacheLoaded = loadedSection && section && section->isPartial();
    // Only the original, compatible cache may disambiguate a saved page.
    // A rebuild (changed fonts, geometry, etc.) must follow the text anchor.
    resumeUsingMatchingCache = loadedSection && !buildingFootnotePreview && cachedChapterPageNumber >= 0 &&
                               cachedChapterPageNumber < section->pageCount &&
                               (partialCacheLoaded || cachedChapterTotalPageCount == section->pageCount);

    // A synced page number can be outside this layout even when the local
    // partial already contains the passage. Resolve before numeric catch-up.
    const bool resumeByText = pendingSavedPositionResume && cachedVisibleTextOffset && !pendingPageJump &&
                              !pendingPercentJump && pendingAnchor.empty() && cachedSpineIndex == currentSpineIndex;
    const auto coveredPage = resumeByText && partialCacheLoaded
                                 ? section->getPageForVisibleTextOffset(*cachedVisibleTextOffset, true)
                                 : std::nullopt;
    if (coveredPage && nextPageNumber >= section->pageCount) nextPageNumber = *coveredPage;
    const bool uncoveredResume = resumeByText && (!loadedSection || (partialCacheLoaded && !coveredPage));
    if (resumeByText) {
      LOG_INF("OPEN", "Resume spine=%d cache=%s pages=%u saved=%d offset=%lu covered=%d", currentSpineIndex,
              loadedSection ? (partialCacheLoaded ? "partial" : "full") : (layoutMismatch ? "changed" : "miss"),
              section ? section->pageCount : 0, cachedChapterPageNumber,
              static_cast<unsigned long>(*cachedVisibleTextOffset), loadedSection && !uncoveredResume);
    }
    // A chapter may have caught up just before sleep, while the preview was
    // still on screen. Equal offsets alone cannot identify an illustration.
    const bool coveredResume = resumeByText && !uncoveredResume;
    if (((!loadedSection && layoutMismatch) || resumeByText) && !forceCacheRepair && !fullSectionIndexing &&
        !buildingFootnotePreview &&
        tryRelayoutWindow(readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight,
                                                     buildProfileForRenderMode(selectedRenderMode)),
                          coveredResume)) {
      // Keep the loaded chapter until the preview can verify its page boundaries.
      auto loaded = std::move(section);
      if (renderRelayoutWindow()) {
        if (coveredResume) relayoutWindow->coveredSection = std::move(loaded);
        return;
      }
      discardRelayoutWindow(false);
      section = std::move(loaded);
    }

    if (relayoutWindowParagraph && fontStepPending.exchange(false)) {
      // An uncovered partial was opened for probing only. Its default
      // page zero must never replace the saved passage on the next step.
      section.reset();
      return;
    }
    if (!loadedSection || partialCacheLoaded) {
      bool retainFontMetrics =
          std::exchange(retainRelayoutFontMetrics, false) && pendingRelayoutReposition && !fullSectionIndexing &&
          !buildingFootnotePreview && pendingAnchor.empty() && !pendingPageJump && !pendingPercentJump &&
          pendingClippingIndex == UINT16_MAX && pendingParagraphIndex == UINT16_MAX && !pendingReferenceUnitOffset &&
          MemoryBudget::hasHeap(MemoryBudget::snapshot(), MemoryBudget::EPUB_TEXT_LAYOUT_MIN_FREE + 16 * 1024,
                                MemoryBudget::EPUB_TEXT_LAYOUT_MIN_MAX_ALLOC);
      if (!loadedSection && !retainFontMetrics) {
        // Font selection previews can leave glyph and advance-table caches resident.
        // Drop them before allocating a replacement layout after a render-spec mismatch.
        releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "uncached section build", true);
      }
      if (partialCacheLoaded) {
        LOG_DBG("ERS", "Partial cache found (%u pages), resuming build... (free=%u, maxAlloc=%u)", section->pageCount,
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      } else {
        LOG_DBG("ERS", "Cache not found, building... (free=%u, maxAlloc=%u)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      }

      const auto popupFn = [this]() {
        if (renderer.hasFrameBuffer()) {
          openingFeedback.showIndexing(renderer);
        }
      };

      bool layoutAbortedForLowMemory = false;
      bool fallbackBuildSucceeded = false;
      bool usedReadablePartialFallback = false;
      EpubRenderMode lastAttemptedRenderMode = selectedRenderMode;
      bool lastAttemptUsedSafeMode = false;
      std::unique_ptr<Section> readablePartialFallback;
      if (fullSectionIndexing && partialCacheLoaded) {
        // Keep the known-readable partial alive until its full replacement has
        // been built and atomically promoted. A failed full build must not turn
        // a mode change or reopen into an invalid-book dead end.
        readablePartialFallback = std::move(section);
      }
      auto buildSectionWithProfile = [&](const int fontId, const SectionBuildProfile& profile) {
        lastAttemptedRenderMode = profile.renderMode;
        lastAttemptUsedSafeMode = profile.safeMode;
        const std::string cacheSuffix =
            buildingContentsPreview   ? std::string(sectionCacheSuffixForRenderMode(profile.renderMode)) + "_contents"
            : buildingFootnotePreview ? footnotePreviewCacheSuffix(profile.renderMode, pendingFootnotePreviewAnchor)
                                      : std::string(sectionCacheSuffixForRenderMode(profile.renderMode));
        const bool reuseLoadedPartial = !fullSectionIndexing && section && section->isPartial() &&
                                        fontId == activeSectionFontId && profile.renderMode == usedRenderMode;
        if (!reuseLoadedPartial) {
          resumeUsingMatchingCache = false;
          section.reset();
          section = makeUniqueNoThrow<Section>(epub, currentSpineIndex, renderer, cacheSuffix.c_str());
          if (!section) {
            LOG_ERR("ERS", "Failed to allocate %s section builder for spine %d (free=%u, maxAlloc=%u)", profile.label,
                    currentSpineIndex, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
            layoutAbortedForLowMemory = true;
            return false;
          }
        }

        bool attemptLayoutAbortedForLowMemory = false;
        uint16_t resolvedReferencePage = 0;
        SectionBuildOptions buildOptions{};
        buildOptions.retainReaderFontMetrics = retainFontMetrics;
        buildOptions.paginateNavigationLinks = buildingContentsPreview;
        if (buildingFootnotePreview && !buildingContentsPreview) {
          buildOptions.previewAnchor = pendingFootnotePreviewAnchor.c_str();
          buildOptions.previewMaxPages = FOOTNOTE_PREVIEW_MAX_PAGES;
        }
#if FREEINK_DEVICE_EEGO_A4
        buildOptions.onBuildCheckpoint = idleReaderDisplayDuringBuild;
#endif
        if (pendingReferenceUnitOffset) {
          buildOptions.referenceUnitOffset = *pendingReferenceUnitOffset;
          buildOptions.referenceUnitCount = pendingReferenceUnitCount;
          buildOptions.referenceUnitsAreCharacters = pendingReferenceUnitsAreCharacters;
          buildOptions.resolvedReferencePage = &resolvedReferencePage;
        }
        const ReaderRenderSpec spec = readerRenderSpecForProfile(fontId, viewportWidth, viewportHeight, profile);
        const bool needsFullBuild = fullSectionIndexing || buildingFootnotePreview || pendingPercentJump ||
                                    pendingClippingIndex != UINT16_MAX || pendingParagraphIndex != UINT16_MAX;
        bool buildSucceeded = false;
        if (needsFullBuild) {
          showIndexingPopup();
          {
            GfxRenderer::FrameBufferLoan loan(renderer);
            buildSucceeded =
                section->createSectionFile(spec, popupFn, nullptr, &attemptLayoutAbortedForLowMemory, buildOptions);
            if (buildSucceeded && pendingReferenceUnitOffset) {
              pendingResolvedReferencePage = resolvedReferencePage;
            }
          }
        } else {
          const int target = pendingPageJump.has_value() ? *pendingPageJump : (nextPageNumber < 0 ? 0 : nextPageNumber);
          const size_t spineBytes =
              epub->getCumulativeSpineItemSize(currentSpineIndex) -
              (currentSpineIndex > 0 ? epub->getCumulativeSpineItemSize(currentSpineIndex - 1) : 0);
          const bool willInflate = !section->hasHtmlCache();
          const bool anchorJump = !pendingAnchor.empty();
          const auto anchorPageReady = [&]() {
            const auto page = section->findAnchor(pendingAnchor);
            return page.has_value() &&
                   (static_cast<int>(*page) < static_cast<int>(section->pageCount) || section->isBuildComplete());
          };
          const bool targetAvailable =
              target < static_cast<int>(section->pageCount) && isRelayoutCatchUpComplete(*section);
          // Show a saved page before replaying its chapter to prepare later pages.
          const bool deferPartialBuild = section->isPartial() && (anchorJump ? anchorPageReady() : targetAvailable);
          if (deferPartialBuild) {
            LOG_DBG("ERS", "Partial covers target %d of %d; deferring extension build", target, section->pageCount);
            buildSucceeded = true;
          } else {
            bool showPopup = false;
            if (anchorJump) {
              showPopup = !anchorPageReady() && spineBytes > BUILD_POPUP_BYTE_THRESHOLD;
            } else {
              showPopup = !targetAvailable && ((spineBytes > BUILD_POPUP_BYTE_THRESHOLD && willInflate) ||
                                               target > BUILD_POPUP_PAGE_THRESHOLD);
            }
            if (showPopup) {
              showIndexingPopup();
            }
            buildPopupPending = !showPopup;
            // Nearby landings can use on-demand font widths for the first page.
            // Deep restores still benefit from an eager scan before reflowing the prefix.
            const bool nearbyTarget =
                !pendingRelayoutReposition || cachedChapterPageNumber <= BUILD_POPUP_PAGE_THRESHOLD;
            buildOptions.deferAdvancePrewarm = !anchorJump && nearbyTarget &&
                                               target != std::numeric_limits<uint16_t>::max() &&
                                               !buildOptions.isPreview();
            buildOptions.streamFirstPage = openingFeedback.defersFirstOpenWork() && !profile.safeMode &&
                                           !firstOpenPagePresented.load(std::memory_order_acquire) && !anchorJump &&
                                           !pendingRelayoutReposition && !pendingPercentJump && target == 0 &&
                                           willInflate && spineBytes >= 96 * 1024;
            const unsigned long buildStartMs = millis();
            bool started;
            {
              GfxRenderer::FrameBufferLoan loan(renderer);
              started = section->startBuild(spec, buildOptions, [this] { showBuildPopup(); });
            }
            if (started) {
              bool buildFailed = false;
              while (!section->isBuildComplete() &&
                     (anchorJump                  ? !anchorPageReady()
                      : pendingRelayoutReposition ? !isRelayoutCatchUpComplete()
                                                  : static_cast<int>(section->pageCount) <= target)) {
                if (cancelBuildForBack()) {
                  break;
                }
                if (buildPopupPending && millis() - buildStartMs >= BUILD_POPUP_DEADLINE_MS) {
                  showBuildPopup();
                }
                idleReaderDisplayDuringBuild();
                if (!section->buildSomeMore(INTERACTIVE_BUILD_PAGES_PER_CHUNK)) {
                  LOG_ERR("ERS", "Failed during incremental section build");
                  buildFailed = true;
                  break;
                }
              }
              if (!buildFailed && pendingRelayoutReposition && section->isBuilding() && isRelayoutCatchUpComplete()) {
                LOG_DBG("ERS", "Incremental relayout reached reading position: pages=%u target=%d", section->pageCount,
                        cachedChapterPageNumber);
              }
              attemptLayoutAbortedForLowMemory =
                  attemptLayoutAbortedForLowMemory || section->lastBuildLayoutAbortedForLowMemory();
              const bool requestedPageAvailable = anchorJump ? anchorPageReady()
                                                  : pendingRelayoutReposition
                                                      ? isRelayoutCatchUpComplete()
                                                      : target >= 0 && target < static_cast<int>(section->pageCount);
              if (buildCancelledForBack) {
                buildFailed = false;
              }
              if (buildFailed && attemptLayoutAbortedForLowMemory && requestedPageAvailable) {
                LOG_ERR("ERS", "Incremental section build paused for low heap after reaching requested page");
                attemptLayoutAbortedForLowMemory = false;
                buildFailed = false;
              }
              if (!buildCancelledForBack && !buildFailed && requestedPageAvailable && layoutMismatch &&
                  profile.renderMode == selectedRenderMode && !profile.safeMode) {
                section->keepReplacementLayoutOnSuspend();
              }
              buildSucceeded =
                  buildCancelledForBack || (!buildFailed && (section->pageCount > 0 || section->isBuildComplete()));
            } else {
              attemptLayoutAbortedForLowMemory =
                  attemptLayoutAbortedForLowMemory || section->lastBuildLayoutAbortedForLowMemory();
            }
            buildPopupPending = false;
          }
        }
        layoutAbortedForLowMemory = attemptLayoutAbortedForLowMemory;
        if (buildSucceeded) {
          activeSectionFontId = fontId;
          usedRenderMode = profile.renderMode;
          safeModeBuildSucceeded = profile.safeMode;
          LOG_DBG("ERS",
                  "%s section cache built: spine=%d font=%d mode=%u embedded=%u focus=%u guide=%u pages=%u free=%u "
                  "maxAlloc=%u building=%u",
                  profile.label, currentSpineIndex, fontId, static_cast<unsigned>(profile.renderMode),
                  static_cast<unsigned>(profile.embeddedStyle), static_cast<unsigned>(profile.focusReadingEnabled),
                  static_cast<unsigned>(profile.guideReadingEnabled), section->pageCount, ESP.getFreeHeap(),
                  ESP.getMaxAllocHeap(), section->isBuilding() ? 1U : 0U);
        }
        return buildSucceeded;
      };

      auto buildWithFallback = [&](const SectionBuildProfile& profile) {
        layoutAbortedForLowMemory = false;
        const bool succeeded = buildSectionWithProfile(readerFontId, profile);
        return SectionBuildAttempt{succeeded, layoutAbortedForLowMemory};
      };
      auto beforeFallbackRetry = [&](const SectionBuildProfile& profile) {
        if (profile.safeMode) {
          LOG_ERR("ERS", "EPUB section layout aborted for low heap; retrying Safe Mode");
          releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "safe mode section rebuild", true);
          return;
        }
        LOG_ERR("ERS", "EPUB section layout aborted for low heap; retrying mode %u",
                static_cast<unsigned>(profile.renderMode));
        releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "fallback section rebuild", true);
      };
      const auto initialProfile = buildProfileForRenderMode(selectedRenderMode);
      auto initialAttempt = buildWithFallback(initialProfile);
      if (std::exchange(retainFontMetrics, false) && !initialAttempt.succeeded && initialAttempt.lowMemory &&
          !buildCancelledForBack) {
        LOG_DBG("ERS", "Retrying spacing relayout without retained font metrics");
        releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "spacing relayout retry");
        initialAttempt = buildWithFallback(initialProfile);
      }
      const bool canRestartInitialLayout = !buildingFootnotePreview && !pendingPercentJump && pendingAnchor.empty() &&
                                           pendingClippingIndex == UINT16_MAX && pendingParagraphIndex == UINT16_MAX;
      if (!initialAttempt.succeeded && initialAttempt.lowMemory && canRestartInitialLayout) {
        const int target = pendingPageJump.has_value() ? *pendingPageJump : std::max(0, nextPageNumber);
        const int savedPage =
            section && section->pageCount > 0 ? std::min(target, static_cast<int>(section->pageCount) - 1) : target;
        const int estimatedPages = section ? section->estimatedTotalPages() : 0;
        if (restartForLowMemoryLayout(target, savedPage, estimatedPages, "initial EPUB layout")) {
          return;
        }
      }
      const SectionFallbackResult fallbackResult = runSectionBuildFallbacks(
          selectedRenderMode, shouldAttemptSafeModeFallback(), buildWithFallback, beforeFallbackRetry, &initialAttempt);
      fallbackBuildSucceeded = fallbackResult.succeeded;
      layoutAbortedForLowMemory = fallbackResult.lastAttemptLowMemory;

      if (buildCancelledForBack) {
        return;
      }

      const bool relayoutPositionAvailable =
          pendingRelayoutReposition && readablePartialFallback && isRelayoutCatchUpComplete(*readablePartialFallback);
      if (!fallbackBuildSucceeded && readablePartialFallback && !buildingFootnotePreview && !pendingPercentJump &&
          pendingClippingIndex == UINT16_MAX && pendingParagraphIndex == UINT16_MAX &&
          (!pendingRelayoutReposition || relayoutPositionAvailable)) {
        const int target = pendingPageJump.has_value() ? *pendingPageJump : std::max(0, nextPageNumber);
        bool targetAvailable = target < static_cast<int>(readablePartialFallback->pageCount);
        if (pendingRelayoutReposition && !pendingPageJump) targetAvailable = relayoutPositionAvailable;
        if (!pendingAnchor.empty()) {
          const auto anchorPage = readablePartialFallback->findAnchor(pendingAnchor);
          targetAvailable = anchorPage.has_value() && *anchorPage < readablePartialFallback->pageCount;
        }
        if (targetAvailable) {
          LOG_ERR("ERS", "Full-section build failed; retaining readable partial cache (%u pages)",
                  readablePartialFallback->pageCount);
          section.reset();
          section = std::move(readablePartialFallback);
          fallbackBuildSucceeded = true;
          usedReadablePartialFallback = true;
          layoutAbortedForLowMemory = false;
        }
      }

      if (!fallbackBuildSucceeded && layoutAbortedForLowMemory && section && section->isPartial() &&
          section->pageCount > 0 && !buildingFootnotePreview && !pendingPercentJump && pendingAnchor.empty() &&
          pendingClippingIndex == UINT16_MAX && pendingParagraphIndex == UINT16_MAX && !pendingRelayoutReposition) {
        LOG_ERR("ERS", "Incremental build stopped for low heap; retaining readable partial cache (%u pages)",
                section->pageCount);
        fallbackBuildSucceeded = true;
        usedReadablePartialFallback = true;
        partialRebuildAbortedForLowMemory = true;
        activeSectionFontId = readerFontId;
        usedRenderMode = lastAttemptedRenderMode;
        safeModeBuildSucceeded = lastAttemptUsedSafeMode;
        queueLowMemoryLayoutAlert(false);
      }

      if (!fallbackBuildSucceeded) {
        if (forceCacheRepair) sectionCacheRepair.markFailed(currentSpineIndex);
        if (layoutAbortedForLowMemory) {
          LOG_ERR("ERS", "EPUB section layout aborted for low heap; chapter exceeds safe layout memory");
        }
        if (!layoutAbortedForLowMemory) {
          LOG_ERR("ERS", "Failed to persist page data to SD");
        }
        const bool shouldRestoreFootnoteOrigin = buildingFootnotePreview && footnoteDepth > 0;
        section.reset();
        if (buildingFootnotePreview) clearFootnotePreviewState();
        if (shouldRestoreFootnoteOrigin) {
          const int depth = footnoteDepth.load(std::memory_order_relaxed) - 1;
          const SavedPosition& origin = savedPositions[depth];
          footnoteDepth.store(depth, std::memory_order_relaxed);
          LOG_ERR("ERS", "Footnote preview build failed; restoring origin spine %d page %d", origin.spineIndex,
                  origin.pageNumber);
          pendingAnchor.clear();
          pendingPageJump.reset();
          currentSpineIndex = origin.spineIndex;
          nextPageNumber = origin.pageNumber;
          armReadingPaceWarmup("footnote_preview_failed_restore");
          requestUpdate();
          return;
        }
        if (layoutAbortedForLowMemory) {
          showLowMemoryLayoutError();
        } else {
          showBuildError();
        }
        return;
      }
      if (!section->isBuilding()) {
        releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "section cache build", true);
      }
      if (usedReadablePartialFallback) {
        LOG_DBG("ERS", "Continuing from readable partial cache after failed build: pages=%u free=%u maxAlloc=%u",
                section->pageCount, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      } else {
        LOG_DBG("ERS", "Cache build complete: pages=%u font=%d mode=%u free=%u maxAlloc=%u", section->pageCount,
                activeSectionFontId, static_cast<unsigned>(usedRenderMode), ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      }

      if (!buildingFootnotePreview && safeModeBuildSucceeded) {
        applySafeModeReaderSettings();
        initialBookReaderSettings.hasSafeModeOverride = true;
        bookHasRenderModeOverride = true;
        if (!saveSafeModeReaderSettingsForCache(epub->getCachePath())) {
          LOG_ERR("ERS", "Failed to save Safe Mode reader settings");
        }
        captureReaderSettings(initialBookReaderSettings.readerSettings);
      }

    } else {
      LOG_DBG("ERS", "Cache found, skipping build... (pages=%u, font=%d mode=%u free=%u, maxAlloc=%u)",
              section->pageCount, activeSectionFontId, static_cast<unsigned>(usedRenderMode), ESP.getFreeHeap(),
              ESP.getMaxAllocHeap());
    }

    if (buildingFootnotePreview) {
      activeFootnotePreview = true;
    } else {
      clearFootnotePreviewState();
    }

    if (!buildingFootnotePreview && usedRenderMode != selectedRenderMode && !safeModeBuildSucceeded) {
      SETTINGS.epubRenderMode = static_cast<uint8_t>(usedRenderMode);
      bookHasRenderModeOverride = true;
      saveBookRenderModeForCache(epub->getCachePath(), SETTINGS.epubRenderMode);
    }
    const bool renderModeChangedDuringLoad = usedRenderMode != selectedRenderMode;
    if (!buildingFootnotePreview && safeModeBuildSucceeded && !safeModeToastShown) {
      showSafeModeToast();
    } else if (!buildingFootnotePreview && renderModeChangedDuringLoad &&
               usedRenderMode != EpubRenderMode::CrossInkDefault && !renderModeToastShown) {
      showRenderModeToast(static_cast<uint8_t>(usedRenderMode));
    }

    if (!section) {
      LOG_ERR("ERS", "Section load/build did not produce a section");
      showPendingSyncSaveError();
      return;
    }

    if (pendingPageJump.has_value()) {
      section->currentPage = *pendingPageJump;
      if (pendingClippingIndex != UINT16_MAX && pendingClippingIndex < CLIPPINGS.clippingCount()) {
        const Clipping* clipping = CLIPPINGS.clippingAt(pendingClippingIndex);
        const uint16_t fallbackPage = static_cast<uint16_t>(std::max(0, section->currentPage));
        std::string clippingText;
        clippingText.reserve(CLIPPING_TEXT_MAX);
        if (clipping) CLIPPINGS.readClippingText(*clipping, clippingText);
        section->currentPage =
            clipping ? resolveClippingJumpPage(*section, *clipping, clippingText, fallbackPage) : fallbackPage;
        LOG_DBG("ERS", "Resolved clipping %u to page %d", pendingClippingIndex, section->currentPage);
      } else if (pendingParagraphIndex != UINT16_MAX) {
        const uint16_t fallbackPage = static_cast<uint16_t>(std::max(0, section->currentPage));
        section->currentPage = resolveParagraphJumpPage(*section, pendingParagraphIndex, fallbackPage);
        LOG_DBG("ERS", "Resolved paragraph %u to page %d", pendingParagraphIndex, section->currentPage);
      }
      pendingClippingIndex = UINT16_MAX;
      pendingParagraphIndex = UINT16_MAX;
      pendingPageJump.reset();
    } else {
      section->currentPage = nextPageNumber;
      if (section->currentPage < 0) {
        section->currentPage = 0;
      }
    }

    if (!pendingAnchor.empty()) {
      // Resolve from the pages laid out so far and/or the on-disk map (finalized or partial).
      const auto page = section->findAnchor(pendingAnchor);
      if (page && static_cast<int>(*page) < static_cast<int>(section->pageCount)) {
        section->currentPage = *page;
        LOG_DBG("ERS", "Resolved anchor '%s' to page %d", pendingAnchor.c_str(), *page);
      } else if (page) {
        LOG_DBG("ERS", "Anchor '%s' resolved to unavailable page %d in section %d (pages=%u)", pendingAnchor.c_str(),
                *page, currentSpineIndex, section->pageCount);
      } else {
        LOG_DBG("ERS", "Anchor '%s' not found in section %d", pendingAnchor.c_str(), currentSpineIndex);
      }
      pendingAnchor.clear();
      pendingFootnotePreviewAnchor.clear();
    }

    if (pendingPercentJump && section->pageCount > 0) {
      // Apply the pending percent jump now that we know the new section's page count.
      int newPage = pendingResolvedReferencePage
                        ? static_cast<int>(*pendingResolvedReferencePage)
                        : static_cast<int>(pendingSpineProgress * static_cast<float>(section->pageCount));
      if (newPage >= section->pageCount) {
        newPage = section->pageCount - 1;
      }
      section->currentPage = newPage;
      if (pendingClippingIndex != UINT16_MAX && pendingClippingIndex < CLIPPINGS.clippingCount()) {
        const Clipping* clipping = CLIPPINGS.clippingAt(pendingClippingIndex);
        const uint16_t fallbackPage = static_cast<uint16_t>(std::max(0, section->currentPage));
        std::string clippingText;
        clippingText.reserve(CLIPPING_TEXT_MAX);
        if (clipping) CLIPPINGS.readClippingText(*clipping, clippingText);
        section->currentPage =
            clipping ? resolveClippingJumpPage(*section, *clipping, clippingText, fallbackPage) : fallbackPage;
        LOG_DBG("ERS", "Resolved clipping %u to page %d", pendingClippingIndex, section->currentPage);
      } else if (pendingParagraphIndex != UINT16_MAX) {
        const uint16_t fallbackPage = static_cast<uint16_t>(std::max(0, section->currentPage));
        section->currentPage = resolveParagraphJumpPage(*section, pendingParagraphIndex, fallbackPage);
        LOG_DBG("ERS", "Resolved paragraph %u to page %d", pendingParagraphIndex, section->currentPage);
      }
      if (pendingSearchHighlightResolve) {
        pendingSearchHighlightResolve = false;
        resolveSearchHighlightOnJump(*section);
      }
      pendingClippingIndex = UINT16_MAX;
      pendingParagraphIndex = UINT16_MAX;
      pendingPercentJump = false;
      pendingReferenceUnitOffset.reset();
      pendingReferenceUnitCount = 0;
      pendingReferenceUnitsAreCharacters = false;
      pendingResolvedReferencePage.reset();
    }

    // Keep negative page numbers in bounds now. Upper-bound clamping waits until after
    // lazy build catch-up because pageCount may still be only a partial-build watermark.
    if (section->currentPage < 0) {
      section->currentPage = 0;
    }
  }

  // Extend the build to the requested page if needed. This covers a partial cache that is
  // already loaded but not actively building; pages already available do no work here.
  // An incremental rebuild can also reach the anchor before the old page
  // number. Do not immediately extend it back to that obsolete number.
  if (pendingSavedPositionResume && cachedVisibleTextOffset && currentSpineIndex == cachedSpineIndex &&
      section->isBuilding() && section->currentPage >= section->pageCount) {
    if (const auto page = section->getPageForVisibleTextOffset(*cachedVisibleTextOffset, true))
      section->currentPage = *page;
  }
  const int requestedPageBeforeCatchUp = section->currentPage;
  if (!activeFootnotePreview && partialRebuildAbortedForLowMemory && section->pageCount > 0 &&
      section->currentPage >= static_cast<int>(section->pageCount)) {
    const bool shouldSilentRestartForPartialLowMemory =
        !lowMemoryPartialRestartAttempted && section->lastBuildLayoutAbortedForLowMemory() &&
        section->currentPage == static_cast<int>(section->pageCount) &&
        section->pageCount < std::numeric_limits<uint16_t>::max() && currentSpineIndex >= 0 &&
        currentSpineIndex <= std::numeric_limits<uint16_t>::max();
    if (shouldSilentRestartForPartialLowMemory) {
      const uint16_t lastReadablePage = section->pageCount - 1;
      const uint16_t targetPage = section->pageCount;
      const int estimatedPages = section->estimatedTotalPages();
      if (restartForLowMemoryLayout(targetPage, lastReadablePage, estimatedPages, "partial EPUB layout")) {
        return;
      }
    }
    LOG_ERR("ERS", "Requested page %d exceeds low-memory partial watermark %u; showing last readable page",
            section->currentPage, section->pageCount);
    section->currentPage = section->pageCount - 1;
  }
  if (!activeFootnotePreview && section->isPartial() && section->currentPage >= static_cast<int>(section->pageCount)) {
    showIndexingPopup();
  }
  const bool needsBlockingCatchUp = section->currentPage >= static_cast<int>(section->pageCount) &&
                                    ((!activeFootnotePreview && section->isPartial()) || section->isBuilding());
  bool catchUpCancelled = false;
  bool catchUpFailed = false;
  const auto runBlockingCatchUp = [&]() {
    while (!activeFootnotePreview && section->isPartial() &&
           section->currentPage >= static_cast<int>(section->pageCount)) {
      if (!section->isBuilding()) {
        const int renderFontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
        const SectionBuildProfile profile = buildProfileForRenderMode(normalizeRenderMode(SETTINGS.epubRenderMode));
        if (!section->startBuild(readerRenderSpecForProfile(renderFontId, viewportWidth, viewportHeight, profile))) {
          LOG_ERR("ERS", "Failed to start partial extension build");
          catchUpFailed = true;
          return;
        }
      }
      while (!section->isBuildComplete() && section->currentPage >= static_cast<int>(section->pageCount)) {
        if (cancelBuildForBack()) {
          catchUpCancelled = true;
          return;
        }
        idleReaderDisplayDuringBuild();
        if (!section->buildSomeMore(INTERACTIVE_BUILD_PAGES_PER_CHUNK)) {
          LOG_ERR("ERS", "Failed during incremental section build");
          catchUpFailed = true;
          return;
        }
      }
    }

    if (section->isBuilding()) {
      while (!section->isBuildComplete() && section->currentPage >= static_cast<int>(section->pageCount)) {
        if (cancelBuildForBack()) {
          catchUpCancelled = true;
          return;
        }
        idleReaderDisplayDuringBuild();
        if (!section->buildSomeMore(INTERACTIVE_BUILD_PAGES_PER_CHUNK)) {
          LOG_ERR("ERS", "Failed during incremental section build");
          catchUpFailed = true;
          return;
        }
      }
    }
  };

  if (needsBlockingCatchUp) {
    // The panel keeps its current image, and the page below is redrawn from
    // scratch. Let miniz use the framebuffer while this catch-up blocks.
    releaseGrayscaleStripScratch();
    GfxRenderer::FrameBufferLoan loan(renderer);
    runBlockingCatchUp();
  }
  if (catchUpCancelled) {
    return;
  }
  if (catchUpFailed) {
    if (section->lastBuildLayoutAbortedForLowMemory() && section->pageCount > 0) {
      partialRebuildAbortedForLowMemory = true;
      const int partialWatermark = static_cast<int>(section->pageCount);
      if (requestedPageBeforeCatchUp == partialWatermark &&
          restartForLowMemoryLayout(partialWatermark, partialWatermark - 1, section->estimatedTotalPages(),
                                    "partial EPUB catch-up")) {
        return;
      }
      section->currentPage = std::min(section->currentPage, static_cast<int>(section->pageCount) - 1);
      LOG_ERR("ERS", "Blocking build stopped for low heap; retaining %u readable partial pages", section->pageCount);
      queueLowMemoryLayoutAlert(false);
    } else {
      sectionCacheRepair.markFailed(currentSpineIndex);
      section.reset();
      showBuildError();
      return;
    }
  }

  // The requested page is now as built as it will get. Clamp any past-the-end target
  // against the final count, including the UINT16_MAX "last page" sentinel.
  if (!section->isBuilding() && section->pageCount > 0 &&
      section->currentPage >= static_cast<int>(section->pageCount)) {
    section->currentPage = section->pageCount - 1;
  }

  // Now that the requested layout is available without indexing, a slow
  // cached open can show Loading before resolving progress and reading the page.
  if (section->pageCount && !section->isBuilding() && !section->isPartial() &&
      openingFeedback.showSlowCachedEpubLoading(renderer)) {
    pagesUntilFullRefresh = 1;
  }

  applyDeferredReposition(resumeUsingMatchingCache);

  if (!activeFootnotePreview) {
    refreshStableTextProgress();
    refreshBookPageEstimate();
    refreshChapterGroupEstimate(viewportWidth, viewportHeight);
  }

  if (section->pageCount == 0) {
    LOG_DBG("ERS", "No pages to render");
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    openingFeedback.finish();
    renderer.drawCenteredText(UI_12_FONT_ID, ReaderUtils::messageCenterY(renderer), tr(STR_EMPTY_CHAPTER),
                              ReaderUtils::readerForegroundBlack(), EpdFontFamily::BOLD);
    renderStatusBar();
    renderer.displayBuffer();
    pageBufferStale.store(false, std::memory_order_relaxed);
    automaticPageTurnActive = false;
    showPendingSyncSaveError();
    return;
  }

  if (section->currentPage < 0 || section->currentPage >= section->pageCount) {
    LOG_DBG("ERS", "Page out of bounds: %d (max %d)", section->currentPage, section->pageCount);
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    openingFeedback.finish();
    renderer.drawCenteredText(UI_12_FONT_ID, ReaderUtils::messageCenterY(renderer), tr(STR_OUT_OF_BOUNDS),
                              ReaderUtils::readerForegroundBlack(), EpdFontFamily::BOLD);
    renderStatusBar();
    renderer.displayBuffer();
    pageBufferStale.store(false, std::memory_order_relaxed);
    automaticPageTurnActive = false;
    showPendingSyncSaveError();
    return;
  }

  {
    readingSpeedPageWords = {};
    const int renderFontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
    std::unique_ptr<Page> p;
#if CROSSINK_EPUB_PRERENDER
    // The page model is useful even on a cleanup turn that needs fresh pixels.
    if (prerenderTurnDirection && !activeFootnotePreview && !section->isBuilding() && !section->isPartial() &&
        preparedTextPage &&
        *preparedTextPage == prerenderKey(section->currentPage, renderFontId, layout.marginTop, layout.marginLeft)) {
      p = std::move(preparedPageData);
    }
    preparedPageData.reset();
#endif
    // Unified page read: the in-progress build's in-RAM table if it has reached the page,
    // otherwise the on-disk file (finalized section, or a partial from a previous session).
    if (!p) p = section->loadPage(section->currentPage);
    if (!p) {
      if (sectionCacheRepair.isStaging(currentSpineIndex)) {
        LOG_ERR("ERS", "Page read still failed after rebuilding section cache (spine=%d, page=%d)", currentSpineIndex,
                section->currentPage);
        sectionCacheRepair.markFailed(currentSpineIndex);
        pageLoadRetryCount = 0;
        showPageLoadError();
        return;
      }
      pageLoadRetryCount++;
      if (pageLoadRetryCount <= MAX_PAGE_LOAD_RETRIES) {
        LOG_ERR("ERS", "Failed to load page from SD (retry %d); keeping committed section cache", pageLoadRetryCount);
        nextPageNumber = section->currentPage;
        section->abandonBuild();
        section.reset();
        requestUpdate();
        automaticPageTurnActive = false;
        showPendingSyncSaveError();
        return;
      }

      LOG_ERR("ERS", "Page read failed after %d retries; rebuilding from XHTML", pageLoadRetryCount);
      sectionCacheRepair.begin(currentSpineIndex);
      pageLoadRetryCount = 0;
      nextPageNumber = section->currentPage;
      section->abandonBuild();
      section.reset();
      requestUpdate();
      automaticPageTurnActive = false;
      showPendingSyncSaveError();
      return;
    }
    pageLoadRetryCount = 0;
    if (sectionCacheRepair.isStaging(currentSpineIndex) && !section->isBuilding()) {
      sectionCacheRepair.markCommitted(currentSpineIndex);
    }

    // Preview pages are transient note windows, not full chapter pages with reusable footnote metadata.
    if (activeFootnotePreview && !contentsLinkPreview.load()) {
      currentPageFootnotes.clear();
    } else {
      currentPageFootnotes = std::move(p->footnotes);
    }

    if (statsTrackingActive && !activeFootnotePreview && readingSpeedHasWordBoundaries(epub->getLanguage())) {
      readingSpeedPageWords = countReadingSpeedWords(*p, readingSpeedContinuation);
    }
    const uint16_t fittedSpacing = p->fittedLineSpacingTenths;
    if (!renderContents(std::move(p), renderFontId, layout.marginTop, layout.marginRight, layout.marginBottom,
                        layout.marginLeft, /*updatePanel=*/true)) {
      currentPageFootnotes.clear();
#if CROSSINK_APP_CAP_TOUCH
      currentPageFootnoteTouchTargets.fill({});
#endif
      renderer.clearScreen(ReaderUtils::readerBackgroundColor());
      openingFeedback.finish();
      GUI.drawPopup(renderer, renderer.isSdCardFont(renderFontId) ? tr(STR_MEMORY_ERROR) : tr(STR_PAGE_LOAD_ERROR));
      pageBufferStale.store(false, std::memory_order_relaxed);
      automaticPageTurnActive = false;
      showPendingSyncSaveError();
      return;
    }
    pageBufferStale.store(false, std::memory_order_relaxed);
    lastRenderCompleteMs = millis();
    if (!firstOpenPagePresented.exchange(true, std::memory_order_acq_rel)) {
      section->logFirstPageChapterStaging();
      LOG_DBG("OPEN", "Presented first EPUB page (%d:%d)", currentSpineIndex, section->currentPage);
    }
    lastPresentedSpine = currentSpineIndex;
    lastPresentedPage = section->currentPage;
    lastRelayoutEmbeddedStyle = SETTINGS.embeddedStyle;
    lastPresentedFittedSpacing = fittedSpacing;
#if CROSSINK_SCALABLE_FONTS
    if (!activeFootnotePreview) {
      idleTtfSection = section.get();
      idleTtfLookahead.presented(currentSpineIndex, section->currentPage, section->pageCount);
      idleTtfFont = renderFontId;
      idleTtfReady.store(true, std::memory_order_relaxed);
    }
#endif
    const uint8_t heapShapeRedrawStages = pendingHeapShapeReaderRedrawStages.exchange(0, std::memory_order_relaxed);
    if (heapShapeRedrawStages & HEAP_SHAPE_REDRAW_CLIP) {
      MemoryBudget::logHeapShape("clip.reader_redrawn");
    }
    if (heapShapeRedrawStages & HEAP_SHAPE_REDRAW_DICT) {
      MemoryBudget::logHeapShape("dict.reader_redrawn");
    }
    if (!searchPreview) startDisplayedPageInterval(getCurrentBookProgressPercent(-1.0f));
  }
  if (!activeFootnotePreview && !searchPreview) {
    const int totalPages = section->estimatedTotalPages();
    // render() also runs on menu/bookmark/screenshot re-renders. Avoid repeating
    // the same progress.bin write unless the rendered position or estimated total changed.
    const bool newlyConfirmedFinal = !cachedFinalDisplayPage && isFinalDisplayPage() &&
                                     lastPresentedSpine == currentSpineIndex &&
                                     lastPresentedPage == section->currentPage;
    if (progressSaveRequiredAfterRelayout || currentSpineIndex != lastSavedSpineIndex ||
        section->currentPage != lastSavedPage || totalPages != lastSavedPageCount) {
      if (!queueProgressSave(currentSpineIndex, section->currentPage, totalPages, progressSaveRequiredAfterRelayout)) {
        queueProgressSaveError();
      } else if (progressSaveRequiredAfterRelayout) {
        progressSaveRequiredAfterRelayout = false;
      }
    } else if (newlyConfirmedFinal) {
      // The same saved position can outlive a partial layout or a legacy display cache.
      RecentBookProgress::saveCachedEpubPercent(*epub, currentSpineIndex, section->currentPage, totalPages, true);
      cachedFinalDisplayPage = true;
    }
    silentIndexNextChapterIfNeeded(viewportWidth, viewportHeight);
    queueCompletionPromptIfNeeded();
  }

  showPendingSyncSaveError();
  if (renderQuickActionsPopup()) return;

  takePendingScreenshot();
}

void EpubReaderActivity::takePendingScreenshot() {
  if (std::exchange(pendingScreenshot, false)) ScreenshotUtil::takeScreenshot(renderer);
}

void EpubReaderActivity::silentIndexNextChapterIfNeeded(const uint16_t viewportWidth, const uint16_t viewportHeight) {
  if (SETTINGS.indexingMethod != CrossPointSettings::INDEXING_FULL_SECTION || activeFootnotePreview || !epub ||
      !section || section->isBuilding() || section->isPartial() || section->pageCount == 0) {
    return;
  }

  // Start on the penultimate page, including one-page chapters, and catch up
  // after a direct jump to the last page.
  const int triggerPage = section->pageCount > 1 ? section->pageCount - 2 : 0;
  if (section->currentPage < triggerPage) {
    return;
  }

  const int nextSpineIndex = currentSpineIndex + 1;
  if (nextSpineIndex < 0 || nextSpineIndex >= epub->getSpineItemsCount()) {
    return;
  }
  if (preparedNextSpineIndex == nextSpineIndex && preparedNextViewportWidth == viewportWidth &&
      preparedNextViewportHeight == viewportHeight) {
    return;
  }

  const int readerFontId = SETTINGS.getReaderFontId();
  const EpubRenderMode selectedRenderMode = normalizeRenderMode(SETTINGS.epubRenderMode);
  auto nextSection =
      makeUniqueNoThrow<Section>(epub, nextSpineIndex, renderer, sectionCacheSuffixForRenderMode(selectedRenderMode));
  if (!nextSection) {
    LOG_ERR("ERS", "Failed to allocate next-chapter cache reader for spine %d", nextSpineIndex);
    return;
  }

  if (nextSection->loadSectionFile(readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight,
                                                              buildProfileForRenderMode(selectedRenderMode))) &&
      !nextSection->isPartial()) {
    preparedNextSpineIndex = nextSpineIndex;
    preparedNextViewportWidth = viewportWidth;
    preparedNextViewportHeight = viewportHeight;
    return;
  }
  // Close any loaded partial before rebuilding the same cache path. Real SdFat
  // hardware permits only one reader for a file path at a time.
  nextSection.reset();

  releaseGrayscaleStripScratch();
  const bool releasedSdFontCaches =
      releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "preparing silent next-chapter indexing", true);
  const uint32_t minFreeForPrefetch = releasedSdFontCaches
                                          ? MemoryBudget::OPTIONAL_EPUB_PREFETCH_AFTER_SD_FONT_RELEASE_MIN_FREE
                                          : MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_FREE;
  if (!MemoryBudget::hasHeapForOptionalEpubRebuild("ERS", "silent next-chapter indexing", nextSpineIndex,
                                                   minFreeForPrefetch,
                                                   MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_MAX_ALLOC)) {
    return;
  }

  LOG_DBG("ERS", "Silently indexing next chapter: %d (free=%u, maxAlloc=%u)", nextSpineIndex, ESP.getFreeHeap(),
          ESP.getMaxAllocHeap());
  silentPrefetchCancelRequested.store(false, std::memory_order_relaxed);
  silentPrefetchBuildActive.store(true, std::memory_order_release);
  struct ClearSilentPrefetchBuildActive {
    std::atomic<bool>& active;
    ~ClearSilentPrefetchBuildActive() { active.store(false, std::memory_order_release); }
  } clearSilentPrefetchBuildActive{silentPrefetchBuildActive};

  bool layoutAbortedForLowMemory = false;
  bool buildSucceeded = false;
  bool safeModeBuildSucceeded = false;
  bool prefetchCancelled = false;
  EpubRenderMode usedRenderMode = selectedRenderMode;

  const auto buildNextSection = [&](const SectionBuildProfile& profile) {
    auto attemptSection =
        makeUniqueNoThrow<Section>(epub, nextSpineIndex, renderer, sectionCacheSuffixForRenderMode(profile.renderMode));
    if (!attemptSection) {
      LOG_ERR("ERS", "Failed to allocate next-chapter section builder for spine %d", nextSpineIndex);
      layoutAbortedForLowMemory = true;
      return false;
    }

    bool attemptAbortedForLowMemory = false;
    bool attemptCancelled = false;
    SectionBuildOptions buildOptions;
    buildOptions.shouldCancel = [](void* context) {
      return static_cast<EpubReaderActivity*>(context)->silentPrefetchCancelRequested.load(std::memory_order_relaxed);
    };
    buildOptions.cancelContext = this;
    buildOptions.cancellationObserved = &attemptCancelled;
    // The page is already on the panel, so lend its framebuffer to miniz while
    // preparing the next chapter. Without this, a large EPUB entry makes the
    // inflater take its workspace from the same constrained heap as layout.
    GfxRenderer::FrameBufferLoan loan(renderer);
    const bool succeeded = attemptSection->createSectionFile(
        readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight, profile), nullptr, nullptr,
        &attemptAbortedForLowMemory, buildOptions);
    if (attemptCancelled) {
      prefetchCancelled = true;
      LOG_DBG("ERS", "Silent next-chapter indexing cancelled: chapter=%d", nextSpineIndex);
      return false;
    }
    layoutAbortedForLowMemory = attemptAbortedForLowMemory;
    if (succeeded) {
      usedRenderMode = profile.renderMode;
      LOG_DBG("ERS", "Silent indexing complete: chapter=%d pages=%u mode=%u free=%u maxAlloc=%u", nextSpineIndex,
              attemptSection->pageCount, static_cast<unsigned>(usedRenderMode), ESP.getFreeHeap(),
              ESP.getMaxAllocHeap());
    }
    return succeeded;
  };

  auto buildWithFallback = [&](const SectionBuildProfile& profile) {
    layoutAbortedForLowMemory = false;
    const bool succeeded = buildNextSection(profile);
    return SectionBuildAttempt{succeeded, layoutAbortedForLowMemory};
  };
  auto beforeFallbackRetry = [&](const SectionBuildProfile& profile) {
    releaseReaderSdFontCachesForLowMemory(
        renderer, "ERS",
        profile.safeMode ? "silent next-chapter safe mode indexing" : "silent next-chapter fallback indexing");
  };
  SectionFallbackResult fallbackResult;
  const SectionBuildAttempt initialAttempt = buildWithFallback(buildProfileForRenderMode(selectedRenderMode));
  if (!prefetchCancelled) {
    fallbackResult = runSectionBuildFallbacks(selectedRenderMode, shouldAttemptSafeModeFallback(), buildWithFallback,
                                              beforeFallbackRetry, &initialAttempt);
    buildSucceeded = fallbackResult.succeeded;
    layoutAbortedForLowMemory = fallbackResult.lastAttemptLowMemory;
    safeModeBuildSucceeded = fallbackResult.usedSafeMode;
  }

  releaseReaderSdFontCachesForLowMemory(renderer, "ERS", "silent next-chapter indexing", true);
  // FrameBufferLoan restores the storage as a blank frame. Rebuild the visible
  // page in RAM without refreshing the panel; the panel still holds the page.
  if (!restoreCurrentPageBufferAfterSilentIndex()) {
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    renderer.drawCenteredText(UI_12_FONT_ID, renderer.getScreenHeight() / 2, tr(STR_PAGE_LOAD_ERROR),
                              ReaderUtils::readerForegroundBlack(), EpdFontFamily::BOLD);
    renderer.displayBuffer();
  }

  if (prefetchCancelled) {
    return;
  }

  if (!buildSucceeded) {
    LOG_ERR("ERS", "Failed silent indexing for chapter: %d", nextSpineIndex);
    return;
  }

  // A grouped sibling just changed from missing/partial to exact. Re-scan on the
  // next reader render so the tilde can disappear without doing file I/O in the
  // status-bar drawing function itself.
  chapterGroupEstimate.valid = false;

  if (safeModeBuildSucceeded) {
    applySafeModeReaderSettings();
    initialBookReaderSettings.hasSafeModeOverride = true;
    bookHasRenderModeOverride = true;
    if (!saveSafeModeReaderSettingsForCache(epub->getCachePath())) {
      LOG_ERR("ERS", "Failed to save Safe Mode reader settings after silent indexing");
    }
    captureReaderSettings(initialBookReaderSettings.readerSettings);
  } else if (usedRenderMode != selectedRenderMode) {
    SETTINGS.epubRenderMode = static_cast<uint8_t>(usedRenderMode);
    bookHasRenderModeOverride = true;
    if (!saveBookRenderModeForCache(epub->getCachePath(), SETTINGS.epubRenderMode)) {
      LOG_ERR("ERS", "Failed to save render mode after silent indexing");
    }
  }
  preparedNextSpineIndex = nextSpineIndex;
  preparedNextViewportWidth = viewportWidth;
  preparedNextViewportHeight = viewportHeight;
}

void EpubReaderActivity::cancelSilentPrefetchForInput() {
  if (silentPrefetchBuildActive.load(std::memory_order_relaxed) &&
      !silentPrefetchCancelRequested.exchange(true, std::memory_order_relaxed)) {
    LOG_DBG("ERS", "Reader input requested while silent next-chapter indexing is busy; cancelling prefetch");
  }
}

bool EpubReaderActivity::restoreCurrentPageBufferAfterSilentIndex() {
  if (!section || section->pageCount == 0 || section->currentPage < 0 ||
      section->currentPage >= static_cast<int>(section->pageCount)) {
    LOG_ERR("ERS", "Cannot restore reader frame after silent indexing: invalid current page");
    return false;
  }

  auto page = section->loadPage(section->currentPage);
  if (!page) {
    LOG_ERR("ERS", "Failed to load current page for silent-index framebuffer restore");
    return false;
  }

  const ReaderViewportLayout layout = computeReaderViewportLayout(renderer, automaticPageTurnActive);
  const int renderFontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
  return renderContents(std::move(page), renderFontId, layout.marginTop, layout.marginRight, layout.marginBottom,
                        layout.marginLeft, /*updatePanel=*/false);
}

bool EpubReaderActivity::isRelayoutCatchUpComplete() const {
  if (!pendingRelayoutReposition) return true;
  return section && isRelayoutCatchUpComplete(*section);
}

bool EpubReaderActivity::isRelayoutCatchUpComplete(const Section& candidate) const {
  if (!pendingRelayoutReposition) return true;

  bool positionResolved = static_cast<int>(candidate.pageCount) > cachedChapterPageNumber;
  if (cachedVisibleTextOffset) {
    positionResolved = candidate.getPageForVisibleTextOffset(*cachedVisibleTextOffset).has_value();
  } else if (cachedPageParagraphIndex != UINT16_MAX) {
    positionResolved = candidate.isBuilding()
                           ? candidate.findParagraphDuringBuild(cachedPageParagraphIndex).has_value()
                           : candidate.getPageForParagraphIndex(cachedPageParagraphIndex).has_value();
  }
  // A previous finalized cache may cover the entire chapter. Wait only until
  // the current reading position is available; incremental indexing then keeps
  // its usual small look-ahead window instead of rebuilding the old page count.
  return positionResolved;
}

void EpubReaderActivity::clearDeferredReposition() {
  cachedTocIndex = -1;
  cachedChapterPageNumber = 0;
  cachedChapterTotalPageCount = 0;
  cachedVisibleTextOffset.reset();
  pendingRelayoutReposition = false;
  pendingSavedPositionResume = false;
  cachedPageParagraphIndex = UINT16_MAX;
  cachedPageParagraphOffset = 0;
  cachedPageParagraphSpan = 0;
}

bool EpubReaderActivity::applyDeferredReposition(const bool resumeUsingMatchingCache,
                                                 const std::optional<uint16_t> alignedPage) {
  if ((!cachedVisibleTextOffset && cachedChapterTotalPageCount == 0) || !section) {
    return false;
  }

  if (!alignedPage && section->isBuilding() && !isRelayoutCatchUpComplete()) {
    return false;
  }

  const bool completedRelayout = pendingRelayoutReposition;
  retainRelayoutFontMetrics = false;
  bool changed = false;
  if (currentSpineIndex == cachedSpineIndex) {
    bool restoredFromContent = false;
    if (cachedVisibleTextOffset) {
      // Several consecutive pages may start with the same offset. A saved
      // page whose offset matches in the existing layout is more precise.
      std::optional<uint16_t> contentPage = alignedPage;
      if (!alignedPage && pendingSavedPositionResume && resumeUsingMatchingCache && !pendingPageJump &&
          !pendingPercentJump && cachedChapterPageNumber >= 0 && cachedChapterPageNumber < section->pageCount) {
        const auto savedPage = static_cast<uint16_t>(cachedChapterPageNumber);
        if (section->getVisibleTextOffsetForPage(savedPage) == cachedVisibleTextOffset) contentPage = savedPage;
      }
      if (!contentPage) contentPage = section->getPageForVisibleTextOffset(*cachedVisibleTextOffset, true);
      if (contentPage) {
        section->currentPage = *contentPage;
        restoredFromContent = true;
        changed = true;
        LOG_DBG("ERS", "Resolved visible text offset %lu to page %d",
                static_cast<unsigned long>(*cachedVisibleTextOffset), section->currentPage);
      }
    }

    bool restoredFromParagraph = false;
    if (!restoredFromContent && cachedPageParagraphIndex != UINT16_MAX) {
      if (const auto paragraphPage = section->getPageForParagraphIndex(cachedPageParagraphIndex)) {
        uint16_t newStartPage = *paragraphPage;
        if (newStartPage >= section->pageCount) {
          newStartPage = section->pageCount > 0 ? section->pageCount - 1 : 0;
        }

        uint16_t newEndPage = newStartPage + 1;
        while (newEndPage < section->pageCount) {
          const auto pIdx = section->getParagraphIndexForPage(newEndPage);
          if (!pIdx || *pIdx != cachedPageParagraphIndex) {
            break;
          }
          newEndPage++;
        }

        const uint16_t newSpan = std::max<uint16_t>(1, newEndPage - newStartPage);
        const uint16_t oldSpan = std::max<uint16_t>(1, cachedPageParagraphSpan);
        const uint16_t oldOffset = std::min<uint16_t>(cachedPageParagraphOffset, oldSpan - 1);
        uint16_t newOffset = 0;
        if (oldSpan > 1 && newSpan > 1) {
          newOffset = static_cast<uint16_t>((static_cast<uint32_t>(oldOffset) * (newSpan - 1) + (oldSpan - 1) / 2) /
                                            (oldSpan - 1));
        }

        section->currentPage = newStartPage + newOffset;
        restoredFromParagraph = true;
        changed = true;
        LOG_DBG("ERS", "Resolved cached paragraph %u offset %u/%u to page %d (span %u)", cachedPageParagraphIndex,
                oldOffset, oldSpan, section->currentPage, newSpan);
      }
    }

    // A zero page count carries no ratio to scale, so proportional repositioning is
    // skipped rather than dividing by it.
    if (!restoredFromContent && !restoredFromParagraph && !section->isBuilding() && cachedChapterTotalPageCount > 0 &&
        section->pageCount != cachedChapterTotalPageCount) {
      const float progress =
          static_cast<float>(cachedChapterPageNumber) / static_cast<float>(cachedChapterTotalPageCount);
      int newPage = static_cast<int>(progress * static_cast<float>(section->pageCount));
      if (newPage < 0) newPage = 0;
      if (section->pageCount > 0 && newPage >= static_cast<int>(section->pageCount)) {
        newPage = section->pageCount - 1;
      }
      if (newPage != section->currentPage) {
        section->currentPage = newPage;
        changed = true;
      }
    }
  }

  if (completedRelayout && statusBarRelayoutOffset && currentSpineIndex == statusBarRelayoutSpine)
    statusBarRelayoutPage = section->currentPage;

  clearDeferredReposition();
  if (completedRelayout) {
    progressSaveRequiredAfterRelayout = true;
  }
  return changed;
}

bool EpubReaderActivity::saveProgress(int spineIndex, int currentPage, int pageCount,
                                      const bool allowDuringFootnotePreview,
                                      std::optional<uint32_t> visibleTextOffset) {
  if (searchPreview) return true;
  if (activeFootnotePreview && !allowDuringFootnotePreview) {
    return true;
  }
  if (!epub) {
    return false;
  }
  // Manual server sync reloads the saved file and already supports download-only
  // recovery. Do not publish an unknown fallback or update Home's cached percent.
  if (progressSaveDebouncer.preservesFallback((static_cast<uint32_t>(spineIndex) << 16) |
                                              static_cast<uint16_t>(currentPage))) {
    return true;
  }
  // A preview section's page table describes the note, not the chapter being saved, so
  // its offsets must never be attached to the reading-origin save.
  if (!visibleTextOffset && !activeFootnotePreview && section && spineIndex == currentSpineIndex && currentPage >= 0 &&
      currentPage < section->pageCount) {
    visibleTextOffset = section->getVisibleTextOffsetForPage(static_cast<uint16_t>(currentPage));
  }
  if (section && section->isBuilding() && spineIndex == currentSpineIndex) {
    // Free lazy-build cache files before opening progress.bin; X4/SdFat can reject
    // another file open while a still-building EPUB section keeps files open.
    section->releaseBuildFile();
  }
  const bool saved = EpubReaderUtils::saveProgress(*epub, spineIndex, currentPage, pageCount, visibleTextOffset);
  if (saved) {
    // A completed layout can have exactly the same page, count and offset
    // as the old one. Retire the hint even if the progress write was deduplicated.
    if (!relayoutWindow && hasReflowCheckpoint && EpubReflowCheckpoint::clear(*epub)) hasReflowCheckpoint = false;
    lastSavedSpineIndex = spineIndex;
    lastSavedPage = currentPage;
    lastSavedPageCount = pageCount;
    // Home reads this lightweight value instead of opening the EPUB, so keep it
    // in sync with the position file written above.
    const bool confirmedFinal = isFinalDisplayPage() && spineIndex == currentSpineIndex &&
                                currentPage == section->currentPage && pageCount == section->pageCount;
    cachedFinalDisplayPage = confirmedFinal && lastPresentedSpine == spineIndex && lastPresentedPage == currentPage;
    RecentBookProgress::saveCachedEpubPercent(*epub, spineIndex, currentPage, pageCount, cachedFinalDisplayPage);
    const uint32_t positionKey = (static_cast<uint32_t>(spineIndex) << 16) | static_cast<uint16_t>(currentPage);
    progressSaveDebouncer.markPersisted(positionKey, static_cast<uint32_t>(pageCount));
    pendingSyncDue.store(true, std::memory_order_relaxed);
  }
  return saved;
}

namespace {
EpubReflowCheckpoint::Key reflowKey(const Epub& epub, const ReaderRenderSpec& spec, uint32_t offset, int spine,
                                    int page, int count) {
  return {Section::completedLayoutIdentity(epub, spec), offset, static_cast<uint16_t>(spine),
          static_cast<uint16_t>(page), static_cast<uint16_t>(count)};
}
}  // namespace

bool EpubReaderActivity::saveReadingProgress() {
  if (relayoutWindow) {
    // Keep the prior layout's page/count as a legacy hint. Only the source
    // coordinate identifies the painted passage across layouts and devices.
    auto& window = *relayoutWindow;
    window.preview->releaseBuildFile();
    if (window.exact) window.exact->releaseBuildFile();
    if (!saveProgress(currentSpineIndex, cachedChapterPageNumber, cachedChapterTotalPageCount, false,
                      window.paintedOffset))
      return false;
    if (progressSaveDebouncer.hasUnreadableProgress()) return true;
    // A turn can move currentPage before the display task paints it. Sleep
    // must remember the last displayed page, even for equal text offsets.
    if (window.paintedPage >= 0 && window.checkpointedPage != window.paintedPage) {
      const auto start = window.preview->getVisibleTextOffsetForPage(window.paintedPage);
      if (start && window.preview->reflowBreak()) {
        const EpubReflowCheckpoint checkpoint{window.preview->reflowBreak(), static_cast<uint16_t>(window.paintedPage),
                                              *start};
        if (checkpoint.save(*epub, reflowKey(*epub, window.spec, window.paintedOffset, currentSpineIndex,
                                             cachedChapterPageNumber, cachedChapterTotalPageCount))) {
          window.checkpointedPage = window.paintedPage;
          hasReflowCheckpoint = true;
        } else
          LOG_ERR("ERS", "Could not cache the displayed reflow page");
      }
    }
    return true;
  }
  const bool preview = activeFootnotePreview || !pendingFootnotePreviewAnchor.empty();
  const auto progress = EpubLinkReturnState::readingProgress(
      savedPositions, footnoteDepth, preview, progressSaveDebouncer, lastSavedSpineIndex, lastSavedPageCount);
  if (!progress) return true;
  return saveProgress(progress->spineIndex, progress->pageNumber, progress->pageCount,
                      /*allowDuringFootnotePreview=*/preview);
}

bool EpubReaderActivity::saveLinkStack() const {
  return EpubLinkReturnState::save(epub->getCachePath(), savedPositions, footnoteDepth,
                                   activeFootnotePreview || !pendingFootnotePreviewAnchor.empty());
}

void EpubReaderActivity::loadLinkStack() {
  int depth = 0;
  EpubLinkReturnState::load(epub->getCachePath(), savedPositions, depth, epub->getSpineItemsCount());
  footnoteDepth.store(depth, std::memory_order_relaxed);
}

bool EpubReaderActivity::queueProgressSave(const int spineIndex, const int currentPage, const int pageCount,
                                           const bool forceSave) {
  if (activeFootnotePreview || searchPreview) {
    return true;
  }
  const uint32_t positionKey = (static_cast<uint32_t>(spineIndex) << 16) | static_cast<uint16_t>(currentPage);
  if (!progressSaveDebouncer.observe(positionKey, static_cast<uint32_t>(pageCount)) && !forceSave) {
    return true;
  }
  return saveProgress(spineIndex, currentPage, pageCount);
}

EpubReaderActivity::DrawerLayout::~DrawerLayout() {
  if (!window || !window->preview) return;
  window->preview->abandonBuild();
  window->preview->discardRelayoutPreview();
}

bool EpubReaderActivity::stageDrawerLayout(const int fontId) {
  const auto mode = normalizeRenderMode(SETTINGS.epubRenderMode);
  if (mode != EpubRenderMode::CrossInkDefault || SETTINGS.indexingMethod != CrossPointSettings::INDEXING_INCREMENTAL ||
      SETTINGS.embeddedStyle != lastRelayoutEmbeddedStyle || (!section && !relayoutWindow)) {
    drawerLayout.reset();
    return false;
  }
  const auto layout = computeReaderViewportLayout(renderer, false, false);
  const auto spec =
      readerRenderSpecForProfile(fontId, layout.viewportWidth, layout.viewportHeight, buildProfileForRenderMode(mode));
  if (drawerLayout && readerRenderSpecSignature(drawerLayout->spec) == readerRenderSpecSignature(spec))
    return !drawerLayout->ready;
  // The page is stationary for the lifetime of this drawer, including
  // consecutive changes. Drop only the superseded scratch layout.
  const auto anchor = drawerLayout ? drawerLayout->anchor : SectionAnchor{};
  drawerLayout = makeUniqueNoThrow<DrawerLayout>();
  if (!drawerLayout) return false;
  drawerLayout->spec = spec;
  drawerLayout->anchor = anchor;
  return true;
}

bool EpubReaderActivity::advanceDrawerLayout() {
  if (!drawerLayout || drawerLayout->ready) return false;
  if (readerInputWakePending() || !activityManager.canUpdateBackdropInPlace()) return true;
  if (!MemoryBudget::hasHeap(MemoryBudget::snapshot(), MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_FREE,
                             MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_MAX_ALLOC)) {
    drawerLayout.reset();
    return false;
  }
  auto& work = *drawerLayout;
  if (!work.window) {
    suspendNextChapterBuild();
    if (relayoutWindow) {
      work.anchor.offset = relayoutWindow->visibleOffset;
      work.anchor.startParagraph = relayoutWindow->preview->reflowBreak();
    } else if (section && work.anchor.page < 0) {
      section->releaseBuildFile();
      work.anchor = readSectionAnchor();
    }
    if (!work.anchor.offset || !work.anchor.startParagraph) return false;
    work.window = makeUniqueNoThrow<RelayoutWindow>();
    if (!work.window) return false;
    // A drawer reopened during reflow must leave the displayed parser
    // and its file intact until the user actually accepts another layout.
    work.window->alternateCache = relayoutWindow && !relayoutWindow->alternateCache;
    work.window->visibleOffset = *work.anchor.offset;
    work.window->spec = work.spec;
    work.budget.emplace(millis());
  }
  const auto step = buildPreview(*work.window, work.anchor.startParagraph, 0, *work.budget, true);
  if (step == PreviewStep::Failed) {
    drawerLayout.reset();
    return false;
  }
  work.ready = step == PreviewStep::Ready;
  return !work.ready;
}

EpubReaderActivity::PreviewStep EpubReaderActivity::buildPreview(RelayoutWindow& window, const uint16_t paragraph,
                                                                 const uint32_t startOffset,
                                                                 EpubRelayoutPreviewBudget& budget, const bool idle,
                                                                 const EpubReflowCheckpoint* restore) {
  const auto started = millis();
  const auto& spec = window.spec;
#if CROSSINK_SCALABLE_FONTS
  const BookFontSystem::RelayoutFontScope fonts(bookFontSystem, spec.publisherFonts != PublisherFonts::Off);
#endif
  if (!window.preview) {
    window.preview = makeUniqueNoThrow<Section>(
        epub, currentSpineIndex, renderer,
        window.alternateCache ? ".drawer.relayout-preview" : Section::RELAYOUT_PREVIEW_CACHE_SUFFIX);
    if (!window.preview || !window.preview->hasHtmlCache()) return PreviewStep::Failed;
    SectionBuildOptions options{};
    options.relayoutPreviewParagraph = paragraph;
    options.previewStartOffset = startOffset;
    options.previewMaxPages = EpubReflowCheckpoint::maxPages;
    options.deferAdvancePrewarm = true;
    options.cancelContext = &budget;
    options.shouldCancel = [](void* context) {
      return static_cast<const EpubRelayoutPreviewBudget*>(context)->shouldCancel(millis());
    };
    if (!window.preview->startBuild(spec, options)) return PreviewStep::Failed;
  }
  auto& preview = *window.preview;
  struct ReleaseFiles {
    Section& preview;
    ~ReleaseFiles() { preview.releaseBuildFile(); }
  } release{preview};
  while (preview.isBuilding() && !fontStepPending.load() && !budget.shouldCancel(millis())) {
    if (idle && (millis() - started >= 25 || readerInputWakePending() || mappedInput.hasPendingActivity() ||
                 !activityManager.canUpdateBackdropInPlace()))
      return PreviewStep::More;
    const int before = preview.pageCount;
#if CROSSINK_SCALABLE_FONTS
    const auto fontLoadBefore = bookFontSystem.previewFontLoadMs();
#endif
    if (!preview.buildSomeMore(1, /*singleParseStep=*/true)) return PreviewStep::Failed;
#if CROSSINK_SCALABLE_FONTS
    if (fonts.needsExact()) return PreviewStep::Failed;
    budget.noteFontLoad(bookFontSystem.previewFontLoadMs() - fontLoadBefore);
#endif
    for (int page = before; page < preview.pageCount; ++page) budget.notePageWritten(millis());
    if (restore) {
      if (preview.pageCount <= restore->page) continue;
      if (preview.reflowBreak() != restore->paragraph ||
          preview.getVisibleTextOffsetForPage(restore->page) != restore->pageStart)
        return PreviewStep::Failed;
      preview.currentPage = restore->page;
      window.last = restore->page + 2;
      return PreviewStep::Ready;
    }
    if (preview.pageCount == 0) continue;
    const auto start = preview.getVisibleTextOffsetForPage(0);
    if (!start || *start >= window.visibleOffset) return PreviewStep::Failed;
    // An unfinished next page can already prove which complete page
    // owns the cursor. A sealed preview may have stopped at its page cap,
    // so its final page alone is not evidence that the cursor was reached.
    if (!preview.isBuilding()) {
      const auto last = preview.getVisibleTextOffsetForPage(preview.pageCount - 1);
      if (!last || *last < window.visibleOffset) return PreviewStep::Failed;
    }
    const auto here = preview.getPageForVisibleTextOffset(window.visibleOffset);
    if (here) {
      preview.currentPage = *here;
      window.last = *here + 2;
      return PreviewStep::Ready;
    }
  }
  return PreviewStep::Failed;
}

bool EpubReaderActivity::tryRelayoutWindow(const ReaderRenderSpec& spec, const bool coveredResume) {
  const bool opening = !firstOpenPagePresented.load(std::memory_order_acquire);
  // A saved text coordinate is independent of the old screen dimensions.
  // Start at a prose boundary shortly before it, even without an old layout.
  constexpr uint32_t contextCharacters = 1200;
  const bool resume = opening && pendingSavedPositionResume && hasIndexingPsram && cachedVisibleTextOffset &&
                      cachedChapterPageNumber >= 4 && !keptOffer && pendingClippingIndex == UINT16_MAX &&
                      pendingParagraphIndex == UINT16_MAX;
  if (coveredResume && !resume) return false;
  uint16_t hint = std::exchange(relayoutWindowParagraph, 0);
  if ((!resume && !hint) || !cachedVisibleTextOffset || cachedSpineIndex != currentSpineIndex ||
      !pendingRelayoutReposition || pendingPageJump || pendingPercentJump || pendingReferenceUnitOffset ||
      !pendingAnchor.empty() || (opening && !resume) || automaticPageTurnActive || activeFootnotePreview ||
      (!resume && spec.embeddedStyle != lastRelayoutEmbeddedStyle) ||
      spec.renderMode != EpubRenderMode::CrossInkDefault ||
      !MemoryBudget::hasHeap(MemoryBudget::snapshot(), MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_FREE,
                             MemoryBudget::OPTIONAL_EPUB_REBUILD_MIN_MAX_ALLOC))
    return false;

  std::optional<EpubReflowCheckpoint> restore;
  if (resume) {
    restore = EpubReflowCheckpoint::load(*epub, reflowKey(*epub, spec, *cachedVisibleTextOffset, currentSpineIndex,
                                                          cachedChapterPageNumber, cachedChapterTotalPageCount));
    if (restore) {
      hasReflowCheckpoint = true;
      hint = restore->paragraph;
    } else if (coveredResume || footnoteDepth || *cachedVisibleTextOffset <= 2 * contextCharacters)
      return false;
  }
  const uint16_t paragraph = hint ? hint : 1;
  suspendNextChapterBuild();
  const auto started = millis();
  std::unique_ptr<RelayoutWindow> window;
  bool ready = false;
  if (drawerLayout && drawerLayout->window && drawerLayout->anchor.startParagraph == paragraph &&
      drawerLayout->anchor.offset == cachedVisibleTextOffset &&
      readerRenderSpecSignature(drawerLayout->spec) == readerRenderSpecSignature(spec)) {
    ready = drawerLayout->ready;
    window = std::move(drawerLayout->window);
    // Retiring the previous chapter or paused window releases kerning
    // for every SD font. A resumed parser skips startBuild(), so rearm
    // the selected face before it measures any more text.
    if (window->preview->isBuilding()) {
      if (auto* cache = renderer.getFontCacheManager()) cache->beginSdLayoutKerning(spec.fontId);
    }
  }
  drawerLayout.reset();
  if (!window) {
    window = makeUniqueNoThrow<RelayoutWindow>();
    if (!window) return false;
    window->spec = spec;
    window->visibleOffset = *cachedVisibleTextOffset;
  }
  EpubRelayoutPreviewBudget budget(started);
  if (!ready)
    ready = buildPreview(*window, paragraph, resume && !hint ? *cachedVisibleTextOffset - contextCharacters : 0, budget,
                         false, restore ? &*restore : nullptr) == PreviewStep::Ready;
  if (!ready || fontStepPending.load()) {
    if (fontStepPending.load()) relayoutWindowParagraph = paragraph;
    if (window->preview) {
      window->preview->abandonBuild();
      window->preview->discardRelayoutPreview();
    }
    return false;
  }
  window->statusPageOrigin = window->preview->currentPage - std::exchange(pendingStatusPageDelta, 0);
  window->restoredOverCache = coveredResume;
  relayoutWindow = std::move(window);
  activeSectionFontId = spec.fontId;
  relayoutWindowActive.store(true, std::memory_order_release);
  LOG_DBG("ERS", "Relayout preview ready in %lu ms: page=%u available=%u", millis() - started,
          relayoutWindow->preview->currentPage, relayoutWindow->preview->pageCount);
  return true;
}

void EpubReaderActivity::startDisplayedPageInterval(const float percent) {
  if (!activeFootnotePreview) {
    renderedProgressPermille = percent >= 0.0f && percent <= 100.0f ? static_cast<int16_t>(percent * 10 + 0.5f)
                                                                    : ReadingSessionJournal::UNKNOWN_PROGRESS;
    pluginEvents.rendered(static_cast<int>(std::max(0.0f, percent) * 100));
  }
  pageShownAtMs = activeFootnotePreview ? 0UL : millis();
  startDailyReadingInterval();
}

bool EpubReaderActivity::renderRelayoutWindow() {
  auto& window = *relayoutWindow;
  window.clock[0] = '\0';
  if (window.exact) window.exact->releaseBuildFile();
  window.preview->releaseBuildFile();
  auto page = window.preview->loadPage(window.preview->currentPage);
  if (!page) return false;
  const uint16_t fittedSpacing = page->fittedLineSpacingTenths;
  currentPageFootnotes = std::move(page->footnotes);
  readingSpeedPageWords = {};
#if CROSSINK_SCALABLE_FONTS
  const BookFontSystem::RelayoutFontScope fonts(bookFontSystem, window.spec.publisherFonts != PublisherFonts::Off);
#endif
  const auto layout = computeReaderViewportLayout(renderer, false, false);
  if (!renderContents(std::move(page), window.spec.fontId, layout.marginTop, layout.marginRight, layout.marginBottom,
                      layout.marginLeft, /*updatePanel=*/true))
    return false;
  pageBufferStale.store(false, std::memory_order_relaxed);
  lastRenderCompleteMs = millis();
  window.lastInteractionAt = lastRenderCompleteMs;
  window.lastCheckedPageCount = -1;
  if (!window.presented && !firstOpenPagePresented.exchange(true, std::memory_order_acq_rel)) {
    LOG_DBG("OPEN", "Presented saved EPUB passage (spine=%d offset=%lu)", currentSpineIndex,
            static_cast<unsigned long>(window.visibleOffset));
  }
  lastRelayoutEmbeddedStyle = window.spec.embeddedStyle;
  lastPresentedFittedSpacing = fittedSpacing;
  if (!window.presented || window.paintedOffset != window.visibleOffset || !pageShownAtMs) {
    if (pageShownAtMs) recordCurrentPageReadingTime("preview", true);
    const float fraction =
        cachedChapterTotalPageCount > 0 ? static_cast<float>(cachedChapterPageNumber) / cachedChapterTotalPageCount : 0;
    window.percent = epub->calculateProgress(currentSpineIndex, std::clamp(fraction, 0.0f, 1.0f)) * 100.0f;
    startDisplayedPageInterval(window.percent);
  }
  window.paintedOffset = window.visibleOffset;
  window.paintedPage = window.preview->currentPage;
  window.presented = true;
  takePendingScreenshot();
  return true;
}

bool EpubReaderActivity::advanceRelayoutPreview() {
  auto& window = *relayoutWindow;
  auto& preview = *window.preview;
  if (!preview.isBuilding()) return false;

  const bool canContinue = backgroundSectionBuildHasHeap();
  // Keep a spare offset beyond the preview window for the next-turn handoff.
  if (canContinue && preview.pageCount <= window.last + 1) {
#if CROSSINK_SCALABLE_FONTS
    const BookFontSystem::RelayoutFontScope fonts(bookFontSystem, window.spec.publisherFonts != PublisherFonts::Off);
#endif
    if (!preview.buildSomeMore(1, /*singleParseStep=*/true)) return false;
    preview.releaseBuildFile();
#if CROSSINK_SCALABLE_FONTS
    if (fonts.needsExact()) return false;
#endif
  }

  if (preview.isBuilding() && (!canContinue || preview.pageCount > window.last + 1)) {
    // Seal the private window and free its parser before starting exact layout.
    // Previous pages were laid out on the way to the cursor; the forward
    // pair is the first new work after the current page is on the glass.
    preview.suspendBuild();
    if (preview.pageCount == 0) return false;
    LOG_DBG("ERS", "Relayout preview lookahead ended: available=%u", preview.pageCount);
  }
  if (window.pendingPage >= 0 && (window.pendingPage < preview.pageCount || !preview.isBuilding())) {
    const int target = std::exchange(window.pendingPage, -1);
    selectRelayoutPreviewPage(target);
    if (!relayoutWindow || !relayoutWindow->edgeDirection) requestUpdate();
  }
  return true;
}

bool EpubReaderActivity::advanceExactRelayout() {
  auto& window = *relayoutWindow;
  auto candidate = std::move(window.coveredSection);
  if (candidate) {
    const auto match = candidate->alignToRelayoutPreview(*window.preview);
    if (match == Section::PreviewMatch::Ready) {
      window.exact = std::move(candidate);
      LOG_INF("OPEN", "Reusing cached chapter after reflow: pages=%u", window.exact->pageCount);
      return true;
    }
    if (match == Section::PreviewMatch::Incompatible) candidate.reset();
  }
  // Saving may bypass neighbor preparation. Never keep both parsers alive.
  if (window.preview->isBuilding()) window.preview->abandonBuild();
  if (!window.exact) {
    if (!backgroundSectionBuildHasHeap()) return false;
    // A matching partial may end inside the preview's lookahead. Extend it
    // in place so suspending a shorter replay preserves the old watermark.
    // A different paragraph break requires an independent replacement.
    if (!candidate) {
      candidate = makeUniqueNoThrow<Section>(epub, currentSpineIndex, renderer,
                                             sectionCacheSuffixForRenderMode(window.spec.renderMode));
      if (!candidate) return false;
    }
    SectionBuildOptions options{};
    options.reflowBreakParagraph = window.preview->reflowBreak();
    options.deferAdvancePrewarm = true;
    options.retainReaderFontMetrics =
        retainRelayoutFontMetrics &&
        MemoryBudget::hasHeap(MemoryBudget::snapshot(), MemoryBudget::EPUB_TEXT_LAYOUT_MIN_FREE + 16 * 1024,
                              MemoryBudget::EPUB_TEXT_LAYOUT_MIN_MAX_ALLOC);
    if (!candidate->hasHtmlCache() || !candidate->startBuild(window.spec, options)) return false;
    window.exact = std::move(candidate);
  } else if (window.exact->isBuilding()) {
    if (!backgroundSectionBuildHasHeap()) return false;
    // Amortize reopening and syncing the temp file, but give input priority
    // between parse steps. One statement-sized XML chunk remains the minimum.
    const auto started = millis();
    for (int i = 0; i < 3 && window.exact->isBuilding(); ++i) {
      if (!window.exact->buildSomeMore(BACKGROUND_BUILD_PAGES_PER_TICK, /*singleParseStep=*/true)) return false;
      if (readerInputWakePending() || mappedInput.hasPendingActivity() || !activityManager.canUpdateBackdropInPlace() ||
          millis() - started >= 8)
        break;
    }
  }
  window.exact->releaseBuildFile();
  return true;
}

void EpubReaderActivity::discardRelayoutWindow(const bool useExact) {
  if (relayoutWindow->presented && pageShownAtMs) recordCurrentPageReadingTime("preview_end", true);
  // A second layout edit can replace a preview after one or more turns.
  // Carry only the displayed estimate, leaving the saved text anchor alone.
  pendingStatusPageDelta = !useExact && relayoutWindowParagraph && relayoutWindow->paintedPage >= 0
                               ? relayoutWindow->paintedPage - relayoutWindow->statusPageOrigin
                               : 0;
  cachedVisibleTextOffset = relayoutWindow->visibleOffset;
  relayoutWindow->preview->abandonBuild();
  if (relayoutWindow->exact) relayoutWindow->exact->releaseBuildFile();
  if (useExact) {
    section = std::move(relayoutWindow->exact);
    // Like a foreground relayout, this build now owns the visible layout.
    if (section) section->keepReplacementLayoutOnSuspend();
  } else if (relayoutWindow->exact)
    relayoutWindow->exact->abandonBuild();
  relayoutWindow->preview->discardRelayoutPreview();
  relayoutWindow.reset();
  relayoutWindowActive.store(false, std::memory_order_release);
}

void EpubReaderActivity::pauseRelayoutForReaderMenu() {
  // Caller holds the render lock, so a parser slice cannot race the pause.
  if (!relayoutWindow || relayoutWindow->readerMenuPaused) return;
  auto& window = *relayoutWindow;
  window.readerMenuPaused = true;
  window.edgeDirection = 0;
  window.pendingPage = -1;
  window.preview->releaseBuildFile();
  if (window.exact) window.exact->releaseBuildFile();
  idleChapterWork.store(IdleChapterWork::None, std::memory_order_relaxed);
  LOG_DBG("ERS", "Paused EPUB reflow for reader drawer");
}

// The explicit destination wins even when it is in the same spine.
void EpubReaderActivity::discardRelayoutForJump() {
  relayoutWindowParagraph = 0;
  discardRelayoutWindow(false);
  clearDeferredReposition();
  retainRelayoutFontMetrics = false;
}

bool EpubReaderActivity::finishRelayoutReaderMenu(const bool invalidateLayout, const bool needsExactPosition,
                                                  const bool jumping) {
  RenderLock lock(*this);
  if (!relayoutWindow || !relayoutWindow->readerMenuPaused) return true;
  if (invalidateLayout) {
    // The old render spec is no longer usable; keep the source-text anchor
    // rather than trying to finish a layout with a replaced font or viewport.
    // The drawer batches edits until dismissal. Cancel the superseded parser
    // but retain its start hint even when no canonical section exists yet.
    if (jumping) {
      discardRelayoutForJump();
    } else {
      relayoutWindowParagraph = relayoutWindow->preview->reflowBreak();
      discardRelayoutWindow(false);
    }
    return true;
  }
  relayoutWindow->readerMenuPaused = false;
  relayoutWindow->lastInteractionAt = millis();
  if (needsExactPosition) return resolveRelayoutWindowForSave();
  LOG_DBG("ERS", "Resumed EPUB reflow after reader drawer");
  return true;
}

bool EpubReaderActivity::finishIdleRelayoutWindow(const uint32_t now) {
  constexpr uint32_t RELAYOUT_QUIET_MS = 1200;
  if (!relayoutWindow) return false;
  const auto& window = *relayoutWindow;
  if (window.readerMenuPaused || !window.presented || !window.exact || window.pendingPage >= 0 ||
      window.paintedPage != window.preview->currentPage || window.paintedOffset != window.visibleOffset ||
      (!window.edgeDirection && static_cast<uint32_t>(now - window.lastInteractionAt) < RELAYOUT_QUIET_MS) ||
      window.exact->reflowPage() < 0)
    return false;
  // The paragraph break gives an unambiguous index even for consecutive
  // illustrations with identical offsets. Check both sides of the page
  // before turning or adopting it, without polling the SD card each loop.
  const int current = window.preview->currentPage;
  const int page = window.exact->reflowPage() + current;
  const int count = window.exact->pageCount;
  if (page >= count || (page + 1 == count && window.exact->isBuilding())) return false;
  if (window.lastCheckedPageCount == count && !window.edgeDirection) return false;
  relayoutWindow->lastCheckedPageCount = count;
  const auto start = window.preview->getVisibleTextOffsetForPage(current);
  const auto next =
      current + 1 < window.preview->pageCount ? window.preview->getVisibleTextOffsetForPage(current + 1) : std::nullopt;
  if (!start || window.exact->getVisibleTextOffsetForPage(page) != start ||
      (next && (page + 1 >= count || window.exact->getVisibleTextOffsetForPage(page + 1) != next))) {
    // A failed cache read cannot certify a silent transition. Recover
    // explicitly on navigation, keeping the panel untouched while idle.
    if (!window.edgeDirection) return false;
    relayoutWindowExit = window.edgeDirection > 0 ? RelayoutWindowExit::NextPage : RelayoutWindowExit::PreviousPage;
    relayoutWindowExitPendingPaint = true;
    discardRelayoutWindow(true);
    requestUpdate();
    return true;
  }

  const int direction = window.edgeDirection;
  // The displayed reading interval continues across this metadata change.
  relayoutWindow->presented = false;
  discardRelayoutWindow(true);
  applyDeferredReposition(false, static_cast<uint16_t>(page));
  lastPresentedSpine = currentSpineIndex;
  lastPresentedPage = section->currentPage;
  if (!queueProgressSave(currentSpineIndex, lastPresentedPage, section->estimatedTotalPages(), true))
    queueProgressSaveError();
  progressSaveRequiredAfterRelayout = false;
  if (direction) relayoutWindowExit = direction > 0 ? RelayoutWindowExit::NextPage : RelayoutWindowExit::PreviousPage;
  LOG_DBG("ERS", "Reflow handoff without redraw: spine=%d page=%d", currentSpineIndex, lastPresentedPage);
  return true;
}

void EpubReaderActivity::handleReaderButtonShortcut(const ReaderButtonShortcuts::Result& side) {
  if (side.longPress) {
    if (side.front)
      mappedInput.suppressNextFrontRelease(side.up ? MappedInputManager::Button::Left
                                                   : MappedInputManager::Button::Right);
    else
      mappedInput.suppressNextSideRelease(side.up ? MappedInputManager::Button::Up : MappedInputManager::Button::Down);
  }
  switch (side.action) {
    case CrossPointSettings::PAGE_TURN:
    case CrossPointSettings::PREVIOUS_PAGE: {
      const bool forward = side.action == CrossPointSettings::PAGE_TURN;
      if (relayoutWindowActive.load()) {
        RenderLock lock(*this);
        if (relayoutWindow) {
          if (!relayoutWindow->readerMenuPaused) turnRelayoutWindow(forward);
          return;
        }
      }
      requestManualPageTurn(forward, side.front && deviceUsesMetalioFrontButtons() ? "front_touch" : "side");
      break;
    }
    case CrossPointSettings::SIDE_PREVIOUS_CHAPTER:
    case CrossPointSettings::SIDE_NEXT_CHAPTER: {
      const bool next = side.action == CrossPointSettings::SIDE_NEXT_CHAPTER;
      if (handleEndOfBookPageTurn(next)) break;
      clearPendingManualPageTurns();
      RenderLock lock(*this);
      if (!next && isAtBookStart()) break;
      // Side Previous returns to the start of this chapter first. A preview
      // has a source offset but its page numbers are relative to the window.
      const bool restart = !side.front && !next &&
                           (relayoutWindow ? relayoutWindow->visibleOffset != 0 : section && section->currentPage > 0);
      if (relayoutWindow) {
        // The end screen has no page of its own to record. Keep the painted
        // passage and retire pending writes from the superseded layout.
        if (next && currentSpineIndex + 1 == epub->getSpineItemsCount()) {
          if (!saveReadingProgress()) {
            queueProgressSaveError();
            requestUpdate();
            return;
          }
          progressSaveDebouncer = {};
        }
        discardRelayoutForJump();
      }
      if (restart && section) {
        section->currentPage = 0;
      } else {
        nextPageNumber = 0;
        if (next)
          currentSpineIndex++;
        else if (!restart && currentSpineIndex > 0)
          currentSpineIndex--;
        section.reset();
      }
      requestUpdate();
      break;
    }
    case CrossPointSettings::SIDE_INCREASE_FONT:
    case CrossPointSettings::SIDE_DECREASE_FONT:
      stepReaderFont(side.action == CrossPointSettings::SIDE_INCREASE_FONT, false);
      break;
    case CrossPointSettings::SIDE_ROTATE_COUNTERCLOCKWISE:
    case CrossPointSettings::SIDE_ROTATE_CLOCKWISE:
      applyOrientation(ReaderUtils::rotatedOrientation(SETTINGS.orientation,
                                                       side.action == CrossPointSettings::SIDE_ROTATE_CLOCKWISE));
      requestUpdate();
      break;
    case CrossPointSettings::SIDE_ROTATE_FLIP:
      applyOrientation(ReaderUtils::flippedOrientation(SETTINGS.orientation));
      requestUpdate();
      break;
    case CrossPointSettings::IGNORE:
      break;
    default: {
      const auto action = static_cast<CrossPointSettings::SHORT_PWRBTN>(side.action);
      // Metalio double taps for sync and screenshots also need the exact page.
      const bool exactDoubleTap =
          deviceUsesMetalioFrontButtons() && side.front && side.doublePress &&
          (action == CrossPointSettings::SYNC_PROGRESS || action == CrossPointSettings::SCREENSHOT);
      if (relayoutWindowActive.load() && action != CrossPointSettings::FILE_BROWSER &&
          action != CrossPointSettings::ZOOM_IMAGE &&
          (exactDoubleTap || !isPowerButtonActionAvailableOutsideReader(action))) {
        RenderLock lock(*this);
        if (relayoutWindow && (relayoutWindow->readerMenuPaused || !resolveRelayoutWindowForSave())) {
          requestUpdate();
          return;
        }
      }
      if (action == CrossPointSettings::QUICK_LOCK)
        handleGlobalPowerButtonAction(action, ReaderButtonShortcuts::quickLockTrigger(side));
      else if (!handleShortcutAction(action))
        handleGlobalPowerButtonAction(action);
      break;
    }
  }
}

void EpubReaderActivity::loopRelayoutWindow() {
#if CROSSINK_APP_CAP_TOUCH
  if (handlePinchFontResize()) return;
#endif
  // Consume mapped physical actions before testing raw front releases.
  // Injected chord releases still pass through to detectPageTurn.
  const auto shortcut = readerButtonShortcuts.update(mappedInput, mappedInput.buttonSampleTime());
  if (ReaderButtonShortcuts::shouldConsume(shortcut, mappedInput)) {
    if (shortcut.triggered) handleReaderButtonShortcut(shortcut);
    return;
  }
  const auto touch =
      ReaderUtils::detectTouchPageTurn(renderer, mappedInput, ReaderUtils::isRtlBookLanguage(epub->getLanguage()));
  const auto [prev, next, side, tilt] = ReaderUtils::detectPageTurn(mappedInput);
  // A left-edge swipe can be both a page turn and the synthetic Back gesture.
  // Match the normal reader: an allowed page turn wins while reflow is active.
  const bool back = !touch.prev && !touch.next &&
                    (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasHomeGesture());
  const bool confirm = mappedInput.wasReleased(MappedInputManager::Button::Confirm);
  const auto longPressMenuAction = SETTINGS.effectiveLongPressMenuAction();
  if (!back && (confirm || mappedInput.isPressed(MappedInputManager::Button::Confirm)) &&
      mappedInput.getHeldTime() >= SETTINGS.getReaderButtonLongPressDuration() &&
      (longPressMenuAction == CrossPointSettings::LONG_MENU_OFF ||
       longPressMenuAction == CrossPointSettings::LONG_MENU_ZOOM_IMAGE) &&
      openImageZoom(longPressMenuAction == CrossPointSettings::LONG_MENU_OFF))
    return;
  const bool menu = confirm || ReaderUtils::isTouchMenuGesture(mappedInput);
  const bool turn = prev || next || touch.prev || touch.next;
  // Never drop a release because a short background parse slice owns the lock.
  RenderLock lock(*this, back || menu || turn ? RenderLock::Mode::Blocking : RenderLock::Mode::Try);
  if (!lock.ownsLock() || !relayoutWindow || relayoutWindow->readerMenuPaused) return;
  if (menu && !back) {
    // openReaderMenu takes the same lock and snapshots the still-visible page.
    pauseRelayoutForReaderMenu();
    lock.unlock();
    openReaderMenu();
    return;
  }
  const auto& window = *relayoutWindow;
  if (back) {
    lock.unlock();
    onGoHome();
    return;
  }
  if (turn) {
    turnRelayoutWindow(next || touch.next);
    return;
  }
  const uint32_t now = millis();
  if (mappedInput.hasPendingActivity() || readerInputWakePending()) {
    relayoutWindow->lastInteractionAt = now;
    return;
  }
  flushFirstOpenRecents();
  pluginEvents.pollWhenIdle(getCurrentBookPath());
  if (finishIdleRelayoutWindow(now)) return;
  if ((window.preview->isBuilding() || !window.exact || window.exact->isBuilding()) && now - lastIdleIndexMs >= 40) {
    requestIdleChapterWork(IdleChapterWork::Relayout);
  }
}

void EpubReaderActivity::turnRelayoutWindow(const bool forward) {
  auto& window = *relayoutWindow;
  const int target = window.preview->currentPage + (forward ? 1 : -1);
  lastPageTurnTime = millis();
  window.edgeDirection = 0;
  if (forward && target <= window.last && target >= window.preview->pageCount && window.preview->isBuilding()) {
    // Keep showing the readable page. A single pending turn takes priority in
    // the next parse slice; repeated taps cannot queue a second advance.
    window.pendingPage = target;
    requestIdleChapterWork(IdleChapterWork::Relayout);
    return;
  }
  window.pendingPage = -1;
  selectRelayoutPreviewPage(target);
  if (!window.edgeDirection) requestUpdate();
}

void EpubReaderActivity::selectRelayoutPreviewPage(const int target) {
  auto& window = *relayoutWindow;
  if (target >= 0 && target < window.preview->pageCount) {
    if (const auto anchor = window.preview->getVisibleTextOffsetForPage(static_cast<uint16_t>(target))) {
      window.visibleOffset = *anchor;
      window.preview->currentPage = target;
      return;
    }
  }
  // Keep the current page on the panel while exact layout catches up.
  // Dispatch one normal turn once its source page is known.
  window.edgeDirection = target > window.preview->currentPage ? 1 : -1;
  requestIdleChapterWork(IdleChapterWork::Relayout);
}

bool EpubReaderActivity::resolveRelayoutWindowForSave() {
  // Menu operations and shortcuts requiring an exact page may wait for catch-up.
  while (!relayoutWindow->exact ||
         !relayoutWindow->exact->getPageForVisibleTextOffset(relayoutWindow->visibleOffset).has_value()) {
    if ((relayoutWindow->exact && !relayoutWindow->exact->isBuilding()) || !advanceExactRelayout()) {
      discardRelayoutWindow(false);
      return false;
    }
    delay(1);  // Let the device service input and its watchdog during a deep exit catch-up.
  }
  discardRelayoutWindow(true);
  if (!applyDeferredReposition(false)) return false;
  return saveProgress(currentSpineIndex, section->currentPage, section->estimatedTotalPages());
}

bool EpubReaderActivity::ensureGrayscaleStripScratch() {
  if (!renderer.supportsStripGrayscale()) {
    return false;
  }

  const size_t requiredSize = static_cast<size_t>(renderer.getDisplayWidthBytes()) *
                              std::min<int>(renderer.getDisplayHeight(), EpubGrayscale::GRAYSCALE_STRIP_ROWS);
  if (grayscaleStripScratch && grayscaleStripScratchSize >= requiredSize) {
    return true;
  }

  releaseGrayscaleStripScratch(true);
  grayscaleStripScratch = EpubGrayscale::allocateScratch(renderer.getDisplayWidthBytes(), renderer.getDisplayHeight(),
                                                         grayscaleStripScratchSize, grayscaleStripScratchInPsram);
  if (!grayscaleStripScratch) return false;
  LOG_INF("EPS", "Grayscale strip scratch: bytes=%u pool=%s", static_cast<unsigned>(grayscaleStripScratchSize),
          grayscaleStripScratchInPsram ? "psram" : "default");
  return true;
}

void EpubReaderActivity::releaseGrayscaleStripScratch(const bool force) {
  // Indexing needs internal DRAM headroom. A PSRAM-backed strip does not consume
  // that pool, so retain it for the activity lifetime and avoid external churn.
  if (!force && grayscaleStripScratch && grayscaleStripScratchInPsram) return;
  grayscaleStripScratch.reset();
  grayscaleStripScratchSize = 0;
  grayscaleStripScratchInPsram = false;
}

EpubReaderActivity::SectionAnchor EpubReaderActivity::readSectionAnchor() const {
  SectionAnchor anchor;
  anchor.page = section->currentPage;
  anchor.toc = section->getTocIndexForPage(anchor.page);
  // The fifth displayed page is the earliest with four pages of prior context.
  // Three prior screens usually cover the backward window. Allow more
  // context for large type where each screen contains very little text.
  constexpr int minPage = 4;
  if (hasIndexingPsram && section->currentPage >= minPage && section->currentPage < section->pageCount &&
      SETTINGS.indexingMethod == CrossPointSettings::INDEXING_INCREMENTAL) {
    anchor.offset = section->getVisibleTextOffsetForPage(section->currentPage);
    const auto previous = section->getVisibleTextOffsetForPage(section->currentPage - 1);
    const int lookback =
        anchor.offset && previous && *anchor.offset > *previous && *anchor.offset - *previous >= 400 ? 3 : 4;
    if (const auto earlier =
            section->getParagraphIndexForPage(static_cast<uint16_t>(section->currentPage - lookback))) {
      if (*earlier != UINT16_MAX) anchor.startParagraph = *earlier;
    }
  }
  if (anchor.page >= 0 && anchor.page < section->pageCount) {
    if (!anchor.offset) anchor.offset = section->getVisibleTextOffsetForPage(anchor.page);
    if (const auto position = section->getParagraphPositionForPage(anchor.page)) anchor.paragraph = *position;
  }
  return anchor;
}

void EpubReaderActivity::cacheCurrentSectionPosition(const SectionAnchor* prepared) {
  if (activeFootnotePreview) return;
  const auto anchor = prepared && prepared->page == section->currentPage ? *prepared : readSectionAnchor();
  cachedSpineIndex = currentSpineIndex;
  cachedChapterPageNumber = anchor.page;
  cachedTocIndex = anchor.toc;
  cachedChapterTotalPageCount = section->estimatedTotalPages();
  cachedVisibleTextOffset = anchor.offset;
  relayoutWindowParagraph = anchor.startParagraph;
  pendingStatusPageDelta = 0;
  pendingRelayoutReposition = true;
  pendingSavedPositionResume = false;
  cachedPageParagraphIndex = anchor.paragraph.index;
  cachedPageParagraphOffset = anchor.paragraph.offset;
  cachedPageParagraphSpan = anchor.paragraph.span;
  nextPageNumber = anchor.page;
}

void EpubReaderActivity::prepareCurrentSectionForRelayout(const bool preserveStatusBarAnchor,
                                                          const SectionAnchor* anchor) {
  retainRelayoutFontMetrics = false;
  hasStableTextPosition = false;
  pendingStableReadSeconds = 0;
  bookPageEstimate = {};
  // Screenfuls change with pagination. Pace measured against source text is still valid.
  resetPageReadingPace();
  if (!preserveStatusBarAnchor) statusBarRelayoutOffset.reset();
  if (!section) return;
  cacheCurrentSectionPosition(anchor);
  if (preserveStatusBarAnchor && statusBarRelayoutOffset) cachedVisibleTextOffset = statusBarRelayoutOffset;
}

#if CROSSINK_EPUB_PRERENDER
EpubReaderActivity::PrerenderKey EpubReaderActivity::prerenderKey(const int page, const int fontId, const int top,
                                                                  const int left) const {
  return {currentSpineIndex,
          page,
          section->pageCount,
          fontId,
          top,
          left,
          section->layoutSignature(),
          static_cast<uint8_t>(renderer.getOrientation()),
          SETTINGS.textDarkness};
}

static bool hasPrerenderHeap() { return MemoryBudget::hasHeap(MemoryBudget::snapshot(), 60000, 24 * 1024); }

void EpubReaderActivity::prerenderAdjacentPage(const int target, const int fontId, const int top, const int left) {
  // Read only the atomic queue summary from the display task, not main-loop input state.
  if (pendingManualPageTurns.hasPending() || !hasPrerenderHeap()) return;
  const size_t bytes = renderer.getBufferSize();
  if (!bytes || deferredGrayscalePlanes.bytes != bytes) return;
  if (!prerenderBw || prerenderBwBytes != bytes) {
    prerenderBw.reset();
    const auto psram = byteHeapSnapshot(MemoryPool::Psram);
    if (psram.free < bytes + 128 * 1024 || psram.largest < bytes) return;
    prerenderBw = makePsramByteBufferNoThrow(bytes);
    if (!prerenderBw) return;
    prerenderBwBytes = bytes;
  }
  bool (*stop)(void*) = nullptr;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  stop = [](void* context) {
    const auto& reader = *static_cast<EpubReaderActivity*>(context);
    return reader.backgroundBuildYieldForInput.load(std::memory_order_relaxed) ||
           reader.pendingManualPageTurns.hasPending() || readerInputWakePending();
  };
  if (stop(this)) return;
#endif
  auto page = section->loadPage(target, /*preferPsramText=*/true);
  auto* fonts = renderer.getFontCacheManager();
  if (!page || !fonts || page->hasImages() || !page->hasText()) return;
  if (stop && stop(this)) return;
  auto scope = fonts->createPrewarmScope();
  if (!page->renderText(renderer, fontId, left, top, true, stop, this)) {
    scope.cancelScan();
    return;
  }
  if (!scope.endScanAndPrewarm(stop, this) || (stop && stop(this))) return;
  if (!ReaderUtils::prerenderText(renderer, *page, fontId, left, top, prerenderBw.get(), deferredGrayscalePlanes, stop,
                                  this))
    return;
  preparedTextPage = prerenderKey(target, fontId, top, left);
  // Retain at most one decoded page. Keep the pixel cache usable on its own
  // when retaining the page would cut into the reader's working memory.
  if (hasPrerenderHeap() && byteHeapSnapshot(MemoryPool::Psram).free >= 128 * 1024) {
    preparedPageData = std::move(page);
  }
  LOG_DBG("ERS", "Prerendered text for page %d", target);
}
#endif

bool EpubReaderActivity::renderContents(std::unique_ptr<Page> page, const int fontId, const int orientedMarginTop,
                                        const int orientedMarginRight, const int orientedMarginBottom,
                                        const int orientedMarginLeft, const bool updatePanel) {
  const GfxRenderer::TextDarknessScope darkness(renderer, SETTINGS.textDarkness);
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  // Log after presentation so serial output does not delay the first pixels.
  // The final stage includes AA rendering, upload, panel waits and history.
  struct RenderTiming {
    unsigned long started = millis();
    unsigned long previewDone = started;
    unsigned long fontsDone = started;
    unsigned long bwDone = started;
    bool composed = false;
    ~RenderTiming() {
      if (composed)
        LOG_DBG("ERS", "Page render ms: preview=%lu fonts=%lu draw=%lu display=%lu total=%lu", previewDone - started,
                fontsDone - previewDone, bwDone - fontsDone, millis() - bwDone, millis() - started);
    }
  } timing;
#endif
#if CROSSINK_APP_CAP_TOUCH
  if (mappedInput.hasTouchHardware()) {
    if (!touchReaderPreviewAllocationAttempted) {
      touchReaderPreviewAllocationAttempted = true;
      touchReaderPreviewModel = makeUniqueNoThrow<TouchReaderPreviewModel>();
      if (!touchReaderPreviewModel) {
        LOG_ERR("ERDM", "OOM allocating bounded touch reader preview; keeping the reader background unchanged");
      }
    }
    if (touchReaderPreviewModel &&
        !touchReaderPreviewModel->capture(*page, renderer, fontId, SETTINGS.lineHeightPercent, orientedMarginLeft,
                                          orientedMarginTop)) {
      LOG_DBG("ERDM", "Skipping touch reader preview outside the 8 KiB/256-run snapshot budget");
    }
  }
#endif
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  timing.previewDone = millis();
#endif
  const bool pageHasImages = page->hasImages();
  const auto refreshContent = pageHasImages ? GfxRenderer::RefreshContent::Image
                                            : ReaderUtils::ReaderRefreshScope::text(SETTINGS.twoToneTextAA);
  const ReaderUtils::ReaderRefreshScope readerRefresh(renderer, refreshContent, updatePanel);
  const bool foregroundBlack = ReaderUtils::readerForegroundBlack();
  bool needsImageGrayscale = !renderer.isDisplayInverted() && SETTINGS.imageGrayscale && pageHasImages;
  bool needsTextGrayscale = renderer.supportsTextGrayscale() && SETTINGS.textAntiAliasing && foregroundBlack &&
                            page->hasText() &&
                            !sdFontSystem.fontUsesMonochromeRaster(renderer, fontId, SETTINGS.sdFontFamilyName);
  const int contentBottom = renderer.getScreenHeight() - orientedMarginBottom;

#if CROSSINK_EPUB_PRERENDER
  const int turnDirection = std::exchange(prerenderTurnDirection, 0);
  const bool prerenderEligible = updatePanel && section && !section->isBuilding() && !section->isPartial() &&
                                 !activeFootnotePreview && needsTextGrayscale && !pageHasImages &&
                                 !pendingManualPageTurns.hasPending() && !renderer.grayPlanesAreAbsolute() &&
                                 (renderer.combinesGrayscaleBase() || renderer.supportsDeferredGrayscaleBase()) &&
                                 display.supportsTextPagePrerender();
  const bool forwardHit =
      prerenderEligible && pagesUntilFullRefresh > 1 && turnDirection && prerenderBw && preparedTextPage &&
      deferredGrayscalePlanes.lsb && deferredGrayscalePlanes.msb && prerenderBwBytes == renderer.getBufferSize() &&
      deferredGrayscalePlanes.bytes == prerenderBwBytes &&
      *preparedTextPage == prerenderKey(section->currentPage, fontId, orientedMarginTop, orientedMarginLeft);
  const uint8_t* preparedBw = forwardHit ? prerenderBw.get() : nullptr;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  const bool rememberText = prerenderEligible && !renderer.isDisplayInverted() &&
                            (pagesUntilFullRefresh > 1 || (pagesUntilFullRefresh == 0 && !cleanImageBasePending));
  if (!rememberText) textHistory.clear();
  const auto historyKey =
      rememberText ? prerenderKey(section->currentPage, fontId, orientedMarginTop, orientedMarginLeft) : PrerenderKey{};
  if (rememberText && turnDirection < 0 && pagesUntilFullRefresh > 1 &&
      deferredGrayscalePlanes.bytes == renderer.getBufferSize()) {
    preparedBw = textHistory.restore(historyKey, deferredGrayscalePlanes);
  }
  const bool captureText = rememberText && turnDirection >= 0 && hasPrerenderHeap();
#endif
  const bool prerenderHit = preparedBw != nullptr;
  preparedTextPage.reset();
  preparedPageData.reset();
#else
  constexpr bool prerenderHit = false;
#endif
  // A hit overwrites the whole framebuffer. Only the live status bar needs
  // a font scan; the page glyphs are already in the BW and AA buffers.
  if (!prerenderHit) renderer.clearScreen(ReaderUtils::readerBackgroundColor());

  // Font prewarm: scan pass accumulates text, then prewarm, then real render.
  // SD fonts depend on the prepared bitmap cache; drawing after a failed
  // prewarm would turn every unavailable glyph into a replacement symbol.
  std::optional<FontCacheManager::PrewarmScope> pageRenderScope;
  auto* fcm = renderer.getFontCacheManager();
#if CROSSINK_SCALABLE_FONTS
  if (!fcm && bookFontSystem.usesResidentRelayoutFonts()) return false;
#endif
  if (fcm) {
    const auto prewarmVisibleText = [&]() {
      pageRenderScope.emplace(*fcm, FontCacheManager::PreparationPolicy::Normal);
      if (!prerenderHit) page->renderText(renderer, fontId, orientedMarginLeft, orientedMarginTop);
      // The status-bar title can route to the same SD fallback as the page. Scan
      // it into this batch before rendering so it does not evict page glyphs.
      renderStatusBar();
#if CROSSINK_SCALABLE_FONTS
      if (bookFontSystem.relayoutFontsNeedExact()) {
        pageRenderScope.reset();
        return false;
      }
#endif
      if (!pageRenderScope->endScanAndPrewarm()) {
        pageRenderScope.reset();
        return false;
      }
      return true;
    };

    bool prewarmSucceeded = prewarmVisibleText();
#if CROSSINK_SCALABLE_FONTS
    if (bookFontSystem.relayoutFontsNeedExact()) return false;
#endif
    if (!prewarmSucceeded && renderer.releaseSdCardFontBitmapsForLowMemory(fontId)) {
      LOG_DBG("ERS", "SD-font page prewarm failed; retrying after bitmap eviction (font=%d free=%u maxAlloc=%u)",
              fontId, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      prewarmSucceeded = prewarmVisibleText();
    }
    if (!prewarmSucceeded && renderer.isSdCardFont(fontId)) {
      LOG_ERR("ERS", "SD-font page prewarm failed (font=%d free=%u maxAlloc=%u); releasing caches and retrying", fontId,
              ESP.getFreeHeap(), ESP.getMaxAllocHeap());
      renderer.releaseSdCardFontForLowMemory(fontId, /*preserveAdvanceTable=*/true);
      prewarmSucceeded = prewarmVisibleText();
    }
    if (!prewarmSucceeded) {
      LOG_ERR("ERS", "Font page prewarm failed after retry (font=%d free=%u maxAlloc=%u)", fontId, ESP.getFreeHeap(),
              ESP.getMaxAllocHeap());
      return false;
    }
  }

#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  timing.fontsDone = millis();
#endif
#if CROSSINK_APP_CAP_TOUCH
  if (updatePanel) {
    // Font metrics use RenderLock. Cache the touch geometry while already
    // rendering so the input loop never waits for e-ink to finish.
    int bottomTapHeight = UITheme::getStatusBarHeight(renderer);
    if (!SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom).hidden && automaticPageTurnActive) {
      bottomTapHeight =
          std::max(bottomTapHeight, UITheme::getProgressBarHeight() + UITheme::getReaderStatusBarTextHeight(renderer));
    }
    bottomStatusBarTapHeight.store(bottomTapHeight, std::memory_order_relaxed);
    topStatusBarTapHeight.store(UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Top, renderer),
                                std::memory_order_relaxed);
    buildFootnoteTouchTargets(*page, fontId, orientedMarginTop, orientedMarginLeft);
  }
#endif

  if (updatePanel && !activeFootnotePreview && pageHasImages &&
      SETTINGS.imageRendering == CrossPointSettings::IMAGES_DISPLAY) {
    const int minSide = std::min(renderer.getScreenWidth(), renderer.getScreenHeight()) / 8;
#if !CROSSINK_APP_CAP_TOUCH
    const ImageBlock* largest = nullptr;
#endif
    for (const auto& element : page->elements) {
      if (element->getTag() != TAG_PageImage) continue;
      const auto& item = static_cast<const PageImage&>(*element);
      const auto& image = item.getImageBlock();
      if (item.isInlineImage() || std::min(image.getWidth(), image.getHeight()) < minSide) continue;
#if CROSSINK_APP_CAP_TOUCH
      imageTargets.push_back({orientedMarginLeft + item.xPos, orientedMarginTop + item.yPos, image});
#else
      const auto path = std::string_view(image.getImagePath());
      if (!FsHelpers::hasJpgExtension(path) && !FsHelpers::hasPngExtension(path)) continue;
      if (!largest || image.getWidth() * image.getHeight() > largest->getWidth() * largest->getHeight())
        largest = &image;
#endif
    }
#if !CROSSINK_APP_CAP_TOUCH
    if (largest) largestImage = makeUniqueNoThrow<ImageBlock>(*largest);
#endif
  }
  // The pending count excludes the page currently being rendered. Decide
  // before checking image caches or materializing image data, so an
  // intermediate queued page can use placeholders instead of doing I/O that
  // the final page will immediately replace.
  bool deferQueuedTurnRendering = false;
  if (updatePanel) {
    // A prepared page already committed to AA when we skipped its font scan.
    // For misses, sample the queue after prewarm so slow pages can still defer.
    const bool canDeferRendering = !prerenderHit && (needsTextGrayscale || pageHasImages);
    if (canDeferRendering && pendingManualPageTurns.hasPending()) {
      queuedTurnRendering.beginDecision();
      deferQueuedTurnRendering = queuedTurnRendering.finishDecision(pendingManualPageTurns.hasPending());
    } else {
      queuedTurnRendering.clear();
    }
  }
  const bool deferImageLoading = deferQueuedTurnRendering && pageHasImages;
  if (deferQueuedTurnRendering) {
    needsTextGrayscale = false;
  }
  if (deferImageLoading) {
    needsImageGrayscale = false;
  }

#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  const bool quietEntry = updatePanel && openingFeedback.isQuietEpubEntry();
#endif
  if (updatePanel) openingFeedback.finish();

#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
  GfxRenderer::DarkImageFrameScope darkImageFrame(renderer);
  const bool darkImageGrayscale =
      updatePanel && pageHasImages && !deferImageLoading && SETTINGS.imageGrayscale && renderer.isDisplayInverted() &&
      ReaderUtils::allocateDeferredGrayscalePlanes(renderer, deferredGrayscalePlanes) && darkImageFrame.begin();
  if (darkImageGrayscale) {
    // Resolve the image waveform hints now that grayscale capabilities are visible.
    renderer.setReaderRefresh(refreshContent);
    needsImageGrayscale = true;
    // Normal Night Mode on these panels already draws text without a gray pass.
    needsTextGrayscale = false;
  }
#else
  constexpr bool darkImageGrayscale = false;
#endif

#if CROSSINK_APP_CAP_TOUCH
  const Rect previewHeader = activeFootnotePreview ? TouchHeaderBackButton::headerRect(renderer, mappedInput) : Rect{};
  if (activeFootnotePreview && updatePanel) {
    setFootnoteBackTarget(TouchHeaderBackButton::titleTouchRect(
                              renderer, previewHeader, (contentsLinkPreview ? tr(STR_BACK) : tr(STR_FOOTNOTES))),
                          footnoteDepth.load(std::memory_order_relaxed));
  }
#endif
  const auto finalizeBufferComposition = [&]() {
    drawClippingHighlights(*page, fontId, orientedMarginTop, orientedMarginLeft);
    if (searchPreview) drawSearchHighlight(*page, fontId, orientedMarginTop, orientedMarginLeft);
    drawPublisherPageMarkers(renderer, *page, orientedMarginTop, contentBottom, foregroundBlack);
#if CROSSINK_APP_CAP_TOUCH
    if (activeFootnotePreview) {
      TouchHeaderBackButton::draw(renderer, previewHeader, (contentsLinkPreview ? tr(STR_BACK) : tr(STR_FOOTNOTES)),
                                  /*readerContext=*/true);
    }
#else
    if (activeFootnotePreview && renderer.getRenderMode() == GfxRenderer::BW) {
      const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
      // Some themes draw empty button markers for empty strings. This action
      // needs only a single hint by the physical button assigned to Back.
      const auto visible = [](const char* label) { return label && *label ? label : nullptr; };
      GUI.drawButtonHints(renderer, visible(labels.btn1), visible(labels.btn2), visible(labels.btn3),
                          visible(labels.btn4), true);
    }
#endif
  };

#if !CROSSINK_SCALABLE_FONTS
  DropCapStrikeCache dropCapStrikes;
  const GfxRenderer::DropCapStrikeScope dropCapScope(renderer, dropCapStrikes);
#endif
  const ReaderRuling ruling{SETTINGS.ruledLines, orientedMarginLeft,
                            renderer.getScreenWidth() - orientedMarginLeft - orientedMarginRight, contentBottom,
                            SETTINGS.lineHeightPercent};
  const auto finishTextBase = [&] {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
    if (captureText) textHistory.begin(historyKey, renderer.getFrameBuffer(), renderer.getBufferSize());
#endif
    ruling.drawPage(renderer, *page, fontId, orientedMarginTop);
  };
  const auto drawTextAndRules = [&](const bool grayscaleBase) {
    const GfxRenderer::ScaledGlyphAntialiasScope antialias(renderer, grayscaleBase);
    page->renderText(renderer, fontId, orientedMarginLeft, orientedMarginTop, foregroundBlack);
    finishTextBase();
  };
  const auto composePageBuffer = [&](bool omitImages = false) {
#if CROSSINK_EPUB_PRERENDER
    if (prerenderHit) {
      memcpy(renderer.getFrameBuffer(), preparedBw, renderer.getBufferSize());
      finishTextBase();
    } else
#endif
    {
      drawTextAndRules(updatePanel && needsTextGrayscale);
    }
    if (deferImageLoading) {
      page->renderImagesWithPlaceholders(renderer, fontId, orientedMarginLeft, orientedMarginTop, foregroundBlack,
                                         /*renderCachedImages=*/false, SETTINGS.imageGrayscale);
    } else if (!omitImages) {
      page->renderImages(renderer, fontId, orientedMarginLeft, orientedMarginTop, foregroundBlack,
                         SETTINGS.imageGrayscale);
    }
    finalizeBufferComposition();
  };

  bool imageReplayOk = true;
  const auto composeGrayscaleBuffer = [&]([[maybe_unused]] bool paired = false) {
    if (needsTextGrayscale && !prerenderHit) {
      page->renderText(renderer, fontId, orientedMarginLeft, orientedMarginTop, foregroundBlack);
    }
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
    if (paired && captureText) textHistory.finish(historyKey, deferredGrayscalePlanes);
#endif
    if (needsImageGrayscale) {
      imageReplayOk = page->renderImages(renderer, fontId, orientedMarginLeft, orientedMarginTop) && imageReplayOk;
    }
    finalizeBufferComposition();
  };
#if !FREEINK_DEVICE_PICCO
  // On Picco even a temporary placeholder can trigger a full cleanup after a grayscale image.
  if (updatePanel && !deferImageLoading && pageHasImages && page->hasImagesNeedingDecode(needsImageGrayscale)) {
    drawTextAndRules(needsTextGrayscale);
    page->renderImagesWithPlaceholders(renderer, fontId, orientedMarginLeft, orientedMarginTop, foregroundBlack,
                                       /*renderCachedImages=*/true, SETTINGS.imageGrayscale);
    finalizeBufferComposition();
    renderStatusBar();
#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
    darkImageFrame.setPhysical(true);
#endif
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
    darkImageFrame.setPhysical(false);
#endif
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
  }
#endif
  if (pageHasImages && !deferImageLoading) {
    // The loan can overwrite the framebuffer during image preparation.
    // Rebuild the complete page after returning it.
    GfxRenderer::FrameBufferLoan loan(renderer);
    page->prepareImageCaches(needsImageGrayscale);
    loan.end();
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
  }
#ifndef SIMULATOR
  const bool absoluteImageGrayscale = needsImageGrayscale && !gpio.deviceIsX3() &&
                                      renderer.supportsAbsoluteGrayscale() &&
                                      (darkImageGrayscale || BoardConfig::isPicco() ||
                                       BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::UC8279);
#else
  constexpr bool absoluteImageGrayscale = false;
#endif
  // The legacy blank frame covers the whole image rectangle. Keep text,
  // feedback and the status bar, but only compose the image for its real base.
  int16_t imgX = 0, imgY = 0, imgW = 0, imgH = 0;
  const bool hasImageBounds =
      updatePanel && pageHasImages && !deferImageLoading && page->getImageBoundingBox(imgX, imgY, imgW, imgH);
  const bool directImageBase = hasImageBounds && renderer.shouldSkipImageBlanking();
  const bool blankImage = hasImageBounds && (!directImageBase || cleanImageBasePending);
  // These toasts save the underlying pixels before blanking for later restoration.
  const bool savesToastRegion = pendingSafeModeToast || pendingRenderModeToast;
  composePageBuffer(blankImage && !absoluteImageGrayscale && !renderer.isDisplayInverted() && !savesToastRegion);
  renderStatusBar();
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  timing.bwDone = millis();
  timing.composed = true;
#endif
  if (updatePanel && SdCardFont::takeCorruptGlyphNotice()) {
    pendingFontDamagedToast = true;
    renderModeToastShowTime = millis();
  }
  // Image blanking may recompose only part of the page. Defer this overlay
  // until that finishes, so its saved region contains only clean page pixels.
  const bool deferFontDamagedToast = updatePanel && pageHasImages && !deferImageLoading;
  const auto drawPageFeedback = [&](bool absolutePlane) {
    const auto drawModeFeedback = [&](const char* message) {
      if (absolutePlane)
        drawToastBuffer(renderer, message);
      else
        drawRenderModeToastBuffer(message);
    };
    if (pendingBookmarkFeedback) {
      const char* msg = tr(STR_BOOKMARK_ADDED);
      switch (bookmarkFeedbackType) {
        case BookmarkFeedbackType::Added:
          msg = tr(STR_BOOKMARK_ADDED);
          break;
        case BookmarkFeedbackType::Removed:
          msg = tr(STR_BOOKMARK_REMOVED);
          break;
        case BookmarkFeedbackType::LimitReached:
          msg = tr(STR_BOOKMARK_LIMIT_REACHED);
          break;
        case BookmarkFeedbackType::Unavailable:
          msg = tr(STR_UNAVAILABLE);
          break;
      }
      drawToastBuffer(renderer, msg);
    }
    if (pendingCompletedFeedback) {
      const char* msg = completedFeedbackIsFinished ? tr(STR_MARKED_FINISHED) : tr(STR_MARKED_UNFINISHED);
      drawToastBuffer(renderer, msg);
    }
    if (pendingTiltPageTurnFeedback) {
      const char* msg = homeButtonInReaderFeedback
                            ? (tiltPageTurnFeedbackEnabled ? tr(STR_HOME_BUTTON_ENABLED) : tr(STR_HOME_BUTTON_DISABLED))
                            : (tiltPageTurnFeedbackEnabled ? tr(STR_TILT_TO_TURN_ON) : tr(STR_TILT_TO_TURN_OFF));
      drawToastBuffer(renderer, msg);
    }
    if (pendingFontDamagedToast) {
      if (absolutePlane || !deferFontDamagedToast) drawModeFeedback(tr(STR_FONT_DAMAGED));
    } else if (pendingSafeModeToast) {
      drawModeFeedback(tr(STR_SAFE_MODE));
    } else if (pendingRenderModeToast) {
      drawModeFeedback(labelForRenderModeToast(normalizeRenderMode(renderModeToastMode)));
    }
  };
  drawPageFeedback(false);
  if (!updatePanel) {
    return true;
  }
  presentedPageUsesGrayscale = false;
  const auto displayMonochromePage = [&]() {
#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
    darkImageFrame.end();
#endif
    renderer.setRenderMode(GfxRenderer::BW);
    // An optimizer Gray hit may never have extracted the original. Let ZIP
    // inflation borrow the framebuffer before drawing the monochrome fallback.
    if (pageHasImages) {
      GfxRenderer::FrameBufferLoan loan(renderer);
      page->prepareImageCaches(/*grayscale=*/false);
    }
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    drawTextAndRules(false);
    page->renderImages(renderer, fontId, orientedMarginLeft, orientedMarginTop, foregroundBlack, false);
    finalizeBufferComposition();
    renderStatusBar();
    drawPageFeedback(false);
    renderer.cleanupGrayscaleWithFrameBuffer();
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    pagesUntilFullRefresh = 1;
    return true;
  };
  if (absoluteImageGrayscale && ReaderUtils::allocateDeferredGrayscalePlanes(renderer, deferredGrayscalePlanes)) {
    const auto baseMode = pagesUntilFullRefresh < 0 ? manualScreenRefreshMode()
                          : cleanImageBasePending   ? HalDisplay::HALF_REFRESH
                                                    : HalDisplay::FAST_REFRESH;
    if (pendingFontDamagedToast) drawRenderModeToastBuffer(tr(STR_FONT_DAMAGED));
    // Preserve manual/strong cleanup turns. On ordinary image turns the
    // controller may fold the base into its complete-plane waveform.
    bool allowDirectImagePass = !darkImageGrayscale;
#ifndef SIMULATOR
    // Preserve the existing full-image waveform on the UC8279. For UC8179,
    // the separate base and gray overlay match the light-mode image tones.
    allowDirectImagePass |= BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::UC8279;
#endif
    const bool directImagePass =
        allowDirectImagePass && baseMode == HalDisplay::FAST_REFRESH && renderer.supportsDirectGrayscale();
#if defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
    darkImageFrame.setPhysical(true);
#endif
    if ((directImagePass && renderer.displayDirectGrayscaleBase(baseMode)) ||
        renderer.displayAbsoluteGrayscaleBase(baseMode)) {
      auto renderImageOverlays = [&]() {
        // Absolute image planes are in panel polarity. Paint overlays using
        // their normal logical colors, then return the active plane to panel
        // polarity; the live BW frame remains untouched by invertRect here.
        const auto invertPlane = [&]() {
          if (darkImageGrayscale) renderer.invertRect(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight());
        };
        invertPlane();
        finalizeBufferComposition();
        renderStatusBar();
        drawPageFeedback(true);
        invertPlane();
      };
      if (EpubGrayscale::runAbsoluteImageGrayscalePass(
              renderer, *page, fontId, orientedMarginLeft, orientedMarginTop, deferredGrayscalePlanes.lsb.get(),
              deferredGrayscalePlanes.msb.get(), deferredGrayscalePlanes.bytes,
              [](void* context) { (*static_cast<const decltype(renderImageOverlays)*>(context))(); },
              &renderImageOverlays, needsTextGrayscale, !darkImageGrayscale && foregroundBlack)) {
        cleanImageBasePending = false;
        pagesUntilFullRefresh = 1;
        presentedPageUsesGrayscale = true;
        return true;
      }
      return displayMonochromePage();
    }
    LOG_ERR("ERS", "Absolute image grayscale unavailable; using fallback");
  }
  if (darkImageGrayscale) return displayMonochromePage();
  const bool needsAnyGrayscale = needsTextGrayscale || needsImageGrayscale;
  // Let the controller enforce any outstanding resync. Retained pages,
  // loaders and images still require their usual refresh.
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  const bool trySinglePassEntry =
      quietEntry && pagesUntilFullRefresh == 0 && !cleanImageBasePending && !activeFootnotePreview && !pageHasImages &&
      needsTextGrayscale && SETTINGS.getRefreshFrequency() > 1 && renderer.combinesGrayscaleBase() &&
      renderer.supportsAsyncRefresh() && display.hasPlainUiBaselineForReaderEntry(fromBookSelection);
#else
  constexpr bool trySinglePassEntry = false;
#endif
  // Defer the ordinary entry scrub to the next turn, rather than treating
  // the fast entry as a strong cleanup and restarting the whole cadence.
  int deferredRefreshCountdown = trySinglePassEntry ? 2 : pagesUntilFullRefresh;
  void (*presentPrerender)(void*) = nullptr;
  void* presentContext = nullptr;
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC || FREEINK_DEVICE_EEGO_A4) && !defined(SIMULATOR)
  struct PresentContext {
    EpubReaderActivity& reader;
    std::optional<FontCacheManager::PrewarmScope>& currentFonts;
    int target, fontId, top, left;
    bool ran = false;
    void run() {
      ran = true;
      currentFonts.reset();
      reader.prerenderAdjacentPage(target, fontId, top, left);
    }
  } next{*this,  pageRenderScope,   section ? section->currentPage + (turnDirection == -1 ? -1 : 1) : -1,
         fontId, orientedMarginTop, orientedMarginLeft};
  if (prerenderEligible && pagesUntilFullRefresh > 1 && !deferQueuedTurnRendering && next.target >= 0 &&
      next.target < section->pageCount) {
    presentContext = &next;
    presentPrerender = [](void* context) {
      auto& candidate = *static_cast<PresentContext*>(context);
      display.setRefreshIdleHook([](void* hook) { static_cast<PresentContext*>(hook)->run(); }, context);
      candidate.reader.renderer.displayGrayBuffer();
      display.setRefreshIdleHook(nullptr, nullptr);
      if (!candidate.ran && display.isRefreshPending()) candidate.run();
    };
  }
#endif
  if (needsAnyGrayscale && !pageHasImages &&
      ReaderUtils::displayDeferredGrayscale(
          renderer, deferredRefreshCountdown, deferredGrayscalePlanes,
          [&]() {
            composeGrayscaleBuffer(true);
            return true;
          },
          /*pairTextPlanes=*/!activeFootnotePreview, prerenderHit, presentPrerender, presentContext,
          !activeFootnotePreview && !cleanImageBasePending && deferredRefreshCountdown == 0
              ? SETTINGS.getRefreshFrequency()
              : 0)) {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
    if (prerenderEligible && !deferQueuedTurnRendering && deferredRefreshCountdown > 1 &&
        section->currentPage + 1 < section->pageCount && !renderer.isDisplayInverted()) {
      idlePrerenderFontsReady = fcm && !fcm->isScalableFont(fontId);
      idlePrerender = prerenderKey(section->currentPage + 1, fontId, orientedMarginTop, orientedMarginLeft);
    }
#endif
    if (prerenderHit) LOG_DBG("ERS", "Presented prerendered text for page %d", section->currentPage);
    pagesUntilFullRefresh = deferredRefreshCountdown;
    if (trySinglePassEntry) LOG_DBG("OPEN", "Requested single-pass EPUB entry");
    presentedPageUsesGrayscale = true;
    return true;
  }
  const bool tiledGrayscale = needsAnyGrayscale && renderer.supportsStripGrayscale();
  const bool overlapRefresh =
      tiledGrayscale && !pageHasImages && pagesUntilFullRefresh > 1 && renderer.supportsAsyncGrayscaleBase();
  if (pageHasImages && !deferImageLoading) {
    // Keep the legacy blank/base sequence unless the controller can transition
    // directly to the complete image base.
    if (hasImageBounds) {
      if (blankImage) {
        renderer.fillRect(imgX + orientedMarginLeft, imgY + orientedMarginTop, imgW, imgH, false);
      }
      if (cleanImageBasePending) {
        renderer.displayBuffer(pagesUntilFullRefresh < 0 ? manualScreenRefreshMode() : HalDisplay::HALF_REFRESH);
        cleanImageBasePending = false;
      }
      if (!directImageBase) {
        renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      }
      if (blankImage) {
        // Restore the composed image after legacy blanking or strong cleanup.
        composePageBuffer();
      }
      if (pendingFontDamagedToast) drawRenderModeToastBuffer(tr(STR_FONT_DAMAGED));
      // The restored image frame becomes the base for the grayscale image
      // planes below. On X3, use the same grayscale-aware base waveform as
      // text-only grayscale turns; other panels keep the FAST fallback behavior.
      if (needsAnyGrayscale) {
        renderer.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
      } else {
        renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      }
    } else {
      if (pendingFontDamagedToast) drawRenderModeToastBuffer(tr(STR_FONT_DAMAGED));
      renderer.displayBuffer(pagesUntilFullRefresh < 0 ? manualScreenRefreshMode() : HalDisplay::HALF_REFRESH);
    }
    // The image's own page is handled above and doesn't count toward the full
    // refresh cadence. A grayscale pass leaves gray charge that a fast diff on
    // the next page can't clear (#2190), so only grayscale pages force that
    // next ordinary page onto the HALF ghost-cleanup path.
    if (needsAnyGrayscale) {
      pagesUntilFullRefresh = 1;
    }
  } else if (needsAnyGrayscale) {
    if (renderer.combinesGrayscaleBase()) {
      // Begin the combined pass even on cleanup turns: the driver cleans first,
      // then stages the same text waveform as ordinary turns.
      ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh, ReaderUtils::PageRefresh::GrayscaleBase);
    } else if (pagesUntilFullRefresh <= 1) {
      // Cleanup turns still need the stronger HALF pass, but X3 grayscale
      // overlays settle better if the OEM precondition step runs before the
      // gray planes are written.
      renderer.displayBuffer(pagesUntilFullRefresh < 0 ? manualScreenRefreshMode() : HalDisplay::HALF_REFRESH);
      renderer.preconditionGrayscale();
      pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
    } else if (overlapRefresh) {
      ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh, ReaderUtils::PageRefresh::Async);
    } else {
      // Use the grayscale-aware base waveform so the first visible pass is
      // closer to the final anti-aliased result instead of flashing darker
      // text first and softening after the grayscale overlay.
      renderer.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
      pagesUntilFullRefresh--;
    }
  } else {
    ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh);
  }
  if (needsAnyGrayscale) {
    ensureGrayscaleStripScratch();
  }
  bool imageReplayFailed = false;
  if (EpubGrayscale::runTiledGrayscalePass(renderer, *page, fontId, orientedMarginLeft, orientedMarginTop,
                                           foregroundBlack, needsTextGrayscale, needsImageGrayscale,
                                           grayscaleStripScratch.get(), grayscaleStripScratchSize, overlapRefresh,
                                           &imageReplayFailed, gpio.deviceIsX3())) {
    presentedPageUsesGrayscale = true;
    return true;
  }
  if (imageReplayFailed) return displayMonochromePage();

  // Save bw buffer to reset buffer state after grayscale data sync
  const bool storedBwBuffer = needsAnyGrayscale && renderer.storeBwBuffer();
  const bool canApplyGrayscale = needsAnyGrayscale && storedBwBuffer;
  if (needsAnyGrayscale && !storedBwBuffer) {
    LOG_ERR("ERS", "Skipping grayscale enhancement: failed to store BW backup");
    if (needsImageGrayscale) return displayMonochromePage();
    // A combined driver has not painted this page yet. Complete its B/W fallback
    // while the live framebuffer still contains the intact page.
    renderer.cleanupGrayscaleWithFrameBuffer();
  }

  // grayscale rendering
  if (canApplyGrayscale) {
    renderer.clearScreen(0x00);
    renderer.setRenderMode(GfxRenderer::GRAYSCALE_LSB);
    composeGrayscaleBuffer();
    if (!imageReplayOk) {
      renderer.setRenderMode(GfxRenderer::BW);
      renderer.restoreBwBuffer();
      return displayMonochromePage();
    }
    renderer.copyGrayscaleLsbBuffers();

    // Render and copy to MSB buffer
    renderer.clearScreen(0x00);
    renderer.setRenderMode(GfxRenderer::GRAYSCALE_MSB);
    composeGrayscaleBuffer();
    if (!imageReplayOk) {
      renderer.setRenderMode(GfxRenderer::BW);
      renderer.restoreBwBuffer();
      return displayMonochromePage();
    }
    renderer.copyGrayscaleMsbBuffers();

    // display grayscale part
    renderer.displayGrayBuffer();
    presentedPageUsesGrayscale = true;
    renderer.setRenderMode(GfxRenderer::BW);
    // restore the bw data
    renderer.restoreBwBuffer();
  } else {
    if (storedBwBuffer) {
      // Restore the BW data when we skipped grayscale entirely.
      renderer.restoreBwBuffer();
    }
  }
  return true;
}

#if CROSSINK_APP_CAP_TOUCH
namespace {
Rect footnoteTapArea(const FootnoteLinkTarget& target, const GfxRenderer& renderer) {
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int expandedWidth = std::min(screenWidth, std::max<int>(target.width, TOUCH_FOOTNOTE_TARGET_SIZE));
  const int expandedHeight = std::min(screenHeight, std::max<int>(target.height, TOUCH_FOOTNOTE_TARGET_SIZE));
  const int left = std::clamp(target.x - (expandedWidth - target.width) / 2, 0, screenWidth - expandedWidth);
  const int top = std::clamp(target.y - (expandedHeight - target.height) / 2, 0, screenHeight - expandedHeight);
  return Rect(left, top, expandedWidth, expandedHeight);
}
}  // namespace

void EpubReaderActivity::setFootnoteBackTarget(const Rect& target, const int depth) {
  taskENTER_CRITICAL(&footnoteBackTargetMux);
  footnoteBackTarget = target;
  footnoteBackTargetDepth = depth;
  taskEXIT_CRITICAL(&footnoteBackTargetMux);
}

bool EpubReaderActivity::handleFootnoteBackTap(const int touchX, const int touchY) {
  taskENTER_CRITICAL(&footnoteBackTargetMux);
  const Rect target = footnoteBackTarget;
  const int depth = footnoteBackTargetDepth;
  taskEXIT_CRITICAL(&footnoteBackTargetMux);
  if (depth == 0 || touchX < target.x || touchX >= target.x + target.width || touchY < target.y ||
      touchY >= target.y + target.height)
    return false;

  // The header may already be visible while its refresh still holds RenderLock.
  if (!restoreSavedPosition(depth)) deferredFootnoteBackDepth = depth;
  return true;
}

void EpubReaderActivity::buildFootnoteTouchTargets(const Page& page, const int fontId, const int orientedMarginTop,
                                                   const int orientedMarginLeft) {
  currentPageFootnoteTouchTargets.fill({});
  if ((activeFootnotePreview && !contentsLinkPreview.load()) || currentPageFootnotes.empty()) return;
  currentPageFootnoteTouchTargets =
      buildFootnoteLinkTargets(page, currentPageFootnotes, renderer, fontId, orientedMarginTop, orientedMarginLeft);
  for (const auto& target : currentPageFootnoteTouchTargets) {
    if (target.width > 0 && target.height > 0) {
      TouchRegistry::getInstance().add(footnoteTapArea(target, renderer), static_cast<int16_t>(footnoteTouchFrame),
                                       TouchRegistry::Kind::Footnote);
    }
  }
}

bool EpubReaderActivity::handleTouchFootnoteLink(const int touchX, const int touchY) {
  if (!mappedInput.hasTouch()) return false;
  if (!RenderLock::peek()) {
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (lock.ownsLock()) return openFootnoteAt(touchX, touchY);
  }

  int frame;
  if (!TouchRegistry::getInstance().hitTest(touchX, touchY, TouchRegistry::Kind::Footnote, frame)) return false;
  if (!deferredFootnoteTap) deferredFootnoteTap = DeferredFootnoteTap{touchX, touchY, static_cast<uint16_t>(frame)};
  return true;
}

bool EpubReaderActivity::replayDeferredFootnoteTap() {
  if (!deferredFootnoteTap) return false;
  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock()) return false;
  const auto tap = *deferredFootnoteTap;
  deferredFootnoteTap.reset();
  return tap.frame == footnoteTouchFrame && mappedInput.hasTouch() && openFootnoteAt(tap.x, tap.y);
}

bool EpubReaderActivity::openFootnoteAt(const int touchX, const int touchY) {
  if (!section || (activeFootnotePreview && !contentsLinkPreview.load())) return false;

  int bestIndex = -1;
  int64_t bestDistance = std::numeric_limits<int64_t>::max();
  for (size_t i = 0; i < currentPageFootnotes.size() && i < currentPageFootnoteTouchTargets.size(); ++i) {
    const auto& target = currentPageFootnoteTouchTargets[i];
    if (target.width <= 0 || target.height <= 0) continue;

    const Rect hit = footnoteTapArea(target, renderer);
    if (touchX < hit.x || touchX >= hit.x + hit.width || touchY < hit.y || touchY >= hit.y + hit.height) continue;

    const int centerX = target.x + target.width / 2;
    const int centerY = target.y + target.height / 2;
    const int64_t deltaX = static_cast<int64_t>(touchX) - centerX;
    const int64_t deltaY = static_cast<int64_t>(touchY) - centerY;
    const int64_t distance = deltaX * deltaX + deltaY * deltaY;
    if (distance < bestDistance) {
      bestDistance = distance;
      bestIndex = static_cast<int>(i);
    }
  }

  if (bestIndex < 0) return false;
  navigateToHref(currentPageFootnotes[bestIndex].href, true, /*preferFootnotePreview=*/true);
  return true;
}
#endif

void EpubReaderActivity::drawClippingHighlights(const Page& page, const int fontId, const int orientedMarginTop,
                                                const int orientedMarginLeft) const {
  if (!section || !CLIPPINGS.hasClippings() || renderer.getRenderMode() != GfxRenderer::BW) {
    return;
  }

  // Bounded to 256 bytes; keep rendering allocation-free.
  std::array<ClippingPageMatch, CLIPPING_MAX_PAGE_MATCHES> matches;
  uint16_t matchCount = 0;
  if (section->pageCount == 0 || section->currentPage < 0 || section->currentPage >= section->pageCount) {
    return;
  }
  const auto currentPage = static_cast<uint16_t>(section->currentPage);
  const uint16_t currentPageCount = section->pageCount;
  const uint32_t currentClippingLayoutSignature = clippingWordLayoutSignature(section->layoutSignature());
  const auto& clippings = CLIPPINGS.getClippings();
  for (size_t index = 0; index < clippings.size(); ++index) {
    const Clipping& clipping = clippings[index];
    if (clipping.spineIndex != static_cast<uint16_t>(currentSpineIndex)) continue;
    ClippingPageMatch match;
    bool found = false;
    if (clippingHasSourceRange(clipping)) {
      found = findClippingSourceRangeOnPage(page, clipping, match);
    } else if (clippingStoredRangeMatchesLayout(clipping, currentPageCount, currentClippingLayoutSignature)) {
      found = findClippingStoredRangeOnPage(page, clipping, currentPage, currentPageCount, match);
      if (found) {
        cacheClippingSourceRangeOnPage(page, index, clipping, currentPage, match);
        found = clippingHasSourceRange(clipping) ||
                clippingStoredRangeMatchesLayout(clipping, currentPageCount, currentClippingLayoutSignature);
      }
    }
    if (found) {
      matches[matchCount++] = match;
      if (matchCount >= matches.size()) break;
    }
  }
  if (matchCount == 0) {
    return;
  }

  // Add only the ink dots of the light-gray marker. Painting the spaces
  // between dots white would erase ruled lines and neighboring descenders.
  const auto drawMarker = [&](int x, int y, int width, int height) {
    const int right = std::min(x + width, renderer.getScreenWidth());
    const int bottom = std::min(y + height, renderer.getScreenHeight());
    const int left = (std::max(0, x) + 1) & ~1;
    const int top = (std::max(0, y) + 1) & ~1;
    for (int py = top; py < bottom; py += 2) {
      for (int px = left; px < right; px += 2) renderer.drawPixel(px, py);
    }
  };

  const auto isHighlightedWord = [&matches, matchCount](const uint16_t pageWordIndex, const PageTextLine& line,
                                                        const uint16_t blockWordIndex) {
    for (uint16_t matchIndex = 0; matchIndex < matchCount; ++matchIndex) {
      if (matches[matchIndex].sourceEnd != UINT32_MAX) {
        const auto source = line.block->wordSourceRange(blockWordIndex);
        if (source.valid() && source.start < matches[matchIndex].sourceEnd &&
            source.end > matches[matchIndex].sourceStart)
          return true;
        continue;
      }
      if (pageWordIndex >= matches[matchIndex].startWord && pageWordIndex <= matches[matchIndex].endWord &&
          ClippingHighlightGeometry::matchesTableSelection(matches[matchIndex].tableSelection, line.tableSelection)) {
        return true;
      }
    }
    return false;
  };

  ClippingHighlightGeometry::WordRect previousHighlight;
  const TextBlock* previousHighlightBlock = nullptr;
  bool hasPreviousHighlight = false;
  forEachVisiblePageWord(page, [&](const uint16_t pageWordIndex, const PageTextLine& line, const TextBlock& block,
                                   const size_t i) {
    if (!isHighlightedWord(pageWordIndex, line, i)) {
      hasPreviousHighlight = false;
      return true;
    }

    if (i >= block.wordCount()) {
      return true;
    }

    const auto wordIndex = static_cast<uint16_t>(i);
    const char* wordText = block.visibleWordText(wordIndex);
    const bool hasEmSpace = hasEmSpacePrefix(wordText);
    const int lineFontId = block.wordFontId(renderer, fontId, wordIndex);
    const auto textStyle = static_cast<EpdFontFamily::Style>(block.wordStyle(wordIndex) & ~EpdFontFamily::UNDERLINE);
    const int skipX = hasEmSpace ? renderer.getTextAdvanceX(lineFontId, "\xe2\x80\x83", textStyle) : 0;
    const PageWordGeometry geometry = pageWordGeometry(renderer, fontId, line, block, wordIndex);
    const int wordX = orientedMarginLeft + line.xPos + geometry.xOffset + skipX;
    const auto band = ClippingHighlightGeometry::lineBand(
        orientedMarginTop + line.yPos - block.getBlockStyle().ruledTextOffset,
        SETTINGS.ruledLines && line.lineHeight ? line.lineHeight : block.maxLineHeight(renderer, fontId),
        line.lineHeight, SETTINGS.lineHeightPercent);
    const int wordY = band.y;
    int wordW = geometry.width - skipX;
    const int wordH = band.height;
    if (wordIndex + 1 < block.wordCount()) {
      const uint16_t nextIndex = static_cast<uint16_t>(wordIndex + 1);
      const char* nextWordText = block.wordText(nextIndex);
      const bool nextHasEmSpace = hasEmSpacePrefix(nextWordText);
      const auto nextTextStyle =
          static_cast<EpdFontFamily::Style>(block.wordStyle(nextIndex) & ~EpdFontFamily::UNDERLINE);
      const int nextSkipX = nextHasEmSpace ? renderer.getTextAdvanceX(lineFontId, "\xe2\x80\x83", nextTextStyle) : 0;
      const PageWordGeometry nextGeometry = pageWordGeometry(renderer, fontId, line, block, nextIndex);
      const int nextWordX = orientedMarginLeft + line.xPos + nextGeometry.xOffset + nextSkipX;
      if (isHighlightedWord(pageWordIndex + 1, line, nextIndex) && nextWordX > wordX + wordW) {
        wordW = nextWordX - wordX;
      } else if (nextWordX > wordX && wordW > nextWordX - wordX) {
        wordW = nextWordX - wordX;
      }
    }
    if (wordW > 0) {
      const bool clipped = line.clipWidth > 0 && line.clipHeight > 0;
      if (clipped) {
        renderer.beginTextClip(orientedMarginLeft + line.clipX, orientedMarginTop + line.clipY, line.clipWidth,
                               line.clipHeight);
      }
      const ClippingHighlightGeometry::WordRect currentHighlight{pageWordIndex, wordX, wordY, wordW, wordH};
      ClippingHighlightGeometry::GapRect gap;
      // No-break spaces are stored as hidden layout words. Bridge to the next
      // visible word in the same line even when that hidden token interrupted
      // the immediate-word lookahead above.
      if (hasPreviousHighlight && previousHighlightBlock == &block &&
          ClippingHighlightGeometry::gapBetweenAdjacentWords(previousHighlight, currentHighlight, gap)) {
        drawMarker(gap.x, gap.y, gap.width, gap.height);
      }
      drawMarker(wordX, wordY, wordW, wordH);
      if (clipped) renderer.endTextClip();
      previousHighlight = currentHighlight;
      previousHighlightBlock = &block;
      hasPreviousHighlight = true;
    } else {
      hasPreviousHighlight = false;
    }
    return true;
  });
}

void EpubReaderActivity::resolveSearchHighlightOnJump(Section& section) {
  if (bookSearchSelection.selected < 0 ||
      bookSearchSelection.selected >= static_cast<int>(bookSearchSelection.listHits.size())) {
    return;
  }
  const auto& hit = bookSearchSelection.listHits[bookSearchSelection.selected];
  uint16_t hitContext[4];
  std::vector<std::string> queryTokens;
  SearchText::wildcardTokens(hit.previewQuery(searchHighlightQuery), queryTokens);
  SearchText::contextFromSnippet(hit.snippet, hit.snippetMatchOffset, queryTokens.size(), hitContext);
  uint16_t foundPage = 0;
  searchWordCount = 0;
  if (findSearchHighlightPageNear(section, queryTokens, hitContext,
                                  static_cast<uint16_t>(std::max(0, section.currentPage)), 8, foundPage,
                                  searchStartWord)) {
    searchWordCount = queryTokens.size();
    section.currentPage = foundPage;
  }
}

void EpubReaderActivity::drawSearchHighlight(const Page& page, const int fontId, const int orientedMarginTop,
                                             const int orientedMarginLeft) const {
  // Draw only the resolved words, including each grayscale pass. Separate
  // outlines avoid boxing unrelated text between lines of a phrase.
  if (!searchWordCount) return;
  forEachVisiblePageWord(page, [&](uint16_t index, const PageTextLine& line, const TextBlock& block, size_t i) {
    if (index < searchStartWord) return true;
    if (index >= searchStartWord + searchWordCount) return false;
    const auto word = static_cast<uint16_t>(i);
    const auto geometry = pageWordGeometry(renderer, fontId, line, block, word);
    const auto band = ClippingHighlightGeometry::lineBand(
        orientedMarginTop + line.yPos - block.getBlockStyle().ruledTextOffset,
        SETTINGS.ruledLines && line.lineHeight ? line.lineHeight : block.maxLineHeight(renderer, fontId),
        line.lineHeight, SETTINGS.lineHeightPercent);
    const int x = orientedMarginLeft + line.xPos + geometry.xOffset;
    if (geometry.width > 0 && band.height > 2) {
      renderer.drawRect(x - 3, band.y, geometry.width + 6, band.height, true);
      renderer.drawRect(x - 2, band.y + 1, geometry.width + 4, band.height - 2, true);
    }
    return true;
  });
}

void EpubReaderActivity::jumpToSearchHit(const BookmarkResult& bm, const bool resolveHighlight) {
  RenderLock lock(*this);
  clearPendingManualPageTurns();
  if (relayoutWindow) discardRelayoutForJump();
  clearFootnotePreviewState();
  searchPreview = resolveHighlight;
  searchWordCount = 0;
  pendingSearchHighlightResolve = false;
  pendingPageJump.reset();
  pendingParagraphIndex = UINT16_MAX;
  pendingPercentJump = false;
  if (!resolveHighlight) {
    endSearchPreview();
    // The original page is exact even if its chapter was only partly indexed.
    if (currentSpineIndex != searchOriginSpine) section.reset();
    currentSpineIndex = searchOriginSpine;
    nextPageNumber = searchOriginPage;
    if (section)
      section->currentPage = nextPageNumber;
    else
      pendingPageJump = searchOriginPage;
  } else if (section && currentSpineIndex == bm.spineIndex && !section->isPartial() && !section->isBuilding()) {
    const auto fallback = pageFromStoredProgress(bm.progress, section->pageCount);
    section->currentPage = resolveParagraphJumpPage(*section, bm.paragraphIndex, fallback);
    resolveSearchHighlightOnJump(*section);
    nextPageNumber = section->currentPage;
  } else {
    currentSpineIndex = bm.spineIndex;
    pendingSpineProgress = bm.progress;
    pendingParagraphIndex = bm.paragraphIndex;
    pendingPercentJump = true;
    pendingSearchHighlightResolve = true;
    section.reset();
  }
  armReadingPaceWarmup("book_search_jump");
  pauseReadingPaceTimer("book_search_jump");
  requestUpdate();
}

void EpubReaderActivity::captureSearchOrigin() {
  RenderLock lock(*this);
  searchOriginSpine = currentSpineIndex;
  searchOriginPercent = getScreenshotInfo().progressPercent;
  searchOriginPage = std::max(0, section ? section->currentPage : nextPageNumber);
  if (!saveReadingProgress()) queueProgressSaveError();
}

void EpubReaderActivity::endSearchPreview() {
  searchPreview = false;
  pendingSearchHighlightResolve = false;
  bookSearchSelection.releaseList();
  std::string().swap(searchHighlightQuery);
}

void EpubReaderActivity::returnToSearchOrigin() { jumpToSearchHit({}, /*resolveHighlight=*/false); }

void EpubReaderActivity::stepSearchResult(const bool forward) {
  RenderLock lock(*this);
  const int count = static_cast<int>(bookSearchSelection.listHits.size());
  if (count == 0 || bookSearchSelection.selected < 0) return;
  const int next = bookSearchSelection.selected + (forward ? 1 : -1);
  // No wraparound: stepping past either end of the list simply does nothing.
  if (next < 0 || next >= count) return;
  bookSearchSelection.selected = next;
  const auto& hit = bookSearchSelection.listHits[static_cast<size_t>(next)];
  const BookmarkResult target{hit.spineIndex, hit.chapterProgress, hit.paragraphIndex};
  lock.unlock();
  jumpToSearchHit(target);
}

void EpubReaderActivity::openSearchResultsList() {
  RenderLock lock(*this);
  if (bookSearchSelection.listHits.empty()) return;
  auto search =
      makeUniqueNoThrow<BookSearchActivity>(renderer, mappedInput, epub, searchHighlightQuery, &bookSearchSelection);
  if (!search) {
    LOG_ERR("ERS", "OOM: book search activity (reopen)");
    requestUpdate();
    return;
  }
  pendingSearchHighlightResolve = false;
  lock.unlock();
  pauseReadingPaceTimer("book_search_reopen");
  startActivityForResult(std::move(search), [this](const ActivityResult& searchResult) {
    if (!searchResult.isCancelled) {
      const auto& bm = std::get<BookmarkResult>(searchResult.data);
      jumpToSearchHit(bm);
      return;
    }
    returnToSearchOrigin();
  });
}

void EpubReaderActivity::renderIdle() {
  const auto work = idleChapterWork.exchange(IdleChapterWork::None, std::memory_order_relaxed);
  if (work == IdleChapterWork::Relayout) {
    if (!relayoutWindow || relayoutWindow->readerMenuPaused || readerInputWakePending() ||
        mappedInput.hasPendingActivity())
      return;
    lastIdleIndexMs = millis();
    const bool advanced = relayoutWindow->preview->isBuilding() ? advanceRelayoutPreview() : advanceExactRelayout();
    if (!advanced && relayoutWindow) {
      if (relayoutWindow->pendingPage >= 0 || relayoutWindow->edgeDirection) {
        relayoutWindowExit =
            relayoutWindow->edgeDirection < 0 ? RelayoutWindowExit::PreviousPage : RelayoutWindowExit::NextPage;
        relayoutWindowExitPendingPaint = true;
      }
      discardRelayoutWindow(false);
      requestUpdate();
    }
    return;
  }
  if (work == IdleChapterWork::None || !section || !backgroundBuildCanUsePageBuffer()) return;
  if (pendingManualPageTurns.hasPending() && (work != IdleChapterWork::BuildAhead || !pendingRelayoutReposition)) {
    return;
  }
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
  if (work == IdleChapterWork::PrerenderText) {
    const auto target = std::exchange(idlePrerender, std::nullopt);
    if (!target || prerenderTurnDirection || section->isBuilding() || section->isPartial() || activeFootnotePreview ||
        target->page != section->currentPage + 1 || target->page >= section->pageCount ||
        *target != prerenderKey(target->page, activeSectionFontId ? activeSectionFontId : SETTINGS.getReaderFontId(),
                                target->top, target->left))
      return;
    const GfxRenderer::TextDarknessScope darkness(renderer, SETTINGS.textDarkness);
    prerenderAdjacentPage(target->page, target->fontId, target->top, target->left);
    return;
  }
#endif
  if (work == IdleChapterWork::PrepareHomeCover) {
    const int height = UITheme::getInstance().getMetrics().homeCoverHeight;
    if (height <= 0 || readerInputWakePending() || mappedInput.hasPendingActivity() ||
        Storage.exists(epub->getThumbBmpPath(0, height).c_str()) ||
        !MemoryBudget::hasHeapForOptionalEpubRebuild("ERS", "Home thumbnail", currentSpineIndex))
      return;

    // A cancelled attempt leaves the existing Home generator as the fallback.
    struct InputCheck {
      const std::atomic<bool>& mapped;
      bool stopped = false;
    } input{backgroundBuildYieldForInput};
    EpubCancellation stop{[](void* context) {
                            auto& input = *static_cast<InputCheck*>(context);
                            input.stopped = input.stopped || input.mapped.load(std::memory_order_relaxed) ||
                                            readerInputWakePending();
                            return input.stopped;
                          },
                          &input};
    epub->setCancellation(&stop);
    epub->generateThumbBmp(0, height);
    epub->setCancellation(nullptr);
    return;
  }
  if (work == IdleChapterWork::RefreshCount) {
    if (!chapterCountRefreshPending) return;
    chapterCountRefreshPending = false;
    refreshChapterGroupEstimate(buildViewportWidth, buildViewportHeight);
    refreshChapterCountStatusBars();
    return;
  }
  if (work == IdleChapterWork::PrepareNextChapter && readerInputWakePending()) return;
  const bool advanced =
      work == IdleChapterWork::PrepareNextChapter ? advanceNextChapterBuild() : runBackgroundSectionBuildStep();
  if (work != IdleChapterWork::BuildAhead) lastIdleIndexMs = millis();
#ifndef SIMULATOR
  // Bridge the 150 ms gap between indexing slices, but let stalled builds idle.
  if (advanced) powerManager.deferPowerSaving(250);
#else
  (void)advanced;
#endif
}

void EpubReaderActivity::refreshChapterCountStatusBars() {
  if (!statusBarVisible || activeFootnotePreview || lastPresentedSpine != currentSpineIndex ||
      lastPresentedPage != section->currentPage || !backgroundBuildCanUsePageBuffer() ||
      !activityManager.canUpdateBackdropInPlace()) {
    return;
  }

  const int width = renderer.getScreenWidth();
  const auto strip = [&](const ReaderStatusBarPosition position) -> Rect {
    const auto config = SETTINGS.readerStatusBar(position);
    if (config.hidden || !config.contains(ReaderStatusBarItem::ChapterPageCount)) return Rect();
    const int height = UITheme::getReaderStatusBarHeight(position, renderer, &config);
    int top, right, bottom, left;
    renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
    const int y = position == ReaderStatusBarPosition::Top ? UITheme::getTopStatusBarY(renderer)
                                                           : renderer.getScreenHeight() - bottom - height;
    return Rect(0, y, width, height);
  };
  const Rect strips[] = {strip(ReaderStatusBarPosition::Top), strip(ReaderStatusBarPosition::Bottom)};
  if (strips[0].height == 0 && strips[1].height == 0) return;
  // Recheck the displayed page before touching the framebuffer. Some
  // grayscale waveforms alter pixels outside the requested rectangle.
  if (presentedPageUsesGrayscale && !renderer.canUpdateGrayscaleWindow()) {
    requestUpdate();
    return;
  }
  std::optional<FontCacheManager::PrewarmScope> prewarm;
  if (auto* fontCache = renderer.getFontCacheManager()) {
    prewarm.emplace(*fontCache, FontCacheManager::PreparationPolicy::Normal);
    renderStatusBar(/*onlyChapterCountBars=*/true);
    if (!prewarm->endScanAndPrewarm()) {
      requestUpdate();
      return;
    }
  }
  for (const auto& rect : strips) {
    if (rect.height > 0)
      renderer.fillRect(rect.x, rect.y, rect.width, rect.height, ReaderUtils::readerDarkModeEnabled());
  }
  renderStatusBar(/*onlyChapterCountBars=*/true);
  for (const auto& rect : strips) {
    if (rect.height > 0 &&
        !renderer.displayWindow(rect.x, rect.y, rect.width, rect.height, presentedPageUsesGrayscale)) {
      LOG_ERR("ERS", "Chapter count strip refresh failed; requesting a recovery render");
      requestUpdate();
      return;
    }
  }
  LOG_DBG("ERS", "Refreshed chapter page count: spine=%d page=%d", currentSpineIndex, section->currentPage);
}

void EpubReaderActivity::renderStatusBar(const bool onlyChapterCountBars) const {
  if (!statusBarVisible || (!section && !relayoutWindow)) return;
#if !CROSSINK_APP_CAP_TOUCH
  // Search uses the book's existing pagination. Full-height button hints can
  // cover the last line, so reuse a text lane only when already reserved.
  if (searchPreview) {
    const auto position =
        ReaderUtils::bottomStatusBarHasTextLane() ? ReaderStatusBarPosition::Bottom : ReaderStatusBarPosition::Top;
    auto bar = SETTINGS.readerStatusBar(position);
    if (bar.hidden || !bar.hasTextItems(halClock.isAvailable())) return;
    const auto orientation = renderer.getOrientation();
    const bool isLandscape = orientation == GfxRenderer::Orientation::LandscapeClockwise ||
                             orientation == GfxRenderer::Orientation::LandscapeCounterClockwise;
    const char* previousLabel = isLandscape ? tr(STR_DIR_UP) : tr(STR_DIR_LEFT);
    const char* nextLabel = isLandscape ? tr(STR_DIR_DOWN) : tr(STR_DIR_RIGHT);
    const auto labels =
        mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_STAY_HERE), previousLabel, nextLabel);
    char hints[160];
    snprintf(hints, sizeof(hints), "%s    %s    %s    %s", labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    bar.slots.fill(ReaderStatusBarItem::Empty);
    bar.slots[ReaderStatusBarConfig::CENTER] = ReaderStatusBarItem::TitleChapter;
    ReaderStatusBarContent content;
    content.chapterTitle = hints;
    content.darkMode = ReaderUtils::readerDarkModeEnabled();
    content.showProgress = false;
    GUI.drawReaderStatusBar(renderer, position, content, &bar);
    return;
  }
#endif
  const bool preview = relayoutWindow != nullptr;
  const int delta = preview ? relayoutWindow->preview->currentPage - relayoutWindow->statusPageOrigin : 0;
  const auto& last = displayedProgress;
  const bool hasSnapshot = preview && last.spine == currentSpineIndex && last.page == cachedChapterPageNumber &&
                           last.total > 0 && last.chapterTotal > 0;
  // Keep the displayed values until the next normal redraw. A chapter can
  // span several files, so advance chapter and file page numbers separately.
  const int estimatedPageCount =
      preview ? (hasSnapshot ? last.total : cachedChapterTotalPageCount) : section->estimatedTotalPages();
  const int page = preview ? std::clamp(cachedChapterPageNumber + delta, 0, std::max(0, estimatedPageCount - 1))
                           : section->currentPage;
  const float sectionProgress = estimatedPageCount > 0 ? static_cast<float>(page) / estimatedPageCount : 0.0f;
  int currentPage = page + 1;
  int pageCount = estimatedPageCount;
  float chapterProgress = sectionProgress;
  bool pageCountEstimated = preview || section->isBuilding() || section->isPartial();
  float bookProgress = 0;
  if (preview) {
    if (hasSnapshot) {
      pageCount = last.chapterTotal;
      currentPage = std::clamp(last.chapterPage + delta, 1, pageCount);
      chapterProgress = static_cast<float>(currentPage - 1) / pageCount;
    }
    bookProgress = hasSnapshot && delta == 0
                       ? last.bookPercent
                       : epub->calculateProgress(currentSpineIndex,
                                                 EpubDisplayProgress::pageEndFraction(page, estimatedPageCount)) *
                             100.0f;
  } else if (!activeFootnotePreview) {
    bookProgress = getDisplayBookProgressPercent();
    resolveChapterGroupPageProgress(currentPage, pageCount, chapterProgress, pageCountEstimated);
  }

  const auto topBar = SETTINGS.readerStatusBar(ReaderStatusBarPosition::Top);
  const auto bottomBar = SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom);
  const auto shouldDraw = [onlyChapterCountBars](const ReaderStatusBarConfig& bar) {
    return !bar.hidden && (!onlyChapterCountBars || bar.contains(ReaderStatusBarItem::ChapterPageCount));
  };
  const bool drawTop = shouldDraw(topBar);
  const bool drawBottom = shouldDraw(bottomBar);
  const auto uses = [&](const ReaderStatusBarItem item) {
    return (drawTop && topBar.contains(item)) || (drawBottom && bottomBar.contains(item));
  };

  uint32_t referencePage = 0;
  uint32_t referencePageCount = 0;
  if (activeFootnotePreview || !uses(ReaderStatusBarItem::StablePageNumber) ||
      !epub->resolveReferencePage(currentSpineIndex, sectionProgress, referencePage, referencePageCount)) {
    referencePage = 0;
    referencePageCount = 0;
  }

  std::string chapterTitle;
  char autoTurnLabel[96] = {};

  if (automaticPageTurnActive) {
    // Fixed-shape label on a per-page-render path: format on the stack instead of
    // allocating a std::to_string temporary and a concatenation result each time.
    // Sized for the translated label, separator, and interval digits so no locale
    // is cut short or sliced mid-codepoint.
    snprintf(autoTurnLabel, sizeof(autoTurnLabel), "%s: %lu", tr(STR_AUTO_TURN_INTERVAL_SECONDS),
             pageTurnDuration / 1000);
  }

#if CROSSINK_APP_CAP_TOUCH
  if (activeFootnotePreview) {
    // The touch header owns the preview title; keep the footer from repeating it.
  }
#else
  if (activeFootnotePreview && uses(ReaderStatusBarItem::TitleChapter)) {
    chapterTitle = contentsLinkPreview ? "" : tr(STR_FOOTNOTES);
  }
#endif
  else if (uses(ReaderStatusBarItem::TitleChapter)) {
    chapterTitle = tr(STR_UNNAMED);
    int titleSpineIndex = currentSpineIndex;
    int groupLastSpineIndex = currentSpineIndex;
    epub->resolveChapterGroupRange(currentSpineIndex, titleSpineIndex, groupLastSpineIndex);
    const int tocIndex = epub->getTocIndexForSpineIndex(titleSpineIndex);
    if (tocIndex != -1) {
      const auto tocItem = epub->getTocItem(tocIndex);
      chapterTitle = tocItem.title;
    }
  }

  const int bookmarkPageCount = estimatedPageCount > 0 ? estimatedPageCount : 1;
  const bool bookmarked =
      !activeFootnotePreview &&
      BOOKMARKS.hasBookmarkForPage(static_cast<uint16_t>(currentSpineIndex), sectionProgress, bookmarkPageCount);
  ReaderStatusBarContent content;
  if (preview && uses(ReaderStatusBarItem::Clock)) {
    // All font-prewarm and grayscale passes for this paint share one clock sample.
    auto& clock = relayoutWindow->clock;
    if (!clock[0] && halClock.isAvailable())
      halClock.formatTime(clock, sizeof(clock), SETTINGS.clockUtcOffsetQ, SETTINGS.clockFormat == 1);
    if (clock[0]) content.previewClock = clock;
  }
  if (uses(ReaderStatusBarItem::Battery)) content.batteryPercentage = powerManager.getBatteryPercentage();
  content.bookProgress = bookProgress;
  content.capEpubBookProgress = !isFinalDisplayPage();
  content.chapterProgress = chapterProgress * 100.0f;
  content.chapterPage = currentPage;
  content.chapterPageCount = pageCount;
  content.stablePage = static_cast<int>(referencePage);
  content.stablePageCount = static_cast<int>(referencePageCount);
  const char* bookTitle = uses(ReaderStatusBarItem::TitleBook) ? epub->getTitle().c_str() : nullptr;
  if (activeFootnotePreview) {
#if CROSSINK_APP_CAP_TOUCH
    bookTitle = nullptr;
#else
    bookTitle = contentsLinkPreview ? nullptr : tr(STR_FOOTNOTES);
#endif
  }
  content.bookTitle = bookTitle;
  content.chapterTitle = chapterTitle.c_str();
  if (!preview && !activeFootnotePreview) {
    displayedProgress = {currentSpineIndex, page,         estimatedPageCount,  currentPage,
                         pageCount,         bookProgress, getSummaryTimeLeft()};
  }
  if (preview && !hasSnapshot) {
    // A wake can start with a preview before any reading time has been measured.
    if (uses(ReaderStatusBarItem::TimeLeftBook)) content.timeLeftBook = tr(STR_TIME_LEFT_CALCULATING);
    if (uses(ReaderStatusBarItem::TimeLeftChapter)) content.timeLeftChapter = tr(STR_TIME_LEFT_CALCULATING);
  } else if (!activeFootnotePreview) {
    if (last.timeLeft.book[0]) content.timeLeftBook = last.timeLeft.book;
    if (last.timeLeft.chapter[0]) content.timeLeftChapter = last.timeLeft.chapter;
  }
  if (!activeFootnotePreview && statsTrackingActive) {
    if (uses(ReaderStatusBarItem::SessionWpm)) content.sessionWpm = sessionReadingSpeed.wordsPerMinute();
    if (uses(ReaderStatusBarItem::BookWpm)) content.bookWpm = stats.readingSpeed.wordsPerMinute();
  }
  content.bookmarked = bookmarked;
  content.showProgress = !activeFootnotePreview;
  content.pageCountEstimated = pageCountEstimated;
  content.darkMode = ReaderUtils::readerDarkModeEnabled();
#if !CROSSINK_APP_CAP_TOUCH
  Rect safe{};
  std::array<int, 4> buttonInsets{};
  if (activeFootnotePreview) {
    safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    buttonInsets = footnoteButtonHintInsets(renderer, safe);
    if (buttonInsets[1] || buttonInsets[3]) content.horizontalBounds = &safe;
    content.edgePadding = buttonInsets[0];
  }
#endif
  if (drawTop) GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content, &topBar);
  if (automaticPageTurnActive) {
    // Replace titles only after the configured top bar has been drawn.
    content.bookTitle = autoTurnLabel;
    content.chapterTitle = autoTurnLabel;
    content.autoTurnLabel = autoTurnLabel;
  }
#if !CROSSINK_APP_CAP_TOUCH
  content.edgePadding = buttonInsets[2];
#endif
  if (drawBottom) GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content, &bottomBar);
}

void EpubReaderActivity::refreshChapterGroupEstimate(const uint16_t viewportWidth, const uint16_t viewportHeight) {
  if (!epub || !section) {
    chapterGroupEstimate = {};
    return;
  }

  int firstSpineIndex = currentSpineIndex;
  int lastSpineIndex = currentSpineIndex;
  if (!epub->resolveChapterGroupRange(currentSpineIndex, firstSpineIndex, lastSpineIndex) ||
      firstSpineIndex == lastSpineIndex) {
    chapterGroupEstimate = {};
    return;
  }

  uint32_t signature = 2166136261U;
  const auto mix = [&signature](const uint32_t value) {
    signature ^= value;
    signature *= 16777619U;
  };
  mix(static_cast<uint32_t>(activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId()));
  mix(viewportWidth);
  mix(viewportHeight);
  mix(static_cast<uint32_t>(SETTINGS.getReaderLineCompression() * 1000.0f));
  mix(SETTINGS.extraParagraphSpacing);
  mix(SETTINGS.paragraphIndentation);
  mix(SETTINGS.paragraphAlignment);
  mix(SETTINGS.hyphenationEnabled);
  mix(SETTINGS.hyphenationEnabled ? Hyphenator::patternIdentity(epub->getLanguage()) : 0u);
  mix(SETTINGS.embeddedStyle);
  mix(SETTINGS.publisherFonts);
  mix(SETTINGS.imageRendering);
  mix(SETTINGS.focusReadingEnabled);
  if (SETTINGS.ruledLines) mix(4);
  if (SETTINGS.epubAutoFitLineSpacing) mix(0x41554C31u);
  mix(SETTINGS.guideReadingEnabled);
  mix(SETTINGS.wordSpacing);
  mix(SETTINGS.characterSpacing);
  mix(SETTINGS.epubRenderMode);
  const bool siblingCountsReady = chapterSiblingCountChanged && nextChapterSiblingSpine > lastSpineIndex;
  if (!siblingCountsReady && chapterGroupEstimate.valid &&
      chapterGroupEstimate.currentSpineIndex == currentSpineIndex &&
      chapterGroupEstimate.settingsSignature == signature) {
    return;
  }

  if (chapterGroupEstimate.currentSpineIndex != currentSpineIndex ||
      chapterGroupEstimate.settingsSignature != signature) {
    nextChapterSiblingSpine = -1;
    chapterSiblingCountChanged = false;
    nextChapterBuildAttempted = false;
  }
  ChapterGroupEstimateCache refreshed;
  refreshed.currentSpineIndex = currentSpineIndex;
  refreshed.firstSpineIndex = firstSpineIndex;
  refreshed.lastSpineIndex = lastSpineIndex;
  refreshed.settingsSignature = signature;
  const int readerFontId = activeSectionFontId != 0 ? activeSectionFontId : SETTINGS.getReaderFontId();
  const EpubRenderMode renderMode = normalizeRenderMode(SETTINGS.epubRenderMode);

  for (int spineIndex = firstSpineIndex; spineIndex <= lastSpineIndex; ++spineIndex) {
    if (spineIndex == currentSpineIndex) continue;
    const size_t previousCumulative = spineIndex > 0 ? epub->getCumulativeSpineItemSize(spineIndex - 1) : 0;
    const size_t cumulative = epub->getCumulativeSpineItemSize(spineIndex);
    const uint32_t spineBytes =
        cumulative > previousCumulative
            ? static_cast<uint32_t>(std::min<size_t>(cumulative - previousCumulative, UINT32_MAX))
            : 0;

    Section sibling(epub, spineIndex, renderer, sectionCacheSuffixForRenderMode(renderMode));
    const bool loaded = sibling.loadSectionFile(
        readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight, buildProfileForRenderMode(renderMode)));
    const uint64_t siblingImageUnits = loaded ? sibling.estimatedProtectedImageUnits() : 0;
    const uint64_t siblingNonImageUnits = loaded ? sibling.estimatedNonImageProjectionUnits() : 0;
    // An empty but finalized sibling is a known zero pages, not a missing cache.
    if (loaded && (!sibling.isPartial() || siblingImageUnits > 0 || siblingNonImageUnits > 0)) {
      refreshed.knownSiblingImageUnits += siblingImageUnits;
      refreshed.knownSiblingNonImageUnits += siblingNonImageUnits;
      refreshed.knownSiblingBytes += spineBytes;
      refreshed.siblingEstimateUsed = refreshed.siblingEstimateUsed || sibling.isPartial() || sibling.isBuilding();
      if (spineIndex < currentSpineIndex) {
        refreshed.precedingKnownImageUnits += siblingImageUnits;
        refreshed.precedingKnownNonImageUnits += siblingNonImageUnits;
      }
    } else {
      refreshed.unknownSiblingBytes += spineBytes;
      refreshed.unknownSiblingCount++;
      if (spineIndex < currentSpineIndex) {
        refreshed.precedingUnknownBytes += spineBytes;
        refreshed.precedingUnknownCount++;
      }
    }
  }
  refreshed.valid = true;
  chapterGroupEstimate = refreshed;
  if (siblingCountsReady) chapterSiblingCountChanged = false;
  LOG_DBG(
      "ERS",
      "Chapter group estimate: spine=%d range=%d-%d known=%llu image/%llu text units/%lu bytes unknown=%u/%lu bytes",
      currentSpineIndex, firstSpineIndex, lastSpineIndex,
      static_cast<unsigned long long>(refreshed.knownSiblingImageUnits),
      static_cast<unsigned long long>(refreshed.knownSiblingNonImageUnits),
      static_cast<unsigned long>(refreshed.knownSiblingBytes), refreshed.unknownSiblingCount,
      static_cast<unsigned long>(refreshed.unknownSiblingBytes));
}

bool EpubReaderActivity::resolveChapterGroupPageProgress(int& currentPage, int& pageCount, float& chapterProgress,
                                                         bool& pageCountEstimated) const {
  if (!chapterGroupEstimate.valid || !section || chapterGroupEstimate.currentSpineIndex != currentSpineIndex) {
    return false;
  }
  const size_t previousCumulative = currentSpineIndex > 0 ? epub->getCumulativeSpineItemSize(currentSpineIndex - 1) : 0;
  const size_t cumulative = epub->getCumulativeSpineItemSize(currentSpineIndex);
  const uint32_t currentBytes =
      cumulative > previousCumulative
          ? static_cast<uint32_t>(std::min<size_t>(cumulative - previousCumulative, UINT32_MAX))
          : 0;
  const uint64_t currentImageUnits = section->estimatedProtectedImageUnits();
  const uint64_t currentNonImageUnits = section->estimatedNonImageProjectionUnits();
  const uint64_t knownImageUnits = chapterGroupEstimate.knownSiblingImageUnits + currentImageUnits;
  const uint64_t knownNonImageUnits = chapterGroupEstimate.knownSiblingNonImageUnits + currentNonImageUnits;
  const uint64_t knownBytes = static_cast<uint64_t>(chapterGroupEstimate.knownSiblingBytes) + currentBytes;
  if (knownImageUnits + knownNonImageUnits == 0 || knownBytes == 0) return false;

  const auto estimateUnknownUnits = [knownNonImageUnits, knownBytes](const uint32_t bytes, const uint16_t itemCount) {
    if (bytes == 0 || itemCount == 0) return uint64_t{0};
    const uint64_t projected = PageCountEstimator::projectNonImageUnits(knownNonImageUnits, bytes, knownBytes);
    const uint64_t minimum = static_cast<uint64_t>(itemCount) * PageCountEstimator::kUnitsPerPage;
    return std::max(minimum, projected);
  };
  const uint64_t unknownUnits =
      estimateUnknownUnits(chapterGroupEstimate.unknownSiblingBytes, chapterGroupEstimate.unknownSiblingCount);
  const uint64_t precedingUnknownUnits =
      estimateUnknownUnits(chapterGroupEstimate.precedingUnknownBytes, chapterGroupEstimate.precedingUnknownCount);
  const uint64_t groupedTotalUnits = knownImageUnits + knownNonImageUnits + unknownUnits;
  const uint64_t groupedCurrentUnits =
      chapterGroupEstimate.precedingKnownImageUnits + chapterGroupEstimate.precedingKnownNonImageUnits +
      precedingUnknownUnits + (static_cast<uint64_t>(section->currentPage) + 1U) * PageCountEstimator::kUnitsPerPage;
  const uint64_t groupedTotal = groupedTotalUnits / PageCountEstimator::kUnitsPerPage;
  const uint64_t groupedCurrent = groupedCurrentUnits / PageCountEstimator::kUnitsPerPage;
  pageCount = static_cast<int>(std::min<uint64_t>(PageCountEstimator::kMaxPages, std::max<uint64_t>(1, groupedTotal)));
  currentPage =
      static_cast<int>(std::min<uint64_t>(std::max<uint64_t>(1, groupedCurrent), static_cast<uint64_t>(pageCount)));
  chapterProgress = pageCount > 0 ? static_cast<float>(currentPage - 1) / static_cast<float>(pageCount) : 0.0f;
  pageCountEstimated = section->isBuilding() || section->isPartial() || chapterGroupEstimate.siblingEstimateUsed ||
                       chapterGroupEstimate.unknownSiblingCount > 0;
  return true;
}

std::optional<bool> EpubReaderActivity::probeNavigationDocument(const int spineIndex) {
  if (!epub || spineIndex < 0 || spineIndex >= epub->getSpineItemsCount()) return std::nullopt;
  // Menu and tap handling hold RenderLock here. Reuse definitive results across
  // links without keeping a per-spine allocation or re-opening the OPF on wake.
  auto& probe = navigationDocumentProbes[static_cast<size_t>(spineIndex) % navigationDocumentProbes.size()];
  if (probe.spineIndex == spineIndex) return probe.isContents;

  bool scanSucceeded = false;
  const bool isContents = epub->isNavigationDocumentSpine(spineIndex, &scanSucceeded);
  if (!scanSucceeded) return std::nullopt;
  probe = {spineIndex, isContents};
  return isContents;
}

bool EpubReaderActivity::isNavigationLink(const std::string& href) {
  const auto hashPos = href.find('#');
  const auto anchor =
      hashPos == std::string::npos ? std::string{} : FsHelpers::decodeUriEscapes(href.substr(hashPos + 1));
  const int targetSpineIndex = resolvePageLinkSpine(href);
  if (isTocChapterDestination(targetSpineIndex, anchor)) return true;
  // Some books link their headings back to individual entries in the Contents
  // document. Those anchors aren't chapter destinations in the EPUB TOC.
  return probeNavigationDocument(currentSpineIndex).value_or(false) ||
         probeNavigationDocument(targetSpineIndex).value_or(false);
}

int EpubReaderActivity::resolvePageLinkSpine(const std::string& href) const {
  if (!epub || href.empty()) return -1;
  return href.front() == '#' ? currentSpineIndex : epub->resolveHrefToSpineIndex(href, currentSpineIndex);
}

bool EpubReaderActivity::isTocChapterDestination(const int targetSpineIndex, const std::string& anchor) const {
  if (!epub || targetSpineIndex < 0 || targetSpineIndex >= epub->getSpineItemsCount()) {
    return false;
  }

  const int firstTocIndex = epub->getTocIndexForSpineIndex(targetSpineIndex);
  if (firstTocIndex < 0) {
    return false;
  }

  // Match the exact target: a note may share a file with a chapter entry.
  for (int tocIndex = firstTocIndex; tocIndex < epub->getTocItemsCount(); ++tocIndex) {
    const auto tocItem = epub->getTocItem(tocIndex);
    if (tocItem.spineIndex != targetSpineIndex) {
      break;
    }
    if (tocItem.anchor == anchor) {
      return true;
    }
  }
  return false;
}

std::string EpubReaderActivity::footnotePreviewCacheSuffix(const EpubRenderMode renderMode,
                                                           const std::string& anchor) const {
  const uint64_t anchorHash = hashFootnotePreviewAnchor(anchor);
  char previewSuffix[32];
  // Older previews may start at the wrapper for several notes. Rebuild only
  // preview caches; the ordinary chapter layout and reading progress are unchanged.
  snprintf(previewSuffix, sizeof(previewSuffix), "_fn2_%08lx%08lx", static_cast<unsigned long>(anchorHash >> 32),
           static_cast<unsigned long>(anchorHash & 0xffffffffULL));
  return std::string(sectionCacheSuffixForRenderMode(renderMode)) + previewSuffix;
}

void EpubReaderActivity::clearFootnotePreviewState() {
  pendingFootnotePreviewAnchor.clear();
  activeFootnotePreview = false;
  contentsLinkPreview = false;
#if CROSSINK_APP_CAP_TOUCH
  setFootnoteBackTarget(Rect{}, 0);
#endif
}

void EpubReaderActivity::navigateToHref(const std::string& hrefStr, const bool savePosition,
                                        const bool preferFootnotePreview) {
  pageLoadRetryCount = 0;
  if (!epub) return;

  // Extract fragment anchor (e.g. "#note1" or "chapter2.xhtml#note1")
  std::string anchor;
  const auto hashPos = hrefStr.find('#');
  if (hashPos != std::string::npos && hashPos + 1 < hrefStr.size()) {
    anchor = FsHelpers::decodeUriEscapes(hrefStr.substr(hashPos + 1));
  }

  bool saveReturnPosition = false;
  {
    std::optional<RenderLock> lock;
    if (!RenderLock::heldByCurrentTask()) lock.emplace(*this);

    const int targetSpineIndex = resolvePageLinkSpine(hrefStr);
    if (targetSpineIndex < 0) {
      LOG_DBG("ERS", "Could not resolve href: %s", hrefStr.c_str());
      return;
    }

    clearPendingManualPageTurns();
    const bool fromContentsPreview = contentsLinkPreview.load();
    const bool withinContentsPreview = fromContentsPreview && targetSpineIndex == currentSpineIndex;
    bool targetIsContents = withinContentsPreview;
    if (savePosition && !fromContentsPreview) {
      // Navigation repaints the page; unlike the menu and shortcut, this path
      // can lend the framebuffer to ZIP reads without disturbing a shown page.
      GfxRenderer::FrameBufferLoan loan(renderer);
      // Contents links can point at anchors absent from the chapter list.
      const auto sourceIsContents = probeNavigationDocument(currentSpineIndex);
      if (!sourceIsContents.value_or(false)) {
        targetIsContents = probeNavigationDocument(targetSpineIndex).value_or(false);
      }
      // A linked heading pointing back into the publisher's Contents is a
      // temporary detour, even when the destination is itself a TOC entry.
      // Links FROM Contents still navigate normally to the chosen chapter.
      saveReturnPosition =
          !sourceIsContents.value_or(false) && (targetIsContents || !isTocChapterDestination(targetSpineIndex, anchor));
      if (!sourceIsContents.has_value()) {
        LOG_ERR("ERS", "Could not inspect contents source for link: %s", hrefStr.c_str());
      }
    }
    if (fromContentsPreview && !withinContentsPreview) {
      // Choosing a chapter ends the detour; the destination is now the user's
      // reading position. Explicit Back is the path to the original page.
      const int depth = footnoteDepth.load(std::memory_order_relaxed);
      if (depth > 0) footnoteDepth.store(depth - 1, std::memory_order_relaxed);
    }
    if (saveReturnPosition) {
      int depth = footnoteDepth.load(std::memory_order_relaxed);
      EpubLinkReturnState::push(savedPositions, depth,
                                {currentSpineIndex, section ? section->currentPage : nextPageNumber});
      footnoteDepth.store(depth, std::memory_order_relaxed);
    }

    bool useFootnotePreview = targetIsContents;
    if (saveReturnPosition && !anchor.empty()) {
      // Inline IDs (e.g. converter-generated spans) aren't all in the page
      // map. Reuse the on-demand XHTML preview for a missing target rather
      // than jumping to the first page. Its parser honors the actual markup
      // and layout; estimating a text offset can drift past hidden/ruby text.
      useFootnotePreview = targetIsContents || preferFootnotePreview || targetSpineIndex != currentSpineIndex;
      // Don't extend preview-relative return positions to nested same-spine
      // links. Their existing navigation behavior is unchanged.
      if (!useFootnotePreview && !activeFootnotePreview) {
        // Like incremental jumps, prefer the active or on-disk page map
        // before scheduling a new read of the XHTML on the next render.
        const auto page = section ? section->findAnchor(anchor) : std::nullopt;
        useFootnotePreview = !page || *page >= section->pageCount;
      }
    }
    pendingAnchor = anchor;
    clearFootnotePreviewState();
    if (useFootnotePreview) {
      pendingFootnotePreviewAnchor = anchor;
      contentsLinkPreview = targetIsContents;
      // Also reserve the header for an unanchored Contents link, for which the
      // pending anchor is empty. The complete Contents section stays transient.
      if (targetIsContents) activeFootnotePreview = true;
    }
    currentSpineIndex = targetSpineIndex;
    nextPageNumber = 0;
    section.reset();
  }
  armReadingPaceWarmup(saveReturnPosition ? "href_navigation" : "chapter_link_navigation");
  requestUpdate();
}

bool EpubReaderActivity::restoreSavedPosition(const int deferredDepth) {
  {
    RenderLock lock(*this, deferredDepth > 0 ? RenderLock::Mode::Try : RenderLock::Mode::Blocking);
    if (!lock.ownsLock()) return false;
    const int depth = footnoteDepth.load(std::memory_order_relaxed);
    // The renderer can already have restored the origin on preview build failure.
    if (depth == 0 || (deferredDepth > 0 && depth != deferredDepth)) return true;
    pageLoadRetryCount = 0;
    clearPendingManualPageTurns();
    const auto& pos = savedPositions[depth - 1];
    footnoteDepth.store(depth - 1, std::memory_order_relaxed);
    clearFootnotePreviewState();
    pendingAnchor.clear();
    currentSpineIndex = pos.spineIndex;
    nextPageNumber = pos.pageNumber;
    section.reset();
  }
  armReadingPaceWarmup("saved_position_restore");
  requestUpdate();
  return true;
}

namespace {
// Both sleep-page reconstruction and charging preparation must produce exactly
// the layout that opening this book in the reader will request.
class SleepBookLayout {
 public:
  SleepBookLayout() {
    sdFontSystem.setSettingsPersistenceCallback([](void*) {}, nullptr);
  }
  ~SleepBookLayout() {
    sdFontSystem.setSettingsPersistenceCallback(nullptr, nullptr);
#if CROSSINK_SCALABLE_FONTS
    bookFontSystem.close();
#endif
  }
  bool load(Epub& epub, GfxRenderer& renderer, const SectionBuildOptions& options = {}, bool cachedOnly = false,
            bool charging = false) {
    const auto readerSettings = EpubReaderActivity::readBookReaderSettings(epub);
    if (readerSettings.hasCustomReaderSettings) {
      applyReaderSettings(readerSettings.readerSettings);
    }
    if (readerSettings.hasSafeModeOverride) {
      applySafeModeReaderSettings();
    }
    SETTINGS.epubRenderMode = readerSettings.hasRenderModeOverride
                                  ? normalizeRenderModeRaw(readerSettings.renderMode)
                                  : static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);

    const bool needFontCss = needsFontCss(SETTINGS.embeddedStyle, normalizeRenderMode(SETTINGS.epubRenderMode),
                                          SETTINGS.sdFontFamilyName, SETTINGS.publisherFonts);
    if (cachedOnly) {
      // Access checks still run. A missing/partial CSS cache gets the normal repair path.
      if (!epub.load(false, true, Epub::XLocationLoadMode::Skip)) return false;
      if (needFontCss) {
        const auto status = epub.getCssParser()->inspectCache();
        if (status == CssParser::CacheStatus::RuleLimited) {
          CssCacheSource::Identity identity{};
          if (!CssCacheSource::read(epub.getPath(), CssParser::CSS_CACHE_VERSION, CssParser::maxSourceBytes(),
                                    identity) ||
              !CssCacheSource::matches(epub.getCachePath(), identity))
            return false;
        } else if (status != CssParser::CacheStatus::Complete) {
          return false;
        }
      }
    } else {
      epub.setupCacheDir();
      GfxRenderer::FrameBufferLoan loan(renderer);
      if (!epub.load(true, !needFontCss, Epub::XLocationLoadMode::Skip)) {
        LOG_DBG("SLP", "EPUB: failed to load %s", epub.getPath().c_str());
        return false;
      }
      if (options.isCancellationRequested()) return false;
      if (!charging) epub.ensureOptimizerImageIndex();
    }
    if (options.isCancellationRequested()) return false;
    ensureReaderSdFontLoaded(renderer, &epub);
#if CROSSINK_SCALABLE_FONTS
    bookFontSystem.ensure(
        epub, renderer,
        SETTINGS.readerRenderSpec(0, 0, normalizeRenderMode(SETTINGS.epubRenderMode)).publisherFonts !=
            PublisherFonts::Off);
#endif
    return true;
  }

 private:
  ScopedReaderSettingsRestore restoreSettings;
};
}  // namespace

bool EpubReaderActivity::prepareBookWhileCharging(const std::string& path, GfxRenderer& renderer,
                                                  const SectionBuildOptions& options, bool (*beginWork)(void*),
                                                  void* workContext) {
  if (options.isCancellationRequested() || !MemoryBudget::hasHeapForOptionalEpubRebuild("CHG", "open book", 0))
    return false;
  auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) {
    LOG_ERR("CHG", "Cannot allocate book");
    return false;
  }
  uint64_t fingerprint;
  if (!ZipFile(path).directoryFingerprint(fingerprint, options.shouldCancel, options.cancelContext)) return false;
  const auto cachePath = epub->getCachePath();
  const auto stamp = cachePath + "/charging-source-v1";
  auto file = Storage.open(stamp.c_str());
  uint64_t previous = 0;
  bool identified = false;
  if (file) {
    const bool sized = file.size() == sizeof(previous);
    const bool read = !sized || file.read(&previous, sizeof(previous)) == sizeof(previous);
    if (!file.close() || !read) return false;
    identified = sized;
  } else if (Storage.exists(stamp.c_str())) {
    return false;
  }
  const bool sameSource = identified && previous == fingerprint;
  const auto renderSpec = [&] {
    ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
    const auto viewport = computeReaderViewportLayout(renderer, false);
    return readerRenderSpecForProfile(SETTINGS.getReaderFontId(), viewport.viewportWidth, viewport.viewportHeight,
                                      buildProfileForRenderMode(normalizeRenderMode(SETTINGS.epubRenderMode)));
  };
  const auto originalOrientation = renderer.getOrientation();
  if (sameSource && Storage.exists(prepared_epub_layout::path(epub->getCachePath()).c_str())) {
    SleepBookLayout cached;
    epub->setCancellation(&options);
    if (cached.load(*epub, renderer, options, true, true) &&
        prepared_epub_layout::matches(*epub, renderSpec(), epub->getSpineItemsCount(), options)) {
      renderer.setOrientation(originalOrientation);
      LOG_DBG("CHG", "Reused prepared layout for %s", path.c_str());
      return true;
    }
    // Release metadata and font readers before the sleep screen can reopen the same book.
  }
  epub.reset();
  renderer.setOrientation(originalOrientation);
  if (options.isCancellationRequested() || (beginWork && !beginWork(workContext))) return false;
  if (!sameSource) {
    // Also recovers an interrupted preservation transaction when the cache directory is absent.
    if (!clearBookCachePreservingUserState(path, identified)) return false;
    if (!Storage.ensureDirectoryExists(cachePath.c_str()) || !Storage.openFileForWrite("CHG", stamp, file))
      return false;
    const bool written = file.write(&fingerprint, sizeof(fingerprint)) == sizeof(fingerprint) && file.sync();
    if (!file.close() || !written) return false;
  }
  epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) return false;
  epub->setCancellation(&options);
  SleepBookLayout bookLayout;
  if (!bookLayout.load(*epub, renderer, options, false, true)) return false;
  // Finish an admitted image parse step before publishing any of its pages.
  epub->setCancellation(nullptr);
  const auto spec = renderSpec();
  const auto mode = normalizeRenderMode(SETTINGS.epubRenderMode);
  const int spineCount = epub->getSpineItemsCount();
  bool checkedImages = false;
  uint32_t faces = 0;
  bool canSaveReceipt = true;
  for (int spine = 0; spine < spineCount; ++spine) {
    if (options.isCancellationRequested()) return false;
    auto chapter = makeUniqueNoThrow<Section>(*epub, spine, renderer, sectionCacheSuffixForRenderMode(mode));
    if (!chapter) {
      LOG_ERR("CHG", "Cannot allocate section");
      return false;
    }
    bool layoutMismatch = false;
    if (chapter->loadSectionFile(spec, &layoutMismatch) && !chapter->isPartial()) {
      canSaveReceipt &= chapter->collectPreparedFaces(faces);
      continue;
    }
    // loadSectionFile closes its handle before returning, including for partials.
    if (!MemoryBudget::hasHeapForOptionalEpubRebuild("CHG", "prepare chapter", spine)) return false;
    GfxRenderer::FrameBufferLoan loan(renderer);
    if (!checkedImages) {
      epub->ensureOptimizerImageIndex();
      checkedImages = true;
    }
    if (!chapter->startBuild(spec, options)) return false;
    while (!chapter->isBuildComplete()) {
      if (options.onBuildCheckpoint) options.onBuildCheckpoint();
      if (options.isCancellationRequested()) {
        if (options.cancellationObserved) *options.cancellationObserved = true;
        chapter->suspendBuild(layoutMismatch);
        return false;
      }
      if (!chapter->buildSomeMore(0, /*singleParseStep=*/true)) return false;
    }
    canSaveReceipt &= chapter->collectPreparedFaces(faces);
    LOG_INF("CHG", "Prepared chapter %d of %s", spine, path.c_str());
  }
  if (canSaveReceipt) prepared_epub_layout::save(*epub, renderer, spec, spineCount, faces, options);
  return true;
}

bool EpubReaderActivity::drawCurrentPageToBuffer(const std::string& filePath, GfxRenderer& renderer) {
  auto epub = makeUniqueNoThrow<Epub>(filePath, "/.crosspoint");
  if (!epub) {
    LOG_ERR("SLP", "EPUB: failed to allocate book for sleep-page rendering");
    return false;
  }
  SleepBookLayout bookLayout;
  if (!bookLayout.load(*epub, renderer)) return false;

  // Load saved spine index and page number
  int spineIndex = 0, pageNumber = 0;
  EpubReaderUtils::Progress progress;
  if (EpubReaderUtils::loadProgress(*epub, progress, "SLP")) {
    spineIndex = progress.spineIndex;
    pageNumber = progress.pageNumber;
  }
  if (spineIndex < 0 || spineIndex >= epub->getSpineItemsCount()) spineIndex = 0;

  // Apply the reader orientation so margins match what the reader would produce
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);

  const ReaderViewportLayout layout = computeReaderViewportLayout(renderer, /*automaticPageTurnActive=*/false);
  const uint16_t viewportWidth = layout.viewportWidth;
  const uint16_t viewportHeight = layout.viewportHeight;

  // Load or rebuild the section cache. Rebuilding is needed when the cache is missing or stale
  // (e.g. after a firmware update). A no-op popup callback avoids any UI during sleep preparation.
  const int readerFontId = SETTINGS.getReaderFontId();
  int renderFontId = readerFontId;
  const EpubRenderMode selectedRenderMode = normalizeRenderMode(SETTINGS.epubRenderMode);
  auto section =
      makeUniqueNoThrow<Section>(*epub, spineIndex, renderer, sectionCacheSuffixForRenderMode(selectedRenderMode));
  bool loadedSection = false;
  if (section) {
    loadedSection = section->loadSectionFile(readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight,
                                                                        buildProfileForRenderMode(selectedRenderMode)));
  } else {
    LOG_ERR("SLP", "EPUB: failed to allocate section for spine %d", spineIndex);
  }

  // Sleep must not repay deferred pagination when the panel snapshot is unavailable.
  // The saved page number may still describe an older layout or a different reader.
  if (progress.hasVisibleTextOffset && SETTINGS.indexingMethod == CrossPointSettings::INDEXING_INCREMENTAL &&
      ESP.getPsramSize() > 0) {
    if (!loadedSection) return false;
    if (pageNumber >= section->pageCount ||
        section->getVisibleTextOffsetForPage(pageNumber) != progress.visibleTextOffset) {
      const auto resolved = section->getPageForVisibleTextOffset(progress.visibleTextOffset, true);
      if (!resolved) return false;
      pageNumber = *resolved;
    }
  }

  bool sectionRebuilt = false;
  bool safeModeBuildSucceeded = false;
  EpubRenderMode usedRenderMode = selectedRenderMode;
  const auto rebuildSectionWithFallback = [&]() {
    bool layoutAbortedForLowMemory = false;
    auto buildWithFallback = [&](const SectionBuildProfile& profile) {
      layoutAbortedForLowMemory = false;
      section =
          makeUniqueNoThrow<Section>(*epub, spineIndex, renderer, sectionCacheSuffixForRenderMode(profile.renderMode));
      if (!section) {
        LOG_ERR("SLP", "EPUB: failed to allocate section builder for spine %d", spineIndex);
        return SectionBuildAttempt{false, true};
      }
      const bool succeeded = section->createSectionFile(
          readerRenderSpecForProfile(readerFontId, viewportWidth, viewportHeight, profile), []() {}, nullptr,
          &layoutAbortedForLowMemory);
      if (succeeded) usedRenderMode = profile.renderMode;
      return SectionBuildAttempt{succeeded, layoutAbortedForLowMemory};
    };
    auto beforeFallbackRetry = [&](const SectionBuildProfile& profile) {
      if (profile.safeMode) {
        LOG_DBG("SLP", "EPUB: retrying sleep-page rebuild with Safe Mode for spine %d", spineIndex);
        releaseReaderSdFontCachesForLowMemory(renderer, "SLP", "sleep-page safe mode rebuild");
      } else {
        LOG_DBG("SLP", "EPUB: retrying sleep-page rebuild with mode %u for spine %d",
                static_cast<unsigned>(profile.renderMode), spineIndex);
        releaseReaderSdFontCachesForLowMemory(renderer, "SLP", "sleep-page fallback rebuild");
      }
    };
    const SectionFallbackResult result = runSectionBuildFallbacks(selectedRenderMode, shouldAttemptSafeModeFallback(),
                                                                  buildWithFallback, beforeFallbackRetry);
    safeModeBuildSucceeded = result.usedSafeMode;
    return result.succeeded;
  };

  if (!loadedSection) {
    if (!MemoryBudget::hasHeapForOptionalEpubRebuild("SLP", "EPUB sleep-page cache rebuild", spineIndex)) {
      return false;
    }

    LOG_DBG("SLP", "EPUB: section cache not found for spine %d, rebuilding (free=%u, maxAlloc=%u)", spineIndex,
            ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    if (!rebuildSectionWithFallback()) {
      LOG_ERR("SLP", "EPUB: failed to rebuild section cache for spine %d", spineIndex);
      return false;
    }
    sectionRebuilt = true;
  }

  if (pageNumber >= section->pageCount && loadedSection && section->isPartial()) {
    if (!MemoryBudget::hasHeapForOptionalEpubRebuild("SLP", "EPUB sleep-page partial catch-up", spineIndex)) {
      return false;
    }
    bool catchUpSucceeded = section->startBuild(readerRenderSpecForProfile(
        readerFontId, viewportWidth, viewportHeight, buildProfileForRenderMode(selectedRenderMode)));
    while (catchUpSucceeded && !section->isBuildComplete() && pageNumber >= section->pageCount) {
      catchUpSucceeded = section->buildSomeMore(BUILD_PAGES_PER_CHUNK);
    }
    if (!catchUpSucceeded) {
      if (!section->lastBuildLayoutAbortedForLowMemory()) return false;
      LOG_DBG("SLP", "EPUB: partial catch-up hit low heap; rebuilding with fallback modes");
      releaseReaderSdFontCachesForLowMemory(renderer, "SLP", "sleep-page partial fallback rebuild");
      section.reset();
      if (!rebuildSectionWithFallback()) return false;
      sectionRebuilt = true;
    }
  }
  if (sectionRebuilt) {
    if (safeModeBuildSucceeded) {
      applySafeModeReaderSettings();
      if (!saveSafeModeReaderSettingsForCache(epub->getCachePath())) {
        LOG_ERR("SLP", "EPUB: failed to save Safe Mode reader settings");
      }
    } else if (usedRenderMode != selectedRenderMode) {
      SETTINGS.epubRenderMode = static_cast<uint8_t>(usedRenderMode);
      saveBookRenderModeForCache(epub->getCachePath(), SETTINGS.epubRenderMode);
    }
    releaseReaderSdFontCachesForLowMemory(renderer, "SLP", "sleep-page section cache rebuild");
    LOG_DBG("SLP", "EPUB: section cache rebuilt for spine %d (pages=%u, font=%d, mode=%u free=%u, maxAlloc=%u)",
            spineIndex, section->pageCount, renderFontId, static_cast<unsigned>(usedRenderMode), ESP.getFreeHeap(),
            ESP.getMaxAllocHeap());
  }
  if (pageNumber < 0 || pageNumber >= section->pageCount) return false;
  section->currentPage = pageNumber;

  auto page = section->loadPage(pageNumber);
  if (!page) {
    LOG_DBG("SLP", "EPUB: failed to load page %d", pageNumber);
    return false;
  }

  {
    GfxRenderer::FrameBufferLoan loan(renderer);
    ImageBlock::setExtractor(
        epub.get(),
        [](void* context, const char* source, const char* destination) {
          return static_cast<Epub*>(context)->extractItemToFile(source, destination, 256);
        },
        [](void* context, const char* source, int width, int height, const char* destination, Print* preview) {
          return static_cast<Epub*>(context)->seedOptimizerImageCache(source, width, height, destination, preview);
        });
    page->prepareImageCaches(/*grayscale=*/false);
    ImageBlock::setExtractor(nullptr, nullptr, nullptr);
  }
  renderer.clearScreen(ReaderUtils::readerBackgroundColor());
  page->renderText(renderer, renderFontId, layout.marginLeft, layout.marginTop, ReaderUtils::readerForegroundBlack());
  ReaderRuling{SETTINGS.ruledLines, layout.marginLeft, layout.viewportWidth, layout.marginTop + layout.viewportHeight,
               SETTINGS.lineHeightPercent}
      .drawPage(renderer, *page, renderFontId, layout.marginTop);
  page->renderImages(renderer, renderFontId, layout.marginLeft, layout.marginTop, ReaderUtils::readerForegroundBlack(),
                     false);
  drawPublisherPageMarkers(renderer, *page, layout.marginTop, renderer.getScreenHeight() - layout.marginBottom,
                           ReaderUtils::readerForegroundBlack());
  // No displayBuffer call; caller (SleepActivity) handles that after compositing the overlay.
  return true;
}

ScreenshotInfo EpubReaderActivity::getScreenshotInfo() const {
  ScreenshotInfo info;
  info.readerType = ScreenshotInfo::ReaderType::Epub;
  if (epub) {
    snprintf(info.title, sizeof(info.title), "%s", epub->getTitle().c_str());
    info.spineIndex = currentSpineIndex;
  }
  if (section) {
    const int totalPages = section->estimatedTotalPages();
    info.currentPage = section->currentPage + 1;
    info.totalPages = totalPages;
    if (epub && epub->getBookSize() > 0 && totalPages > 0) {
      const float chapterProgress = static_cast<float>(section->currentPage) / static_cast<float>(totalPages);
      int pct = static_cast<int>(epub->calculateProgress(currentSpineIndex, chapterProgress) * 100.0f + 0.5f);
      if (pct < 0) pct = 0;
      if (pct > 100) pct = 100;
      info.progressPercent = pct;
    }
  }
  if (relayoutWindow) info.progressPercent = static_cast<int>(relayoutWindow->percent + 0.5f);
  return info;
}

void EpubReaderActivity::startDailyReadingInterval() {
  // Shortcuts can reach this without a lock; rendering/page turns already hold it.
  std::optional<RenderLock> statsLock;
  if (!RenderLock::heldByCurrentTask()) statsLock.emplace(*this);
  ReadingStatsDateTime local;
  if (pageShownAtMs != 0) getCurrentLocalDailyReadingDateTime(local);
  // Capture the new page clock before storage, but drain with the old start
  // time before replacing it. Storage time is spent reading the visible page.
  flushDeferredReadingStats(false);
  dailyReadingSession.start(local, SETTINGS.clockUtcOffsetQ);
  readingSessionDates.start(local, SETTINGS.clockUtcOffsetQ);
  readingSessionJournal.start(local, SETTINGS.clockUtcOffsetQ, renderedProgressPermille);
}

bool EpubReaderActivity::checkpointReadingStatsBeforeRestart() {
  recordCurrentPageReadingTime("restart_checkpoint");
  bool saved = readingSessionJournal.checkpoint();
  if (epub) {
    if (statsTrackingActive || pendingStatsCommit) {
      if (!saveReadingSessionCheckpoint(stats, globalStats.get(), sessionReadingSeconds, &readingSessionDates,
                                        epub->getCachePath())) {
        saved = false;
      }
    } else if (paceDirty && !stats.save(epub->getCachePath())) {
      saved = false;
    }
  }
  if (!saved) LOG_ERR("READER", "Cannot save reading stats before restart; retaining the live session");
  return saved;
}

std::optional<StrId> EpubReaderActivity::checkpointBeforeRestart() {
  // Silent network-mode restarts skip onExit(); coordinate with the render task.
  RenderLock lock(*this);
  flushDrawerSave();
  // Stats may need to open SD files even if the page position is already saved.
  // Release both incremental builders' handles before the first checkpoint write.
  if (section) section->releaseBuildFile();
  if (nextChapterBuild) nextChapterBuild->releaseBuildFile();

  std::optional<StrId> error;
  if (!checkpointReadingStatsBeforeRestart()) error = StrId::STR_SAVE_READING_STATS_FAILED;
  if (!saveReadingProgress()) {
    LOG_ERR("READER", "Failed to save progress before restart");
    error = StrId::STR_SAVE_PROGRESS_FAILED;  // The page position takes precedence.
  }
  if (epub && !saveLinkStack()) {
    LOG_ERR("READER", "Failed to save link return stack before restart");
    if (!error) error = StrId::STR_SAVE_FOOTNOTE_RETURN_FAILED;
  }
  // The restart skips loop() and onExit(), so queue the book for sync now.
  flushPendingSyncMark();
  return error;
}
