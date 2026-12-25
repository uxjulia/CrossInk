#pragma once

namespace device_ui {
// Use panel dimensions in either mounting orientation. A new device with
// the same screen can share the same spacing without a model-name check.
constexpr bool isRoomyPanel(const int width, const int height) {
  return (width == 684 && height == 1216) || (width == 1216 && height == 684);
}
}  // namespace device_ui
