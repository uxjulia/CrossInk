#pragma once
#include <cstddef>
#include <cstdint>

constexpr int ESP_OK = 0;
constexpr unsigned ESP_PARTITION_TYPE_APP = 0, ESP_PARTITION_TYPE_DATA = 1;
constexpr unsigned ESP_PARTITION_SUBTYPE_DATA_OTA = 0, ESP_PARTITION_SUBTYPE_APP_OTA_0 = 16,
                   ESP_PARTITION_SUBTYPE_APP_OTA_1 = 17;
struct esp_partition_t {
  unsigned type, subtype, address, size;
  const char* label;
};
const esp_partition_t* esp_partition_find_first(unsigned type, unsigned subtype, const char*);
int esp_partition_read(const esp_partition_t*, size_t, void*, size_t);
int esp_partition_erase_range(const esp_partition_t*, size_t, size_t);
int esp_partition_write(const esp_partition_t*, size_t, const void*, size_t);
