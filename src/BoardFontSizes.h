#pragma once

#include <cstdint>

#if FREEINK_DEVICE_METALIO_EINK4_PLUS || defined(SIMULATOR_DEVICE_METALIO_EINK4_PLUS)
#include <BoardConfig.h>
inline constexpr float READER_BOARD_SCALE = BoardConfig::DEFAULT_DEVICE.uiScale;
inline constexpr uint8_t DEFAULT_READER_POINT_SIZE = 19;
#else
// Keep the established size range on existing CrossInk profiles.
inline constexpr float READER_BOARD_SCALE = 1.0f;
inline constexpr uint8_t DEFAULT_READER_POINT_SIZE = 14;
#endif

constexpr uint8_t scaledReaderPointSize(int base) { return static_cast<uint8_t>(base * READER_BOARD_SCALE + 0.5f); }

inline constexpr uint8_t MIN_SCALABLE_READER_POINT_SIZE = 8;
inline constexpr uint8_t MAX_SCALABLE_READER_POINT_SIZE = scaledReaderPointSize(22);
