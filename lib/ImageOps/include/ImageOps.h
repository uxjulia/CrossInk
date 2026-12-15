#pragma once

#include "ImageOpsConfig.h"

#if CROSSINK_ACCELERATED_IMAGES
#include <cstddef>
#include <cstdint>

namespace imageops {
// Apply the existing 4×4 ordered dither to a contiguous gray span.
// Coordinates are logical pixels; output is one 0..3 level per input.
void ditherBayer4LevelSpan(const uint8_t* input, uint8_t* output, size_t count, int x, int y);

// Transpose eight rows of two MSB-first 2bpp bytes each into 16 bytes.
// Bytes 0–7 hold the low bits by column, 8–15 the high bits; row 0 is bit 7.
// Caller pads partial tiles and masks their output. Input rows may alias.
void packed2BitTile8x8ToPlanes(const uint8_t* const rows[8], uint8_t* planes);
}  // namespace imageops
#endif
