#include <ImageOps.h>

#include <array>
#include <cassert>

#include "DecodePixelWriter.h"

int main() {
  std::array<uint8_t, 259> gray{};
  std::array<uint8_t, 259> levels{};
  imageops::ditherBayer4LevelSpan(nullptr, nullptr, 0, 0, 0);
  for (unsigned i = 0; i < gray.size(); ++i) gray[i] = (i * 47) & 255;
  for (int y = -1; y < 5; ++y) {
    for (int x = -1; x < 5; ++x) {
      for (unsigned width : {1u, 15u, 16u, 17u, 63u, 64u, 65u, 257u}) {
        levels.fill(0xa5);
        imageops::ditherBayer4LevelSpan(gray.data() + 1, levels.data() + 1, width, x, y);
        assert(levels[0] == 0xa5 && levels[width + 1] == 0xa5);
        for (unsigned i = 0; i < width; ++i) {
          assert(levels[i + 1] == applyBayerDither4Level(gray[i + 1], x + static_cast<int>(i), y));
        }
      }
    }
  }

  for (const auto rotation : {GfxRenderer::Portrait, GfxRenderer::PortraitInverted, GfxRenderer::LandscapeClockwise}) {
    for (const auto mode : {GfxRenderer::BW, GfxRenderer::GRAYSCALE_LSB, GfxRenderer::GRAYSCALE_MSB}) {
      for (int flags = 0; flags < 8; ++flags) {
        std::array<uint8_t, 128> expected;
        expected.fill(0x96);
        auto actual = expected;
        const bool absolute = flags & 1, inverted = flags & 2, mono = flags & 4;
        GfxRenderer scalarTarget{expected.data(), 4, 20, absolute, inverted, mode, rotation};
        GfxRenderer packedTarget{actual.data(), 4, 20, absolute, inverted, mode, rotation};
        DirectPixelWriter reference;
        reference.init(scalarTarget, true, mono);
        {
          DecodePixelWriter selected;
          selected.init(packedTarget, false, true, mono, 2, 25, 1, 29);
          for (int y = 1; y < 29; ++y) {
            selected.beginRow(y);
            reference.beginRow(y);
            for (int x = 2; x < 25; ++x) {
              // Incomplete row at end; a gap in an earlier row.
              if ((y == 28 && x > 13) || (y == 3 && x == 12)) continue;
              const unsigned level = static_cast<unsigned>((x ^ (y * 5)) & 3);
              reference.writePixel(x, level);
              selected.writePixel(x, level);
            }
          }
        }
        assert(actual == expected);
        {
          DecodePixelWriter offscreen;
          offscreen.init(packedTarget, true, true, mono, 2, 25, 1, 29);
          for (int y = 1; y < 29; ++y) {
            offscreen.beginRow(y);
            for (int x = 2; x < 25; ++x) offscreen.writePixel(x, 0);
          }
        }
        assert(actual == expected);
      }
    }
  }
}
