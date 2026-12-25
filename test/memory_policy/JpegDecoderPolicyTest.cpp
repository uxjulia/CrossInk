#include <GfxRenderer.h>
#include <HalStorage.h>
#include <JPEGDEC.h>
#include <JpegToFramebufferConverter.h>
#include <MemoryBudget.h>
#include <gtest/gtest.h>

class JpegDecoderPolicyTest : public testing::Test {
 protected:
  void SetUp() override {
    fakeheap::reset();
    Storage.reset();
    Storage.put("image.jpg", {0xff, 0xd8, 0xff, 0xd9});
    jpegdec_test::reset();
  }

  void TearDown() override { EXPECT_TRUE(fakeheap::live.empty()); }
};

TEST_F(JpegDecoderPolicyTest, PsramFailureTakesFreshSafeInternalFallback) {
  fakeheap::internal.free = MemoryBudget::EPUB_INLINE_JPEG_MIN_FREE;
  fakeheap::internal.largest = MemoryBudget::EPUB_INLINE_JPEG_MIN_MAX_ALLOC;
  fakeheap::external.free = MemoryBudget::EPUB_PSRAM_RESERVE + sizeof(JPEGDEC);
  fakeheap::external.largest = sizeof(JPEGDEC);
  fakeheap::external.fail = 1;

  ImageDimensions dimensions{};
  EXPECT_TRUE(JpegToFramebufferConverter::getDimensionsStatic("image.jpg", dimensions));
  EXPECT_EQ(dimensions.width, jpegdec_test::width);
  EXPECT_EQ(dimensions.height, jpegdec_test::height);
  EXPECT_EQ(fakeheap::external.attempts, 1u);
  EXPECT_EQ(fakeheap::internal.attempts, 1u);
  EXPECT_EQ(jpegdec_test::closeCalls, 1);
  EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
}

TEST_F(JpegDecoderPolicyTest, PsramFailureRejectsWhenFreshSnapshotLosesInternalFallback) {
  fakeheap::internal.free = MemoryBudget::EPUB_INLINE_JPEG_MIN_FREE;
  fakeheap::internal.largest = MemoryBudget::EPUB_INLINE_JPEG_MIN_MAX_ALLOC;
  fakeheap::external.free = MemoryBudget::EPUB_PSRAM_RESERVE + sizeof(JPEGDEC);
  fakeheap::external.largest = sizeof(JPEGDEC);
  fakeheap::external.fail = 1;
  fakeheap::reduceInternalFreeOnExternalFailure = MemoryBudget::IMAGE_DECODER_HEADROOM - 1;

  ImageDimensions dimensions{};
  EXPECT_FALSE(JpegToFramebufferConverter::getDimensionsStatic("image.jpg", dimensions));
  EXPECT_EQ(fakeheap::external.attempts, 1u);
  EXPECT_EQ(fakeheap::internal.attempts, 0u);
  EXPECT_EQ(jpegdec_test::closeCalls, 0);
  EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
}

TEST_F(JpegDecoderPolicyTest, MalformedOpenClosesTakenFileExactlyOnce) {
  fakeheap::reset(false);
  jpegdec_test::openResult = 0;

  ImageDimensions dimensions{};
  EXPECT_FALSE(JpegToFramebufferConverter::getDimensionsStatic("image.jpg", dimensions));
  EXPECT_EQ(jpegdec_test::closeCalls, 1);
  EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
}

TEST_F(JpegDecoderPolicyTest, DecodeFailureClosesTakenFileExactlyOnce) {
  fakeheap::reset(false);
  jpegdec_test::decodeResult = 0;
  GfxRenderer renderer;
  RenderConfig config{};
  config.maxWidth = 320;
  config.maxHeight = 240;
  JpegToFramebufferConverter converter;

  EXPECT_FALSE(converter.decodeToFramebuffer("image.jpg", renderer, config));
  EXPECT_EQ(jpegdec_test::closeCalls, 1);
  EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
}

TEST_F(JpegDecoderPolicyTest, SuccessfulDecodeUsesPsramAndClosesTakenFileExactlyOnce) {
  fakeheap::internal.free = MemoryBudget::IMAGE_DECODER_HEADROOM;
  fakeheap::internal.largest = 1;
  fakeheap::external.free = MemoryBudget::EPUB_PSRAM_RESERVE + sizeof(JPEGDEC);
  fakeheap::external.largest = sizeof(JPEGDEC);
  GfxRenderer renderer;
  RenderConfig config{};
  config.maxWidth = 320;
  config.maxHeight = 240;
  JpegToFramebufferConverter converter;

  EXPECT_TRUE(converter.decodeToFramebuffer("image.jpg", renderer, config));
  EXPECT_EQ(fakeheap::external.attempts, 1u);
  EXPECT_EQ(fakeheap::internal.attempts, 0u);
  EXPECT_EQ(jpegdec_test::closeCalls, 1);
  EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
}

TEST_F(JpegDecoderPolicyTest, DownsamplesWideChapterOrnamentWithoutPsram) {
  fakeheap::reset(false);
  jpegdec_test::width = 4638;
  jpegdec_test::height = 289;
  RenderConfig config{};
  config.useExactDimensions = true;
  config.maxWidth = 394;
  config.maxHeight = 25;
  GfxRenderer renderer;
  JpegToFramebufferConverter converter;

  ASSERT_TRUE(converter.decodeToFramebuffer("image.jpg", renderer, config));
  EXPECT_EQ(jpegdec_test::decodeOptions, JPEG_SCALE_EIGHTH);
  EXPECT_EQ(fakeheap::internal.attempts, 1u);
  EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
}

TEST_F(JpegDecoderPolicyTest, RejectsWideJpegsOutsideDownsampleLimits) {
  GfxRenderer renderer;
  JpegToFramebufferConverter converter;
  RenderConfig config{};
  config.maxWidth = 394;
  config.maxHeight = 25;

  const auto expectRejected = [&](int width, int height) {
    jpegdec_test::width = width;
    jpegdec_test::height = height;
    EXPECT_FALSE(converter.decodeToFramebuffer("image.jpg", renderer, config)) << width << "x" << height;
    EXPECT_EQ(jpegdec_test::decodeOptions, -1);
    EXPECT_EQ(Storage.openHandles("image.jpg"), 0);
  };
  expectRejected(8193, 289);
  expectRejected(4638, 1400);  // Over the original source-pixel budget.
  config.maxWidth = 0;
  config.maxHeight = 0;
  expectRejected(4638, 289);  // Full-size decode.
}

TEST_F(JpegDecoderPolicyTest, RejectsInvalidZoomOutputBeforeOpeningSource) {
  GfxRenderer renderer;
  JpegToFramebufferConverter converter;
  uint8_t pixels[4]{};
  RenderConfig config{};
  config.maxWidth = 5;
  config.maxHeight = 2;
  config.useExactDimensions = true;
  config.pixels = pixels;
  config.pixelCapacity = sizeof(pixels) - 1;
  EXPECT_FALSE(converter.decodeToFramebuffer("image.jpg", renderer, config));
  config.pixelCapacity = sizeof(pixels);
  EXPECT_TRUE(config.validOutput());
  config.x = 1;
  EXPECT_FALSE(config.validOutput());
  config.x = 0;
  config.cachePath = "page.pxc";
  EXPECT_FALSE(config.validOutput());
  config.cacheOnly = true;
  EXPECT_FALSE(config.validOutput());
  config.pixels = nullptr;
  EXPECT_TRUE(config.validOutput());
  EXPECT_TRUE(config.offscreen());
  config.cachePath.clear();
  EXPECT_FALSE(config.validOutput());
  EXPECT_EQ(jpegdec_test::closeCalls, 0);
}
