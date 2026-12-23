#include <algorithm>
#include <cassert>
#include <cstdint>
#include <initializer_list>

#include "JpegSamplingBounds.h"

int main() {
  constexpr int64_t scale = 1 << 16;
  for (int src : {1, 7, 64, 128, 320, 528, 700}) {
    for (int dst : {1, 100, 480, 792, 1000}) {
      const auto forward = dst * scale / src;
      const auto inverse = src * scale / dst;
      for (int block = 0; block < src; block += 16) {
        const int count = std::min(16, src - block);
        const int start = block * forward / scale;
        const int end = block + count == src ? dst : (block + count) * forward / scale;
        const auto [lo, hi] = jpegSampling::interiorRange(start, end, block, count, inverse);
        assert(start <= lo && lo <= hi && hi <= end);
        for (int x = lo; x < hi; ++x) {
          const auto local = x * inverse / scale - block;
          assert(local >= 0 && local + 1 < count);
        }
      }
    }
  }
}
