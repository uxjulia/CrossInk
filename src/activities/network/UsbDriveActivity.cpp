#include "UsbDriveActivity.h"

#include <Arduino.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <SdCardFontSystem.h>

#include "FilenameFontSystem.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/boot_sleep/ImageFolderIndex.h"
#include "components/CompactHeader.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/SdDebugLog.h"

void UsbDriveActivity::onEnter() {
  Activity::onEnter();
  state = State::Unsupported;
  preparing = true;
  startFailed = false;
  restartRequested = false;
  forcedDisconnectRequested = false;
  hostWaitStartedAt = 0;
  startFailureStartedAt = 0;
  forcedDisconnectRequestedAt = 0;
#if FREEINK_DEVICE_PICCO && !defined(SIMULATOR)
  unplugDetector = {};
#endif

  // Paint the instruction screen before detaching the filesystem and exposing
  // its block device to the host. The two operations must never overlap.
  requestUpdateAndWait();
  {
    RenderLock lock(*this);
    filenameFontSystem.suspend(renderer);
  }
  SdDebugLog::beforeUsbDrive();
#ifndef SIMULATOR
  // The host can replace fonts without going through firmware file APIs.
  sdFontSystem.markRegistryDirty();
  // Invalidate while FAT is still mounted. USB writes bypass firmware hooks,
  // and endUsbDrive() leaves the filesystem detached until the reboot.
  ImageFolderIndex::invalidate();
  if (!Storage.beginUsbDrive()) {
    LOG_ERR("USB", "Unable to start USB Drive");
    preparing = false;
    startFailed = true;
    state = State::IoError;
    startFailureStartedAt = millis();
    requestUpdate();
    return;
  }

#endif
  preparing = false;
  state = State::WaitingForHost;
  hostWaitStartedAt = millis();
  requestUpdate();
}

void UsbDriveActivity::onExit() {
  library::invalidateLibraryIndex();
#ifndef SIMULATOR
  if (!restartRequested) Storage.endUsbDrive();
#endif
  filenameFontSystem.resume();
  Activity::onExit();
}

void UsbDriveActivity::loop() {
#ifndef SIMULATOR
  if (!startFailed) {
    const auto storageState = Storage.usbDriveState();
    const State nextState = static_cast<State>(storageState);
    if (nextState != state) {
      const bool messageChanged = state != State::Connected || nextState != State::Accessed;
      state = nextState;
      if (messageChanged) requestUpdate();
    }
  }
#endif

#if FREEINK_DEVICE_PICCO && !defined(SIMULATOR)
  // TinyUSB can remain mounted after unplugging a battery-powered S3.
  // Suspend alone also happens on a sleeping host; check the input rail instead.
  const bool hostOwnsStorage = state == State::Connected || state == State::Accessed;
  if (!forcedDisconnectRequested && (state == State::WaitingForHost || hostOwnsStorage)) {
    const auto now = static_cast<uint32_t>(millis());
    if (unplugDetector.sampleDue(now)) {
      bool present = false;
      const bool known = gpio.readUsbInputPower(present);
      if (unplugDetector.observe(now, known, present) && hostOwnsStorage) {
        LOG_INF("USB", "USB Drive cable removed; draining storage");
        restartToHome();
        return;
      }
    }
  }
#endif

  if (state == State::WaitingForHost && millis() - hostWaitStartedAt >= HOST_WAIT_TIMEOUT_MS) {
    LOG_INF("USB", "USB Drive host wait timed out");
    restartToHome();
    return;
  }

  if (startFailed && millis() - startFailureStartedAt >= START_FAILURE_TIMEOUT_MS) {
    LOG_INF("USB", "USB Drive startup failure timed out");
    restartToHome();
    return;
  }

  if (forcedDisconnectRequested) {
    if (millis() - forcedDisconnectRequestedAt >= FORCED_DISCONNECT_TIMEOUT_MS) {
      LOG_ERR("USB", "USB Drive host disconnect grace period ended; draining storage");
      restartToHome();
    }
    return;
  }

  if (!startFailed && state == State::IoError) {
    forcedDisconnectRequested = true;
    forcedDisconnectRequestedAt = millis();
    LOG_ERR("USB", "USB Drive I/O error; disconnecting host");
#ifndef SIMULATOR
    if (!Storage.disconnectUsbDriveHost()) {
      LOG_ERR("USB", "Unable to request USB Drive host disconnect");
    }
#endif
    return;
  }

  const bool canExitWithInput = state == State::WaitingForHost || state == State::IoError;
  if (canExitWithInput) {
    if (TouchHeaderBackButton::wasTapped(mappedInput, renderer) ||
        mappedInput.wasPressed(MappedInputManager::Button::Back) ||
        mappedInput.wasPressed(MappedInputManager::Button::Power) || mappedInput.wasHomeGesture()) {
      restartToHome();
      return;
    }
    if (state == State::WaitingForHost) return;
  }

  if (state == State::Ejected || state == State::Disconnected || state == State::Unsupported) {
    restartToHome();
  }
}

void UsbDriveActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const char* title = tr(STR_USB_DRIVE);
  const bool canExitWithInput = state == State::WaitingForHost || state == State::IoError;
  if (mappedInput.hasTouchHardware() && canExitWithInput) {
    TouchHeaderBackButton::drawCompact(renderer, title);
  } else {
    CompactHeader::drawTitle(renderer, title);
  }

  if (preparing) {
    renderMessage(tr(STR_USB_DRIVE_PREPARING), tr(STR_USB_DRIVE_EJECT_HINT));
  } else if (forcedDisconnectRequested) {
    renderMessage(tr(STR_USB_DRIVE_ERROR));
  } else
    switch (state) {
      case State::WaitingForHost:
        renderMessage(tr(STR_USB_DRIVE_WAITING));
        break;
      case State::Connected:
      case State::Accessed:
        renderMessage(tr(STR_USB_DRIVE_CONNECTED), tr(STR_USB_DRIVE_EJECT_HINT));
        break;
      case State::IoError:
        renderMessage(startFailed ? tr(STR_USB_DRIVE_START_ERROR) : tr(STR_USB_DRIVE_ERROR));
        break;
      case State::Ejected:
      case State::Disconnected:
      case State::Unsupported:
        break;
    }

  if (state == State::WaitingForHost || state == State::IoError) {
    const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(screenTransitionRefresh.modeFor(0));
}

void UsbDriveActivity::renderMessage(const char* message, const char* detail) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const Rect textArea{safe.x + metrics.contentSidePadding, safe.y, safe.width - metrics.contentSidePadding * 2,
                      safe.height};
  int y = safe.y + safe.height / 2 - renderer.getLineHeight(UI_10_FONT_ID);
  y += UITheme::drawCenteredWrappedText(renderer, textArea, UI_10_FONT_ID, y, message, 2, true, EpdFontFamily::BOLD);
  if (detail) {
    y += metrics.verticalSpacing;
    UITheme::drawCenteredWrappedText(renderer, textArea, UI_10_FONT_ID, y, detail, 3);
  }
}

void UsbDriveActivity::restartToHome() {
  if (restartRequested) return;
  restartRequested = true;
#ifndef SIMULATOR
  if (startFailed && Storage.ready()) {
    // A failed pre-handoff flush still belongs to the firmware. Keep that
    // mount alive and leave normally instead of resetting around the failure.
    activityManager.goHome();
    return;
  }
  if (!Storage.endUsbDrive()) {
    LOG_ERR("USB", "USB Drive flush failed; retaining storage for retry");
    restartRequested = false;
    forcedDisconnectRequestedAt = millis();
    state = State::IoError;
    requestUpdate();
    return;
  }
#endif
#ifdef SIMULATOR
  activityManager.goHome();
#else
  delay(20);
  restartToHomeAfterStorageHandoff();
#endif
}
