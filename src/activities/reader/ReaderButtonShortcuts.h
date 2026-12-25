#pragma once

#include <cstdint>

#include "CrossPointSettings.h"
#include "DeviceCapabilities.h"
#include "MappedInputManager.h"
#include "ReaderUtils.h"
#include "util/DoublePress.h"
#include "util/QuickLockTrigger.h"

// A reader owns one tracker for each logical side/front navigation button. Page turns fire
// on press when no long or double action is assigned; other short actions wait for release.
// Long actions fire once when the hold threshold is reached.
// Tracking only starts on a press edge, so a button already held while a
// reader activity opens cannot turn into an accidental shortcut.
class ReaderButtonShortcuts {
 public:
  struct Result {
    bool consumed = false;
    bool triggered = false;
    bool longPress = false;
    bool up = false;
    bool front = false;
    uint8_t action = CrossPointSettings::IGNORE;
    bool doublePress = false;
  };

  static QuickLockTrigger quickLockTrigger(const Result& result) {
    if (result.front) return result.up ? QuickLockTrigger::FrontLeftLong : QuickLockTrigger::FrontRightLong;
    if (result.doublePress) return result.up ? QuickLockTrigger::SideUpDouble : QuickLockTrigger::SideDownDouble;
    if (result.up) return result.longPress ? QuickLockTrigger::SideUpLong : QuickLockTrigger::SideUpShort;
    return result.longPress ? QuickLockTrigger::SideDownLong : QuickLockTrigger::SideDownShort;
  }

  static bool shouldConsume(const Result& result, const MappedInputManager& input) {
    // Chord Page Turn arrives as an injected front-button release while a side
    // button may still be held. Let that release reach the reader page handler.
    return result.consumed && !input.hasInjectedRelease(MappedInputManager::Button::Right) &&
           !input.hasInjectedRelease(MappedInputManager::Button::Left);
  }

  Result update(MappedInputManager& input, const unsigned long now) {
    if (sideContext_ != input.doublePressContext() || sideOrientation_ != SETTINGS.orientation) {
      cancelDoublePresses();
      sideContext_ = input.doublePressContext();
      sideOrientation_ = SETTINGS.orientation;
    }
    Result upResult =
        updateOne(input, MappedInputManager::Button::Up, true, up_, now, SETTINGS.sideButtonUpShort,
                  input.readerNavigationLongAction(MappedInputManager::Button::Up), SETTINGS.sideButtonUpDouble);
    Result downResult =
        updateOne(input, MappedInputManager::Button::Down, false, down_, now, SETTINGS.sideButtonDownShort,
                  input.readerNavigationLongAction(MappedInputManager::Button::Down), SETTINGS.sideButtonDownDouble);
    const uint8_t leftShort = deviceUsesMetalioFrontButtons() ? SETTINGS.frontButtonLeftShort
                                                              : static_cast<uint8_t>(CrossPointSettings::PREVIOUS_PAGE);
    const uint8_t rightShort = deviceUsesMetalioFrontButtons() ? SETTINGS.frontButtonRightShort
                                                               : static_cast<uint8_t>(CrossPointSettings::PAGE_TURN);
    Result leftResult =
        updateOne(input, MappedInputManager::Button::Left, true, left_, now, leftShort,
                  input.readerNavigationLongAction(MappedInputManager::Button::Left),
                  deviceUsesMetalioFrontButtons() ? input.readerFrontDoubleAction(MappedInputManager::Button::Left)
                                                  : static_cast<uint8_t>(CrossPointSettings::IGNORE));
    Result rightResult =
        updateOne(input, MappedInputManager::Button::Right, false, right_, now, rightShort,
                  input.readerNavigationLongAction(MappedInputManager::Button::Right),
                  deviceUsesMetalioFrontButtons() ? input.readerFrontDoubleAction(MappedInputManager::Button::Right)
                                                  : static_cast<uint8_t>(CrossPointSettings::IGNORE));
    leftResult.front = rightResult.front = true;
    if (leftResult.triggered) return leftResult;
    if (rightResult.triggered) return rightResult;
    if (upResult.triggered) return upResult;
    if (downResult.triggered) return downResult;
    upResult.consumed = upResult.consumed || downResult.consumed || leftResult.consumed || rightResult.consumed;
    return upResult;
  }

  void cancelDoublePresses() {
    up_.doublePress.reset();
    down_.doublePress.reset();
    left_.doublePress.reset();
    right_.doublePress.reset();
  }

 private:
  struct ButtonState {
    DoublePress doublePress;
    unsigned long pressedAt = 0;
    bool tracking = false;
    bool actionFired = false;
  };
  ButtonState up_;
  ButtonState down_;
  ButtonState left_;
  ButtonState right_;
  uint32_t sideContext_ = 0;
  uint8_t sideOrientation_ = 0;

  static Result updateOne(MappedInputManager& input, const MappedInputManager::Button button, const bool up,
                          ButtonState& state, const unsigned long now, const uint8_t originalShortAction,
                          const uint8_t longAction, const uint8_t doubleAction = CrossPointSettings::IGNORE) {
    Result result;
    result.up = up;
    const bool pressEdge = input.wasPressed(button);
    if (pressEdge) {
      state.pressedAt = now;
      state.tracking = true;
      state.actionFired = false;
    }
    const bool doubleEnabled = doubleAction != CrossPointSettings::IGNORE;
    if (!doubleEnabled) state.doublePress.reset();
    const bool pressed = input.isPressed(button);
    const bool released = state.tracking && input.wasReleased(button);
    const bool held = state.tracking && now - state.pressedAt >= SETTINGS.getReaderButtonLongPressDuration();
    if (held) state.doublePress.reset();
    if (doubleEnabled && !held && (!state.tracking || !state.actionFired)) {
      const auto click = state.doublePress.update(now, pressed, released, SETTINGS.getDoublePressThreshold());
      if (click != DoublePress::Event::None) {
        result.consumed = result.triggered = true;
        result.doublePress = click == DoublePress::Event::Double;
        result.action = result.doublePress ? doubleAction : input.readerPageTurnAction(button, originalShortAction);
      }
    }
    if (!state.tracking) return result;

    result.consumed = true;
    const auto shortAction = input.readerPageTurnAction(button, originalShortAction);
    const bool immediatePageTurn =
        !doubleEnabled && longAction == CrossPointSettings::IGNORE &&
        (shortAction == CrossPointSettings::PAGE_TURN || shortAction == CrossPointSettings::PREVIOUS_PAGE);
    if (pressEdge && immediatePageTurn) {
      state.actionFired = true;
      result.triggered = true;
      result.action = shortAction;
      // A page turn can open the end-of-book menu before release. Suppress at
      // the input layer so earlier menu handlers cannot reuse this press.
      if (button == MappedInputManager::Button::Left || button == MappedInputManager::Button::Right)
        input.suppressNextFrontRelease(button);
      else
        input.suppressNextSideRelease(button);
    } else if (!state.actionFired && longAction != CrossPointSettings::IGNORE &&
               now - state.pressedAt >= SETTINGS.getReaderButtonLongPressDuration() && (pressed || released)) {
      state.actionFired = true;
      result.triggered = true;
      result.longPress = true;
      result.action = longAction;
    } else if (released) {
      if (!state.actionFired && (!doubleEnabled || held)) {
        result.triggered = true;
        result.action = shortAction;
      }
    }
    if (!pressed) state.tracking = false;
    return result;
  }
};
