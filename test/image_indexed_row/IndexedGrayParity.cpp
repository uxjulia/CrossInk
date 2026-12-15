#include <ImageIndexedRow.h>

#include <array>
#include <cassert>

int main() {
  imageops::IndexedGrayPalette converter;
  std::array<uint8_t, 1024> palette{};
  std::array<uint8_t, 260> input{};
  std::array<uint8_t, 264> output{};
  for (size_t i = 0; i < palette.size(); ++i) palette[i] = (i * i + 31 * i + 5) & 255;
  for (size_t i = 0; i < input.size(); ++i) input[i] = (19 * i + 123) & 255;
  for (unsigned mode = 0; mode < 6; ++mode) {
    const bool alpha = mode % 2;
    const uint8_t* colors = mode / 2 == 1 ? nullptr : palette.data();
    for (unsigned bits : {1u, 2u, 4u, 8u}) {
      const unsigned mask = (1u << bits) - 1;
      for (size_t width = 0; width <= 257; ++width) {
        for (unsigned offset : {0u, 1u, 3u}) {
          output.fill(0x42);
          const auto* src = input.data() + offset;
          converter.expand(src, output.data() + offset, width, bits, colors, alpha);
          for (size_t i = 0; i < width; ++i) {
            const unsigned index = (src[i * bits / 8] >> (8 - bits - ((i * bits) % 8))) & mask;
            unsigned exp = index * 255 / mask;
            if (colors) {
              exp = (77 * colors[3 * index] + 150 * colors[3 * index + 1] + 29 * colors[3 * index + 2]) >> 8;
              if (alpha) {
                const unsigned a = colors[768 + index];
                exp = (exp * a + 255 * (255 - a)) / 255;
              }
            }
            assert(output[offset + i] == exp);
          }
          for (size_t i = 0; i < offset; ++i) assert(output[i] == 0x42);
          for (size_t i = offset + width; i < output.size(); ++i) assert(output[i] == 0x42);
        }
      }
    }
  }
}
