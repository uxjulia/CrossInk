#include <array>
#include <cassert>
#include <cstddef>

#include "ImageRgb24.h"
int main() {
  std::array<uint8_t, 3 * 257 + 4> in{};
  std::array<uint8_t, 257 + 8> out{};
  uint32_t random = 123456789;
  for (auto& x : in) {
    random = 1664525u * random + 1013904223u;
    x = random >> 24;
  }
  imageops::rgb24ToGraySpan(nullptr, nullptr, 0);
  imageops::bgr24ToGraySpan(nullptr, nullptr, 0);
  imageops::rgb24ToCoverGraySpan(nullptr, nullptr, 0);
  for (size_t offsets = 0; offsets < 16; ++offsets) {
    size_t ioff = offsets / 4, ooff = offsets % 4;
    for (size_t n = 0; n <= 257; ++n) {
      out.fill(0xa5);
      imageops::rgb24ToGraySpan(in.data() + ioff, out.data() + ooff, n);
      for (size_t i = 0; i < n; ++i) {
        const auto* p = in.data() + ioff + 3 * i;
        assert(out[i + ooff] == (77u * p[0] + 150u * p[1] + 29u * p[2]) / 256u);
      }
      imageops::bgr24ToGraySpan(in.data() + ioff, out.data() + ooff, n);
      for (size_t i = 0; i < n; ++i) {
        const auto* p = in.data() + ioff + 3 * i;
        assert(out[i + ooff] == (29u * p[0] + 150u * p[1] + 77u * p[2]) / 256u);
      }
      imageops::rgb24ToCoverGraySpan(in.data() + ioff, out.data() + ooff, n);
      for (size_t i = 0; i < n; ++i) {
        const auto* p = in.data() + ioff + 3 * i;
        assert(out[i + ooff] == (25u * p[0] + 50u * p[1] + 25u * p[2]) / 100u);
      }
      for (size_t i = 0; i < ooff; ++i) assert(out[i] == 0xa5);
      for (size_t i = ooff + n; i < out.size(); ++i) assert(out[i] == 0xa5);
    }
  }
}
