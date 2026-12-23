#include "PendingFirmwareBoot.h"

#ifndef SIMULATOR
#include <sdkconfig.h>
#endif

#if !defined(SIMULATOR) && defined(CONFIG_APP_ROLLBACK_ENABLE) && CONFIG_APP_ROLLBACK_ENABLE
#include <Arduino.h>
#include <Logging.h>
#include <esp_ota_ops.h>

namespace {
bool awaitingHealth = false;

bool readRunningState(esp_ota_img_states_t& state) {
  const auto* running = esp_ota_get_running_partition();
  return running && esp_ota_get_state_partition(running, &state) == ESP_OK;
}
}  // namespace

// Arduino-ESP32 otherwise accepts a new image in initArduino(), before setup.
// Do not create an OTA state, change slots, or assume a vendor loader supports rollback.
extern "C" bool verifyRollbackLater() {
  esp_ota_img_states_t state;
  const bool known = readRunningState(state);
  awaitingHealth = known && state == ESP_OTA_IMG_PENDING_VERIFY;
  // Don't let Arduino retry an unknown state and accept it in initArduino.
  // Unknown/factory means no app-managed confirmation or startup change.
  return !known || awaitingHealth;
}

bool pending_firmware_boot::pending() { return awaitingHealth; }

void pending_firmware_boot::confirm() {
  if (!awaitingHealth) return;
  awaitingHealth = false;
  esp_ota_img_states_t state;
  if (!readRunningState(state) || state != ESP_OTA_IMG_PENDING_VERIFY) {
    LOG_ERR("BOOT", "Pending firmware state no longer verifiable; leaving OTA state untouched");
    return;
  }
  const auto result = esp_ota_mark_app_valid_cancel_rollback();
  if (result != ESP_OK) LOG_ERR("BOOT", "Could not confirm pending firmware: %d", static_cast<int>(result));
}
#else
bool pending_firmware_boot::pending() { return false; }
void pending_firmware_boot::confirm() {}
#endif
