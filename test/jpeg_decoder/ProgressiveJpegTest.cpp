#include <gtest/gtest.h>
#include <lowzag.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
struct Fixture {
  std::ifstream file{JPEG_FIXTURE_DIR "/luma-420.jpg", std::ios::binary};
  std::vector<uint8_t> input{std::istreambuf_iterator<char>{file}, {}};
  size_t offset = 0;
  int width = 0;
  int rows = 0;

  lowzag_cfg_t config(size_t limit) {
    lowzag_cfg_t result{};
    result.struct_size = sizeof(result);
    result.force_scale = 2;
    result.target_w = 12;
    result.target_h = 20;
    result.mem_limit = limit;
    result.alloc = [](void*, size_t size) { return std::malloc(size); };
    result.free = [](void*, void* ptr) { std::free(ptr); };
    result.read_ctx = this;
    result.read = [](void* user, uint8_t* buffer, size_t size) {
      auto& self = *static_cast<Fixture*>(user);
      const size_t count = std::min(size, self.input.size() - self.offset);
      std::memcpy(buffer, self.input.data() + self.offset, count);
      self.offset += count;
      return static_cast<int>(count);
    };
    result.row_ctx = this;
    result.row = [](void* user, int y, int w, const uint8_t*) {
      auto& self = *static_cast<Fixture*>(user);
      EXPECT_EQ(y, self.rows);
      self.width = w;
      ++self.rows;
    };
    return result;
  }
};
}  // namespace

TEST(ProgressiveJpegTest, EmitsAllRowsAtHalfScale) {
  Fixture fixture;
  auto config = fixture.config(4 * 1024 * 1024);
  lowzag_info_t info{};
  info.struct_size = sizeof(info);
  ASSERT_EQ(lowzag_decode(&config, &info), LOWZAG_OK);
  EXPECT_EQ(fixture.width, 12);
  EXPECT_EQ(fixture.rows, 20);
  EXPECT_EQ(info.rows_delivered, fixture.rows);
}

TEST(ProgressiveJpegTest, TinyMemoryBudgetMakesNoPartialOutput) {
  Fixture fixture;
  auto config = fixture.config(256);
  lowzag_info_t info{};
  info.struct_size = sizeof(info);
  EXPECT_EQ(lowzag_decode(&config, &info), LOWZAG_ERR_NOMEM);
  EXPECT_EQ(fixture.rows, 0);
}
