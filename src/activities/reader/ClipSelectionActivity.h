#pragma once

#include <Epub/Page.h>
#include <Epub/Section.h>
#include <Memory.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ClipAdvanceCollector.h"
#include "WordRef.h"
#include "activities/Activity.h"
#include "clippings/ClippingHighlightGeometry.h"
#include "util/ButtonNavigator.h"

struct ClipWordStyle {
  enum Flags : uint8_t {
    NONE = 0,
    FILL = 1 << 0,
    BORDER = 1 << 1,
  };

  uint8_t flags = FILL;
};

class ClipSelectionActivity final : public Activity {
 public:
  bool usesMenuButtonOrientation() const override { return false; }
  ClipSelectionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, ClipWordStore wordStore, int fontId,
                        Section& section, int startPageInSection, int marginTop, int marginLeft,
                        const DictionaryClippingRequest* dictionaryRequest = nullptr,
                        bool ignoreInitialBackRelease = false);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return true; }
  bool handleHomeGesture() override;

 private:
#if defined(SIMULATOR)
  friend struct ClippingSelectionSmokeTest;
#endif
  static constexpr size_t BUFFER_CHUNK_SIZE = 4096;
  static constexpr size_t MAX_SAVED_BUFFER_CHUNKS = 16;
  static constexpr size_t MAX_READING_ORDER_WORDS = 240;

  ClipWordStore wordStore;
  int renderFontId = 0;
  const int layoutFontId;
  Section& section;
  int startPageInSection = 0;
  int marginTop = 0;
  int marginLeft = 0;

  std::array<std::unique_ptr<uint8_t[]>, MAX_SAVED_BUFFER_CHUNKS> savedBufferChunks;
  size_t savedBufferChunkCount = 0;
  size_t savedBufferSize = 0;
  int savedSectionPage = 0;

  int cursorIdx = 0;
  // Interactive selection survives replacing the current word window. The
  // dictionary path still has its own short, byte-bounded request.
  using Position = std::pair<int, size_t>;  // page offset, reading-order ordinal
  std::optional<Position> anchor;
  HeapByteBuffer windowStorage;
  size_t windowCapacity = 0;
  size_t windowBegin = 0;
  size_t windowSize = 0;
  size_t pageWords = 0;
  int windowPage = 0;
  const char* selectionError = nullptr;
  bool needsPageSwitch = false;
  bool pageRenderFailed = false;
  bool hasSavedBuffer = false;
  bool usingFallbackFont = false;
  bool touchDragSelecting = false;
  bool touchDragHasMoved = false;
  int touchDragStartX = 0;
  int touchDragStartY = 0;
  int touchDragPageEndIdx = -1;
  uint32_t touchDragPageEndHeldSince = 0;
  bool hasDictionaryRequest = false;
  bool textBuildMemoryError = false;
  bool ignoreInitialConfirmRelease = false;
  bool ignoreInitialPowerRelease = false;
  bool ignoreInitialBackRelease = false;
  DictionaryClippingRequest dictionaryRequest{};
  std::array<uint16_t, MAX_READING_ORDER_WORDS> readingOrder{};
  size_t readingOrderSize = 0;

  ButtonNavigator buttonNavigator;

  void buildReadingOrder();
  WordRef* windowWords() { return reinterpret_cast<WordRef*>(windowStorage.get()); }
  const WordRef* windowWords() const { return reinterpret_cast<const WordRef*>(windowStorage.get()); }
  Position cursorPosition() const { return {windowPage, static_cast<size_t>(cursorIdx)}; }
  bool initializeWindow();
  bool loadWindow(int pageIdx, size_t ordinal, bool fromEnd = false);
  std::unique_ptr<Page> loadWordPage(int pageIdx);
  void moveCursor(int direction, bool byLine);
  bool moveToAdjacentPage(int direction);
  void cancelSelection();
  bool canAdvanceTouch() const;
  bool visitSelection(const Position& first, const Position& last, uint16_t table, ClippingResult& result);
  bool isInWindow(size_t ordinal) const { return ordinal >= windowBegin && ordinal - windowBegin < windowSize; }
  const WordRef& cursorWord() const { return windowWords()[static_cast<size_t>(cursorIdx) - windowBegin]; }
  void resetSavedBufferChunks();
  void allocateSavedBuffer();
  void storeCurrentBuffer();
  void restoreSavedBuffer() const;
  bool switchToPage(int pageIdx);
  void drawHighlights();
  ClippingHighlightGeometry::WordRect wordHighlightRect(const WordRef& word) const;
  void applyHighlightStyle(const ClippingHighlightGeometry::WordRect& rect, const ClipWordStyle& style) const;
  void useFallbackFont(const char* reason);
  bool selectWordAtPoint(int x, int y);
  bool isWithinCurrentPageEndDwellSlop(int x, int y) const;
  bool hasTextBuildMemory(int from, int to, uint16_t tableSelection = UINT16_MAX) const;
  void confirmSelection();
  bool finishDictionarySelection();
};
