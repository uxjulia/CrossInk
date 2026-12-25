#pragma once

#include <cstdint>

#include "DoublePress.h"

// One physical key must not act in two different screens just because the
// first screen changed while the key was held.
class SideShortcutRouting {
 public:
  struct Context {
    const void* owner = nullptr;
    uint8_t assigned = 0;
    bool bookPage = false;
    bool useAssigned = false;
    bool enabled = true;
    uint8_t longAction = 0;
    bool useLong = false;
    uint8_t doubleAction = 0;
    bool useDouble = false;
    uint32_t inputEpoch = 0;

    constexpr bool operator==(const Context&) const = default;
  };

  struct Result {
    bool suppressSelect = false;
    bool dispatchAssigned = false;
    uint8_t action = 0;
  };

  Result update(const Context context, const bool pressed, const bool held, const bool released, const uint32_t now,
                const uint32_t longThreshold, const uint32_t doubleThreshold) {
    if (owner_ != context) doublePress_.reset();
    if (pressed) {
      owner_ = context;
      active_ = true;
      start_ = now;
      longHandled_ = false;
      canceled_ = !context.enabled || !context.owner;
    }
    if (active_ && owner_ != context) canceled_ = true;

    // An unmatched edge (for example an already-held GPIO at startup) must
    // not select or launch anything until the next fresh press.
    const bool blocked = !active_ || canceled_;
    const bool isHold = !blocked && (held || released) && now - start_ >= longThreshold;
    const bool fireLong = isHold && owner_.useLong && !longHandled_;
    if (fireLong) longHandled_ = true;
    const bool shortRelease = !blocked && !longHandled_ && released;
    bool fireShort = shortRelease && owner_.useAssigned;
    bool fireDouble = false;
    if (isHold) doublePress_.reset();
    if (context.useDouble && !isHold) {
      // Poll even on idle frames so a single tap can resolve to ordinary Select.
      const auto click = doublePress_.update(now, pressed || held, shortRelease, doubleThreshold);
      fireShort = click == DoublePress::Event::Single;
      fireDouble = click == DoublePress::Event::Double;
    }
    const bool suppress =
        (pressed || held || released) && (blocked || longHandled_ || owner_.useAssigned ||
                                          (owner_.useDouble && !isHold) || (owner_.useLong && !released));
    const Result result{suppress, fireLong || fireShort || fireDouble,
                        fireLong     ? owner_.longAction
                        : fireDouble ? owner_.doubleAction
                                     : owner_.assigned};
    if (released || (!pressed && !held)) active_ = false;
    return result;
  }

 private:
  DoublePress doublePress_;
  Context owner_;
  uint32_t start_ = 0;
  bool longHandled_ = false;
  bool active_ = false;
  bool canceled_ = false;
};
