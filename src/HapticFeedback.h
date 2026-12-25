#pragma once

#include <BoardConfig.h>

#include <cstdint>

#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
#include <HapticManager.h>

#include "CrossPointSettings.h"
#endif

namespace haptic_feedback {

// Match CrossPoint's Metalio profile (568fe002e). The SDK time-slices the
// expander's binary output at the lower gains; short-pulse duration also
// increases with strength.
constexpr uint8_t intensityGain(const uint8_t strength) { return strength == 0 ? 153 : strength == 1 ? 191 : 224; }

constexpr uint32_t pulseDurationMs(const uint8_t strength) { return strength == 0 ? 35 : strength == 1 ? 50 : 70; }

constexpr bool shouldBuzzOnTouch(const bool routed, const bool released, const int dragPermille) {
  return routed && released && dragPermille < 0;
}

inline void pulse(const bool enabled, const bool longPress = false) {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
  if (!enabled) return;
  auto& motor = HapticManager::getInstance();
  // Don't write to the motor for every input frame or when a different
  // feedback category is off. The SDK makes playback finite and nonblocking.
  if (!motor.begin()) return;
  motor.setEnabled(true);
  motor.setIntensity(intensityGain(SETTINGS.hapticStrength));
  if (longPress) {
    static constexpr HapticManager::Step pattern[] = {{45, 255}, {55, 0}, {45, 255}};
    motor.play(pattern, 3);
  } else {
    motor.pulse(pulseDurationMs(SETTINGS.hapticStrength));
  }
#else
  (void)enabled;
  (void)longPress;
#endif
}

enum class PageInput { Automatic, Mechanical, Touch };

constexpr bool pageTurnEnabled(PageInput input, bool onTouch, bool onPageTurns) {
  // Mechanical keys already click. Even with Page Turns enabled, only
  // screen and capacitive-key page turns need a motor pulse.
  return input == PageInput::Touch && (onTouch || onPageTurns);
}

inline void touch(const bool longPress = false) {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
  pulse(SETTINGS.hapticMenus != 0, longPress);
#else
  (void)longPress;
#endif
}

inline void pageTurn(const PageInput input = PageInput::Mechanical) {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
  pulse(pageTurnEnabled(input, SETTINGS.hapticMenus != 0, SETTINGS.hapticPageTurns != 0));
#else
  (void)input;
#endif
}

}  // namespace haptic_feedback
