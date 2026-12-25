#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "../Activity.h"
#include "BookSearchSelection.h"
#include "BookTextScanner.h"
#include "components/themes/BaseTheme.h"
#include "util/ButtonNavigator.h"

class Epub;

// Searches every chapter for one word or phrase, showing a progress bar, then
// lists the matches. Choosing one returns a BookmarkResult the reader jumps
// to, and fills `selectionOut` (if given) with the list itself so Back from
// the jump can show the same results again without searching a second time.
// If `selectionOut` already holds a list when this opens, that list is shown
// again (selection on `selectionOut->selected`) without searching.
class BookSearchActivity final : public Activity {
 public:
  BookSearchActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::shared_ptr<Epub> epub,
                     std::string query, BookSearchSelection* selectionOut = nullptr);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool skipLoopDelay() override { return state == State::Searching; }
  bool isReaderActivity() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return true; }

 private:
  enum class State : uint8_t { Searching, Results, Failed };

  void restoreList();
  void searchNextChapter();
  void drawProgress(bool force);
  void finishSearch();
  void cancel();
  void selectResult();
  const char* chapterTitle(int16_t tocIndex);

  static void provideRow(void* user, uint16_t index, freeink::ui::ListItem& item);
  static void listScreen(freeink::ui::FreeInkApp<20, 4>::ScreenType& screen, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  void buildListScreen(freeink::ui::FreeInkApp<20, 4>::ScreenType& screen);

  std::shared_ptr<Epub> epub;
  std::string query;
  BookSearchSelection* selectionOut = nullptr;  // owned by the reader, outlives this activity
  BookTextScanner scanner;
  std::atomic<State> state{State::Searching};
  int nextSpine = 0;
  int spineCount = 0;
  size_t bookSize = 0;
  uint32_t scannedSize = 0;
  Rect popupRect{};
  bool popupShown = false;
  int lastDrawnPercent = -1;
  uint32_t lastDrawMs = 0;

  struct Title {
    int16_t index = -1;
    char title[62] = {};
  };
  std::array<Title, 8> titles;
  char rowValue[8] = {};
  char headerSubtitle[40] = {};

  int selectedIndex = 0;
  int topIndex = 0;
  int visibleRows = 1;
  ButtonNavigator buttonNavigator;
  using UiApp = freeink::ui::FreeInkApp<20, 4>;
  freeink::ui::GfxRendererTarget uiTarget;
  UiApp app;
  std::atomic<bool> uiReady{false};
};
