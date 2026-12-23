#include <BitmapHelpers.h>
#include <JpegToBmpConverter.h>
#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <vector>

namespace {
class JpegThumbnailTest : public ::testing::TestWithParam<const char*> {};

TEST_P(JpegThumbnailTest, BothCarouselOutputsMatchIndependentDecodes) {
  std::ifstream input(std::string(JPEG_FIXTURE_DIR) + "/" + GetParam() + ".jpg", std::ios::binary);
  ASSERT_TRUE(input.is_open());
  Storage.reset();
  Storage.put("cover", {std::istreambuf_iterator<char>(input), {}});
  FsFile jpeg, center, side;
  ASSERT_TRUE(Storage.openFileForRead("TEST", "cover", jpeg));
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "center", center));
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "side", side));
  ASSERT_TRUE(JpegToBmpConverter::jpegFileToThumbnailPair(jpeg, {center, 296, 468}, {side, 200, 390}));
  center.close();
  side.close();
  const auto pairReads = Storage.readCalls("cover");
  FsFile single;
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "single", single));
  ASSERT_TRUE(JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(jpeg, single, 296, 468));
  single.close();
  EXPECT_EQ(Storage.readCalls("cover") - pairReads, pairReads);
  EXPECT_EQ(Storage.bytes("center"), Storage.bytes("single"));
  EXPECT_EQ(Storage.bytes("center").size(), 62u + 40u * 468);
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "single", single));
  ASSERT_TRUE(JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(jpeg, single, 200, 390));
  single.close();
  EXPECT_EQ(Storage.bytes("side"), Storage.bytes("single"));
  EXPECT_EQ(Storage.bytes("side").size(), 62u + 28u * 390);
  jpeg.close();
}

TEST(JpegThumbnailWrites, StopsAtFirstBlockWhenInputArrives) {
  std::ifstream input(std::string(JPEG_FIXTURE_DIR) + "/baseline-422.jpg", std::ios::binary);
  ASSERT_TRUE(input.is_open());
  Storage.reset();
  Storage.put("cover", {std::istreambuf_iterator<char>(input), {}});
  FsFile jpeg, thumb;
  ASSERT_TRUE(Storage.openFileForRead("TEST", "cover", jpeg));
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "thumb", thumb));
  EXPECT_FALSE(JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(jpeg, thumb, 151, 226, false, MonoDither::Atkinson,
                                                                   [](void*) { return true; }));
  thumb.close();
  jpeg.close();
  EXPECT_LT(Storage.bytes("thumb").size(), 62u + 20u * 226);
}

TEST(JpegThumbnailWrites, ReportsFailureWhenSecondOutputRunsOutOfSpace) {
  std::ifstream input(std::string(JPEG_FIXTURE_DIR) + "/baseline-422.jpg", std::ios::binary);
  ASSERT_TRUE(input.is_open());
  Storage.reset();
  Storage.put("cover", {std::istreambuf_iterator<char>(input), {}});
  FsFile jpeg, center, side;
  ASSERT_TRUE(Storage.openFileForRead("TEST", "cover", jpeg));
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "center", center));
  ASSERT_TRUE(Storage.openFileForWrite("TEST", "side", side));
  Storage.failWritesAt("side", 100);
  EXPECT_FALSE(JpegToBmpConverter::jpegFileToThumbnailPair(jpeg, {center, 296, 468}, {side, 200, 390}));
  center.close();
  side.close();
  jpeg.close();
}

TEST(CoverGridThumbnail, DitheringKeepsHighlightAndShadowDetail) {
  constexpr int size = 96;
  for (const int gray : {0, 32, 96, 160, 224, 255}) {
    Atkinson1BitDitherer oldDither(size);
    Atkinson1BitDitherer gridDither(size, MonoDither::PreserveTones);
    ASSERT_TRUE(gridDither.isValid());
    int oldWhite = 0, gridWhite = 0;
    for (int y = 0; y < size; ++y) {
      for (int x = 0; x < size; ++x) {
        oldWhite += oldDither.processPixel(gray, x);
        gridWhite += gridDither.processPixel(gray, x);
      }
      oldDither.nextRow();
      gridDither.nextRow();
    }
    const int expected = gray * size * size / 255;
    EXPECT_NEAR(gridWhite, expected, size * size * 0.035) << gray;
    if (gray == 32 || gray == 224) {
      EXPECT_LT(std::abs(gridWhite - expected), std::abs(oldWhite - expected)) << gray;
    }
  }
}

TEST(CoverGridThumbnail, BuildsAnExactOneBitPortraitFromBaselineAndProgressiveJpeg) {
  for (const char* name : {"baseline-422.jpg", "interleaved-420.jpg"}) {
    std::ifstream input(std::string(JPEG_FIXTURE_DIR) + "/" + name, std::ios::binary);
    ASSERT_TRUE(input.is_open()) << name;
    Storage.reset();
    Storage.put("cover", {std::istreambuf_iterator<char>(input), {}});
    FsFile jpeg, output;
    ASSERT_TRUE(Storage.openFileForRead("TEST", "cover", jpeg));
    ASSERT_TRUE(Storage.openFileForWrite("TEST", "grid", output));
    ASSERT_TRUE(
        JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(jpeg, output, 165, 247, false, MonoDither::PreserveTones))
        << name;
    output.close();
    jpeg.close();
    EXPECT_EQ(Storage.bytes("grid").size(), 62u + 24u * 247);
    EXPECT_EQ(Storage.bytes("grid")[28], 1);
  }
}

TEST(CoverGridThumbnail, DoesNotReuseOtherThemesThumbnails) {
  EXPECT_EQ(coverGridThumbnailPath("/epub/cover_165x247_v2.bmp"), "/epub/cover_165x247_v2_grid_v1.bmp");
  EXPECT_EQ(coverGridThumbnailPath("/xtc/cover_165x247.bmp"), "/xtc/cover_165x247_grid_v1.bmp");
  EXPECT_TRUE(coverGridThumbnailPath("").empty());
}

INSTANTIATE_TEST_SUITE_P(Covers, JpegThumbnailTest,
                         ::testing::Values("baseline-422", "interleaved-420", "luma-422-wide"));
}  // namespace
