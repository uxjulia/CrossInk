#include <gtest/gtest.h>

#include <cstdint>

#include "ButtonShortcutController.h"
#include "DoublePress.h"
#include "QuickLockState.h"

TEST(QuickLockState, NeverTimeoutDoesNotSleep) {
  QuickLockState state;
  state.toggle(100U);
  EXPECT_FALSE(state.shouldSleep(100000U, 0U));
}

TEST(QuickLockState, TimeoutUsesWraparoundSafeElapsedTime) {
  QuickLockState state;
  state.toggle(UINT32_MAX - 20U);
  EXPECT_FALSE(state.shouldSleep(10U, 40U));
  EXPECT_TRUE(state.shouldSleep(25U, 40U));
}

TEST(ButtonShortcutController, QuickLockChordFiresOnceUntilFullRelease) {
  ButtonShortcutController controller;
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  EXPECT_EQ(controller.update(10U, true, true, false, false, Action::QuickLock).event, Event::QuickLockChanged);
  EXPECT_TRUE(controller.isQuickLocked());
  EXPECT_EQ(controller.update(11U, true, true, false, false, Action::QuickLock).event, Event::None);
  EXPECT_TRUE(controller.update(12U, false, false, false, false, Action::QuickLock).consumeInput);
  EXPECT_EQ(controller.update(13U, true, true, false, false, Action::QuickLock).event, Event::QuickLockChanged);
  EXPECT_FALSE(controller.isQuickLocked());
}

TEST(ButtonShortcutController, LockedStateBlocksOtherChordsAndShortPower) {
  ButtonShortcutController controller;
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  EXPECT_EQ(controller.update(10U, true, true, false, false, Action::QuickLock).event, Event::QuickLockChanged);
  controller.update(11U, false, false, false, false, Action::QuickLock);
  const auto blocked = controller.update(12U, true, true, false, false, Action::Screenshot);
  EXPECT_EQ(blocked.event, Event::None);
  EXPECT_TRUE(blocked.consumeInput);
  controller.update(13U, false, false, false, false, Action::Screenshot);
  EXPECT_EQ(controller.update(14U, false, false, true, false, Action::Screenshot).event, Event::None);
  EXPECT_TRUE(controller.isQuickLocked());
  EXPECT_EQ(controller.update(15U, true, true, false, false, Action::QuickLock).event, Event::QuickLockChanged);
  EXPECT_FALSE(controller.isQuickLocked());
}

TEST(ButtonShortcutController, ShortPowerQuickLockOnlyUnlocksOnShortPowerRelease) {
  ButtonShortcutController controller;
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  EXPECT_EQ(controller.update(10U, false, false, true, true, Action::Disabled).event, Event::QuickLockChanged);
  EXPECT_EQ(controller.quickLockTrigger(), QuickLockTrigger::ShortPower);
  EXPECT_EQ(controller.update(11U, true, true, false, false, Action::Screenshot).event, Event::None);
  controller.update(12U, false, false, false, false, Action::Screenshot);
  EXPECT_EQ(controller.update(13U, false, false, true, false, Action::Disabled).event, Event::QuickLockChanged);
  EXPECT_FALSE(controller.isQuickLocked());
}

TEST(ButtonShortcutController, LongPowerRequiresReleaseBeforeItCanUnlock) {
  ButtonShortcutController controller;

  controller.toggleQuickLock(10U, QuickLockTrigger::LongPower, true);
  EXPECT_TRUE(controller.isQuickLocked());
  EXPECT_FALSE(controller.tryUnlockLongPower(11U, true));
  EXPECT_FALSE(controller.tryUnlockLongPower(12U, false));
  EXPECT_TRUE(controller.tryUnlockLongPower(13U, true));
  EXPECT_FALSE(controller.isQuickLocked());
}

TEST(ButtonShortcutController, HomeQuickLockOnlyUnlocksWithTheMatchingHomeGesture) {
  ButtonShortcutController controller;

  constexpr QuickLockTrigger homeTriggers[] = {QuickLockTrigger::HomeTap, QuickLockTrigger::HomeDoubleTap,
                                               QuickLockTrigger::HomeLongPress};
  for (const auto trigger : homeTriggers) {
    controller.toggleQuickLock(10U, trigger);

    EXPECT_FALSE(controller.tryUnlockWithTrigger(11U, QuickLockTrigger::ShortPower));
    EXPECT_TRUE(controller.isQuickLocked());
    EXPECT_TRUE(controller.tryUnlockWithTrigger(12U, trigger));
    EXPECT_FALSE(controller.isQuickLocked());
  }
}

TEST(ButtonShortcutController, PageTurnChordEmitsPageTurn) {
  ButtonShortcutController controller;
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  EXPECT_EQ(controller.update(1U, true, true, false, false, Action::PageTurn).event, Event::PageTurn);
}

TEST(ButtonShortcutController, UpDownChordWorksWithoutTouchscreenEscapeHatch) {
  ButtonShortcutController controller;
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  const auto result = controller.updateUpDown(1U, true, true, Action::QuickActions, false);
  EXPECT_EQ(result.event, Event::ConfiguredAction);
  EXPECT_TRUE(result.consumeInput);
  EXPECT_EQ(result.action, Action::QuickActions);
}

TEST(ButtonShortcutController, IdleUpDownDoesNotPreemptReaderQuickLockUnlock) {
  ButtonShortcutController controller;
  controller.toggleQuickLock(1U, QuickLockTrigger::LongMenu);

  const auto result = controller.updateUpDown(2U, false, false, ButtonShortcutController::ChordAction::Disabled, false);

  EXPECT_EQ(result.event, ButtonShortcutController::Event::None);
  EXPECT_FALSE(result.consumeInput);
  EXPECT_TRUE(controller.isQuickLocked());
}

TEST(ButtonShortcutController, EveryChordActionConsumesBothReleaseOrders) {
  using Action = ButtonShortcutController::ChordAction;
  constexpr Action actions[] = {
      Action::Screenshot,       Action::QuickLock,          Action::Sleep,
      Action::PageTurn,         Action::ToggleBookmark,     Action::ReadingStats,
      Action::MarkFinished,     Action::ForceRefresh,       Action::ToggleFont,
      Action::ToggleGuideDots,  Action::ToggleFocusReading, Action::CyclePageTurn,
      Action::SyncProgress,     Action::FileTransfer,       Action::CalibreWireless,
      Action::JoinNetwork,      Action::CreateHotspot,      Action::ToggleDarkMode,
      Action::Footnotes,        Action::FileBrowser,        Action::CreateClipping,
      Action::LookupWord,       Action::ToggleHomeButton,   Action::QuickActions,
      Action::ToggleFrontlight, Action::ToggleTouchscreen,  Action::Library,
      Action::SelectChapter,    Action::RotateFlip,         Action::RotateCCW,
      Action::RotateCW,         Action::SearchBook,         Action::ZoomImage,
  };

  for (const auto action : actions) {
    for (const bool releasePowerFirst : {false, true}) {
      ButtonShortcutController controller;

      EXPECT_NE(controller.update(1U, true, true, false, false, action).event, ButtonShortcutController::Event::None);
      const auto firstRelease = controller.update(2U, !releasePowerFirst, releasePowerFirst, false, false, action);
      EXPECT_EQ(firstRelease.event, ButtonShortcutController::Event::None);
      EXPECT_TRUE(firstRelease.consumeInput);
      const auto secondRelease = controller.update(3U, false, false, false, false, action);
      EXPECT_EQ(secondRelease.event, ButtonShortcutController::Event::None);
      EXPECT_TRUE(secondRelease.consumeInput);
      const auto afterRelease = controller.update(4U, false, false, false, false, action);
      EXPECT_EQ(afterRelease.consumeInput, action == Action::QuickLock);
    }
  }
}

TEST(ButtonShortcutController, NavigationUpDownChordsFireOnceAndReleaseBothButtons) {
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  for (const auto action : {Action::Library, Action::SelectChapter, Action::RotateFlip, Action::RotateCCW,
                            Action::RotateCW, Action::SearchBook, Action::ZoomImage}) {
    for (const bool releaseUpFirst : {false, true}) {
      ButtonShortcutController controller;
      const auto started = controller.updateUpDown(1U, true, true, action, false);
      EXPECT_EQ(started.event, Event::ConfiguredAction);
      EXPECT_EQ(started.action, action);
      EXPECT_TRUE(started.consumeInput);

      const auto firstRelease = controller.updateUpDown(2U, !releaseUpFirst, releaseUpFirst, action, false);
      EXPECT_EQ(firstRelease.event, Event::None);
      EXPECT_TRUE(firstRelease.consumeInput);
      EXPECT_TRUE(controller.updateUpDown(3U, false, false, action, false).consumeInput);
      EXPECT_FALSE(controller.updateUpDown(4U, false, false, action, false).consumeInput);
    }
  }
}

TEST(ButtonShortcutController, ModalConsumesPowerUpChordThroughBothReleases) {
  ButtonShortcutController controller;
  using Action = ButtonShortcutController::ChordAction;

  const auto started = controller.update(1U, true, true, false, false, Action::QuickLock, true);
  EXPECT_EQ(started.event, ButtonShortcutController::Event::None);
  EXPECT_TRUE(started.consumeInput);
  EXPECT_FALSE(controller.isQuickLocked());
  EXPECT_TRUE(controller.update(2U, false, true, false, false, Action::QuickLock, true).consumeInput);
  EXPECT_TRUE(controller.update(3U, false, false, false, false, Action::QuickLock, true).consumeInput);
  EXPECT_FALSE(controller.update(4U, false, false, false, false, Action::QuickLock, false).consumeInput);
}

TEST(ButtonShortcutController, ModalConsumesPowerDownScreenshotChordThroughBothReleaseOrders) {
  for (const bool releasePowerFirst : {false, true}) {
    ButtonShortcutController controller;
    const auto started = controller.updatePowerDown(true, true, true);
    EXPECT_EQ(started.event, ButtonShortcutController::Event::None);
    EXPECT_TRUE(started.consumeInput);
    EXPECT_TRUE(controller.updatePowerDown(!releasePowerFirst, releasePowerFirst, true).consumeInput);
    EXPECT_TRUE(controller.updatePowerDown(false, false, true).consumeInput);
    EXPECT_FALSE(controller.updatePowerDown(false, false, false).consumeInput);
  }
}

TEST(ButtonShortcutController, QuickLockConsumesPowerDownScreenshotChord) {
  ButtonShortcutController controller;
  controller.toggleQuickLock(1U, QuickLockTrigger::ShortPower);

  const auto result = controller.updatePowerDown(true, true, true);

  EXPECT_EQ(result.event, ButtonShortcutController::Event::None);
  EXPECT_TRUE(result.consumeInput);
  EXPECT_TRUE(controller.isQuickLocked());
}

TEST(ButtonShortcutController, ModalConsumesUpDownChordThroughBothReleaseOrders) {
  using Action = ButtonShortcutController::ChordAction;

  for (const bool releaseUpFirst : {false, true}) {
    ButtonShortcutController controller;
    const auto started = controller.updateUpDown(1U, true, true, Action::QuickActions, false, true);
    EXPECT_EQ(started.event, ButtonShortcutController::Event::None);
    EXPECT_TRUE(started.consumeInput);
    EXPECT_TRUE(
        controller.updateUpDown(2U, !releaseUpFirst, releaseUpFirst, Action::QuickActions, false, true).consumeInput);
    EXPECT_TRUE(controller.updateUpDown(3U, false, false, Action::QuickActions, false, true).consumeInput);
    EXPECT_FALSE(controller.updateUpDown(4U, false, false, Action::QuickActions, false, false).consumeInput);
  }
}

TEST(ButtonShortcutController, DisabledTouchRecoveryOverridesConfiguredChordUntilBothButtonsRelease) {
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  for (const auto action : {Action::Disabled, Action::RotateFlip, Action::ToggleTouchscreen}) {
    for (const bool releaseUpFirst : {false, true}) {
      ButtonShortcutController controller;
      const auto opened = controller.updateUpDown(1U, true, true, action, true);
      EXPECT_EQ(opened.event, Event::TouchscreenEscapeHatch);
      EXPECT_TRUE(opened.consumeInput);
      EXPECT_EQ(controller.updateUpDown(2U, true, true, action, true).event, Event::None);
      const auto firstRelease = controller.updateUpDown(3U, !releaseUpFirst, releaseUpFirst, action, true);
      EXPECT_EQ(firstRelease.event, Event::None);
      EXPECT_TRUE(firstRelease.consumeInput);
      EXPECT_TRUE(controller.updateUpDown(4U, false, false, action, true).consumeInput);
      EXPECT_FALSE(controller.updateUpDown(5U, false, false, action, false).consumeInput);
      EXPECT_EQ(controller.updateUpDown(6U, true, true, action, true).event, Event::TouchscreenEscapeHatch);
    }
  }
}

TEST(ButtonShortcutController, ModalAndQuickLockBlockDisabledTouchRecovery) {
  using Action = ButtonShortcutController::ChordAction;
  using Event = ButtonShortcutController::Event;

  ButtonShortcutController modalController;
  const auto modal = modalController.updateUpDown(1U, true, true, Action::RotateFlip, true, true);
  EXPECT_EQ(modal.event, Event::None);
  EXPECT_TRUE(modal.consumeInput);

  ButtonShortcutController lockedController;
  lockedController.toggleQuickLock(1U, QuickLockTrigger::ShortPower);
  const auto locked = lockedController.updateUpDown(2U, true, true, Action::RotateFlip, true);
  EXPECT_EQ(locked.event, Event::None);
  EXPECT_TRUE(locked.consumeInput);
  EXPECT_TRUE(lockedController.isQuickLocked());
}

TEST(DoublePress, SingleFiresOnceAfterWindowIncludingClockWrap) {
  DoublePress clicks;
  using Event = DoublePress::Event;
  constexpr uint32_t first = UINT32_MAX - 100;
  EXPECT_EQ(clicks.update(first, false, true), Event::None);
  EXPECT_EQ(clicks.update(first + 219, false, false), Event::None);
  EXPECT_EQ(clicks.update(first + 220, false, false), Event::Single);
  EXPECT_EQ(clicks.update(first + 221, false, false), Event::None);
}

TEST(DoublePress, SecondPressInWindowCanReleaseAfterWindow) {
  DoublePress clicks;
  using Event = DoublePress::Event;
  EXPECT_EQ(clicks.update(1000, false, true), Event::None);
  EXPECT_EQ(clicks.update(1219, true, false), Event::None);
  EXPECT_EQ(clicks.update(1230, true, false), Event::None);
  EXPECT_EQ(clicks.update(1350, false, true), Event::Double);
  EXPECT_EQ(clicks.update(1650, false, false), Event::None);
}

TEST(DoublePress, JustOutsideWindowIsTwoSinglesAndCancelDropsPending) {
  DoublePress clicks;
  using Event = DoublePress::Event;
  EXPECT_EQ(clicks.update(1000, false, true), Event::None);
  EXPECT_EQ(clicks.update(1220, true, false), Event::None);
  EXPECT_EQ(clicks.update(1230, false, true), Event::Single);
  EXPECT_EQ(clicks.update(1450, false, false), Event::Single);
  EXPECT_EQ(clicks.update(2000, false, true), Event::None);
  EXPECT_EQ(clicks.update(2100, true, false), Event::None);
  clicks.reset();  // A hold, chord, or context change invalidates both taps.
  EXPECT_EQ(clicks.update(2400, false, false), Event::None);
}

TEST(DoublePress, QuickLockOnlyAcceptsMatchingDoublePressTrigger) {
  ButtonShortcutController controller;
  controller.toggleQuickLock(100, QuickLockTrigger::SideDownDouble);
  EXPECT_FALSE(controller.tryUnlockWithTrigger(200, QuickLockTrigger::SideDownShort));
  EXPECT_FALSE(controller.tryUnlockWithTrigger(200, QuickLockTrigger::SideUpDouble));
  EXPECT_TRUE(controller.tryUnlockWithTrigger(200, QuickLockTrigger::SideDownDouble));
}

TEST(ButtonPressTiming, DefaultsPreserveDistinctExistingDurations) {
  using namespace ButtonPressTiming;
  EXPECT_EQ(LONG.effective(0, READER_LONG_MS), 600);
  EXPECT_EQ(LONG.effective(0, POWER_LONG_MS), 400);
  EXPECT_EQ(LONG.effective(0, BACK_LONG_MS), 1000);
  EXPECT_EQ(DOUBLE.effective(0, DOUBLE_MS), 220);
  EXPECT_EQ(DOUBLE.effective(0, HOME_DOUBLE_MS), 300);
  EXPECT_EQ(LONG.effective(250, BACK_LONG_MS), 250);
  EXPECT_EQ(LONG.effective(1200, POWER_LONG_MS), 1200);
  EXPECT_EQ(DOUBLE.effective(150, HOME_DOUBLE_MS), 150);
  EXPECT_EQ(DOUBLE.normalize(100), 0);
  EXPECT_EQ(DOUBLE.normalize(140), 0);
  EXPECT_EQ(DOUBLE.normalize(220), 220);
}

TEST(ButtonPressTiming, SliderNotchesRoundTripAndRejectInvalidValues) {
  for (const auto range : {ButtonPressTiming::LONG, ButtonPressTiming::DOUBLE}) {
    EXPECT_EQ(range.value(0), range.min);
    EXPECT_EQ(range.value(range.maxIndex()), range.max);
    EXPECT_EQ(range.value(range.defaultIndex()), 0);
    EXPECT_EQ(range.value(range.defaultIndex() + 1), range.primaryDefault);
    for (int i = 0; i <= range.maxIndex(); ++i) EXPECT_EQ(range.index(range.value(i)), i);
    for (int invalid : {-1, 1, range.min - 1, range.min + 1, range.max + 1, 65536}) {
      EXPECT_EQ(range.normalize(invalid), 0);
      EXPECT_EQ(range.index(invalid), range.defaultIndex());
    }
  }
}

TEST(DoublePress, CustomWindowControlsBothSingleDeadlineAndSecondPress) {
  using Event = DoublePress::Event;
  for (const uint32_t window : {150u, 500u}) {
    DoublePress clicks;
    EXPECT_EQ(clicks.update(1000, false, true, window), Event::None);
    EXPECT_EQ(clicks.update(1000 + window - 1, false, false, window), Event::None);
    EXPECT_EQ(clicks.update(1000 + window, false, false, window), Event::Single);
    EXPECT_EQ(clicks.update(1001 + window, false, false, window), Event::None);
    EXPECT_EQ(clicks.update(3000, false, true, window), Event::None);
    EXPECT_EQ(clicks.update(3000 + window - 1, true, false, window), Event::None);
    EXPECT_EQ(clicks.update(3000 + window + 80, false, true, window), Event::Double);
    EXPECT_EQ(clicks.update(5000, false, true, window), Event::None);
    EXPECT_EQ(clicks.update(5000 + window, true, false, window), Event::None);
    EXPECT_EQ(clicks.update(5000 + window + 50, false, true, window), Event::Single);
    EXPECT_EQ(clicks.update(5000 + window * 2 + 50, false, false, window), Event::Single);
  }
}
