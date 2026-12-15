#pragma once

#include <stddef.h>
#include <stdint.h>

namespace imageops {

// Convert packed RGB888 with the existing (77 R + 150 G + 29 B) / 256 weights.
// Input and output must not overlap; no alignment is required.
void rgb24ToGraySpan(const uint8_t* input, uint8_t* output, size_t count);

}  // namespace imageops
