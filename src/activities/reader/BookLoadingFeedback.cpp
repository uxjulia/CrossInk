#include "BookLoadingFeedback.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include "components/UITheme.h"

void BookLoadingFeedback::start(const ReaderOpeningNotice mode) {
  notice = mode;
  if (mode == ReaderOpeningNotice::Delayed) startedAt = millis();
}

bool BookLoadingFeedback::showIfPending(GfxRenderer& renderer) {
  if (notice == ReaderOpeningNotice::Disabled || !renderer.hasFrameBuffer()) return false;
  // Let a quick open go straight to the page without an extra display refresh.
  constexpr uint32_t LOADING_DELAY_MS = 300;
  if (static_cast<uint32_t>(millis() - startedAt) < LOADING_DELAY_MS) return false;
  finish();
  // A prior notice may have a different size or orientation. Replace its pixels.
  renderer.clearScreen();
  GUI.drawPopup(renderer, tr(STR_LOADING));
  return true;
}

void BookLoadingFeedback::showIndexing(GfxRenderer& renderer) {
  finish();
  if (!renderer.hasFrameBuffer()) return;
  renderer.clearScreen();
  GUI.drawPopup(renderer, tr(STR_INDEXING));
}
