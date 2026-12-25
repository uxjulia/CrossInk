#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "GfxRenderer.h"
#include "MappedInputManager.h"
#include "activities/reader/BookLoadingFeedback.h"
#include "util/QuickLockTrigger.h"
#include "util/ScreenshotInfo.h"
#include "util/SideShortcutRouting.h"

#ifndef portMUX_INITIALIZER_UNLOCKED
struct portMUX_TYPE {};
#define portMUX_INITIALIZER_UNLOCKED \
  {                                  \
  }
#endif

enum class SleepTrigger : uint8_t { PowerButton, Timeout, CableBoot };

struct SleepRequest {
  SleepTrigger trigger = SleepTrigger::PowerButton;
  bool hasSavedPage = false;

  bool isCableBoot() const { return trigger == SleepTrigger::CableBoot; }
  bool allowsTimeoutQuickResume() const { return trigger == SleepTrigger::Timeout || hasSavedPage; }
};

struct SleepSyncBook {
  std::string path;
  bool progressSafe = false;
  bool pluginJoinAttempted = false;
};

enum class StrId : uint16_t;

class Activity;    // forward declaration
class RenderLock;  // forward declaration
class ChargingBookPreparation;

#if CROSSINK_APP_CAP_TOUCH
struct LiveLightSwipeState {
  Activity* owner = nullptr;
  bool tracking = false;
  bool active = false;
  bool blocked = false;
  bool changed = false;
  bool initialOn = false;
  uint8_t action = 0;
  int startX = 0;
  int startY = 0;
  int firstX = 0;
  int firstY = 0;
  int secondX = 0;
  int secondY = 0;
  int direction = 0;
  int movementSign = 0;
  bool vertical = false;
  uint8_t initialValue = 0;
};
#endif

enum class RequestUpdateResult { Rendered, Rejected };
enum class HomeMenuItem { NONE, FILE_BROWSER, LIBRARY, FILE_TRANSFER, SETTINGS_MENU, PLUGINS };

/**
 * ActivityManager
 *
 * This mirrors the same concept of Activity in Android, where an activity represents a single screen of the UI. The
 * manager is responsible for launching activities, and ensuring that only one activity is active at a time.
 *
 * It also provides a stack mechanism to allow activities to launch sub-activities and get back the results when the
 * sub-activity is done. For example, the WebServer activity can launch a WifiSelect activity to let the user choose a
 * wifi network, and get back the selected network when the user is done.
 *
 * Main differences from Android's ActivityManager:
 * - No onPause/onResume, since we don't have a concept of background activities
 * - onActivityResult is implemented via a callback instead of a separate method, for simplicity
 */
class ActivityManager {
  friend class RenderLock;

 protected:
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
  std::vector<std::unique_ptr<Activity>> stackActivities;
  std::unique_ptr<Activity> currentActivity;
#if CROSSINK_APP_CAP_TOUCH
  LiveLightSwipeState edgeLightSwipe;
  LiveLightSwipeState twoFingerLightSwipe;
#endif

  void exitActivity(const RenderLock& lock);
  // Apply navigation and render requests without polling the outgoing activity.
  void processPendingActivities();
  bool prepareSleepPlugins(bool quickResume, bool fromReaderOrHome, bool& attemptedJoin);

  // Pending activity to be launched on next loop iteration
  std::unique_ptr<Activity> pendingActivity;
  enum class PendingAction { None, Push, Pop, Replace };
  PendingAction pendingAction = PendingAction::None;
  // Set once What's New has entered this boot, so a dismissal whose save failed doesn't re-show it.
  bool releaseNotesShown = false;
#if CROSSPOINT_DESSEN_APPS
  // Never re-enter a third-party launcher's code immediately after crash recovery.
  bool skipCustomHomeAfterCrash = false;
#endif
  // Set when an overlay is closed specifically to hand control back to the
  // reader's menu. It must wait until the reader is current again.
  int16_t pendingReaderMenuAction = -1;
  // Launched by replaceAfterReturn() after the requesting activity has popped.
  std::unique_ptr<Activity> afterReturnActivity;
  // Compared only while the owner is still alive; once it is destroyed the
  // flag below decides, so a reused address can never stand in for it.
  const Activity* afterReturnOwner = nullptr;
  bool afterReturnOwnerExited = false;
  // Target reader retained underneath nested screens while Home/Reader cancels
  // each child through the ordinary activity-result path.
  Activity* pendingHomeReaderTarget = nullptr;

  // A one-shot Home selection to restore after Settings replaces Home. This
  // is intentionally not persisted as recent-book order.
  std::string preferredHomeBookPath;
  bool returningHomeThroughSettings = false;

  // Task to render and display the activity
  TaskHandle_t renderTaskHandle = nullptr;
#if !defined(SIMULATOR) && configNUM_CORES > 1
  // Protected by RenderLock. The worker owns no Activity or book pointer.
  TaskHandle_t chapterTask = nullptr;
  void chapterTaskLoop();
#endif
  void runIdleRender();
  bool hasReaderRenderStack = false;
  enum RenderWork : uint8_t { FullRender = 1, IdleRender = 2, IdleChapter = 4 };
  std::atomic<uint8_t> queuedRenderWork{0};
  void notifyRenderTask(RenderWork work);
  // Guarded by RenderLock. Entry may explicitly render a ready loading screen
  // with requestUpdateAndWait(), but stale/asynchronous notifications must wait.
  bool enteringActivity = false;
  bool entryRenderRequested = false;
#if CROSSINK_APP_CAP_TOUCH
  bool touchHardwareAvailable = false;
#endif
  void enterCurrentActivity();
  static void renderTaskTrampoline(void* param);
  [[noreturn]] virtual void renderTaskLoop();

  // Set by requestUpdateAndWait(); read and cleared by the render task after render completes.
  // Note: only one waiting task is supported at a time
  TaskHandle_t waitingTaskHandle = nullptr;
  portMUX_TYPE renderStateMux = portMUX_INITIALIZER_UNLOCKED;

  // Mutex to protect rendering operations from race conditions
  // Must only be used via RenderLock
  SemaphoreHandle_t renderingMutex = nullptr;

  // Whether to trigger a render after the current loop()
  // This variable must only be set by the main loop, to avoid race conditions
  std::atomic<bool> requestedUpdate{false};
  // A popped full-screen child leaves its pixels in the framebuffer until the
  // restored activity renders. Partial-screen overlays must not preserve that
  // stale child as their backdrop.
  std::atomic<bool> restoredActivityNeedsRender{false};

  Activity* findEpubReader() const;
  bool handleHomeReaderShortcut();
  bool continueHomeReaderUnwind();
  bool handleGlobalHomeGesture();

 public:
  explicit ActivityManager(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : renderer(renderer), mappedInput(mappedInput), renderingMutex(xSemaphoreCreateMutex()) {
    assert(renderingMutex != nullptr);
    stackActivities.reserve(10);
  }
  ~ActivityManager() { assert(false); /* should never be called */ };

  // Scalable-font rasterization also uses the S3 render task stack.
  static constexpr uint32_t ReaderRenderStackBytes = FREEINK_MCU_S3 ? 24576 : 16384;
  void begin(uint32_t renderTaskStackBytes = ReaderRenderStackBytes);
  void loop(bool isolatedInput = false);
  bool paintUsableBootScreen();

  // Will replace currentActivity and drop all activities on stack
  void replaceActivity(std::unique_ptr<Activity>&& newActivity);

  // goTo... functions are convenient wrapper for replaceActivity()
  bool goToFileTransfer(std::string returnBookPath = {});
  static void goToCalibreWireless(const std::string& returnBookPath = {});
  static void goToJoinNetworkFileTransfer(const std::string& returnBookPath = {});
  static void goToHotspotFileTransfer(const std::string& returnBookPath = {});
  void goToUsbDrive();
  bool resumeFileTransferFromNetworkBoot(uint32_t payload);
  void goToNearbyStatsSync();
  bool goToNearbyBookSend(std::string path, bool returnToReader);
  void goToNearbyBookReceive();
  bool goToSettings(bool dismissOnUpSwipe = false, bool openLanguageDownloads = false,
                    bool touchscreenRecovery = false);
  void markReleaseNotesShown() { releaseNotesShown = true; }
  bool goToFileBrowser(std::string path = {});
  bool goToLibrary();
  bool goToBrowser();
  bool goToPlugins(bool networkBootReady = false);
  bool goToOpdsServer(uint32_t serverIndex, bool networkBootReady = false);
  bool goToReader(std::string path, bool suppressBackRelease = false, bool allowFastInitialRefresh = false,
                  bool cleanImageBaseOnEntry = false, ReaderOpeningNotice notice = ReaderOpeningNotice::Delayed,
                  bool fromBookSelection = false);
  void goToSelectedBook(std::string path);
  void goToReaderAndRunMenuAction(std::string path, uint8_t action);
  // Returns true only when sleep rendered a known complete B/W frame.
  bool goToSleep(SleepRequest request = {}, ChargingBookPreparation* preparation = nullptr,
                 SleepSyncBook* syncBook = nullptr, void (*beforePreparation)(const SleepSyncBook&) = nullptr);
  void goToBoot(bool resumingEpub);
  void goToFullScreenMessage(StrId title, StrId message);
  void goToCrashReport();
  void goHome(HomeMenuItem initialMenuItem = HomeMenuItem::NONE,
              HalDisplay::RefreshMode initialRefreshMode = HalDisplay::FAST_REFRESH, bool forceDefaultHome = false);

  // This will move current activity to stack instead of deleting it
  void pushActivity(std::unique_ptr<Activity>&& activity);

  // Replace the whole stack with `activity` once the current activity has
  // finished and its parent's result handler has run. Lets a nested screen
  // start a full-stack flow without skipping the parent's own cleanup.
  void replaceAfterReturn(std::unique_ptr<Activity>&& activity);
  // A parent's result handler can skip reopening its own UI when the whole
  // stack is about to be replaced anyway.
  bool hasDeferredReplace() const { return afterReturnActivity != nullptr; }

  // Remove the currentActivity, returning the last one on stack
  // Note: if popActivity() on last activity on the stack, we will goHome()
  void popActivity();

  bool preventAutoSleep() const;
  bool requiresExclusiveStorageLoop() const;
  // The active activity has an open modal that owns all global shortcuts and
  // gestures until it is dismissed.
  bool blocksGlobalInput() const;
  SideShortcutRouting::Context sideShortcutContext(bool enabled) const;
  const Activity* inputActivity() const { return currentActivity.get(); }
  bool isHomeActivity() const;
  bool canSyncOpenEpubOverUsb() const;
  bool closeOpenEpubForUsbSync(std::string& path);
  bool isReaderActivity() const;
  bool openReaderSettingsForTouchscreenEscapeHatch();
  bool handleHomeButtonBackOrHome();
  bool openReaderMenuFromShortcut();
  bool handleShortcutAction(uint8_t action, bool fromTouch = false);
  bool hasActivityNamed(const char* activityName) const;
#ifdef SIMULATOR
  bool isCurrentActivityNamed(const char* activityName) const;
  Activity* simulatorCurrentActivity() const { return currentActivity.get(); }
#endif
  bool isCurrentActivity(const Activity* activity) const { return currentActivity.get() == activity; }
  bool canSnapshotForSleepOverlay() const;
  bool canUpdateBackdropInPlace() const {
    return !restoredActivityNeedsRender && !requestedUpdate && !(queuedRenderWork.load() & FullRender);
  }
  bool requestManualReaderRefresh();
  bool handleShortcutAction(CrossPointSettings::SHORT_PWRBTN action);
  bool handleQuickLockUnlock(QuickLockTrigger trigger);
  void persistGlobalSettings();
  bool beginGlobalSettingsEdit();
  void endGlobalSettingsEdit();
  void notifyInputLockChanged(bool locked);
  void notifyUserInput();
  bool skipLoopDelay() const;
  uint8_t inputPollDelayMs() const;
  std::string getCurrentBookPath() const;
  ScreenshotInfo getScreenshotInfo() const;

  // If immediate is true, the update will be triggered immediately.
  // Otherwise, it will be deferred until the end of the current loop iteration.
  void requestUpdate(bool immediate = false);
  void requestIdleRender(bool allowChapterWorker);

  // Main-loop only, without RenderLock: restore the reader pixels covered by
  // a dismissed popup inside a partial-screen overlay.
  bool restoreBackdropBehindCurrentOverlay();

  // Trigger a render and block until it completes.
  // Returns Rejected when a synchronous render would be unsafe, such as from the render task,
  // while another task is already waiting, or while holding a RenderLock.
  RequestUpdateResult requestUpdateAndWait();
};

extern ActivityManager activityManager;  // singleton, to be defined in main.cpp
