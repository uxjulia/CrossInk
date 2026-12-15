#pragma once

#include <stddef.h>
#include <stdint.h>

namespace imageops {
class IndexedGrayPalette {
 public:
  // Packed indices are most-significant first; output holds count bytes.
  // A supplied PNG palette contains RGB triples and optionally tRNS at offset 768.
  void expand(const uint8_t* input, uint8_t* output, size_t count, unsigned bits, const uint8_t* palette,
              bool hasAlpha);

 private:
  uint8_t gray_[256]{};
  const uint8_t* palette_{nullptr};
  unsigned bits_{0};
  bool hasAlpha_{false};
};
}  // namespace imageops
