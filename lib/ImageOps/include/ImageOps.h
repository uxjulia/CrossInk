#pragma once

#include "ImageOpsConfig.h"

#if CROSSINK_ACCELERATED_IMAGES
#include <cstdint>

namespace imageops {
// Transpose eight rows of two MSB-first 2bpp bytes each into 16 bytes.
// Bytes 0–7 hold the low bits by column, 8–15 the high bits; row 0 is bit 7.
// Caller pads partial tiles and masks their output. Input rows may alias.
void packed2BitTile8x8ToPlanes(const uint8_t* const rows[8], uint8_t* planes);
}  // namespace imageops
#endif
