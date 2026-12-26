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

#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
namespace {
Rect disconnectButton(const GfxRenderer& renderer, const bool confirmButton) {
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const int height = renderer.getLineHeight(UI_10_FONT_ID) * 2 + 16;
  const int width = safe.width * 3 / 4;
  return Rect{safe.x + (safe.width - width) / 2, safe.y + safe.height - (confirmButton ? 2 : 1) * (height + 8), width,
              height};
}

bool tapped(const MappedInputManager& input, const Rect& rect) {
  return input.hasTouchHardware() && input.wasTapInRect(rect.x, rect.y, rect.width, rect.height);
}

void drawDisconnectButton(GfxRenderer& renderer, const Rect& rect, const char* label) {
  renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
  constexpr auto style = EpdFontFamily::BOLD;
  const Rect textArea{rect.x + 8, rect.y, rect.width - 16, rect.height};
  const auto lines = renderer.wrappedText(UI_10_FONT_ID, label, textArea.width, 2, style);
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  GfxRenderer::TextVerticalBounds bounds;
  int offset = 0;
  for (const auto& line : lines) {
    const auto ink = renderer.getTextVerticalBounds(UI_10_FONT_ID, line.c_str(), style);
    bounds.include(offset + ink.top, ink.bottom - ink.top);
    offset += lineHeight;
  }

  int y = rect.y + (rect.height - (bounds.bottom - bounds.top)) / 2 - bounds.top;
  for (const auto& line : lines) {
    UITheme::drawCenteredText(renderer, textArea, UI_10_FONT_ID, y, line.c_str(), true, style);
    y += lineHeight;
  }
}
}  // namespace

bool UsbDriveActivity::canRequestManualDisconnect() const {
  return !preparing && !manualDisconnectPending && !forcedDisconnectRequested &&
         (state == State::Connected || state == State::Accessed);
}
#endif

void UsbDriveActivity::onEnter() {
  Activity::onEnter();
  state = State::Unsupported;
  preparing = true;
#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
  confirmManualDisconnect = false;
  manualDisconnectPending = false;
  manualDisconnectDraining = false;
  manualDisconnectAttemptAt = 0;
#endif
  startFailed = false;
  restartRequested = false;
  forcedDisconnectRequested = false;
  hostWaitStartedAt = 0;
  startFailureStartedAt = 0;
  forcedDisconnectRequestedAt = 0;
#if (FREEINK_DEVICE_PICCO || FREEINK_DEVICE_METALIO_EINK4_PLUS) && !defined(SIMULATOR)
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

#if (FREEINK_DEVICE_PICCO || FREEINK_DEVICE_METALIO_EINK4_PLUS) && !defined(SIMULATOR)
  // TinyUSB can remain mounted after unplugging a battery-powered reader.
  // Picco and Metalio 4 Plus expose charger input power independently of
  // USB bus suspend and battery charging state.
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

#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
  if (manualDisconnectPending) {
    if (state == State::Ejected || state == State::Disconnected) {
      manualDisconnectPending = false;
      restartToHome();
    } else if (millis() - manualDisconnectAttemptAt >= FORCED_DISCONNECT_TIMEOUT_MS) {
      attemptManualDisconnect();
    }
    return;
  }

  if (canRequestManualDisconnect()) {
    using Button = MappedInputManager::Button;
    const bool touchAvailable = mappedInput.hasTouchHardware();
    const bool confirm =
        mappedInput.wasReleased(Button::Confirm) || (!touchAvailable && mappedInput.wasReleased(Button::Power));
    if (confirmManualDisconnect) {
      if (mappedInput.wasPressed(Button::Back) || (!touchAvailable && mappedInput.wasPressed(Button::Up)) ||
          tapped(mappedInput, disconnectButton(renderer, false))) {
        confirmManualDisconnect = false;
        requestUpdate();
      } else if (confirm || tapped(mappedInput, disconnectButton(renderer, true))) {
        confirmManualDisconnect = false;
        attemptManualDisconnect();
      }
    } else if (confirm || tapped(mappedInput, disconnectButton(renderer, false))) {
      confirmManualDisconnect = true;
      if (requestUpdateAndWait() != RequestUpdateResult::Rendered) {
        confirmManualDisconnect = false;
        requestUpdate();
      }
    }
    return;
  }
  confirmManualDisconnect = false;
#endif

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

#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
void UsbDriveActivity::attemptManualDisconnect() {
  // MSC mount and suspend indicate protocol state, not EEGO VBUS. Only an
  // explicit request may close admission when there is no observed eject.
  manualDisconnectAttemptAt = millis();
  if (Storage.disconnectUsbDriveHost()) {
    manualDisconnectPending = false;
    manualDisconnectDraining = true;
    forcedDisconnectRequested = true;
    forcedDisconnectRequestedAt = manualDisconnectAttemptAt;
    LOG_INF("USB", "User requested USB Drive disconnect");
  } else {
    manualDisconnectPending = true;
    LOG_ERR("USB", "USB Drive disconnect failed; retaining SD card for retry");
  }
  requestUpdate();
}
#endif

void UsbDriveActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const char* title = tr(STR_USB_DRIVE);
  const bool canExitWithInput = state == State::WaitingForHost || state == State::IoError;
  if (mappedInput.hasTouchHardware()) {
    if (canExitWithInput) {
      TouchHeaderBackButton::drawCompact(renderer, title);
    } else {
      // Keep the expanded touch header when the Back control disappears.
      // Otherwise high-density screens lose the title's divider clearance.
      const Rect header = TouchHeaderBackButton::compactHeaderRect(renderer);
      CompactHeader::drawTitle(renderer, title, false, &header);
    }
  } else {
    CompactHeader::drawTitle(renderer, title);
  }

#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
  if (manualDisconnectPending || manualDisconnectDraining) {
    renderMessage(manualDisconnectDraining ? tr(STR_USB_DRIVE_DISCONNECT) : tr(STR_USB_DRIVE_ERROR));
    renderer.displayBuffer(screenTransitionRefresh.modeFor(0));
    return;
  }
  if (canRequestManualDisconnect()) {
    if (confirmManualDisconnect) {
      renderMessage(tr(STR_USB_DRIVE_DISCONNECT), tr(STR_USB_DRIVE_DISCONNECT_WARNING));
      drawDisconnectButton(renderer, disconnectButton(renderer, true), tr(STR_USB_DRIVE_DISCONNECT));
      drawDisconnectButton(renderer, disconnectButton(renderer, false), tr(STR_CANCEL));
    } else {
      renderMessage(tr(STR_USB_DRIVE_CONNECTED), tr(STR_USB_DRIVE_EJECT_HINT));
      drawDisconnectButton(renderer, disconnectButton(renderer, false), tr(STR_USB_DRIVE_DISCONNECT));
    }
    if (!mappedInput.hasTouchHardware()) {
      const auto labels =
          mappedInput.mapLabels(confirmManualDisconnect ? tr(STR_CANCEL) : "", tr(STR_USB_DRIVE_DISCONNECT), "", "");
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    }
    renderer.displayBuffer(screenTransitionRefresh.modeFor(0));
    return;
  }
#endif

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
  const auto refresh = screenTransitionRefresh.modeFor(0);
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  // A fast refresh leaves the waiting text visible under the connected text.
  // A half refresh can stall while the host owns the drive.
  const bool connected = !preparing && !startFailed && (state == State::Connected || state == State::Accessed);
  renderer.displayBuffer(connected ? HalDisplay::FULL_REFRESH : refresh);
#else
  renderer.displayBuffer(refresh);
#endif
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
#if FREEINK_DEVICE_EEGO_A4 && !defined(SIMULATOR)
    manualDisconnectDraining = false;
#endif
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
