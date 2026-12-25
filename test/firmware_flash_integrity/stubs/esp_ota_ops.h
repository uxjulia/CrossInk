#pragma once
#include "esp_partition.h"
const esp_partition_t* esp_ota_get_running_partition();
const esp_partition_t* esp_ota_get_boot_partition();
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*);
uint8_t esp_ota_get_app_partition_count();

constexpr int ESP_ERR_NOT_FOUND = 0x105;
enum esp_ota_img_states_t { ESP_OTA_IMG_NEW, ESP_OTA_IMG_PENDING_VERIFY, ESP_OTA_IMG_VALID };
int esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t*);

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
struct esp_bootloader_desc_t {
  char idf_ver[32];
};
int esp_ota_get_bootloader_description(const esp_partition_t*, esp_bootloader_desc_t*);
#endif
