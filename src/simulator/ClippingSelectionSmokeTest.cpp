#if defined(SIMULATOR) && CROSSINK_APP_CAP_TOUCH
#include "ClippingSelectionSmokeTest.h"

#include <Arduino.h>
#include <I18n.h>
#include <Logging.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <tuple>

#include "ClippingStore.h"
#include "Epub/ParsedText.h"
#include "Epub/Section.h"
#include "SdCardFontSystem.h"
#include "SettingsList.h"
#include "activities/ActivityManager.h"
#include "activities/reader/ClipPageWords.h"
#include "activities/reader/ClipSelectionActivity.h"
#include "activities/reader/DictionaryDefinitionActivity.h"
#include "activities/reader/DictionaryWordSelectActivity.h"
#include "activities/reader/EpubReaderActivity.h"
#include "activities/reader/EpubReaderDrawerActivity.h"

extern ActivityManager activityManager;
extern GfxRenderer renderer;
extern MappedInputManager mappedInputManager;

namespace {
void require(bool condition, const char* message) {
  if (condition) return;
  LOG_ERR("SMOKE", "Clipping selection: %s", message);
  std::_Exit(1);
}

void capture(const char* name) {
  const char* directory = std::getenv("CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES");
  if (!directory) return;
  std::filesystem::create_directories(directory);
  const auto path = std::filesystem::path(directory) / (std::string(name) + ".pgm");
  FILE* output = std::fopen(path.c_str(), "wb");
  require(output, "Cannot create screenshot");
  RenderLock lock;
  const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
  std::fprintf(output, "P5\n%d %d\n255\n", width, height);
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) std::fputc(renderer.isPixelBlack(x, y) ? 0 : 255, output);
  std::fclose(output);
}
bool overlaps(const TextSelectionOverlay::Rect a, const TextSelectionOverlay::Rect b) {
  return !a.empty() && !b.empty() && a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

void verifyTightWordHighlight() {
  RenderLock lock;
  const int font = SETTINGS.getReaderFontId();
  const int height = renderer.getLineHeight(font);
  constexpr int left = 20, top = 40, gap = 6;
  constexpr char text[] = "First\0Next";
  WordSelectNavigator::WordInfo words[2];
  words[0].screenX = left;
  words[0].width = renderer.getTextAdvanceX(font, text, EpdFontFamily::REGULAR);
  words[0].textLen = 5;
  const int right = left + words[0].width;
  words[1].textOffset = 6;
  words[1].textLen = 4;
  words[1].screenX = right + gap;
  words[1].width = renderer.getTextAdvanceX(font, text + 6, EpdFontFamily::REGULAR);
  for (auto& word : words) {
    word.screenY = top;
    word.fontId = font;
  }
  WordSelectNavigator::Row row{top, 0, 2};
  WordSelectNavigator navigator;
  WordSelectNavigator::HighlightSnapshotStorage snapshot;
  navigator.setHighlightSnapshotStorage(&snapshot);
  navigator.setTouchDragCursorVisible(false);
  navigator.loadView(words, 2, &row, 1, text, false);

  for (const bool foregroundBlack : {true, false}) {
    const auto reset = [&] { renderer.fillRect(left - 4, top - 4, 120, height + 8, !foregroundBlack); };
    const auto checkEdges = [&] {
      require(renderer.isPixelBlack(left, top - 1) == foregroundBlack &&
                  renderer.isPixelBlack(right - 1, top - 1) == foregroundBlack,
              "Lookup highlight did not cover the word");
      require(renderer.isPixelBlack(left - 1, top - 1) != foregroundBlack,
              "Lookup highlight painted space before the word");
      for (int x = right; x < right + gap; ++x) {
        require(renderer.isPixelBlack(x, top - 1) != foregroundBlack,
                "Lookup highlight painted the space after the word");
      }
    };

    reset();
    navigator.setTouchSelection(0, 0);
    navigator.renderHighlight(renderer, height, foregroundBlack);
    checkEdges();  // A touch hold opens as a one-word drag range.
    navigator.clearTouchSelection();

    reset();
    require(navigator.renderHighlightDifferential(renderer, height, -1, 0, foregroundBlack).has_value(),
            "Could not snapshot first lookup highlight");
    checkEdges();
    require(navigator.renderHighlightDifferential(renderer, height, 0, 1, foregroundBlack).has_value(),
            "Could not move lookup highlight");
    require(renderer.isPixelBlack(right - 1, top - 1) != foregroundBlack &&
                renderer.isPixelBlack(words[1].screenX, top - 1) == foregroundBlack,
            "Moving lookup highlight did not restore the old word");
  }
}

void verifyDragRows() {
  WordSelectNavigator navigator;
  WordSelectNavigator::WordInfo words[4];
  WordSelectNavigator::Row rows[] = {{40, 0, 2}, {65, 2, 2}};
  for (int i = 0; i < 4; ++i) {
    words[i].row = i / 2;
    words[i].screenX = i % 2 ? 124 : 20;
    words[i].width = i % 2 ? 12 : 100;
    words[i].screenY = rows[i / 2].yPos + (i % 2 ? 2 : 0);
  }
  navigator.loadView(words, 4, rows, 2, "", false);
  bool hit = false;
  navigator.selectWordAtPoint(119, 50, 20, &hit);
  require(hit && navigator.getCurrentFlatIndex() == 0, "Short neighbor stole a press inside a wide word");
  for (int i : {1, 3, 2, 0}) {
    navigator.selectNearestWord(words[i].screenX + 1, rows[i / 2].yPos + 10, 20);
    require(navigator.getCurrentFlatIndex() == i, "Drag missed the target word on a mixed-baseline row");
  }
}

void verifyOverlayBounds() {
  RenderLock lock;
  const auto orientation = renderer.getOrientation();
  const auto scale = SETTINGS.uiScale;
  for (int rotation = 0; rotation < 4; ++rotation) {
    renderer.setOrientation(static_cast<GfxRenderer::Orientation>(rotation));
    for (int size = 0; size < CrossPointSettings::UI_SCALE_COUNT; ++size) {
      SETTINGS.uiScale = static_cast<CrossPointSettings::UI_SCALE>(size);
      const auto safe = TextSelectionOverlay::safeArea(renderer);
      const auto inside = [&](const TextSelectionOverlay::Rect rect) {
        return rect.empty() ||
               (rect.x >= safe.x && rect.right() <= safe.right() && rect.y >= safe.y && rect.bottom() <= safe.bottom());
      };
      for (const auto point : {TextSelectionOverlay::Rect{safe.x, safe.y, 1, 1},
                               TextSelectionOverlay::Rect{safe.right(), safe.bottom(), 1, 1}}) {
        for (const bool lookup : {false, true}) {
          TextSelectionOverlay::Layout layout;
          TextSelectionOverlay::placeActions(renderer, layout, point, point, lookup);
          require(inside(layout.bar), "Scaled or rotated toolbar escaped usable screen bounds");
          for (const auto& button : layout.actions) {
            require(inside(button), "Scaled or rotated toolbar escaped usable screen bounds");
          }
          require(layout.actions[TextSelectionOverlay::lookupAction].empty() != lookup,
                  "Look Up visibility does not follow dictionary availability");
        }
        for (const bool left : {false, true}) {
          for (const bool isStart : {false, true}) {
            const auto handle = TextSelectionOverlay::handle(safe, point, left, isStart);
            require(inside(handle.stem) && inside(handle.dot) && inside(handle.hit),
                    "Selection handle escaped usable screen bounds");
          }
        }
      }
      // Placement rules: above when there is room, otherwise below; never on the word.
      const int16_t lineHeight = static_cast<int16_t>(renderer.getLineHeight(SETTINGS.getReaderFontId()));
      for (const int16_t wordY : {safe.y, static_cast<int16_t>(safe.y + safe.height / 2)}) {
        const TextSelectionOverlay::Rect word{static_cast<int16_t>(safe.x + safe.width / 3), wordY, 40, lineHeight};
        TextSelectionOverlay::Layout layout;
        layout.start = TextSelectionOverlay::handle(safe, word, true, true);
        layout.end = TextSelectionOverlay::handle(safe, word, false, false);
        TextSelectionOverlay::placeActions(renderer, layout, word, word, true);
        const bool atTop = wordY == safe.y;
        require(layout.showPointer && layout.pointerUp == atTop, "Toolbar did not flip below a top-edge selection");
        require(atTop ? layout.bar.y >= layout.end.dot.bottom() : layout.bar.bottom() <= layout.start.dot.y,
                "Toolbar overlaps the selection or its handles");
        for (const auto* handle : {&layout.start, &layout.end}) {
          for (const auto rect : {handle->stem, handle->dot}) {
            for (const int y : {static_cast<int>(rect.y), rect.bottom() - 1}) {
              require(TextSelectionOverlay::handleAt(layout, rect.x + rect.width / 2, y) == handle,
                      "Visible handle did not pick its own endpoint");
            }
          }
        }
      }
      const int16_t middleX = static_cast<int16_t>(safe.x + safe.width / 2 - 20);
      for (const int16_t firstX : {static_cast<int16_t>(safe.x + safe.width / 3), middleX}) {
        // Fallback: a selection from the first line to the last leaves no room
        // above or below, but the bar must still leave both handles reachable,
        // including when both handles sit mid-screen.
        const TextSelectionOverlay::Rect first{firstX, safe.y, 40, lineHeight};
        const TextSelectionOverlay::Rect last{middleX, static_cast<int16_t>(safe.bottom() - lineHeight), 40,
                                              lineHeight};
        TextSelectionOverlay::Layout layout;
        layout.start = TextSelectionOverlay::handle(safe, first, true, true);
        layout.end = TextSelectionOverlay::handle(safe, last, false, false);
        TextSelectionOverlay::placeActions(renderer, layout, first, last, true);
        require(inside(layout.bar) && !layout.showPointer, "Fallback toolbar placement escaped the screen");
        for (const auto* handle : {&layout.start, &layout.end}) {
          require(!overlaps(layout.bar, handle->dot) && !overlaps(layout.bar, handle->stem),
                  "Fallback toolbar hides a drag handle");
        }
      }
    }
  }
  SETTINGS.uiScale = scale;
  renderer.setOrientation(orientation);
}
}  // namespace

void ClippingSelectionSmokeTest::verifyOnDemandClipping(EpubReaderActivity& reader) {
  RenderLock lock;
  auto& section = *reader.section;
  const int start = section.currentPage;
  const int font = SETTINGS.getReaderFontId();
  require(section.pageCount >= start + 3, "Clipping needs three cached pages in the same section");
  ClipSelectionActivity picker(renderer, mappedInputManager, {}, font, section, start, 0, 0);
  require(picker.initializeWindow(), "Could not open bounded clipping window");
  const auto* storage = picker.windowStorage.get();
  require(picker.windowCapacity == 240, "C3-sized clipping path was not exercised");
  require(picker.loadWindow(0, 0, true), "Could not select last word on first page");
  picker.anchor = picker.cursorPosition();
  require(picker.moveToAdjacentPage(1) && picker.windowPage == 1, "Clipping could not reach second page");
  require(picker.moveToAdjacentPage(1) && picker.windowPage == 2, "Clipping could not reach third page");
  const auto end = picker.cursorPosition();
  ClippingResult clip;
  require(picker.visitSelection(*picker.anchor, end, UINT16_MAX, clip), "Could not stream three-page selection");
  require(clip.sectionPage == start && clip.endSectionPage == start + 2 && clip.wordCount > 2 && !clip.text.empty() &&
              clip.sourceStart < clip.sourceEnd,
          "Streamed clipping lost an endpoint, intervening text, or source range");
  require(picker.moveToAdjacentPage(-1) && picker.moveToAdjacentPage(-1) && picker.cursorPosition() == *picker.anchor,
          "Returning to the start page did not restore the same word");
  require(picker.windowStorage.get() == storage, "Turning selection pages reallocated the word buffer");
  require(!picker.loadWindow(section.pageCount - start, 0), "Selection crossed the EPUB spine boundary");

  Page dense;
  const auto lineHeight = renderer.getLineHeight(font);
  const std::vector<std::string> words(16, "an");
  const std::vector<EpdFontFamily::Style> styles(16, EpdFontFamily::REGULAR);
  std::vector<int16_t> positions;
  for (int i = 0; i < 16; ++i) positions.push_back(i * 24);
  for (int i = 0; i < 17; ++i) {
    auto block =
        std::make_shared<TextBlock>(words, positions, styles, std::vector<uint8_t>{}, std::vector<uint16_t>{},
                                    std::vector<uint16_t>{}, std::vector<uint8_t>{}, std::vector<bool>{}, BlockStyle{});
    dense.elements.push_back(std::make_unique<PageLine>(std::move(block), 12, i * lineHeight));
  }
  bool reachedLateWord = false;
  require(ClipPageWords::visit(dense, renderer, font, 0, 0, 0,
                               [&](size_t order, const WordRef& word, std::string_view text) {
                                 if (order == 250) reachedLateWord = word.pageWordIndex == 250 && text == "an";
                                 return true;
                               }) &&
              reachedLateWord,
          "Dense-page traversal lost a word beyond the old 240-word cap");
  LOG_INF("SMOKE", "Bounded on-demand clipping verified");
}

void ClippingSelectionSmokeTest::verifyHighlightAnchoring(EpubReaderActivity& reader) {
  require(!CLIPPINGS.hasClippings(), "Anchoring test requires an empty clipping store");
  require(reader.section && reader.section->pageCount > 1, "Missing anchoring test section");
  const auto currentPage = static_cast<uint16_t>(reader.section->currentPage);
  const auto pageCount = static_cast<uint16_t>(reader.section->pageCount);
  const auto readerSignature = reader.section->layoutSignature();
  const auto signature = clippingWordLayoutSignature(readerSignature);
  const int fontId = SETTINGS.getReaderFontId();
  const int lineHeight = renderer.getLineHeight(fontId) * 2;
  Page page;
  const std::vector<std::string> words{"best", "in", "the", "world"};
  const std::vector<EpdFontFamily::Style> styles(4, EpdFontFamily::REGULAR);
  std::vector<int16_t> positions;
  positions.reserve(words.size());
  page.elements.reserve(4);
  int x = 0;
  for (const auto& word : words) {
    positions.push_back(x);
    x += renderer.getTextAdvanceX(fontId, word.c_str(), EpdFontFamily::REGULAR) + 12;
  }
  // The same phrase occurs four times; only its second occurrence is clipped.
  for (int row = 0; row < 4; ++row) {
    auto block =
        std::make_shared<TextBlock>(words, positions, styles, std::vector<uint8_t>{}, std::vector<uint16_t>{},
                                    std::vector<uint16_t>{}, std::vector<uint8_t>{}, std::vector<bool>{}, BlockStyle{});
    page.elements.push_back(std::make_unique<PageLine>(std::move(block), 24, 40 + row * lineHeight));
  }
  struct Case {
    const char* name;
    uint32_t signature;
    uint16_t page;
    bool marked;
    const char* text = "best in the world";
    int8_t paginationDelta = 0;
  };
  const uint16_t otherPage = currentPage == 0 ? 1 : 0;
  for (const auto& test :
       {Case{"clip-anchor-exact", signature, currentPage, true},
        Case{"clip-anchor-other-page", signature, otherPage, false},
        Case{"clip-anchor-stale-layout", signature ^ 1U, currentPage, false},
        Case{"clip-anchor-unsigned", 0, currentPage, false},
        Case{"clip-anchor-legacy", readerSignature, currentPage, false},
        Case{"clip-anchor-stale-other-page", signature ^ 1U, otherPage, false},
        Case{"clip-anchor-partial-phrase", signature ^ 1U, currentPage, false, "intro best in the world"},
        Case{"clip-anchor-restored", signature, currentPage, true},
        Case{"clip-anchor-pagination-growth", signature, currentPage, true, "best in the world", 1},
        Case{"clip-anchor-cache-rebuild", signature, currentPage, true, "best in the world", -1}}) {
    require(CLIPPINGS.addClipping(reader.currentSpineIndex, test.page, test.page, pageCount, 4, 7, 4, "", UINT16_MAX,
                                  test.text, UINT16_MAX, test.signature) == ClippingStore::AddResult::Added,
            "Could not save anchoring test range");
    {
      RenderLock lock;
      renderer.clearScreen();
      page.renderText(renderer, fontId, 0, 0, true);
      const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
      std::vector<uint8_t> before(static_cast<size_t>(width) * height);
      for (int y = 0; y < height; ++y)
        for (int px = 0; px < width; ++px) before[y * width + px] = renderer.isPixelBlack(px, y);
      // Model appended pages and a shorter readable prefix after cache deletion.
      reader.section->pageCount = pageCount + test.paginationDelta;
      reader.drawClippingHighlights(page, fontId, 0, 0);
      reader.section->pageCount = pageCount;
      size_t changed = 0;
      const int selectedY = 40 + lineHeight;
      const int bandHeight = (renderer.getLineHeight(fontId) * SETTINGS.lineHeightPercent + 50) / 100;
      for (int y = 0; y < height; ++y) {
        for (int px = 0; px < width; ++px) {
          if (before[y * width + px] == renderer.isPixelBlack(px, y)) continue;
          ++changed;
          require(test.marked && y >= selectedY && y < selectedY + bandHeight,
                  "Highlight escaped its exact saved occurrence");
        }
      }
      require(test.marked ? changed > 100 : changed == 0, "Unexpected anchored marker pixels");
    }
    capture(test.name);
    LOG_INF("SMOKE", "Highlight anchoring passed: %s", test.name);
    require(CLIPPINGS.removeClippingAt(0), "Could not remove anchoring test range");
  }
  reader.requestUpdate();
}

void ClippingSelectionSmokeTest::verifyStableHighlightAnchoring(EpubReaderActivity& reader) {
  require(!CLIPPINGS.hasClippings(), "Stable anchor test requires an empty clipping store");
  require(CLIPPINGS.addClipping(reader.currentSpineIndex, 0, 0, 1, 4, 7, 4, "", UINT16_MAX, "best in the world",
                                UINT16_MAX, 0, 18, 35) == ClippingStore::AddResult::Added,
          "Could not save stable highlight");
  // Exercise the actual saved format before reflowing the passage.
  CLIPPINGS.unload();
  require(CLIPPINGS.loadForBook(reader.epub->getPath(), reader.epub->getTitle(), reader.epub->getAuthor(), "epub"),
          "Could not reload stable highlight");
  const auto oldFamily = SETTINGS.fontFamily;
  const auto oldSize = SETTINGS.readerFontPointSize;
  const auto oldOrientation = renderer.getOrientation();
  for (int variant = 0; variant < 4; ++variant) {
    size_t markedWords = 0;
    {
      RenderLock lock;
      SETTINGS.fontFamily = variant % 2 ? CrossPointSettings::BITTER : CrossPointSettings::LEXENDDECA;
      SETTINGS.readerFontPointSize = variant < 2 ? 12 : 18;
      renderer.setOrientation(variant < 2 ? GfxRenderer::Portrait : GfxRenderer::LandscapeClockwise);
      const int fontId = sdFontSystem.ensureBuiltInReaderFont(renderer);
      require(renderer.getFontMap().contains(fontId), "Reflow font was not loaded");
      ParsedText text(false, false, true, variant == 2, variant == 3);
      for (uint32_t repeat = 0; repeat < 4; ++repeat) {
        uint32_t source = repeat * 18;
        for (const std::string word : {"best", "in", "the", "world"}) {
          text.addWord(word, EpdFontFamily::REGULAR, false, false, false, 0, source);
          source += word.size() + 1;
        }
      }
      Page page;
      page.elements.reserve(16);
      int y = 40;
      require(text.layoutAndExtractLines(renderer, fontId, variant % 2 ? 360 : 220,
                                         [&](std::shared_ptr<TextBlock> line, uint32_t, uint32_t) {
                                           page.elements.push_back(std::make_unique<PageLine>(std::move(line), 24, y));
                                           y += renderer.getLineHeight(fontId);
                                         }),
              "Could not reflow stable highlight fixture");
      renderer.clearScreen();
      page.renderText(renderer, fontId, 0, 0, true);
      const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
      std::vector<uint8_t> before(static_cast<size_t>(width) * height);
      for (int py = 0; py < height; ++py)
        for (int px = 0; px < width; ++px) before[py * width + px] = renderer.isPixelBlack(px, py);
      reader.drawClippingHighlights(page, fontId, 0, 0);
      std::tuple<const std::vector<uint8_t>&, int, int, size_t&> context{before, width, fontId, markedWords};
      page.forEachTextLine(
          [](const PageTextLine& line, void* raw) {
            auto& context = *static_cast<std::tuple<const std::vector<uint8_t>&, int, int, size_t&>*>(raw);
            const auto& before = std::get<0>(context);
            const int width = std::get<1>(context), fontId = std::get<2>(context);
            for (uint16_t i = 0; i < line.block->wordCount(); ++i) {
              const auto source = line.block->wordSourceRange(i);
              const bool selected = source.valid() && source.start < 35 && source.end > 18;
              const int x = line.xPos + line.block->wordXpos(i);
              const int wordWidth = renderer.getTextAdvanceX(fontId, line.block->wordText(i), line.block->wordStyle(i));
              size_t changed = 0;
              for (int py = line.yPos; py < line.yPos + renderer.getLineHeight(fontId); ++py)
                for (int px = x; px < x + wordWidth; ++px)
                  if (before[py * width + px] != renderer.isPixelBlack(px, py)) ++changed;
              require(selected ? changed > 5 : changed == 0,
                      "Stable marker moved to a different occurrence after reflow");
              if (selected) ++std::get<3>(context);
            }
            return true;
          },
          &context);
      require(markedWords == 4, "Reflow lost a word of the anchored passage");
      if (variant == 0) {
        require(CLIPPINGS.removeClippingAt(0), "Could not replace migration fixture");
        const auto currentPage = static_cast<uint16_t>(reader.section->currentPage);
        require(CLIPPINGS.addClipping(reader.currentSpineIndex, currentPage, currentPage, reader.section->pageCount, 4,
                                      7, 4, "", UINT16_MAX, "best in the world", UINT16_MAX,
                                      clippingWordLayoutSignature(reader.section->layoutSignature())) ==
                    ClippingStore::AddResult::Added,
                "Could not save old-coordinate migration fixture");
        reader.drawClippingHighlights(page, fontId, 0, 0);
        require(CLIPPINGS.clippingAt(0)->sourceStart == 18 && CLIPPINGS.clippingAt(0)->sourceEnd == 35,
                "Exact old clipping did not acquire stable source endpoints");
        require(CLIPPINGS.saveToFile(), "Could not persist migrated source endpoints");
      }
    }
    char name[40];
    snprintf(name, sizeof(name), "clip-stable-reflow-%d", variant);
    capture(name);
    LOG_INF("SMOKE", "Stable highlight passed: %s", name);
  }
  SETTINGS.fontFamily = oldFamily;
  SETTINGS.readerFontPointSize = oldSize;
  renderer.setOrientation(oldOrientation);
  require(CLIPPINGS.removeClippingAt(0), "Could not remove stable highlight test range");
  reader.requestUpdate();
}

void ClippingSelectionSmokeTest::verifySavedHighlightSpacing(EpubReaderActivity& reader) {
  const auto oldSpacing = SETTINGS.lineHeightPercent;
  const int fontId = SETTINGS.getReaderFontId();
  const int fontHeight = renderer.getLineHeight(fontId);
  const size_t clippingIndex = CLIPPINGS.clippingCount();
  require(reader.section && reader.section->pageCount > 0, "Missing highlight test section");
  const auto currentPage = static_cast<uint16_t>(reader.section->currentPage);
  // The reader can repaint between assertions. Give this synthetic passage a
  // source range that can't be migrated to unrelated text in the real EPUB.
  constexpr uint32_t sourceBase = 4'000'000;
  require(CLIPPINGS.addClipping(reader.currentSpineIndex, currentPage, currentPage, reader.section->pageCount, 4, 10, 7,
                                "", UINT16_MAX, "Synthetic spacing regression", UINT16_MAX,
                                clippingWordLayoutSignature(reader.section->layoutSignature()), sourceBase + 16,
                                sourceBase + 44) == ClippingStore::AddResult::Added,
          "Could not save highlight test range");
  for (const uint8_t spacing : {70, 100, 200}) {
    for (const bool explicitHeight : {false, true}) {
      size_t erasedPixels = 0;
      {
        RenderLock lock;
        SETTINGS.lineHeightPercent = spacing;
        const int lineHeight = std::max(1, (fontHeight * spacing + 50) / 100);
        Page page;
        page.elements.reserve(4);
        BlockStyle style;
        if (explicitHeight) style.lineHeight = lineHeight;
        const std::vector<std::string> words{"gyp", "spacing", "Ag", "test"};
        const std::vector<EpdFontFamily::Style> styles(4, EpdFontFamily::REGULAR);
        std::vector<int16_t> positions;
        positions.reserve(words.size());
        int x = 0;
        for (const auto& word : words) {
          positions.push_back(x);
          x += renderer.getTextAdvanceX(fontId, word.c_str(), EpdFontFamily::REGULAR) + 12;
        }
        for (int row = 0; row < 4; ++row) {
          std::vector<TextBlock::SourceRange> ranges;
          for (uint32_t column = 0; column < words.size(); ++column) {
            const uint32_t begin = sourceBase + (row * words.size() + column) * 4;
            ranges.push_back({begin, begin + 4});
          }
          auto block = std::make_shared<TextBlock>(
              words, positions, styles, std::vector<uint8_t>{}, std::vector<uint16_t>{}, std::vector<uint16_t>{},
              std::vector<uint8_t>{}, std::vector<bool>{}, style, std::vector<std::string>{}, std::vector<uint8_t>{},
              "", 0, std::vector<uint32_t>{}, ranges);
          page.elements.push_back(std::make_unique<PageLine>(std::move(block), 24, 40 + row * lineHeight));
        }
        renderer.clearScreen();
        page.renderText(renderer, fontId, 0, 0, true);
        const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
        // Host-only snapshot: prove that neither selected letters nor adjacent
        // unselected ascenders/descenders are erased by later marker rows.
        std::vector<uint8_t> ink(static_cast<size_t>(width) * height);
        for (int y = 0; y < height; ++y)
          for (int px = 0; px < width; ++px) ink[y * width + px] = renderer.isPixelBlack(px, y);
        reader.drawClippingHighlights(page, fontId, 0, 0);
        size_t markerPixels = 0;
        for (int y = 0; y < height; ++y) {
          for (int px = 0; px < width; ++px) {
            const bool black = renderer.isPixelBlack(px, y);
            if (ink[y * width + px] && !black) ++erasedPixels;
            if (!ink[y * width + px] && black) ++markerPixels;
          }
        }
        require(markerPixels > 100, "Saved highlight was not drawn");
      }
      char name[64];
      std::snprintf(name, sizeof(name), "clip-spacing-%u-%s", spacing, explicitHeight ? "explicit" : "default");
      capture(name);
      LOG_INF("SMOKE", "%s: erased text pixels=%u", name, static_cast<unsigned>(erasedPixels));
      require(erasedPixels == 0, "Saved highlight erased a text pixel");
    }
  }
  require(CLIPPINGS.removeClippingAt(clippingIndex), "Could not remove highlight test range");
  SETTINGS.lineHeightPercent = oldSpacing;
  reader.requestUpdate();
}

bool ClippingSelectionSmokeTest::tick() {
  static int stage = 0;
  static uint32_t lastStep = 0;
  static size_t initialCount = 0;
  static int directClippingStartPage = 0;
  static bool pageFailureTestDone = false, blankDwellTestDone = false;
  static uint32_t blankDwellStarted = 0;
  static bool dwellJitterInjected = false;
  static bool dwellEscapeTestDone = false;
  static DictionaryClippingRequest savedCrossPageRequest;
  static DictionaryWordSelectActivity::ReaderPageLoadFn originalPageLoad = nullptr;
  static int x = 0, y = 0, initialIndex = 0;
  static int holdX = 0, holdY = 0, synonymX = 0, synonymY = 0;
  static uint8_t dictionaryDefinitionWaitTicks = 0;
  static int holdMode = 0;
  if (millis() - lastStep < 250 || RenderLock::peek()) return false;
  lastStep = millis();
  auto* reader = dynamic_cast<EpubReaderActivity*>(activityManager.simulatorCurrentActivity());
  auto* selection = dynamic_cast<DictionaryWordSelectActivity*>(activityManager.simulatorCurrentActivity());
  const auto press = [&](const TextSelectionOverlay::Rect rect) {
    x = rect.x + rect.width / 2;
    y = rect.y + rect.height / 2;
    mappedInputManager.simulatorInjectTouchDown(x, y);
  };
  const auto selectWord = [&] {
    require(selection, "Expected text selector");
    const auto* word = selection->navigator.getSelected();
    require(word, "No selected word");
    initialIndex = selection->navigator.getCurrentFlatIndex();
    x = word->screenX + word->width / 2;
    y = word->screenY + word->heightOr(renderer.getLineHeight(SETTINGS.getReaderFontId())) / 2;
    mappedInputManager.simulatorInjectTouchDown(x, y);
  };
  const auto actionsReady = [&] {
    require(selection && selection->touchSelectionActive_ && !selection->touchDragLookup_, "Missing floating actions");
    require(!selection->controller.isActive(), "Lookup began before choosing an action");
    const auto layout = selection->touchSelectionLayout();
    const auto safe = TextSelectionOverlay::safeArea(renderer);
    for (const auto& button : layout.actions) {
      require(button.empty() || (button.x >= safe.x && button.right() <= safe.right() && button.y >= safe.y &&
                                 button.bottom() <= safe.bottom()),
              "Toolbar escaped usable screen bounds");
    }
    const auto& lookup = layout.actions[TextSelectionOverlay::lookupAction];
    const auto& clip = layout.actions[TextSelectionOverlay::clipAction];
    require(!clip.empty() && (lookup.empty() || lookup.y == clip.y), "Actions are not horizontal");
    require(lookup.empty() != selection->touchLookupEnabled_, "Look Up visibility does not follow the dictionary");
  };
  const auto moveEndpoint = [&](int index) {
    require(selection && selection->touchDragLookup_, "Handle did not start a drag");
    const auto* word = selection->navigator.getWordAt(index);
    require(word, "Missing drag target");
    x = word->screenX + word->width / 2 - selection->touchDragOffsetX_;
    y = word->screenY + word->heightOr(renderer.getLineHeight(SETTINGS.getReaderFontId())) / 2 -
        selection->touchDragOffsetY_;
    mappedInputManager.simulatorInjectTouchMove(x, y);
  };
  LOG_DBG("SMOKE", "Clipping selection stage %d", stage);
  switch (stage++) {
    case 0:
      require(reader, "Expected reader");
      initialCount = CLIPPINGS.clippingCount();
      verifyHighlightAnchoring(*reader);
      verifyOnDemandClipping(*reader);
      verifyStableHighlightAnchoring(*reader);
      verifyTightWordHighlight();
      directClippingStartPage = reader->section->currentPage;
      reader->startClipSelection();
      stage = 110;
      break;
    case 110: {
      auto* direct = dynamic_cast<ClipSelectionActivity*>(activityManager.simulatorCurrentActivity());
      require(direct, "Direct clipping did not open");
      {
        RenderLock lock;
        require(direct->loadWindow(0, 0, true), "Direct clipping could not reach last word of first page");
      }
      mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Confirm);
      break;
    }
    case 111:
    case 112: {
      auto* direct = dynamic_cast<ClipSelectionActivity*>(activityManager.simulatorCurrentActivity());
      require(direct && direct->anchor, "Direct clipping did not retain the first button endpoint");
      RenderLock lock;
      require(direct->moveToAdjacentPage(1), "Direct clipping could not extend to the next page");
      break;
    }
    case 113:
      mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Confirm);
      break;
    case 114: {
      if (!reader) {
        --stage;
        break;
      }
      const auto* clipping = CLIPPINGS.clippingAt(initialCount);
      require(clipping && clipping->startPage == directClippingStartPage &&
                  clipping->endPage == directClippingStartPage + 2 && clippingHasSourceRange(*clipping),
              "Direct clipping did not save the three-page source range");
      std::string text;
      require(CLIPPINGS.readClippingText(*clipping, text) && !text.empty(), "Direct clipping saved no text");
      require(CLIPPINGS.removeClippingAt(initialCount), "Could not remove direct clipping fixture");
      {
        RenderLock lock;
        reader->section->currentPage = directClippingStartPage;
      }
      reader->requestUpdateAndWait();
      reader->openWordSelect(false);
      stage = 1;
      break;
    }
    case 1:
    case 5:
    case 17:
    case 22:
      selectWord();
      if (stage == 23) Dictionary::setLookupDictPathOverride("/dictionary-smoke/dict");
      if (stage == 18) {
        for (int i = 0; const auto* word = selection->navigator.getWordAt(i); ++i) {
          const auto text = Dictionary::cleanWord(selection->navigator.getLookup(*word));
          if (text != "the" && text != "bottom") continue;
          const auto px = word->screenX + word->width / 2;
          const auto py = word->screenY + word->heightOr(renderer.getLineHeight(SETTINGS.getReaderFontId())) / 2;
          if (text == "the" && !holdX) {
            holdX = px;
            holdY = py;
          }
          if (text == "bottom") {
            synonymX = px;
            synonymY = py;
          }
        }
        require(holdX > 0 && synonymX > 0, "Fixture has no fallback headword or synonym");
      }
      break;
    case 2:
    case 6:
    case 9:
    case 12:
    case 15:
    case 18:
    case 20:
    case 23:
    case 25:
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      break;
    case 3:
      actionsReady();
      require(!selection->touchLookupEnabled_, "Missing dictionary lookup enabled");
      require(selection->hasPendingClippingRequest_, "Selection range was lost");
      capture("clip-actions-no-dictionary");
      mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
      break;
    case 4:
      require(selection && !selection->touchSelectionActive_, "Back did not clear selection");
      require(CLIPPINGS.clippingCount() == initialCount, "Dismissal saved a clipping");
      break;
    case 7:
      actionsReady();
      press(selection->touchSelectionLayout().end.stem);
      break;
    case 8:
      require(selection && selection->navigator.getSelected() &&
                  x + selection->touchDragOffsetX_ ==
                      selection->navigator.getSelected()->screenX + selection->navigator.getSelected()->width - 1,
              "End handle did not track the grabbed word edge");
      moveEndpoint(initialIndex + 3);
      break;
    case 10:
      actionsReady();
      require(selection->navigator.getLookupSelectionWordCount() == 4, "End handle did not extend the range");
      capture("clip-actions-end-handle");
      press(selection->touchSelectionLayout().start.hit);
      break;
    case 11:
      moveEndpoint(initialIndex - 2);
      break;
    case 13:
      actionsReady();
      require(selection->navigator.getLookupSelectionWordCount() == 6,
              "Start handle did not preserve opposite endpoint");
      capture("clip-actions-both-handles");
      verifyOverlayBounds();
      verifyDragRows();
      {
        RenderLock lock;
        auto& first = selection->workingSet_.words[initialIndex - 2];
        auto& last = selection->workingSet_.words[initialIndex + 3];
        const bool firstRtl = first.isRtl, lastRtl = last.isRtl;
        first.isRtl = last.isRtl = true;
        const auto layout = selection->touchSelectionLayout();
        require(layout.start.stem.x >= first.screenX + first.width && layout.end.stem.right() <= last.screenX,
                "RTL handles were not reversed");
        first.isRtl = firstRtl;
        last.isRtl = lastRtl;
        int oldAnchor = -1, oldCursor = -1;
        selection->navigator.getLookupSelectionRange(oldAnchor, oldCursor);
        int wrap = 0;
        while (selection->navigator.getWordAt(wrap + 1) &&
               selection->workingSet_.words[wrap].row == selection->workingSet_.words[wrap + 1].row)
          ++wrap;
        require(selection->navigator.getWordAt(wrap + 1), "Fixture has no row boundary");
        auto& prefix = selection->workingSet_.words[wrap];
        auto& suffix = selection->workingSet_.words[wrap + 1];
        const int oldNext = prefix.continuationIndex, oldPrevious = suffix.continuationOf;
        prefix.continuationIndex = wrap + 1;
        suffix.continuationOf = wrap;
        for (const int fragment : {wrap, wrap + 1}) {
          selection->navigator.setTouchSelection(fragment, fragment);
          int begin = -1, end = -1;
          require(selection->navigator.getExpandedSelectionRange(begin, end) && begin == wrap && end == wrap + 1,
                  "Wrapped selection did not include both fragments");
          const auto handles = selection->touchSelectionLayout();
          const int lineHeight = renderer.getLineHeight(SETTINGS.getReaderFontId());
          require(handles.start.stem.y <= prefix.screenY &&
                      handles.start.stem.bottom() >= prefix.screenY + prefix.heightOr(lineHeight) &&
                      handles.end.stem.y <= suffix.screenY &&
                      handles.end.stem.bottom() >= suffix.screenY + suffix.heightOr(lineHeight),
                  "Wrapped word handles do not match highlighted fragments");
          DictionaryClippingRequest request;
          require(selection->captureCurrentClippingRequest(request) &&
                      request.firstPageWordOrdinal == prefix.pageWordOrdinal &&
                      request.lastPageWordOrdinal == suffix.pageWordOrdinal,
                  "Wrapped word clipping bounds differ from handles");
        }
        prefix.continuationIndex = oldNext;
        suffix.continuationOf = oldPrevious;
        selection->navigator.setTouchSelection(oldAnchor, oldCursor);
      }
      break;
    case 14:
      press(selection->touchSelectionLayout().actions[1]);
      break;
    case 16:
      if (!reader) {
        --stage;
        break;
      }
      require(CLIPPINGS.clippingCount() == initialCount + 1, "Clip was not saved exactly once");
      require(clippingHasSourceRange(*CLIPPINGS.clippingAt(initialCount)), "New clipping lost its source range");
      capture("clip-actions-saved-highlight");
      verifySavedHighlightSpacing(*reader);
      reader->openWordSelect(false);
      stage = 40;
      break;
    case 19:
      actionsReady();
      press(TextSelectionOverlay::Rect{0, 0, 2, 2});
      break;
    case 21: {
      require(reader, "Outside tap did not dismiss selection");
      // Install the fixtures after the checks for reading without a dictionary.
      std::filesystem::create_directories("fs_/.dictionaries");
      std::filesystem::copy("fs_/dictionary-smoke", "fs_/.dictionaries/Primary",
                            std::filesystem::copy_options::recursive);
      std::filesystem::copy("fs_/dictionary-smoke", "fs_/.dictionaries/Another",
                            std::filesystem::copy_options::recursive);
      std::filesystem::rename("fs_/Fallback", "fs_/.dictionaries/Fallback");
      std::filesystem::copy("fs_/.dictionaries/Fallback", "fs_/.dictionaries/Zeta",
                            std::filesystem::copy_options::recursive);
      DictionaryRegistry registry;
#ifndef _WIN32
      // A dangling entry makes the POSIX simulator report an interrupted directory walk.
      const auto broken = std::filesystem::path("fs_/.dictionaries/Another/broken");
      std::filesystem::create_symlink("missing-file", broken);
      require(!registry.scan({}), "Incomplete dictionary scan reported success");
      std::filesystem::remove(broken);
#endif
      require(registry.discover() && registry.count() == 4, "Installed dictionaries were not discovered");
      const auto rows = buildReaderSettingsParentList(getSettingsList(nullptr, &registry));
      const auto choose = [&](StrId label, const char* name) {
        const auto row =
            std::find_if(rows.begin(), rows.end(), [label](const auto& entry) { return entry.nameId == label; });
        require(row != rows.end(), "Missing dictionary picker");
        const auto option = std::find(row->enumStringValues.begin(), row->enumStringValues.end(), name);
        require(option != row->enumStringValues.end(), "Dictionary missing from picker");
        const auto value = static_cast<uint8_t>(std::distance(row->enumStringValues.begin(), option));
        row->valueSetter(value);
        require(row->valueGetter() == value, "Dictionary selection did not persist");
      };
      choose(StrId::STR_DICTIONARY, "Primary");

      require(EpubReaderActivity::saveBookRenderMode(reader->epub->getPath(),
                                                     static_cast<uint8_t>(EpubRenderMode::CrossInkDefault)),
              "Could not create pre-override reader settings");
      stage = 87;
      break;
    }
    case 87:
      require(reader, "Long press did not return to reader");
      SETTINGS.wordHoldAction = CrossPointSettings::WORD_HOLD_LOOKUP;
      reader->openReaderMenu();
      break;
    case 88: {
      auto* drawer = dynamic_cast<EpubReaderDrawerActivity*>(activityManager.simulatorCurrentActivity());
      require(drawer, "Could not open EPUB drawer");
      drawer->changeTab(ReaderDrawerTab::Settings);
      const auto& rows = drawer->activeRows();
      constexpr auto row = ReaderDrawerCatalogItem::BookWordHoldAction;
      require(std::find(rows.begin(), rows.end(), row) != rows.end(), "Missing per-book long-press setting");
      drawer->activateRow(row);
      require(drawer->state.pane == ReaderDrawerPane::EnumOptions, "Long-press options did not open");
      const int expectedIndex = holdMode == 0 ? 0 : holdMode == 1 ? 3 : holdMode == 2 ? 2 : 1;
      require(drawer->enumOptionSelectedIndex == expectedIndex, "Saved long-press action was not selected");
      break;
    }
    case 89: {
      auto* drawer = dynamic_cast<EpubReaderDrawerActivity*>(activityManager.simulatorCurrentActivity());
      require(drawer, "Long-press picker closed before choosing");
      const int index = holdMode == 0 ? 3 : holdMode == 1 ? 2 : holdMode == 2 ? 1 : 0;
      if (holdMode == 0) capture("book-word-hold-picker");
      drawer->selectEnumOption(index);
      require(SETTINGS.wordHoldAction == CrossPointSettings::WORD_HOLD_LOOKUP,
              "Per-book choice changed the global setting");
      drawer->closeAndReturn(true);
      break;
    }
    case 90: {
      require(reader, "Long-press picker did not return to reader");
      const auto saved = EpubReaderActivity::readBookReaderSettings(*reader->epub);
      const uint8_t expected = holdMode == 0   ? CrossPointSettings::WORD_HOLD_ASK
                               : holdMode == 1 ? CrossPointSettings::WORD_HOLD_CLIP
                               : holdMode == 2 ? CrossPointSettings::WORD_HOLD_LOOKUP
                                               : CrossPointSettings::WORD_HOLD_USE_GLOBAL;
      require(saved.wordHoldAction == expected && saved.hasRenderModeOverride,
              "Per-book action did not persist alongside existing settings");
      Epub otherBook("/books/other.epub", "/.crosspoint");
      require(EpubReaderActivity::readBookReaderSettings(otherBook).wordHoldAction ==
                  CrossPointSettings::WORD_HOLD_USE_GLOBAL,
              "Another book picked up the override");
      // The explicit Look Up matched the global value when selected and must survive a change to it.
      if (holdMode == 2) SETTINGS.wordHoldAction = CrossPointSettings::WORD_HOLD_ASK;
      stage = 82;
      break;
    }
    case 82:
      require(reader, "Long press did not return to reader");
      mappedInputManager.simulatorInjectTouchDown(holdX, holdY);
      break;
    case 83:
      if (!selection) {
        --stage;
        break;
      }
      if (holdMode == 0 || holdMode == 5) {
        require(selection->touchDragLookup_, "Long press lost the contact when opening text selection");
        initialIndex = selection->navigator.getCurrentFlatIndex();
        moveEndpoint(initialIndex + (holdMode == 0 ? 4 : -4));
        stage = 91;
      } else if (holdMode == 1 || holdMode == 2) {
        require(selection->touchDragLookup_, "Long press lost the contact when opening text selection");
        initialIndex = selection->navigator.getCurrentFlatIndex();
        const auto* word = selection->navigator.getSelected();
        require(word && word->screenX + word->width > holdX + 4, "Fixture word too narrow for jitter test");
        // A small real finger movement is still within the highlighted word,
        // but exceeds ClipSelectionPaging's four-pixel drag threshold.
        mappedInputManager.simulatorInjectTouchMove(holdX + 4, holdY);
        stage = 92;
      } else {
        mappedInputManager.simulatorInjectTouchRelease(holdX, holdY);
      }
      break;
    case 91:
      require(selection && selection->touchDragLookup_ &&
                  selection->navigator.getCurrentFlatIndex() == initialIndex + (holdMode == 0 ? 4 : -4),
              "Dragging after the long press did not extend the highlight");
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      stage = 84;
      break;
    case 92:
      require(selection && selection->touchDragHasMoved_ && selection->navigator.getLookupSelectionWordCount() == 1 &&
                  selection->navigator.getCurrentFlatIndex() == initialIndex,
              "Jitter did not exceed the drag threshold while retaining the held word");
      mappedInputManager.simulatorInjectTouchRelease(holdX + 4, holdY);
      stage = 84;
      break;
    case 84:
      if (holdMode == 0 || holdMode == 5) {
        actionsReady();
        require(selection->navigator.getLookupSelectionWordCount() == 5,
                "Lifting the finger did not keep the five selected words");
        require(selection->touchLookupEnabled_, "Installed dictionary lookup disabled");
        capture("word-hold-menu");
        press(TextSelectionOverlay::Rect{0, 0, 2, 2});
      } else if (holdMode == 1) {
        require(!selection || selection->touchDragLookup_ || !selection->touchSelectionActive_,
                "Single-word Clip with slight finger movement unexpectedly opened the toolbar");
        if (!reader) {
          --stage;
          break;
        }
        require(CLIPPINGS.clippingCount() == initialCount + 3, "Direct clip did not save exactly once");
        capture("word-hold-clip");
        ++holdMode;
        stage = 87;
      } else {
        require(!selection || selection->touchDragLookup_ || !selection->touchSelectionActive_,
                "Single-word Look Up with slight finger movement unexpectedly opened the toolbar");
        auto* definition = dynamic_cast<DictionaryDefinitionActivity*>(activityManager.simulatorCurrentActivity());
        if (!definition) {
          --stage;
          break;
        }
        const std::string expectedPrimary = holdMode == 4 ? "/.dictionaries/Zeta/dict" : "/.dictionaries/Primary/dict";
        const std::string expectedSource = holdMode == 4 ? expectedPrimary : "/.dictionaries/Fallback/dict";
        require(definition->foundLocation.folderPath == expectedSource && definition->headword == "the",
                "Direct lookup did not open the fallback definition");
        require(Dictionary::readConfiguredDictPath() == expectedPrimary, "Fallback changed the primary");
        require((holdMode >= 3) == !definition->alternativeNoticeLines_.empty(),
                "Alternate-form notice was shown for the wrong result");
        if (holdMode >= 3)
          require(definition->historyStatus == LookupHistory::Status::AltForm && definition->historyWord == "bottom",
                  "Dictionary alternate form was not resolved automatically");
        capture(holdMode == 4 ? "word-hold-primary" : holdMode == 3 ? "word-hold-synonym" : "word-hold-fallback");
        mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
        stage = 86;
      }
      break;
    case 85:
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      if (holdMode == 5) {
        stage = 86;
      } else {
        ++holdMode;
        stage = 87;
      }
      break;
    case 86:
      if (!reader) {
        if (selection) mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
        --stage;
        break;
      }
      if (holdMode == 4) {
        // An intentional multi-word drag should still ask for an action even
        // when this book inherits the global Look Up preference.
        ++holdMode;
        stage = 82;
        break;
      }
      if (holdMode == 2 || holdMode == 3) {
        ++holdMode;
        if (holdMode == 4) Dictionary::saveGlobalDictPath("/.dictionaries/Zeta/dict");
        holdX = synonymX;
        holdY = synonymY;
        stage = holdMode == 4 ? 87 : 82;
        break;
      }

      reader->openWordSelect(false);
      stage = 22;
      break;
    case 24:
      actionsReady();
      require(selection->touchLookupEnabled_, "Installed dictionary lookup disabled");
      capture("clip-actions-lookup");
      press(selection->touchSelectionLayout().actions[0]);
      break;
    case 40: {
      require(selection && selection->hasNextReaderPage_, "Fixture has no next reader page");
      if (!pageFailureTestDone) {
        originalPageLoad = selection->readerPageLoad_;
        selection->readerPageLoad_ = [](void*, int) -> std::unique_ptr<Page> { return nullptr; };
      }
      int last = 0;
      while (selection->navigator.getWordAt(last + 1)) ++last;
      selection->navigator.selectIndex(last - 1);
      selectWord();
      dwellJitterInjected = false;
      if (pageFailureTestDone) stage = 70;
      break;
    }
    case 70:
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      break;
    case 71:
      actionsReady();
      press(selection->touchSelectionLayout().end.hit);
      stage = 41;
      break;
    case 41:
      if (!blankDwellTestDone) {
        const auto* word = selection->navigator.getWordAt(initialIndex + 1);
        x = word->screenX + word->width / 2;
        y = renderer.getScreenHeight() - 1;
        require(y > word->screenY + word->heightOr(renderer.getLineHeight(SETTINGS.getReaderFontId())) + 8,
                "Fixture has no blank space below its last word");
        mappedInputManager.simulatorInjectTouchMove(x, y);
        blankDwellStarted = millis();
        stage = 60;
        break;
      }
      moveEndpoint(initialIndex + 1);
      break;
    case 60:
      require(selection && selection->activePageOffset_ == 0 && selection->touchPageEndIndex_ == -1,
              "Blank-space drag armed page continuation");
      if (millis() - blankDwellStarted < 1250) {
        --stage;
        break;
      }
      blankDwellTestDone = true;
      moveEndpoint(initialIndex + 1);
      stage = 42;
      break;
    case 42:
      require(selection, "Lost selector while paging");
      if (!dwellJitterInjected) {
        require(selection->touchPageEndIndex_ == initialIndex + 1, "Final word did not arm page continuation");
        const auto* word = selection->navigator.getSelected();
        // A real capacitive contact can drift into the preceding inter-word
        // gap while the user holds the final word. Stay inside the dwell slop.
        x = word->screenX - 7 - selection->touchDragOffsetX_;
        mappedInputManager.simulatorInjectTouchMove(x, y);
        dwellJitterInjected = true;
        if (pageFailureTestDone && !dwellEscapeTestDone) {
          stage = 72;
          break;
        }
        --stage;
        break;
      }
      require(selection->activePageOffset_ == 1 || selection->navigator.getCurrentFlatIndex() == initialIndex + 1,
              "Small final-word jitter cancelled the held endpoint");
      if (!pageFailureTestDone) {
        if (selection->pendingTouchPhrase_.empty()) {
          --stage;
          break;
        }
        mappedInputManager.simulatorInjectTouchRelease(x, y);
        stage = 50;
        break;
      }
      if (selection->activePageOffset_ == 0) {
        --stage;
        break;
      }
      require(selection->navigator.getCurrentFlatIndex() == 0, "Paging did not start at the first word");
      break;
    case 72:
      require(selection->navigator.getCurrentFlatIndex() == initialIndex + 1,
              "Handle dwell did not tolerate final-word jitter");
      moveEndpoint(initialIndex);
      break;
    case 73:
      require(selection->navigator.getCurrentFlatIndex() == initialIndex && selection->touchPageEndIndex_ == -1,
              "Dragging away from the final word did not cancel page continuation");
      dwellEscapeTestDone = true;
      dwellJitterInjected = false;
      moveEndpoint(initialIndex + 1);
      stage = 42;
      break;
    case 43:
      require(selection->navigator.getCurrentFlatIndex() == 0, "Stationary finger selected the whole next page");
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      break;
    case 44:
      actionsReady();
      require(selection->hasCrossPageSelection_, "Paging lost the first endpoint");
      require(selection->pendingClippingRequest_.firstPageOffset == 0 &&
                  selection->pendingClippingRequest_.lastPageOffset == 1,
              "Clipping request lost its page boundary");
      require(selection->touchSelectionLayout().start.empty(), "Off-page start handle was drawn");
      press(selection->touchSelectionLayout().end.hit);
      break;
    case 45:
      moveEndpoint(2);
      break;
    case 46:
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      break;
    case 47:
      actionsReady();
      require(selection->navigator.getLookupSelectionWordCount() == 3, "Next-page end handle did not update");
      capture("clip-actions-next-page");
      savedCrossPageRequest = selection->pendingClippingRequest_;
      press(selection->touchSelectionLayout().actions[1]);
      break;
    case 48:
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      break;
    case 49: {
      if (!reader) {
        --stage;
        break;
      }
      require(CLIPPINGS.clippingCount() == initialCount + 2, "Cross-page clipping was not saved exactly once");
      const auto* clipping = CLIPPINGS.clippingAt(initialCount + 1);
      require(clipping && clipping->endPage == clipping->startPage + 1 &&
                  clipping->startWordIndex == savedCrossPageRequest.firstPageWordOrdinal &&
                  clipping->endWordIndex == savedCrossPageRequest.lastPageWordOrdinal,
              "Saved cross-page clipping lost its endpoints");
      require(clippingHasSourceRange(*clipping), "Cross-page clipping lost its source range");
      std::string text;
      require(CLIPPINGS.readClippingText(*clipping, text) && !text.empty(), "Saved cross-page clipping has no text");
      capture("clip-actions-cross-page-saved");
      reader->openWordSelect(false);
      stage = 17;
      break;
    }
    case 50:
      actionsReady();
      press(selection->touchSelectionLayout().start.hit);
      break;
    case 51:
      moveEndpoint(initialIndex - 2);
      break;
    case 52:
      mappedInputManager.simulatorInjectTouchRelease(x, y);
      break;
    case 53:
      actionsReady();
      require(selection->pendingTouchPhrase_.empty(), "Handle edit retained stale fallback lookup text");
      require(selection->navigator.getLookupSelectionWordCount() == 4, "Fallback range did not follow handle edit");
      selection->readerPageLoad_ = originalPageLoad;
      pageFailureTestDone = true;
      mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
      break;
    case 54:
      mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Back);
      break;
    case 55:
      require(reader, "Fallback dismissal did not return to reader");
      reader->openWordSelect(false);
      stage = 40;
      break;
    case 26:
    case 27: {
      const bool followedSuggestion = stage == 28;
      if (!followedSuggestion && activityManager.isCurrentActivityNamed("DictionarySuggestions")) {
        mappedInputManager.simulatorInjectRelease(MappedInputManager::Button::Confirm);
        break;
      }
      if (!followedSuggestion && selection && selection->controller.hasFailureFeedback()) {
        const auto& lookup = selection->controller;
        require(!lookup.getLookupWord().empty(), "Lookup searched for an empty word");
        require(std::string_view(lookup.getFailureMessage()) == tr(STR_NOT_FOUND), "Fixture dictionary read failed");
        LOG_INF("SMOKE", "Fixture dictionary has no match for '%s'", lookup.getLookupWord().c_str());
      } else if (!activityManager.isCurrentActivityNamed("DictionaryDefinition")) {
        require(++dictionaryDefinitionWaitTicks <= 20, "Dictionary lookup did not finish");
        --stage;
        break;
      }
      require(CLIPPINGS.clippingCount() == initialCount + 3, "Other actions unexpectedly saved a clipping");
      return true;
    }
  }
  return false;
}
#endif
