#pragma once
#include <Arduino.h>

#include <cstdint>
class InputManager {
 public:
  bool isPowerButtonPhysicallyPressed() const { return power_test::powerPressed; }
  static constexpr uint8_t MAX_TOUCH_CONTACTS = 5;
};
