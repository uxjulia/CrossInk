#pragma once

namespace pending_firmware_boot {
// True only on a loader that actually handed us a PENDING_VERIFY OTA image.
bool pending();
// Call only after polling input and completing a usable UI/recovery render.
void confirm();
}  // namespace pending_firmware_boot
