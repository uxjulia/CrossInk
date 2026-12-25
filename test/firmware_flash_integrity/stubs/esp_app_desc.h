#pragma once

#include <cstdint>

constexpr uint32_t ESP_APP_DESC_MAGIC_WORD = 0xabcd5432;
struct esp_app_desc_t {
  uint32_t magic_word;
  char pad[108];
  char idf_ver[32];
  char rest[112];
};
