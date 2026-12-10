#pragma once

#include <HalClock.h>

#include <string>

#include "../Activity.h"
#include "BookReadingStats.h"
#include "BookStatsView.h"
#include "GlobalReadingStats.h"

class BookStatsActivity final : public Activity {
#ifdef SIMULATOR
  friend struct EpubReaderCompletionSmokeTest;
#endif
  enum class Page : uint8_t { PerBook, ThisDevice, AllDevices, EditDates };

  std::string bookTitle;
  std::string bookCachePath;
  std::string syncBookPath;  // the book, for the sync pending-push list; empty when unknown
  BookReadingStats stats;
  bool savedCompleted = false;  // finished state last written, to spot a change on save
  GlobalReadingStats globalStats;
  GlobalReadingStats allDevicesStats;
  DailyReadingStats::Summary dailySummary;
  bool showAllDevicesStats = false;
  bool returnToHomeOnExit = false;
  float progressPercent = -1.0f;
  bool hasEstimatedTimeLeft = false;
  uint32_t estimatedTimeLeftSeconds = 0;
  uint32_t estimatedReadingSpeed = 0;
  GfxRenderer::Orientation previousOrientation = GfxRenderer::Orientation::Portrait;
  Page page = Page::PerBook;
  int selectedEditField = 0;
  bool didChangeStats = false;
  BookReadingStats dateEditStatsSnapshot;
  GlobalReadingStats dateEditGlobalStatsSnapshot;
  bool dateEditSnapshotValid = false;
  bool didChangeStatsBeforeDateEdit = false;
  bool ignoreInitialBackRelease = false;
  bool ignoreInitialConfirmRelease = false;
  bool ignoreInitialPowerRelease = false;

  bool hasEditableBook() const { return !bookCachePath.empty() && halClock.isAvailable(); }
  static bool usesNoRtcSingleScreenLayout() { return !halClock.isAvailable(); }
  void refreshAllDevicesStats();
  void loadDailySummary();
  void saveStats();
  void beginDateEditing();
  void finishDateEditing(bool saveChanges);
  void cycleEditField();
  void adjustSelectedDateField(int delta);
  void applyCompletedState(bool completed);
  ReadingStatsDate defaultDateForField(bool finishedField) const;
  void clearEditedDate(bool finishedField);
  static bool shouldClearDateOnAdjust(const ReadingStatsDate& date, bool finishedField, int fieldIndex, int delta);
  void normalizeEditedDates(const bool editedFinishedField);
  void exitStatsActivity();
  bool showPreviousStatsPage();
  bool showNextStatsPage();
  bool selectEditFieldFromTouchTarget(int touchTarget);
  // "This Device" totals sync from here; needs a configured sync account.
  bool canSyncReadingStats() const;
  void startSyncReadingStats();

 public:
  // The book these stats belong to, so date edits are queued for the next sync.
  void setSyncBookPath(std::string path) { syncBookPath = std::move(path); }
  void setEstimatedReadingSpeed(uint32_t wpm) { estimatedReadingSpeed = wpm; }
  BookStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& title,
                    const std::string& bookCachePath, const BookReadingStats& stats, float progressPercent,
                    bool hasEstimatedTimeLeft, uint32_t estimatedTimeLeftSeconds, const GlobalReadingStats& globalStats,
                    bool returnToHomeOnExit = false);
  BookStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& title,
                    const std::string& bookCachePath, const BookReadingStats& stats, float progressPercent,
                    bool hasEstimatedTimeLeft, uint32_t estimatedTimeLeftSeconds, const GlobalReadingStats& globalStats,
                    const GlobalReadingStats& allDevicesStats, bool returnToHomeOnExit = false);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool allowPowerAsConfirmInReaderMode() const override { return true; }
};
