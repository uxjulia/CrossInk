#pragma once
#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "util/StorageMigration.h"

class DataMigrationActivity final : public Activity {
 public:
  DataMigrationActivity(GfxRenderer& renderer, MappedInputManager& input, MigrationStatus status)
      : Activity("DataMigration", renderer, input), initial(status) {}
  void onEnter() override;
  void loop() override;
  bool preventAutoSleep() override { return action != Action::None; }
  bool isUsableBootScreen() const override { return initial != MigrationStatus::Error; }
  bool blocksGlobalInput() const override { return true; }
  bool allowGlobalHomeGesture() const override { return false; }
  void render(RenderLock&& lock) override;

 private:
  enum class Action { None, Start, Later, Home, Pause };
  void choices(const char* message, StrId first, Action firstAction, StrId second = StrId::STR_BACK,
               Action secondAction = Action::None, bool showCounts = false);
  void runMigration();
  static bool checkpoint(void* context, const MigrationProgress& progress, const char* folder);
  void updateCounts(const MigrationProgress& progress);
  MigrationStatus initial;
  Action action = Action::None;
  OptionPopup popup;
  char counts[96]{};
  char category[64]{};
  unsigned long lastPaint = 0;
  unsigned long lastPoll = 0;
};
