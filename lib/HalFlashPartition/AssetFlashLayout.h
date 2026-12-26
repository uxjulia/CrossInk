#pragma once

#include <atomic>
#include <cstddef>

#if defined(SIMULATOR)
// The simulator's scalable-font profiles model PSRAM-equipped readers.
#if CROSSINK_SCALABLE_FONTS
#define CROSSINK_SHAPING_FLASH_CACHE 0
#else
#define CROSSINK_SHAPING_FLASH_CACHE 1
#endif
#elif defined(ESP_PLATFORM)
#include <BoardConfig.h>
#define CROSSINK_SHAPING_FLASH_CACHE FREEINK_MCU_C3
#else
#define CROSSINK_SHAPING_FLASH_CACHE 0
#endif

// Language slots retain their existing positions at the end of the partition.
// Indic shaping uses a reserved tail of hyphenation bank 1 on C3 devices.
namespace asset_flash_layout {
constexpr size_t LanguageBytes = 2 * 65536;
constexpr size_t ShapingBytes = 3 * 128 * 1024;
// A stock 1 MiB partition has two 448 KiB banks after the language slots.
// Keep room for a maximum-size pack and align both font mappings to 64 KiB.
constexpr size_t CompactSlotBytes = 64 * 1024;
constexpr size_t CompactShapingBytes = 4096 + 2 * CompactSlotBytes;
constexpr size_t shapingReserve(size_t hyphenationBytes) {
  if (!CROSSINK_SHAPING_FLASH_CACHE || hyphenationBytes % (2 * 65536)) return 0;
  if (hyphenationBytes >= 4 * ShapingBytes) return ShapingBytes;
  return hyphenationBytes >= 1024 * 1024 - LanguageBytes ? CompactShapingBytes : 0;
}
// Confirm only the live hyphenation writer's actual reservation. Once a
// session begins without it, a later-free tail must wait until the next boot.
inline std::atomic<size_t> shapingTailReserved{0};
inline void confirmShapingReservation(size_t reservedTail) {
  if (CROSSINK_SHAPING_FLASH_CACHE && (reservedTail == ShapingBytes || reservedTail == CompactShapingBytes))
    shapingTailReserved.store(reservedTail);
}
inline bool hasShapingReservation(size_t blobBytes = 1) {
  const size_t reserved = shapingTailReserved.load();
  return reserved && blobBytes <= (reserved == CompactShapingBytes ? CompactSlotBytes : ShapingBytes / 3);
}
}  // namespace asset_flash_layout
