#include "ClipSelectionActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <MemoryBudget.h>

#include <algorithm>
#include <cstring>

#include "ClipSelectionPaging.h"
#include "MappedInputManager.h"
#include "ReaderRefreshScope.h"
#include "ReaderRuling.h"
#include "ReaderUtils.h"
#include "activities/ActivityResult.h"
#include "clippings/ClipTextBuilder.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/InputReleaseGuard.h"

namespace {

constexpr int CLIP_SELECTION_FALLBACK_FONT_ID = UI_12_FONT_ID;
constexpr unsigned long TOUCH_CLIP_HOLD_MS = 500;

bool hasEmSpace(const char* text) { return text[0] == '\xe2' && text[1] == '\x80' && text[2] == '\x83'; }

bool pageUsesButtonHintBand(GfxRenderer& renderer) {
  // Button hints occupy the physical portrait footer in every reader orientation.
  const auto originalOrientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Portrait);
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  const int hintTop = std::max(0, screenHeight - UITheme::getButtonHintsReserve(renderer));
  const bool foregroundBlack = ReaderUtils::readerForegroundBlack();
  bool hasInk = false;
  for (int y = hintTop; y < screenHeight && !hasInk; ++y) {
    for (int x = 0; x < screenWidth; ++x) {
      if (renderer.isPixelBlack(x, y) == foregroundBlack) {
        hasInk = true;
        break;
      }
    }
  }
  renderer.setOrientation(originalOrientation);
  return hasInk;
}

}  // namespace

ClipSelectionActivity::ClipSelectionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                             ClipWordStore wordStore, const int fontId, Section& section,
                                             const int startPageInSection, const int marginTop, const int marginLeft,
                                             const DictionaryClippingRequest* dictionaryRequest,
                                             const bool ignoreInitialBackRelease)
    : Activity("ClipSelection", renderer, mappedInput),
      wordStore(std::move(wordStore)),
      renderFontId(fontId),
      section(section),
      startPageInSection(startPageInSection),
      marginTop(marginTop),
      marginLeft(marginLeft),
      hasDictionaryRequest(dictionaryRequest != nullptr),
      ignoreInitialBackRelease(ignoreInitialBackRelease),
      dictionaryRequest(dictionaryRequest ? *dictionaryRequest : DictionaryClippingRequest{}) {}

void ClipSelectionActivity::onEnter() {
  Activity::onEnter();
  // Clipping needs direct word selection even when touch is disabled for the
  // reader. onExit() restores the reader's configured touch state.
  mappedInput.setReaderTouchscreenOverride(true);
  ignoreInitialConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  ignoreInitialPowerRelease = mappedInput.isPressed(MappedInputManager::Button::Power);

  if (wordStore.words.empty()) {
    LOG_ERR("CLIP", "No words available for selection");
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return;
  }
  buildReadingOrder();
  if (readingOrderSize == 0) {
    LOG_ERR("CLIP", "No readable word order available");
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return;
  }
  positionCursorAtInitialPageCenter();
  savedSectionPage = section.currentPage;

  if (hasDictionaryRequest) {
    if (!finishDictionarySelection()) {
      ActivityResult result;
      if (textBuildMemoryError) {
        ClippingResult failure;
        failure.memoryError = true;
        result = ActivityResult{std::move(failure)};
      } else {
        result.isCancelled = true;
      }
      setResult(std::move(result));
      finish();
    }
    return;
  }

  if (!switchToPage(0)) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return;
  }
  requestUpdate();
}

void ClipSelectionActivity::onExit() {
  mappedInput.setReaderTouchscreenOverride(false);
  section.currentPage = savedSectionPage;
  resetSavedBufferChunks();
  hasSavedBuffer = false;
  if (usingFallbackFont) {
    if (auto* fcm = renderer.getFontCacheManager()) {
      fcm->clearCache();
    }
  }
  Activity::onExit();
}

bool ClipSelectionActivity::handleHomeGesture() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
  return true;
}

void ClipSelectionActivity::allocateSavedBuffer() {
  savedBufferSize = renderer.getBufferSize();
  const size_t chunkCount = (savedBufferSize + BUFFER_CHUNK_SIZE - 1) / BUFFER_CHUNK_SIZE;
  savedBufferChunkCount = 0;

  if (chunkCount > savedBufferChunks.size()) {
    LOG_ERR("CLIP", "Framebuffer snapshot needs %u chunks; using rerender fallback", static_cast<unsigned>(chunkCount));
    savedBufferSize = 0;
    return;
  }

  for (size_t i = 0; i < chunkCount; i++) {
    const size_t offset = i * BUFFER_CHUNK_SIZE;
    const size_t chunkSize = std::min(BUFFER_CHUNK_SIZE, savedBufferSize - offset);
    auto chunk = makeUniqueNoThrow<uint8_t[]>(chunkSize);
    if (!chunk) {
      LOG_ERR("CLIP", "OOM: clipping page snapshot chunk %u (%u bytes); using rerender fallback",
              static_cast<unsigned>(i), static_cast<unsigned>(chunkSize));
      resetSavedBufferChunks();
      savedBufferSize = 0;
      return;
    }
    savedBufferChunks[i] = std::move(chunk);
  }
  savedBufferChunkCount = chunkCount;
}

void ClipSelectionActivity::resetSavedBufferChunks() {
  for (auto& chunk : savedBufferChunks) {
    chunk.reset();
  }
  savedBufferChunkCount = 0;
}

void ClipSelectionActivity::storeCurrentBuffer() {
  if (savedBufferChunkCount == 0) {
    hasSavedBuffer = false;
    return;
  }

  const uint8_t* frameBuffer = renderer.getFrameBuffer();
  for (size_t i = 0; i < savedBufferChunkCount; i++) {
    const size_t offset = i * BUFFER_CHUNK_SIZE;
    const size_t chunkSize = std::min(BUFFER_CHUNK_SIZE, savedBufferSize - offset);
    memcpy(savedBufferChunks[i].get(), frameBuffer + offset, chunkSize);
  }
  hasSavedBuffer = true;
}

void ClipSelectionActivity::restoreSavedBuffer() const {
  if (!hasSavedBuffer) return;

  uint8_t* frameBuffer = renderer.getFrameBuffer();
  for (size_t i = 0; i < savedBufferChunkCount; i++) {
    const size_t offset = i * BUFFER_CHUNK_SIZE;
    const size_t chunkSize = std::min(BUFFER_CHUNK_SIZE, savedBufferSize - offset);
    memcpy(frameBuffer + offset, savedBufferChunks[i].get(), chunkSize);
  }
}

void ClipSelectionActivity::buildReadingOrder() {
  readingOrderSize = 0;

  int lineStart = 0;
  const auto& words = wordStore.words;
  const int total = static_cast<int>(words.size());
  while (lineStart < total) {
    int lineEnd = lineStart + 1;
    while (lineEnd < total && words[lineEnd].pageIdx == words[lineStart].pageIdx &&
           words[lineEnd].y == words[lineStart].y) {
      lineEnd++;
    }

    if (words[lineStart].lineIsRtl) {
      for (int i = lineEnd - 1; i >= lineStart; --i) {
        if (readingOrderSize >= readingOrder.size()) {
          LOG_ERR("CLIP", "Reading order cap hit (%u words); clipping range truncated",
                  static_cast<unsigned>(readingOrder.size()));
          return;
        }
        readingOrder[readingOrderSize++] = static_cast<uint16_t>(i);
      }
    } else {
      for (int i = lineStart; i < lineEnd; ++i) {
        if (readingOrderSize >= readingOrder.size()) {
          LOG_ERR("CLIP", "Reading order cap hit (%u words); clipping range truncated",
                  static_cast<unsigned>(readingOrder.size()));
          return;
        }
        readingOrder[readingOrderSize++] = static_cast<uint16_t>(i);
      }
    }
    lineStart = lineEnd;
  }
}

void ClipSelectionActivity::positionCursorAtInitialPageCenter() {
  // Match button-driven dictionary lookup: begin on the middle text row and
  // middle word of the reader's current page, not at the opening word.
  size_t pageEnd = 0;
  while (pageEnd < readingOrderSize && wordStore.words[readingOrder[pageEnd]].pageIdx == 0) {
    ++pageEnd;
  }
  if (pageEnd == 0) return;

  size_t rowCount = 0;
  for (size_t rowStart = 0; rowStart < pageEnd;) {
    const int y = wordStore.words[readingOrder[rowStart]].y;
    size_t rowEnd = rowStart + 1;
    while (rowEnd < pageEnd && wordStore.words[readingOrder[rowEnd]].y == y) ++rowEnd;
    ++rowCount;
    rowStart = rowEnd;
  }

  const size_t targetRow = rowCount / 2;
  size_t rowIndex = 0;
  for (size_t rowStart = 0; rowStart < pageEnd;) {
    const int y = wordStore.words[readingOrder[rowStart]].y;
    size_t rowEnd = rowStart + 1;
    while (rowEnd < pageEnd && wordStore.words[readingOrder[rowEnd]].y == y) ++rowEnd;
    if (rowIndex == targetRow) {
      cursorIdx = static_cast<int>(rowStart + (rowEnd - rowStart) / 2);
      return;
    }
    ++rowIndex;
    rowStart = rowEnd;
  }
}

void ClipSelectionActivity::loop() {
  using Button = MappedInputManager::Button;

  if (InputReleaseGuard::consumeInitialRelease(mappedInput, Button::Back, ignoreInitialBackRelease) ||
      InputReleaseGuard::consumeInitialRelease(mappedInput, Button::Power, ignoreInitialPowerRelease) ||
      InputReleaseGuard::consumeInitialRelease(mappedInput, Button::Confirm, ignoreInitialConfirmRelease)) {
    return;
  }

  if (textBuildMemoryError) {
    int x = 0, y = 0;
    if (mappedInput.wasReleased(Button::Back) || mappedInput.wasReleased(Button::Confirm) ||
        mappedInput.wasScreenTapped(x, y)) {
      textBuildMemoryError = false;
      requestUpdate();
    }
    return;
  }

  const int total = static_cast<int>(readingOrderSize);

  auto moveCursor = [this](const int nextOrderIdx) {
    if (nextOrderIdx == cursorIdx || nextOrderIdx < 0 || nextOrderIdx >= static_cast<int>(readingOrderSize)) return;
    const int previousPage = wordStore.words[readingOrder[cursorIdx]].pageIdx;
    cursorIdx = nextOrderIdx;
    if (wordStore.words[readingOrder[cursorIdx]].pageIdx != previousPage) {
      needsPageSwitch = true;
    }
    requestUpdate();
  };

  int touchX = 0;
  int touchY = 0;
  if (touchDragSelecting) {
    if (mappedInput.isScreenTouchHeld(touchX, touchY)) {
      touchDragHasMoved =
          touchDragHasMoved || ClipSelectionPaging::hasDraggedFrom(touchDragStartX, touchDragStartY, touchX, touchY);
      // Keep timing through a small capacitive-touch jitter margin around the
      // selected final word, but reset when the finger genuinely drags away.
      const bool keepPageEnd = touchDragPageEndIdx == cursorIdx && isWithinCurrentPageEndDwellSlop(touchX, touchY);
      const bool touchedWord = !keepPageEnd && selectWordAtPoint(touchX, touchY);
      // Releasing on the final word finishes there. Holding it for a moment
      // is the explicit intent to continue the clipping onto the next page.
      const int nextPageStart = ClipSelectionPaging::nextPageStartIndexForTouchDrag(
          touchDragHasMoved, startMarkIdx, wordStore.words, readingOrder.data(), readingOrderSize, cursorIdx);
      if (nextPageStart >= 0 && (touchedWord || isWithinCurrentPageEndDwellSlop(touchX, touchY))) {
        const uint32_t now = static_cast<uint32_t>(millis());
        if (touchDragPageEndIdx != cursorIdx) {
          touchDragPageEndIdx = cursorIdx;
          touchDragPageEndHeldSince = now;
        } else if (ClipSelectionPaging::hasHeldPageEndLongEnough(now, touchDragPageEndHeldSince)) {
          touchDragPageEndIdx = -1;
          moveCursor(nextPageStart);
        }
      } else {
        touchDragPageEndIdx = -1;
      }
      return;
    }
    if (mappedInput.wasScreenTouchReleased()) {
      touchDragSelecting = false;
      touchDragHasMoved = false;
      touchDragPageEndIdx = -1;
      confirmSelection();
      return;
    }
  } else if (mappedInput.isScreenTouchLongPress(touchX, touchY, TOUCH_CLIP_HOLD_MS) &&
             selectWordAtPoint(touchX, touchY)) {
    if (startMarkIdx == -1) startMarkIdx = cursorIdx;
    touchDragSelecting = true;
    touchDragHasMoved = false;
    touchDragStartX = touchX;
    touchDragStartY = touchY;
    touchDragPageEndIdx = -1;
    requestUpdate();
    return;
  }

  if (mappedInput.wasScreenTapped(touchX, touchY) && selectWordAtPoint(touchX, touchY)) {
    confirmSelection();
    return;
  }

  // Both slots must be explicit: a missing second slot would bind Back.
  buttonNavigator.onRelease({Button::Left, Button::Left}, [this, &moveCursor] {
    if (cursorIdx > 0) moveCursor(cursorIdx - 1);
  });
  buttonNavigator.onContinuous({Button::Left, Button::Left}, [this, &moveCursor] {
    if (cursorIdx > 0) moveCursor(cursorIdx - 1);
  });
  buttonNavigator.onRelease({Button::Right, Button::Right}, [this, total, &moveCursor] {
    if (cursorIdx + 1 < total) moveCursor(cursorIdx + 1);
  });
  buttonNavigator.onContinuous({Button::Right, Button::Right}, [this, total, &moveCursor] {
    if (cursorIdx + 1 < total) moveCursor(cursorIdx + 1);
  });
  buttonNavigator.onRelease({Button::Down, Button::Down},
                            [this, &moveCursor] { moveCursor(lineEndForward(cursorIdx)); });
  buttonNavigator.onContinuous({Button::Down, Button::Down},
                               [this, &moveCursor] { moveCursor(lineEndForward(cursorIdx)); });
  buttonNavigator.onRelease({Button::Up, Button::Up}, [this, &moveCursor] { moveCursor(lineEndBackward(cursorIdx)); });
  buttonNavigator.onContinuous({Button::Up, Button::Up},
                               [this, &moveCursor] { moveCursor(lineEndBackward(cursorIdx)); });

  if (mappedInput.wasReleased(Button::Confirm)) {
    confirmSelection();
    return;
  }

  if (mappedInput.wasReleased(Button::Back)) {
    if (ignoreInitialBackRelease) {
      // A long Back press can launch this activity. Its release belongs to the
      // shortcut, not to the selection screen that has just opened.
      ignoreInitialBackRelease = false;
      return;
    }
    if (startMarkIdx != -1) {
      startMarkIdx = -1;
      requestUpdate();
      return;
    }

    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
  }
}

bool ClipSelectionActivity::selectWordAtPoint(const int x, const int y) {
  for (size_t orderIdx = 0; orderIdx < readingOrderSize; orderIdx++) {
    const WordRef& word = wordStore.words[readingOrder[orderIdx]];
    if (word.pageIdx != currentDisplayPage || x < word.x || x >= word.x + word.w || y < word.y ||
        y >= word.y + word.h) {
      continue;
    }
    if (cursorIdx != static_cast<int>(orderIdx)) {
      cursorIdx = static_cast<int>(orderIdx);
      requestUpdate();
    }
    return true;
  }
  return false;
}

bool ClipSelectionActivity::isWithinCurrentPageEndDwellSlop(const int x, const int y) const {
  if (cursorIdx < 0 || cursorIdx >= static_cast<int>(readingOrderSize)) return false;
  const uint16_t wordIdx = readingOrder[cursorIdx];
  if (wordIdx >= wordStore.words.size()) return false;
  const WordRef& word = wordStore.words[wordIdx];
  return word.pageIdx == currentDisplayPage && ClipSelectionPaging::isWithinPageEndDwellSlop(word, x, y);
}

uint16_t ClipSelectionActivity::tableSelectionForRange(const int from, const int to) const {
  const WordRef& first = wordStore.words[readingOrder[from]];
  const WordRef& last = wordStore.words[readingOrder[to]];
  if (first.pageIdx != last.pageIdx || first.tableSelection == UINT16_MAX ||
      first.tableSelection != last.tableSelection) {
    return UINT16_MAX;
  }
  return first.tableSelection;
}

bool ClipSelectionActivity::hasTextBuildMemory(const int from, const int to, const uint16_t tableSelection) const {
  const auto budget = ClipTextBuilder::allocationBudget(wordStore, readingOrder.data(), from, to, tableSelection);
  const auto heap = MemoryBudget::snapshot();
  if (budget.fits(heap.freeHeap, heap.maxAllocHeap)) return true;
  LOG_ERR("CLIP", "Low heap assembling selection (%u free, %u largest; %u text)", heap.freeHeap, heap.maxAllocHeap,
          static_cast<unsigned>(budget.textCapacity));
  return false;
}

void ClipSelectionActivity::confirmSelection() {
  if (startMarkIdx == -1) {
    startMarkIdx = cursorIdx;
    requestUpdate();
    return;
  }

  const int from = std::min(startMarkIdx, cursorIdx);
  const int to = std::max(startMarkIdx, cursorIdx);
  const uint16_t tableSelection = tableSelectionForRange(from, to);
  if (!hasTextBuildMemory(from, to, tableSelection)) {
    textBuildMemoryError = true;
    requestUpdate();
    return;
  }
  auto result = ClipTextBuilder::build(wordStore, readingOrder.data(), from, to, startPageInSection, section.pageCount,
                                       nullptr, tableSelection);
  if (const auto paragraphIndex = section.getParagraphIndexForPage(result.sectionPage)) {
    result.paragraphIndex = *paragraphIndex;
  }
  // onExit() restores savedSectionPage so cancelling a clipping does not move
  // the reader. A confirmed selection instead resumes at the final cursor,
  // including when that cursor advanced onto the next page.
  savedSectionPage = startPageInSection + wordStore.words[readingOrder[cursorIdx]].pageIdx;
  setResult(std::move(result));
  finish();
}

bool ClipSelectionActivity::finishDictionarySelection() {
  const bool rangeIsReversed = dictionaryRequest.firstPageOffset > dictionaryRequest.lastPageOffset ||
                               (dictionaryRequest.firstPageOffset == dictionaryRequest.lastPageOffset &&
                                dictionaryRequest.firstPageWordOrdinal > dictionaryRequest.lastPageWordOrdinal);
  if (rangeIsReversed) {
    LOG_ERR("CLIP", "Dictionary clipping range is reversed (%u:%u > %u:%u)",
            static_cast<unsigned>(dictionaryRequest.firstPageOffset),
            static_cast<unsigned>(dictionaryRequest.firstPageWordOrdinal),
            static_cast<unsigned>(dictionaryRequest.lastPageOffset),
            static_cast<unsigned>(dictionaryRequest.lastPageWordOrdinal));
    return false;
  }

  int firstOrder = -1;
  int lastOrder = -1;
  const WordRef* firstRequestedWord = nullptr;
  const WordRef* lastRequestedWord = nullptr;
  for (size_t orderIdx = 0; orderIdx < readingOrderSize; ++orderIdx) {
    const WordRef& word = wordStore.words[readingOrder[orderIdx]];
    if (word.pageIdx == dictionaryRequest.firstPageOffset &&
        word.pageWordIndex == dictionaryRequest.firstPageWordOrdinal) {
      firstOrder = static_cast<int>(orderIdx);
      firstRequestedWord = &word;
    }
    if (word.pageIdx == dictionaryRequest.lastPageOffset &&
        word.pageWordIndex == dictionaryRequest.lastPageWordOrdinal) {
      lastOrder = static_cast<int>(orderIdx);
      lastRequestedWord = &word;
    }
  }
  if (firstOrder < 0 || lastOrder < 0) {
    LOG_ERR("CLIP", "Dictionary clipping range is missing (%u:%u..%u:%u)",
            static_cast<unsigned>(dictionaryRequest.firstPageOffset),
            static_cast<unsigned>(dictionaryRequest.firstPageWordOrdinal),
            static_cast<unsigned>(dictionaryRequest.lastPageOffset),
            static_cast<unsigned>(dictionaryRequest.lastPageWordOrdinal));
    return false;
  }

  const int from = std::min(firstOrder, lastOrder);
  const int to = std::max(firstOrder, lastOrder);
  if (!firstRequestedWord || !lastRequestedWord ||
      dictionaryRequest.firstWordByteOffset > firstRequestedWord->textLength ||
      dictionaryRequest.lastWordByteEndOffset > lastRequestedWord->textLength ||
      (dictionaryRequest.firstPageOffset == dictionaryRequest.lastPageOffset &&
       dictionaryRequest.firstPageWordOrdinal == dictionaryRequest.lastPageWordOrdinal &&
       dictionaryRequest.firstWordByteOffset > dictionaryRequest.lastWordByteEndOffset)) {
    LOG_ERR("CLIP", "Dictionary clipping fragment range is invalid");
    return false;
  }
  const ClipTextBuilder::SelectionBounds selectionBounds{
      dictionaryRequest.firstPageOffset,     dictionaryRequest.firstPageWordOrdinal,
      dictionaryRequest.firstWordByteOffset, dictionaryRequest.lastPageOffset,
      dictionaryRequest.lastPageWordOrdinal, dictionaryRequest.lastWordByteEndOffset};
  if (!hasTextBuildMemory(from, to)) {
    textBuildMemoryError = true;
    return false;
  }
  auto result = ClipTextBuilder::build(wordStore, readingOrder.data(), from, to, startPageInSection, section.pageCount,
                                       &selectionBounds);
  if (const auto paragraphIndex = section.getParagraphIndexForPage(result.sectionPage)) {
    result.paragraphIndex = *paragraphIndex;
  }
  if (result.text.empty()) {
    LOG_ERR("CLIP", "Dictionary clipping text is empty");
    return false;
  }
  // Dictionary touch-drag selection skips confirmSelection(), so retain its
  // final page here before onExit() restores the reader position. The request
  // records the actual drag endpoint, rather than the first clipping page.
  savedSectionPage = startPageInSection + lastRequestedWord->pageIdx;
  setResult(std::move(result));
  finish();
  return true;
}

void ClipSelectionActivity::render(RenderLock&&) {
  if (needsPageSwitch) {
    switchToPage(wordStore.words[readingOrder[cursorIdx]].pageIdx);
    needsPageSwitch = false;
  } else if (hasSavedBuffer) {
    restoreSavedBuffer();
  } else if (!switchToPage(currentDisplayPage)) {
    return;
  }

  drawHighlights();
  if (textBuildMemoryError) {
    GUI.drawPopup(renderer, tr(STR_MEMORY_ERROR));
    renderer.displayBuffer();
    return;
  }

  const auto confirmLabel = startMarkIdx == -1 ? tr(STR_SELECT) : tr(STR_DONE);
  const auto labels =
      mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), confirmLabel, tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
  if (!mappedInput.hasTouchHardware() && !pageUsesButtonHintBand(renderer)) {
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }

  ReaderUtils::displayTextSelection(renderer);
}

bool ClipSelectionActivity::switchToPage(const int pageIdx) {
  const int oldPage = section.currentPage;
  section.currentPage = startPageInSection + pageIdx;
  auto page = section.loadPageFromSectionFile();
  if (!page) {
    section.currentPage = oldPage;
    LOG_ERR("CLIP", "Failed to load selection page %d", pageIdx);
    return false;
  }

  // The snapshot is almost a full framebuffer. Release it before SD-font
  // prewarming so its chunks do not crowd out the contiguous glyph bitmap.
  resetSavedBufferChunks();
  hasSavedBuffer = false;

  if (page->hasImages()) {
    GfxRenderer::FrameBufferLoan loan(renderer);
    page->prepareImageCaches(/*grayscale=*/false);
  }

  const auto drawPage = [&]() {
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    page->renderText(renderer, renderFontId, marginLeft, marginTop, ReaderUtils::readerForegroundBlack());
    ReaderRuling::drawSelectionPage(renderer, *page, renderFontId, marginLeft, marginTop);
    page->renderImages(renderer, renderFontId, marginLeft, marginTop, ReaderUtils::readerForegroundBlack(), false);
  };
  if (auto* fcm = renderer.getFontCacheManager()) {
    bool renderWithFallback = false;
    {
      auto scope = fcm->createPrewarmScope();
      page->renderText(renderer, renderFontId, marginLeft, marginTop, ReaderUtils::readerForegroundBlack());
      if (!scope.endScanAndPrewarm() && renderer.isSdCardFont(renderFontId)) {
        useFallbackFont("page prewarm");
        renderWithFallback = true;
      } else {
        drawPage();
      }
    }
    if (renderWithFallback) {
      auto fallbackScope = fcm->createPrewarmScope();
      page->renderText(renderer, renderFontId, marginLeft, marginTop, ReaderUtils::readerForegroundBlack());
      fallbackScope.endScanAndPrewarm();
      drawPage();
    }
  } else {
    drawPage();
  }

  // The rendered page is now in the framebuffer, so its deserialized objects
  // no longer need to overlap with the snapshot allocation.
  page.reset();
  allocateSavedBuffer();
  storeCurrentBuffer();
  currentDisplayPage = pageIdx;
  return true;
}

ClippingHighlightGeometry::WordRect ClipSelectionActivity::wordHighlightRect(const WordRef& word) const {
  const auto textStyle = static_cast<EpdFontFamily::Style>(word.style & ~EpdFontFamily::UNDERLINE);
  const int skipX =
      hasEmSpace(wordStore.text(word)) ? renderer.getTextAdvanceX(renderFontId, "\xe2\x80\x83", textStyle) : 0;
  return {word.pageWordIndex, word.x + skipX, word.y, word.w - skipX, word.h};
}

void ClipSelectionActivity::applyHighlightStyle(const ClippingHighlightGeometry::WordRect& rect,
                                                const ClipWordStyle& style) const {
  if (rect.width <= 0) return;
  const bool fill = (style.flags & ClipWordStyle::FILL) != 0;
  if (fill) {
    // Build the highlight from the existing framebuffer instead of redrawing
    // the word, which avoids font-cache work on every selection step.
    for (int y = rect.y; y < rect.y + rect.height; y += 2) {
      for (int x = rect.x; x < rect.x + rect.width; x += 2) {
        renderer.drawPixel(x, y, true);
      }
    }
  }

  if ((style.flags & ClipWordStyle::BORDER) != 0) {
    renderer.drawRect(rect.x, rect.y, rect.width, rect.height, true);
  }
}

void ClipSelectionActivity::useFallbackFont(const char* reason) {
  if (usingFallbackFont) return;
  LOG_ERR("CLIP", "SD font %d failed during %s; using fallback font %d for clipping selection", renderFontId, reason,
          CLIP_SELECTION_FALLBACK_FONT_ID);
  renderFontId = CLIP_SELECTION_FALLBACK_FONT_ID;
  usingFallbackFont = true;
}

void ClipSelectionActivity::drawHighlights() {
  // An underline sits below the ascender and collides with descenders when
  // the reader's line height has no spare leading. The fill and cursor border
  // already distinguish the selected range and its active endpoint.
  static constexpr ClipWordStyle selectionStyle{ClipWordStyle::FILL};
  static constexpr ClipWordStyle initialCursorStyle{ClipWordStyle::FILL | ClipWordStyle::BORDER};
  static constexpr ClipWordStyle selectedCursorStyle{ClipWordStyle::BORDER};

  if (startMarkIdx != -1) {
    const int from = std::min(startMarkIdx, cursorIdx);
    const int to = std::max(startMarkIdx, cursorIdx);
    const uint16_t tableSelection = tableSelectionForRange(from, to);
    ClippingHighlightGeometry::WordRect previousRect;
    uint16_t previousTableSelection = UINT16_MAX;
    bool hasPreviousRect = false;
    for (int i = from; i <= to; i++) {
      const WordRef& word = wordStore.words[readingOrder[i]];
      if (word.pageIdx == currentDisplayPage &&
          (tableSelection == UINT16_MAX || word.tableSelection == tableSelection)) {
        const auto rect = wordHighlightRect(word);
        ClippingHighlightGeometry::GapRect gap;
        // Reading order can run backwards for RTL lines. Geometry expects
        // ascending page-word indexes, and table cells must stay separate.
        const auto& first = previousRect.pageWordIndex < rect.pageWordIndex ? previousRect : rect;
        const auto& second = previousRect.pageWordIndex < rect.pageWordIndex ? rect : previousRect;
        if (hasPreviousRect && previousTableSelection == word.tableSelection &&
            ClippingHighlightGeometry::gapBetweenAdjacentWords(first, second, gap)) {
          applyHighlightStyle({0, gap.x, gap.y, gap.width, gap.height}, selectionStyle);
        }
        applyHighlightStyle(rect, selectionStyle);
        previousRect = rect;
        previousTableSelection = word.tableSelection;
        hasPreviousRect = rect.width > 0;
      } else {
        hasPreviousRect = false;
      }
    }
  }

  const WordRef& cursorWord = wordStore.words[readingOrder[cursorIdx]];
  if (cursorWord.pageIdx == currentDisplayPage) {
    // Before the first endpoint, the cursor supplies its own fill. Afterwards
    // selectionStyle has already filled it, so only add the active border.
    applyHighlightStyle(wordHighlightRect(cursorWord), startMarkIdx == -1 ? initialCursorStyle : selectedCursorStyle);
  }
}

int ClipSelectionActivity::lineEndForward(const int orderIdx) const {
  const int total = static_cast<int>(readingOrder.size());
  const auto& words = wordStore.words;
  const WordRef& current = words[readingOrder[orderIdx]];
  for (int i = orderIdx + 1; i < total; ++i) {
    const WordRef& word = words[readingOrder[i]];
    if (word.pageIdx != current.pageIdx || word.y != current.y) return i;
  }
  return orderIdx;
}

int ClipSelectionActivity::lineEndBackward(const int orderIdx) const {
  const auto& words = wordStore.words;
  const WordRef& current = words[readingOrder[orderIdx]];
  int i = orderIdx - 1;
  for (; i >= 0; --i) {
    const WordRef& word = words[readingOrder[i]];
    if (word.pageIdx != current.pageIdx || word.y != current.y) break;
  }
  if (i < 0) return orderIdx;

  const WordRef& previous = words[readingOrder[i]];
  int first = i;
  for (; i >= 0; --i) {
    const WordRef& word = words[readingOrder[i]];
    if (word.pageIdx != previous.pageIdx || word.y != previous.y) break;
    first = i;
  }
  return first;
}
