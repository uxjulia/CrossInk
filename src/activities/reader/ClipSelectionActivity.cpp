#include "ClipSelectionActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <MemoryBudget.h>

#include <algorithm>
#include <cstring>

#include "ClipPageWords.h"
#include "ClipSelectionPaging.h"
#include "ClippingStore.h"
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
      layoutFontId(fontId),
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

  savedSectionPage = section.currentPage;
  if (hasDictionaryRequest) {
    buildReadingOrder();
    if (!readingOrderSize || !finishDictionarySelection()) {
      if (textBuildMemoryError) {
        ClippingResult failure;
        failure.memoryError = true;
        setResult(ActivityResult{std::move(failure)});
        finish();
      } else {
        cancelSelection();
      }
    }
    return;
  }

  if (!initializeWindow() || !switchToPage(windowPage)) {
    LOG_ERR("CLIP", "Cannot open selection at page %d", startPageInSection);
    cancelSelection();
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

namespace {
constexpr size_t INTERNAL_WINDOW_WORDS = 240;
constexpr size_t PSRAM_WINDOW_WORDS = 1024;
}  // namespace

bool ClipSelectionActivity::initializeWindow() {
  if (psramHeapAvailable()) {
    windowStorage = makeAlignedByteBufferNoThrow(PSRAM_WINDOW_WORDS * sizeof(WordRef), MemoryPool::Psram);
    if (windowStorage) windowCapacity = PSRAM_WINDOW_WORDS;
  }
  if (!windowStorage) {
    windowStorage = makeAlignedByteBufferNoThrow(INTERNAL_WINDOW_WORDS * sizeof(WordRef), MemoryPool::Internal);
    if (!windowStorage) return false;
    windowCapacity = INTERNAL_WINDOW_WORDS;
  }
  LOG_DBG("CLIP", "Selection window: %u words, %s", static_cast<unsigned>(windowCapacity),
          memoryPoolName(byteBufferPool(windowStorage.get())));
  if (!loadWindow(0, 0) || !pageWords) return false;

  // Start at the center of the middle row, as the button picker did before.
  if (pageWords > windowSize) return loadWindow(0, pageWords / 2);
  size_t rows = 1;
  for (size_t i = 1; i < windowSize; ++i)
    if (windowWords()[i].y != windowWords()[i - 1].y) ++rows;
  size_t middle = rows / 2, begin = 0;
  for (size_t end = 1; end <= windowSize; ++end) {
    if (end < windowSize && windowWords()[end].y == windowWords()[end - 1].y) continue;
    if (!middle) {
      cursorIdx = static_cast<int>(begin + (end - begin) / 2);
      break;
    }
    --middle;
    begin = end;
  }
  return true;
}

std::unique_ptr<Page> ClipSelectionActivity::loadWordPage(const int pageIdx) {
  auto page = section.loadPage(startPageInSection + pageIdx);
  if (page && renderer.isSdCardFont(layoutFontId)) {
    // Only while measuring words; don't retain the scratch alongside the
    // framebuffer snapshot or across idle time.
    if (auto advances = makeUniqueNoThrow<ClipAdvanceCollector>()) {
      advances->prepare(*page, renderer, layoutFontId);
    } else {
      LOG_ERR("CLIP", "Cannot allocate SD-font advance scratch");
      return nullptr;
    }
  }
  return page;
}

bool ClipSelectionActivity::loadWindow(const int pageIdx, const size_t ordinal, const bool fromEnd) {
  if (pageIdx < 0 || startPageInSection + pageIdx >= section.pageCount) return false;
  // Do not overlap the almost full-frame snapshot with page deserialization.
  resetSavedBufferChunks();
  hasSavedBuffer = false;
  auto page = loadWordPage(pageIdx);
  if (!page) return false;

  const size_t oldPageWords = pageWords;
  size_t count = 0;
  size_t begin = ordinal / windowCapacity * windowCapacity;
  size_t stored = 0;
  // One pass for ordinary windows. For backwards page transitions, first find
  // the final selectable ordinal, then load only the window containing it.
  if (fromEnd) {
    if (!ClipPageWords::visit(*page, renderer, layoutFontId, pageIdx, marginLeft, marginTop,
                              [&](size_t, const WordRef&, std::string_view) {
                                ++count;
                                return true;
                              }))
      return false;
    begin = count ? (count - 1) / windowCapacity * windowCapacity : 0;
  }
  const bool complete = ClipPageWords::visit(*page, renderer, layoutFontId, pageIdx, marginLeft, marginTop,
                                             [&](const size_t order, const WordRef& word, std::string_view) {
                                               count = order + 1;
                                               if (order >= begin && stored < windowCapacity) {
                                                 ::new (static_cast<void*>(windowWords() + stored++)) WordRef(word);
                                               }
                                               return true;
                                             });
  if (!complete || (count && (!stored || (!fromEnd && ordinal >= count)))) {
    // A cached page changed underneath selection. Do not use partially
    // replaced coordinates; the caller cancels if the old window can't reload.
    pageWords = oldPageWords;
    windowSize = 0;
    return false;
  }
  windowBegin = begin;
  windowSize = stored;
  windowPage = pageIdx;
  pageWords = count;
  cursorIdx = count ? static_cast<int>(fromEnd ? count - 1 : ordinal) : 0;
  return true;
}

void ClipSelectionActivity::cancelSelection() {
  windowSize = 0;
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

bool ClipSelectionActivity::moveToAdjacentPage(const int direction) {
  const auto old = cursorPosition();
  for (int next = old.first + direction; next >= 0 && startPageInSection + next < section.pageCount;
       next += direction) {
    if (!loadWindow(next, 0, direction < 0)) break;
    if (pageWords) {
      needsPageSwitch = true;
      requestUpdate();
      return true;
    }
  }
  if (windowPage != old.first || !windowSize) {
    if (!loadWindow(old.first, old.second) || !windowSize) cancelSelection();
  }
  return false;
}

void ClipSelectionActivity::moveCursor(const int direction, const bool byLine) {
  const int y = cursorWord().y;
  const auto old = cursorPosition();
  int target = cursorIdx + direction;
  while (target >= 0 && static_cast<size_t>(target) < pageWords) {
    if (!isInWindow(target) && !loadWindow(windowPage, target)) {
      if (!loadWindow(old.first, old.second) || !windowSize) cancelSelection();
      return;
    }
    if (!byLine || windowWords()[target - windowBegin].y != y) {
      if (byLine && direction < 0) {
        const int rowY = windowWords()[target - windowBegin].y;
        while (target > 0) {
          const size_t prior = target - 1;
          if (!isInWindow(prior) && !loadWindow(windowPage, prior)) break;
          if (windowWords()[prior - windowBegin].y != rowY) break;
          --target;
        }
        if (!isInWindow(target) && !loadWindow(old.first, target)) {
          if (!loadWindow(old.first, old.second) || !windowSize) cancelSelection();
          return;
        }
      }
      cursorIdx = target;
      requestUpdate();
      return;
    }
    target += direction;
  }
  if (isInWindow(old.second) || loadWindow(old.first, old.second)) {
    cursorIdx = static_cast<int>(old.second);
    moveToAdjacentPage(direction);
  } else {
    cancelSelection();
  }
}

bool ClipSelectionActivity::canAdvanceTouch() const {
  return windowSize && anchor && cursorPosition() >= *anchor && static_cast<size_t>(cursorIdx) + 1 == pageWords &&
         startPageInSection + windowPage + 1 < section.pageCount;
}

void ClipSelectionActivity::loop() {
  using Button = MappedInputManager::Button;
  int x = 0, y = 0;
  const bool contactEnded = touchDragSelecting && !mappedInput.isScreenTouchHeld(x, y);
  const bool release = contactEnded || mappedInput.wasScreenTouchReleased() || mappedInput.wasAnyReleased();
  // A release lasts one input update. Wait for that event rather than losing
  // it to an in-flight panel refresh; idle and held samples can afford to retry.
  RenderLock lock(*this, release ? RenderLock::Mode::Blocking : RenderLock::Mode::Try);
  if (!lock.ownsLock() || !windowSize) return;
  if (InputReleaseGuard::consumeInitialRelease(mappedInput, Button::Back, ignoreInitialBackRelease) ||
      InputReleaseGuard::consumeInitialRelease(mappedInput, Button::Power, ignoreInitialPowerRelease) ||
      InputReleaseGuard::consumeInitialRelease(mappedInput, Button::Confirm, ignoreInitialConfirmRelease))
    return;

  if (selectionError) {
    if (mappedInput.wasReleased(Button::Back) || mappedInput.wasReleased(Button::Confirm) ||
        mappedInput.wasScreenTapped(x, y)) {
      if (pageRenderFailed) {
        cancelSelection();
        return;
      }
      selectionError = nullptr;
      requestUpdate();
    }
    return;
  }

  if (touchDragSelecting) {
    if (mappedInput.isScreenTouchHeld(x, y)) {
      touchDragHasMoved =
          touchDragHasMoved || ClipSelectionPaging::hasDraggedFrom(touchDragStartX, touchDragStartY, x, y);
      const bool keepPageEnd = touchDragPageEndIdx == cursorIdx && isWithinCurrentPageEndDwellSlop(x, y);
      const bool touched = !keepPageEnd && selectWordAtPoint(x, y);
      if (touchDragHasMoved && canAdvanceTouch() && (touched || isWithinCurrentPageEndDwellSlop(x, y))) {
        const uint32_t now = millis();
        if (touchDragPageEndIdx != cursorIdx) {
          touchDragPageEndIdx = cursorIdx;
          touchDragPageEndHeldSince = now;
        } else if (ClipSelectionPaging::hasHeldPageEndLongEnough(now, touchDragPageEndHeldSince)) {
          touchDragPageEndIdx = -1;
          moveToAdjacentPage(1);
        }
      } else {
        touchDragPageEndIdx = -1;
      }
      return;
    }
    if (contactEnded || mappedInput.wasScreenTouchReleased()) {
      touchDragSelecting = false;
      touchDragHasMoved = false;
      touchDragPageEndIdx = -1;
      confirmSelection();
      return;
    }
  } else if (mappedInput.isScreenTouchLongPress(x, y, TOUCH_CLIP_HOLD_MS) && selectWordAtPoint(x, y)) {
    if (!anchor) anchor = cursorPosition();
    touchDragSelecting = true;
    touchDragHasMoved = false;
    touchDragStartX = x;
    touchDragStartY = y;
    touchDragPageEndIdx = -1;
    requestUpdate();
    return;
  }

  if (mappedInput.wasScreenTapped(x, y) && selectWordAtPoint(x, y)) {
    confirmSelection();
    return;
  }

  const auto navigate = [&](const Button button, const int direction, const bool byLine) {
    if (!windowSize || needsPageSwitch) return;
    const auto move = [this, direction, byLine] { moveCursor(direction, byLine); };
    buttonNavigator.onRelease({button, button}, move);
    buttonNavigator.onContinuous({button, button}, move);
  };
  navigate(Button::Left, -1, false);
  navigate(Button::Right, 1, false);
  navigate(Button::Up, -1, true);
  navigate(Button::Down, 1, true);
  if (!windowSize) return;

  if (mappedInput.wasReleased(Button::Confirm) && !needsPageSwitch) {
    confirmSelection();
    return;
  }
  if (mappedInput.wasReleased(Button::Back)) {
    if (anchor) {
      anchor.reset();
      requestUpdate();
    } else {
      cancelSelection();
    }
  }
}

bool ClipSelectionActivity::selectWordAtPoint(const int x, const int y) {
  const auto contains = [&](const WordRef& word) {
    return x >= word.x && x < word.x + word.w && y >= word.y && y < word.y + word.h;
  };
  for (size_t i = 0; i < windowSize; ++i) {
    if (!contains(windowWords()[i])) continue;
    const int next = static_cast<int>(windowBegin + i);
    if (cursorIdx != next) {
      cursorIdx = next;
      requestUpdate();
    }
    return true;
  }
  if (pageWords <= windowCapacity) return false;
  // Dense page: allow a tap anywhere, not just on the current word window.
  auto page = loadWordPage(windowPage);
  if (!page) return false;
  std::optional<size_t> selected;
  ClipPageWords::visit(*page, renderer, layoutFontId, windowPage, marginLeft, marginTop,
                       [&](size_t order, const WordRef& word, std::string_view) {
                         if (!contains(word)) return true;
                         selected = order;
                         return false;
                       });
  page.reset();
  if (!selected) return false;
  const auto old = cursorPosition();
  if (!loadWindow(windowPage, *selected)) {
    if (!loadWindow(old.first, old.second) || !windowSize) cancelSelection();
    return false;
  }
  requestUpdate();
  return true;
}

bool ClipSelectionActivity::isWithinCurrentPageEndDwellSlop(const int x, const int y) const {
  return ClipSelectionPaging::isWithinPageEndDwellSlop(cursorWord(), x, y);
}

bool ClipSelectionActivity::hasTextBuildMemory(const int from, const int to, const uint16_t tableSelection) const {
  const auto budget = ClipTextBuilder::allocationBudget(wordStore, readingOrder.data(), from, to, tableSelection);
  const auto heap = MemoryBudget::snapshot();
  if (budget.fits(heap.freeHeap, heap.maxAllocHeap)) return true;
  LOG_ERR("CLIP", "Low heap assembling selection (%u free, %u largest; %u text)", heap.freeHeap, heap.maxAllocHeap,
          static_cast<unsigned>(budget.textCapacity));
  return false;
}

bool ClipSelectionActivity::visitSelection(const Position& first, const Position& last, const uint16_t table,
                                           ClippingResult& result) {
  const auto heap = MemoryBudget::snapshot();
  if (!ClipTextBuilder::AllocationBudget{CLIPPING_TEXT_MAX}.fits(heap.freeHeap, heap.maxAllocHeap)) {
    selectionError = tr(STR_MEMORY_ERROR);
    return false;
  }
  ClipTextBuilder::Stream text(CLIPPING_TEXT_MAX);
  bool foundFirst = false, foundLast = false, tooLong = false;
  for (int pageIdx = first.first; pageIdx <= last.first; ++pageIdx) {
    auto page = loadWordPage(pageIdx);
    if (!page) break;
    const bool complete = ClipPageWords::visit(
        *page, renderer, layoutFontId, pageIdx, marginLeft, marginTop,
        [&](const size_t order, const WordRef& word, const std::string_view raw) {
          const Position position{pageIdx, order};
          foundFirst |= position == first;
          foundLast |= position == last;
          if (position < first || position > last || (table != UINT16_MAX && word.tableSelection != table)) return true;
          tooLong = !text.append(word, raw);
          return !tooLong;
        });
    if (!complete) break;
  }
  if (tooLong || !foundFirst || !foundLast) {
    selectionError = tooLong ? tr(STR_CLIPPING_LIMIT_REACHED) : tr(STR_CLIPPING_FAILED);
    return false;
  }
  result = text.finish(startPageInSection, section.pageCount, table);
  return true;
}

void ClipSelectionActivity::confirmSelection() {
  const Position end = cursorPosition();
  if (!anchor) {
    anchor = end;
    requestUpdate();
    return;
  }
  const auto [first, last] = std::minmax(*anchor, end);
  const uint16_t endTable = cursorWord().tableSelection;
  resetSavedBufferChunks();
  hasSavedBuffer = false;
  uint16_t table = UINT16_MAX;
  if (first.first == last.first && endTable != UINT16_MAX) {
    const size_t anchorIndex = anchor->second;
    if (isInWindow(anchorIndex)) {
      if (windowWords()[anchorIndex - windowBegin].tableSelection == endTable) table = endTable;
    } else {
      auto page = loadWordPage(windowPage);
      if (!page) {
        selectionError = tr(STR_CLIPPING_FAILED);
        requestUpdate();
        return;
      }
      ClipPageWords::visit(*page, renderer, layoutFontId, windowPage, marginLeft, marginTop,
                           [&](size_t order, const WordRef& word, std::string_view) {
                             if (order != anchorIndex) return true;
                             if (word.tableSelection == endTable) table = endTable;
                             return false;
                           });
    }
  }
  ClippingResult result;
  if (!visitSelection(first, last, table, result)) {
    requestUpdate();
    return;
  }
  if (const auto paragraphIndex = section.getParagraphIndexForPage(result.sectionPage)) {
    result.paragraphIndex = *paragraphIndex;
  }
  savedSectionPage = startPageInSection + end.first;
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
  if (!windowSize) return;
  if (needsPageSwitch || !hasSavedBuffer) {
    needsPageSwitch = false;
    if (!switchToPage(windowPage)) {
      pageRenderFailed = true;
      selectionError = tr(STR_CLIPPING_FAILED);
      GUI.drawPopup(renderer, selectionError);
      ReaderUtils::displayTextSelection(renderer);
      return;
    }
  } else {
    restoreSavedBuffer();
  }

  drawHighlights();
  if (selectionError) {
    GUI.drawPopup(renderer, selectionError);
    ReaderUtils::displayTextSelection(renderer);
    return;
  }

  const auto confirmLabel = anchor ? tr(STR_DONE) : tr(STR_SELECT);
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
  // A dense page may need to be read again to draw outside its current
  // word window; don't keep another framebuffer alive across that read.
  if (pageWords <= windowCapacity) {
    allocateSavedBuffer();
    storeCurrentBuffer();
  }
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
  static constexpr ClipWordStyle selectionStyle{ClipWordStyle::FILL};
  static constexpr ClipWordStyle initialCursorStyle{ClipWordStyle::FILL | ClipWordStyle::BORDER};
  static constexpr ClipWordStyle selectedCursorStyle{ClipWordStyle::BORDER};

  if (anchor) {
    const Position end = cursorPosition();
    const auto [first, last] = std::minmax(*anchor, end);
    const uint16_t endTable = cursorWord().tableSelection;
    uint16_t table = UINT16_MAX;
    ClippingHighlightGeometry::WordRect previousRect;
    uint16_t previousTable = UINT16_MAX;
    bool hasPrevious = false;
    const auto paint = [&](const size_t order, const WordRef& word, std::string_view) {
      const Position position{windowPage, order};
      if (position < first || position > last || (table != UINT16_MAX && word.tableSelection != table)) {
        hasPrevious = false;
        return true;
      }
      const auto rect = wordHighlightRect(word);
      ClippingHighlightGeometry::GapRect gap;
      const auto& earlier = previousRect.pageWordIndex < rect.pageWordIndex ? previousRect : rect;
      const auto& later = previousRect.pageWordIndex < rect.pageWordIndex ? rect : previousRect;
      if (hasPrevious && previousTable == word.tableSelection &&
          ClippingHighlightGeometry::gapBetweenAdjacentWords(earlier, later, gap)) {
        applyHighlightStyle({0, gap.x, gap.y, gap.width, gap.height}, selectionStyle);
      }
      applyHighlightStyle(rect, selectionStyle);
      previousRect = rect;
      previousTable = word.tableSelection;
      hasPrevious = rect.width > 0;
      return true;
    };
    if (pageWords <= windowCapacity) {
      if (first.first == last.first && windowWords()[anchor->second].tableSelection == endTable) table = endTable;
      for (size_t i = 0; i < windowSize; ++i) paint(i, windowWords()[i], {});
    } else if (auto page = loadWordPage(windowPage)) {
      if (first.first == last.first && endTable != UINT16_MAX) {
        ClipPageWords::visit(*page, renderer, layoutFontId, windowPage, marginLeft, marginTop,
                             [&](size_t order, const WordRef& word, std::string_view) {
                               if (order != anchor->second) return true;
                               if (word.tableSelection == endTable) table = endTable;
                               return false;
                             });
      }
      ClipPageWords::visit(*page, renderer, layoutFontId, windowPage, marginLeft, marginTop, paint);
    }
  }
  applyHighlightStyle(wordHighlightRect(cursorWord()), anchor ? selectedCursorStyle : initialCursorStyle);
}
