#include <array>
#include <cassert>
#include <cstdint>
#include <vector>

#include "ImagePackedWriter.h"

// Compare against the existing DirectPixelWriter rules on initialized
// backgrounds, not just blank output, including white image pixels.
int main() {
  using glyphBitmap::Plane;
  constexpr int panelWidth = 32, stride = 4, height = 30;
  for (const auto plane : {Plane::BW, Plane::GrayLSB, Plane::GrayMSB}) {
    for (bool absolute : {false, true}) {
      for (int direction : {-1, 1}) {
        for (int width = 1; width <= 24; ++width) {
          for (int imageX = -3; imageX <= 5; ++imageX) {
            constexpr int top = 3, bottom = 28;
            for (int bandStart : {0, 8}) {
              const int bandHeight = bandStart == 0 ? height : 14;
              std::vector<uint8_t> actual(stride * bandHeight, 0xa5);
              auto expected = actual;
              std::vector<uint8_t> paired(actual.size(), 0x5a);
              auto expectedHigh = paired;
              const int baseY = direction < 0 ? height - 1 - imageX : imageX;
              std::vector<uint8_t> row((width + 3) / 4);
              const int clipStart = imageX < 0 ? -imageX : 0;
              const int clipEnd = std::min(width, height - imageX);
              {
                imagePacked::Writer writer({actual.data(),
                                            panelWidth,
                                            stride,
                                            bandStart,
                                            bandHeight,
                                            {direction < 0 ? 0 : panelWidth - 1, baseY, 0, direction, -direction, 0}},
                                           width, clipStart, clipEnd, top, bottom, plane, absolute, false, true, {},
                                           plane == Plane::GrayLSB ? paired.data() : nullptr);
                bool hasPixels = false;
                for (int x = clipStart; x < clipEnd; ++x) {
                  const int local = baseY + x * direction - bandStart;
                  hasPixels |= local >= 0 && local < bandHeight;
                }
                assert(writer.isActive() == hasPixels);
                if (!hasPixels) continue;
                for (int y = top; y < bottom; ++y) {
                  std::fill(row.begin(), row.end(), 0xff);
                  for (int x = 0; x < width; ++x) {
                    const unsigned level = ((x * 31 + y * 13) ^ (x >> 1) ^ (y >> 1)) & 3;
                    const int shift = 6 - 2 * (x & 3);
                    row[x / 4] = (row[x / 4] & ~(3u << shift)) | (level << shift);
                    const int localY = baseY + direction * x - bandStart;
                    if (x < clipStart || x >= clipEnd || localY < 0 || localY >= bandHeight) continue;
                    const int physicalX = direction < 0 ? y : panelWidth - 1 - y;
                    auto& value = expected[localY * stride + physicalX / 8];
                    const unsigned mask = 1u << (7 - (physicalX & 7));
                    if (plane == Plane::GrayLSB) {
                      auto& high = expectedHigh[localY * stride + physicalX / 8];
                      if (absolute)
                        high = level >= 2 ? high | mask : high & ~mask;
                      else if (level == 1 || level == 2)
                        high |= mask;
                    }
                    if (plane == Plane::BW) {
                      value = level == 3 ? value | mask : value & ~mask;
                    } else if (absolute) {
                      const bool bit = level == 3 || level == (plane == Plane::GrayMSB ? 2 : 1);
                      value = bit ? value | mask : value & ~mask;
                    } else if (level == 1 || (plane == Plane::GrayMSB && level == 2)) {
                      value |= mask;
                    }
                  }
                  assert(writer.writeRow(row.data(), y));
                }
              }
              assert(actual == expected);
              assert(paired == expectedHigh);
            }
          }
        }
      }
    }
  }
}
