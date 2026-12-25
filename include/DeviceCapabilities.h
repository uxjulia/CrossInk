#pragma once

#include <HalGPIO.h>
#include <Memory.h>

#include "AppCapabilities.h"

inline bool deviceSupportsChargePreparation() {
#if FREEINK_MCU_C3 || defined(SIMULATOR)
  return true;
#else
  return psramHeapAvailable();
#endif
}

inline constexpr bool deviceUsesMetalioFrontButtons() {
#if defined(FREEINK_METALIO_PLUS_FRONT_PAGE_KEYS) && FREEINK_METALIO_PLUS_FRONT_PAGE_KEYS
  return true;
#else
  return false;
#endif
}

// Touch support alone does not dictate whether a board has remappable keys.
inline constexpr bool deviceHasFrontButtons() { return !CROSSINK_APP_CAP_TOUCH || deviceUsesMetalioFrontButtons(); }

// Picco's physical slide switch locks screen input across the whole app.
// Host tests can exercise this policy without enabling Picco hardware drivers.
inline constexpr bool deviceUsesGlobalTouchscreenLock() {
#if FREEINK_DEVICE_PICCO || (defined(SIMULATOR) && defined(CROSSINK_SIMULATOR_GLOBAL_TOUCHSCREEN_LOCK))
  return true;
#else
  return false;
#endif
}

inline bool deviceHasEdgeSideButtons(const HalGPIO& gpio) {
#ifdef SIMULATOR
  return gpio.deviceIsX3();
#else
  return gpio.hasEdgeSideButtons();
#endif
}

// Portrait side-button geometry for orientation-aware menu and slider input.
// Keep the legacy side-button hint layout separate.
inline bool deviceUsesHorizontalSideButtonsForMenus(const HalGPIO& gpio) {
#if defined(SIMULATOR_DEVICE_X4_PRO) || defined(SIMULATOR_DEVICE_X4_CLASSIC)
  return true;
#else
  return deviceHasEdgeSideButtons(gpio) || gpio.deviceIsX3();
#endif
}

inline bool deviceSupportsPageTurnDirections(const HalGPIO& gpio) {
  return deviceUsesMetalioFrontButtons() || gpio.isXteinkDevice() || deviceUsesHorizontalSideButtonsForMenus(gpio);
}

inline bool deviceUsesSideButtonHintGutters(const HalGPIO& gpio) {
  if (!deviceHasEdgeSideButtons(gpio)) return false;
#if CROSSINK_APP_CAP_TOUCH
  return !gpio.hasTouch();
#else
  return true;
#endif
}

// Touch readers can safely dedicate both side buttons to a chord because Back
// and Confirm remain available on-screen. X4 Classic has the same two edge
// buttons plus a separate four-button front cluster, so it has the same escape
// path without a touchscreen.
inline bool deviceSupportsSideButtonChord(const HalGPIO& gpio) {
#if FREEINK_DEVICE_EEGO_A4
  // EEGO reserves Up + Down for a hardware reset.
  return false;
#elif CROSSINK_APP_DEVICE_X4CLASSIC || defined(SIMULATOR_DEVICE_X4_CLASSIC)
  return true;
#else
  return gpio.hasTouch();
#endif
}
