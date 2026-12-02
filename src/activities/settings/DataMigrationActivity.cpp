#include "DataMigrationActivity.h"

#include <cstdio>

#include "SilentRestart.h"

void DataMigrationActivity::choices(const char* message, StrId first, Action firstAction, StrId second,
                                    Action secondAction, bool showCounts) {
  RenderLock lock;
  const char* items[] = {I18N.get(first), I18N.get(second)};
  const int count = secondAction == Action::None ? 1 : 2;
  popup.show(
      message, items, count, 0,
      [this, firstAction, secondAction](int index) { action = index ? secondAction : firstAction; },
      showCounts ? OptionPopup::Note("", counts) : OptionPopup::Note());
  if (count == 2) popup.setPrimaryOptionIndex(1);
  popup.setCancelCallback([this, firstAction] { action = firstAction; });
  requestUpdate();
}

void DataMigrationActivity::onEnter() {
  Activity::onEnter();
  if (initial == MigrationStatus::Complete || initial == MigrationStatus::Unavailable) {
    choices(initial == MigrationStatus::Complete ? tr(STR_COMPLETE) : tr(STR_NO_FILES_FOUND), StrId::STR_CONTINUE,
            Action::Home);
  } else if (initial == MigrationStatus::Error) {
    choices(tr(STR_MIGRATION_ERROR), StrId::STR_LATER, Action::Home, StrId::STR_RETRY, Action::Start);
  } else {
    const bool resume = initial == MigrationStatus::Interrupted || initial == MigrationStatus::DeferredInterrupted;
    LOG_INF("MIGRATE", "%s migration prompt", resume ? "Resume" : "Show");
    choices(tr(STR_MIGRATION_DESCRIPTION), StrId::STR_LATER, Action::Later,
            resume ? StrId::STR_MIGRATION_RESUME : StrId::STR_START, Action::Start);
  }
}

void DataMigrationActivity::updateCounts(const MigrationProgress& progress) {
  snprintf(counts, sizeof(counts), tr(STR_MIGRATION_COUNTS_FORMAT), progress.copied, progress.kept);
}

bool DataMigrationActivity::checkpoint(void* context, const MigrationProgress& progress, const char* folder) {
  auto& self = *static_cast<DataMigrationActivity*>(context);
  const auto now = millis();
  if (self.action == Action::Pause) return false;
  if (now - self.lastPoll >= 10) {
    self.lastPoll = now;
    self.mappedInput.update();
    RenderLock lock;
    self.popup.handleInput(self.mappedInput, [] {}, true);
  }
  if (self.action == Action::Pause) return false;
  if (now - self.lastPaint >= 750) {
    self.lastPaint = now;
    RenderLock lock;
    self.updateCounts(progress);
    snprintf(self.category, sizeof(self.category), "%.60s", folder);
    self.requestUpdate(true);
  }
  return true;
}

void DataMigrationActivity::runMigration() {
  MigrationProgress progress;
  {
    RenderLock lock;
    updateCounts(progress);
  }
  choices(tr(STR_DATA_MIGRATION), StrId::STR_MIGRATION_PAUSE, Action::Pause, StrId::STR_BACK, Action::None, true);
  lastPaint = millis();
  const bool ok =
      requestUpdateAndWait() == RequestUpdateResult::Rendered && migrateLegacyStorage(progress, checkpoint, this);
  {
    RenderLock lock;
    updateCounts(progress);
    category[0] = 0;
  }
  if (ok) {
    LOG_INF("MIGRATE", "Migration complete: %u copied, %u kept", progress.copied, progress.kept);
    choices(tr(STR_COMPLETE), StrId::STR_CONTINUE, Action::Home, StrId::STR_BACK, Action::None, true);
  } else {
    const bool paused = action == Action::Pause;
    LOG_INF("MIGRATE", "%s", paused ? "Migration paused" : "Migration incomplete");
    choices(paused ? tr(STR_MIGRATION_RESUME) : tr(STR_MIGRATION_ERROR), StrId::STR_LATER, Action::Later,
            paused ? StrId::STR_MIGRATION_RESUME : StrId::STR_RETRY, Action::Start);
  }
  action = Action::None;
}

void DataMigrationActivity::loop() {
  // Consume choices on the next input frame so Start cannot also press Pause.
  if (action == Action::None) {
    RenderLock lock;
    popup.handleInput(mappedInput, [this] { requestUpdate(); }, true);
    return;
  }
  const auto selected = action;
  action = Action::None;
  if (selected == Action::Start) {
    runMigration();
  } else if (selected == Action::Later) {
    if (deferStorageMigration()) {
      choices(tr(STR_MIGRATION_LATER), StrId::STR_CONTINUE, Action::Home);
    } else {
      choices(tr(STR_MIGRATION_ERROR), StrId::STR_CONTINUE, Action::Home, StrId::STR_RETRY, Action::Later);
    }
  } else if (selected == Action::Home && !restartHomeAfterDataMigration()) {
    choices(tr(STR_MIGRATION_ERROR), StrId::STR_RETRY, Action::Home);
  }
}

void DataMigrationActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect header = UITheme::getHeaderRect(renderer, metrics.headerHeight);
  GUI.drawHeader(renderer, header, tr(STR_DATA_MIGRATION));
  if (category[0])
    renderer.drawCenteredText(UI_10_FONT_ID, header.y + header.height + metrics.verticalSpacing, category);
  popup.processRender(renderer, mappedInput);
}
