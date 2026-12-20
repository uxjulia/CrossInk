#include "BookLoadingFeedback.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include "components/UITheme.h"

void BookLoadingFeedback::start(const ReaderOpeningNotice mode, const bool restoredPage) {
  restoredPageVisible = restoredPage;
  notice = mode;
  epubOpeningPath = EpubOpeningPath::Undecided;
  openingIndexingShown = false;
  startedAt = millis();
}

bool BookLoadingFeedback::showIfPending(GfxRenderer& renderer) {
  if (notice != ReaderOpeningNotice::Delayed || !renderer.hasFrameBuffer()) return false;
  // Let a quick open go straight to the page without an extra display refresh.
  constexpr uint32_t LOADING_DELAY_MS = 300;
  if (static_cast<uint32_t>(millis() - startedAt) < LOADING_DELAY_MS) return false;
  finish();
  // A prior notice may have a different size or orientation. Replace its pixels.
  renderer.clearScreen();
  GUI.drawPopup(renderer, tr(STR_LOADING));
  return true;
}

bool BookLoadingFeedback::showCachedEpubLoading(GfxRenderer& renderer) {
  if (restoredPageVisible || epubOpeningPath != EpubOpeningPath::Undecided ||
      (notice != ReaderOpeningNotice::IndexingOnly && notice != ReaderOpeningNotice::DelayedIndexing)) {
    return false;
  }
  const auto epubNotice = notice;
  notice = ReaderOpeningNotice::Delayed;
  const bool shown = showIfPending(renderer);
  notice = epubNotice;
  if (shown) epubOpeningPath = EpubOpeningPath::CachedLoading;
  return shown;
}

bool BookLoadingFeedback::showSlowCachedEpubLoading(GfxRenderer& renderer) {
  // Once cached metadata or layout is available, avoid flashing Loading
  // just before the page. Still give feedback on a genuinely slow open.
  constexpr uint32_t SLOW_CACHED_OPEN_MS = 1500;
  return static_cast<uint32_t>(millis() - startedAt) >= SLOW_CACHED_OPEN_MS && showCachedEpubLoading(renderer);
}

bool BookLoadingFeedback::showIndexing(GfxRenderer& renderer) {
  const bool delayed = defersFirstOpenWork();
  const bool openingEpub = notice == ReaderOpeningNotice::IndexingOnly || delayed;
  if (openingEpub) {
    if (epubOpeningPath == EpubOpeningPath::CachedLoading) return false;
    epubOpeningPath = EpubOpeningPath::Indexing;
  }
  if (!openingEpub) finish();
  if (!renderer.hasFrameBuffer() || (openingEpub && openingIndexingShown)) return false;
  constexpr uint32_t INDEXING_DELAY_MS = 450;
  if (delayed && static_cast<uint32_t>(millis() - startedAt) < INDEXING_DELAY_MS) return false;
  openingIndexingShown = openingEpub;
  renderer.clearScreen();
  GUI.drawPopup(renderer, tr(STR_INDEXING));
  return true;
}
