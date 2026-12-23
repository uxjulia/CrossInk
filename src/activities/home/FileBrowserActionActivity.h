#pragma once

#include <I18n.h>

#include <optional>
#include <string>
#include <vector>

#include "../Activity.h"
#include "components/OptionPopup.h"

enum class FileBrowserAction : int {
  Delete = 0,
  PinFavorite = 1,
  UnpinFavorite = 2,
  SetSleepFolder = 3,
  ClearSleepFolder = 4,
  DeleteCache = 5,
  ToggleCompleted = 6,
  RemoveFromRecents = 7,
  DeleteStats = 8,
  ViewBookmarks = 9,
  ViewClippings = 10,
  DeleteBookmarks = 11,
  DeleteClippings = 12,
  EpubRenderMode = 13,
  ResetReaderSettings = 14,
  SendNearby = 15,
  PinBootFavorite = 16,
  UnpinBootFavorite = 17,
  Rename = 18,
  ReadingStats = 19,
  ToggleBookStatsTracking = 20,
  UploadFolderProgress = 21,
  SyncProgress = 22,
};

class FileBrowserActionActivity final : public Activity {
 public:
  struct MenuItem {
    FileBrowserAction action;
    StrId labelId;
    std::optional<StrId> valueId;
  };

  FileBrowserActionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string title,
                            std::vector<MenuItem> items, bool ignoreInitialConfirmRelease = false,
                            bool ignoreOpeningTouchRelease = true);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

#ifdef SIMULATOR
  const std::string& simulatorTitle() const { return title; }
  Rect simulatorOptionRect(const int index) const { return optionPopup.simulatorOptionRect(index); }
#endif

 private:
  void finishCancelled();

  std::string title;
  std::vector<MenuItem> items;
  std::vector<std::string> optionLabels;
  OptionPopup optionPopup;
  bool ignoreConfirmRelease = false;
  bool ignoreOpeningTouchRelease = true;
  bool ignoreTouchRelease = false;
  bool selectionMade = false;
};
