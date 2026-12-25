#include "JpegToFramebufferConverter.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <JPEGDEC.h>
#include <Logging.h>
#include <Memory.h>
#include <MemoryBudget.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "DecodePixelWriter.h"
#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
#include <ImageOps.h>
#endif
#include "DitherUtils.h"
#include "JpegSamplingBounds.h"
#include "PixelCache.h"
#if defined(BOARD_HAS_PSRAM) && !defined(SIMULATOR)
#include "lowzag/lowzag.h"
#endif

namespace {

// Context struct passed through JPEGDEC callbacks to avoid global mutable state.
// The draw callback receives this via pDraw->pUser (set by setUserPointer()).
// The file I/O callbacks receive the FsFile* via pFile->fHandle (set by jpegOpen()).
struct JpegContext {
  GfxRenderer* renderer{nullptr};
  const RenderConfig* config{nullptr};
  int screenWidth{0};
  int screenHeight{0};

  // Source dimensions after JPEGDEC's built-in scaling
  int scaledSrcWidth{0};
  int scaledSrcHeight{0};

  // Final output dimensions
  int dstWidth{0};
  int dstHeight{0};

  // Fine scale in 16.16 fixed-point (ESP32-C3 has no FPU).
  // X and Y axes use separate scale factors: the aspect ratio of the output (dstWidth/dstHeight)
  // may differ from the source (srcWidth/srcHeight) due to integer rounding of displayHeight.
  // Using a single (X-based) scale for both axes causes the wrong srcRow to be skipped
  // during nearest-neighbor downscaling, potentially losing critical image content.
  int32_t fineScaleFPX{1 << 16};  // X: src -> dst column mapping
  int32_t invScaleFPX{1 << 16};   // X: dst -> src column mapping
  int32_t fineScaleFPY{1 << 16};  // Y: src -> dst row mapping
  int32_t invScaleFPY{1 << 16};   // Y: dst -> src row mapping

  PixelCache cache;
#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
  DecodePixelScratch packedScratch;
#endif
  bool caching{false};
  uint32_t lastYieldMs{0};
};

// File I/O callbacks use pFile->fHandle to access the FsFile*,
// avoiding the need for global file state.
void* jpegOpen(const char* filename, int32_t* size) {
  auto f = makeUniqueNoThrow<FsFile>();
  if (!f) {
    LOG_ERR("JPG", "OOM: JPEG file handle (%u free, %u max alloc)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    return nullptr;
  }
  if (!Storage.openFileForRead("JPG", std::string(filename), *f)) {
    return nullptr;
  }
  *size = f->size();
  return f.release();  // JPEGDEC owns this handle until jpegClose deletes it.
}

void jpegClose(void* handle) {
  FsFile* f = reinterpret_cast<FsFile*>(handle);
  if (f) {
    f->close();
    delete f;
  }
}

// JPEGDEC tracks file position via pFile->iPos internally (e.g. JPEGGetMoreData
// checks iPos < iSize to decide whether more data is available). The callbacks
// MUST maintain iPos to match the actual file position, otherwise progressive
// JPEGs with large headers fail during parsing.
int32_t jpegRead(JPEGFILE* pFile, uint8_t* pBuf, int32_t len) {
  FsFile* f = reinterpret_cast<FsFile*>(pFile->fHandle);
  if (!f) return 0;
  int32_t bytesRead = f->read(pBuf, len);
  if (bytesRead < 0) return 0;
  pFile->iPos += bytesRead;
  return bytesRead;
}

int32_t jpegSeek(JPEGFILE* pFile, int32_t pos) {
  FsFile* f = reinterpret_cast<FsFile*>(pFile->fHandle);
  if (!f) return -1;
  if (!f->seek(pos)) return -1;
  pFile->iPos = pos;
  return pos;
}

// The parser uses this conservative admission budget before extracting an
// image. Keep it in sync with the actual pinned JPEGDEC object below.
static_assert(sizeof(JPEGDEC) <= MemoryBudget::JPEG_DECODER_APPROX_BYTES, "JPEGDEC exceeded its shared memory budget");
static_assert(alignof(JPEGDEC) <= alignof(std::max_align_t), "JPEGDEC needs unsupported heap alignment");

bool initJpegDecoder(HeapObject<JPEGDEC>& decoder, const char* imagePath) {
  const MemoryPool preferredPool = MemoryBudget::jpegDecoderPool(sizeof(JPEGDEC));
  if (preferredPool == MemoryPool::None) {
    MemoryBudget::hasHeapForJpegDecoder("JPG", sizeof(JPEGDEC), imagePath);
    return false;
  }

  if (decoder.init(preferredPool)) {
    const auto internal = byteHeapSnapshot(MemoryPool::Internal);
    const auto psram = byteHeapSnapshot(MemoryPool::Psram);
    LOG_DBG("JPG", "JPEG decoder pool=%s bytes=%u; internal free=%u max=%u; psram free=%u max=%u",
            memoryPoolName(decoder.pool()), static_cast<unsigned>(sizeof(JPEGDEC)),
            static_cast<unsigned>(internal.free), static_cast<unsigned>(internal.largest),
            static_cast<unsigned>(psram.free), static_cast<unsigned>(psram.largest));
    return true;
  }

  if (preferredPool != MemoryPool::Psram) {
    const auto internal = byteHeapSnapshot(MemoryPool::Internal);
    const auto psram = byteHeapSnapshot(MemoryPool::Psram);
    LOG_ERR("JPG",
            "Failed to allocate JPEG decoder in internal heap (%u bytes; internal free=%u max=%u; psram free=%u "
            "max=%u)",
            static_cast<unsigned>(sizeof(JPEGDEC)), static_cast<unsigned>(internal.free),
            static_cast<unsigned>(internal.largest), static_cast<unsigned>(psram.free),
            static_cast<unsigned>(psram.largest));
    return false;
  }

  // A pool snapshot is only a preflight. If PSRAM changed before allocation,
  // take a fresh snapshot and use the established internal route only when it
  // remains safe; never weaken the C3 threshold as a fallback.
  const auto internal = byteHeapSnapshot(MemoryPool::Internal);
  const auto psram = byteHeapSnapshot(MemoryPool::Psram);
  LOG_ERR("JPG",
          "Failed to allocate JPEG decoder in PSRAM (%u bytes; internal free=%u max=%u; psram free=%u max=%u); "
          "checking internal fallback",
          static_cast<unsigned>(sizeof(JPEGDEC)), static_cast<unsigned>(internal.free),
          static_cast<unsigned>(internal.largest), static_cast<unsigned>(psram.free),
          static_cast<unsigned>(psram.largest));
  if (!MemoryBudget::canUseInternalHeapForJpegDecoder(internal)) {
    MemoryBudget::hasHeapForJpegDecoder("JPG", sizeof(JPEGDEC), imagePath);
    return false;
  }
  if (!decoder.init(MemoryPool::Internal)) {
    LOG_ERR("JPG", "Failed to allocate JPEG decoder in safe internal fallback (%u bytes)",
            static_cast<unsigned>(sizeof(JPEGDEC)));
    return false;
  }

  LOG_DBG("JPG", "JPEG decoder pool=internal fallback bytes=%u; internal free=%u max=%u; psram free=%u max=%u",
          static_cast<unsigned>(sizeof(JPEGDEC)), static_cast<unsigned>(byteHeapSnapshot(MemoryPool::Internal).free),
          static_cast<unsigned>(byteHeapSnapshot(MemoryPool::Internal).largest),
          static_cast<unsigned>(byteHeapSnapshot(MemoryPool::Psram).free),
          static_cast<unsigned>(byteHeapSnapshot(MemoryPool::Psram).largest));
  return true;
}

// Choose JPEGDEC's built-in scale factor for coarse downscaling.
// Returns the scale denominator (1, 2, 4, or 8) and sets jpegScaleOption.
int chooseJpegScale(float targetScale, int& jpegScaleOption) {
  if (targetScale <= 0.125f) {
    jpegScaleOption = JPEG_SCALE_EIGHTH;
    return 8;
  }
  if (targetScale <= 0.25f) {
    jpegScaleOption = JPEG_SCALE_QUARTER;
    return 4;
  }
  if (targetScale <= 0.5f) {
    jpegScaleOption = JPEG_SCALE_HALF;
    return 2;
  }
  jpegScaleOption = 0;
  return 1;
}

// Fixed-point 16.16 arithmetic avoids software float emulation on ESP32-C3 (no FPU).
constexpr int FP_SHIFT = 16;
constexpr int32_t FP_ONE = 1 << FP_SHIFT;
constexpr int32_t FP_MASK = FP_ONE - 1;

int drawGrayBlock(JpegContext* ctx, int blockX, int blockY, int stride, int validW, int blockH, const uint8_t* pixels,
                  bool overlapLastRow = false) {
  if (!ctx || !ctx->config || !ctx->renderer) return 0;

  ImageToFramebufferDecoder::yieldDuringDecode(ctx->lastYieldMs);

  if (stride <= 0 || blockH <= 0 || validW <= 0) return 1;

  const bool useDithering = ctx->config->useDithering;
  const bool finalMonochrome = ctx->config->finalMonochrome;
  const auto quantize = [useDithering, finalMonochrome, ctx](uint8_t gray, int outX, int outY) -> uint8_t {
    if (finalMonochrome) {
      return quantizeGrayToMono(gray, outX - ctx->config->x, outY - ctx->config->y, useDithering);
    }
    return useDithering ? applyBayerDither4Level(gray, outX, outY) : gray / 85;
  };
  bool caching = ctx->caching;
  const int32_t fineScaleFPX = ctx->fineScaleFPX;
  const int32_t invScaleFPX = ctx->invScaleFPX;
  const int32_t fineScaleFPY = ctx->fineScaleFPY;
  const int32_t invScaleFPY = ctx->invScaleFPY;
  GfxRenderer& renderer = *ctx->renderer;
  const int cfgX = ctx->config->x;
  const int cfgY = ctx->config->y;

  // Determine destination pixel range covered by this source block
  const int srcYEnd = blockY + blockH - (overlapLastRow ? 1 : 0);
  const int srcXEnd = blockX + validW;

  int dstYStart = (int)((int64_t)blockY * fineScaleFPY >> FP_SHIFT);
  int dstYEnd = (srcYEnd >= ctx->scaledSrcHeight) ? ctx->dstHeight : (int)((int64_t)srcYEnd * fineScaleFPY >> FP_SHIFT);
  int dstXStart = (int)((int64_t)blockX * fineScaleFPX >> FP_SHIFT);
  int dstXEnd = (srcXEnd >= ctx->scaledSrcWidth) ? ctx->dstWidth : (int)((int64_t)srcXEnd * fineScaleFPX >> FP_SHIFT);

  // Pre-clamp destination ranges to screen bounds (eliminates per-pixel screen checks)
  int clampYMax = ctx->dstHeight;
  if (ctx->screenHeight - cfgY < clampYMax) clampYMax = ctx->screenHeight - cfgY;
  if (dstYStart < -cfgY) dstYStart = -cfgY;
  if (dstYEnd > clampYMax) dstYEnd = clampYMax;

  int clampXMax = ctx->dstWidth;
  if (ctx->screenWidth - cfgX < clampXMax) clampXMax = ctx->screenWidth - cfgX;
  if (dstXStart < -cfgX) dstXStart = -cfgX;
  if (dstXEnd > clampXMax) dstXEnd = clampXMax;

  if (dstYStart >= dstYEnd || dstXStart >= dstXEnd) return 1;

  // Pre-compute orientation and render-mode state once per callback invocation
  DecodePixelWriter pw;
  pw.init(renderer, ctx->config->offscreen(), ctx->config->useGrayscale, ctx->config->finalMonochrome, cfgX + dstXStart,
          cfgX + dstXEnd, cfgY + dstYStart, cfgY + dstYEnd
#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
          ,
          &ctx->packedScratch
#endif
  );

  // The cache streams to disk one MCU-row band at a time. Flushing rows below
  // this block (raster order guarantees they are final) repositions the band;
  // cacheOriginY then maps screen rows to the band-local buffer rows. If a flush
  // write fails, stop caching for the rest of this decode (and let finalize drop
  // the partial file) rather than writing past the band buffer.
  DirectCacheWriter cw;
  int cacheOriginY = 0;
  if (caching) {
    if (!ctx->cache.advanceTo(dstYStart)) {
      caching = false;
      ctx->caching = false;
    } else {
      cw.init(ctx->cache.buffer, ctx->cache.bytesPerRow, ctx->cache.bandRows, ctx->cache.originX);
      cacheOriginY = ctx->config->y + ctx->cache.bandStart;
    }
  }

  // === 1:1 fast path: no scaling math ===
  if (fineScaleFPX == FP_ONE && fineScaleFPY == FP_ONE) {
    for (int dstY = dstYStart; dstY < dstYEnd; dstY++) {
      const int outY = cfgY + dstY;
      pw.beginRow(outY);
      if (caching) cw.beginRow(outY, cacheOriginY);
      const uint8_t* row = &pixels[(dstY - blockY) * stride];
#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
      if (useDithering && !finalMonochrome && dstXEnd - dstXStart >= 16) {
        alignas(16) uint8_t levels[64];
        for (int dstX = dstXStart; dstX < dstXEnd;) {
          const int count = std::min(static_cast<int>(sizeof(levels)), dstXEnd - dstX);
          const int startX = cfgX + dstX;
          imageops::ditherBayer4LevelSpan(row + dstX - blockX, levels, count, startX, outY);
          for (int i = 0; i < count; ++i) {
            pw.writePixel(startX + i, levels[i]);
            if (caching) cw.writePixel(startX + i, levels[i]);
          }
          dstX += count;
        }
        continue;
      }
#endif
      for (int dstX = dstXStart; dstX < dstXEnd; dstX++) {
        const int outX = cfgX + dstX;
        uint8_t gray = row[dstX - blockX];
        const uint8_t dithered = quantize(gray, outX, outY);
        pw.writePixel(outX, dithered);
        if (caching) cw.writePixel(outX, dithered);
      }
    }
    return 1;
  }

  // === Bilinear interpolation (upscale: fineScale > 1.0) ===
  // Smooths block boundaries that would otherwise create visible banding
  // on progressive JPEG DC-only decode (1/8 resolution upscaled to target).
  if (fineScaleFPX > FP_ONE || fineScaleFPY > FP_ONE) {
    const auto [safeXStart, safeXEnd] = jpegSampling::interiorRange(dstXStart, dstXEnd, blockX, validW, invScaleFPX);

    for (int dstY = dstYStart; dstY < dstYEnd; dstY++) {
      const int outY = cfgY + dstY;
      pw.beginRow(outY);
      if (caching) cw.beginRow(outY, cacheOriginY);
      const int64_t srcFyFP = int64_t{dstY} * invScaleFPY;
      const int32_t fy = srcFyFP & FP_MASK;
      const int32_t fyInv = FP_ONE - fy;
      int ly0 = (srcFyFP >> FP_SHIFT) - blockY;
      int ly1 = ly0 + 1;
      if (ly0 < 0) ly0 = 0;
      if (ly1 < 0) ly1 = 0;
      if (ly0 >= blockH) ly0 = blockH - 1;
      if (ly1 >= blockH) ly1 = blockH - 1;

      const uint8_t* row0 = &pixels[ly0 * stride];
      const uint8_t* row1 = &pixels[ly1 * stride];

      // Left edge (with X boundary clamping)
      for (int dstX = dstXStart; dstX < safeXStart; dstX++) {
        const int outX = cfgX + dstX;
        const int64_t srcFxFP = int64_t{dstX} * invScaleFPX;
        const int32_t fx = srcFxFP & FP_MASK;
        const int32_t fxInv = FP_ONE - fx;
        int lx0 = (srcFxFP >> FP_SHIFT) - blockX;
        int lx1 = lx0 + 1;
        if (lx0 < 0) lx0 = 0;
        if (lx1 < 0) lx1 = 0;
        if (lx0 >= validW) lx0 = validW - 1;
        if (lx1 >= validW) lx1 = validW - 1;

        int top = ((int)row0[lx0] * fxInv + (int)row0[lx1] * fx) >> FP_SHIFT;
        int bot = ((int)row1[lx0] * fxInv + (int)row1[lx1] * fx) >> FP_SHIFT;
        uint8_t gray = (uint8_t)((top * fyInv + bot * fy) >> FP_SHIFT);

        const uint8_t dithered = quantize(gray, outX, outY);
        pw.writePixel(outX, dithered);
        if (caching) cw.writePixel(outX, dithered);
      }

      // Interior (no X boundary checks — lx0 and lx0+1 guaranteed in bounds)
      for (int dstX = safeXStart; dstX < safeXEnd; dstX++) {
        const int outX = cfgX + dstX;
        const int64_t srcFxFP = int64_t{dstX} * invScaleFPX;
        const int32_t fx = srcFxFP & FP_MASK;
        const int32_t fxInv = FP_ONE - fx;
        const int lx0 = (srcFxFP >> FP_SHIFT) - blockX;

        int top = ((int)row0[lx0] * fxInv + (int)row0[lx0 + 1] * fx) >> FP_SHIFT;
        int bot = ((int)row1[lx0] * fxInv + (int)row1[lx0 + 1] * fx) >> FP_SHIFT;
        uint8_t gray = (uint8_t)((top * fyInv + bot * fy) >> FP_SHIFT);

        const uint8_t dithered = quantize(gray, outX, outY);
        pw.writePixel(outX, dithered);
        if (caching) cw.writePixel(outX, dithered);
      }

      // Right edge (with X boundary clamping)
      for (int dstX = safeXEnd; dstX < dstXEnd; dstX++) {
        const int outX = cfgX + dstX;
        const int64_t srcFxFP = int64_t{dstX} * invScaleFPX;
        const int32_t fx = srcFxFP & FP_MASK;
        const int32_t fxInv = FP_ONE - fx;
        int lx0 = (srcFxFP >> FP_SHIFT) - blockX;
        int lx1 = lx0 + 1;
        if (lx0 >= validW) lx0 = validW - 1;
        if (lx1 >= validW) lx1 = validW - 1;

        int top = ((int)row0[lx0] * fxInv + (int)row0[lx1] * fx) >> FP_SHIFT;
        int bot = ((int)row1[lx0] * fxInv + (int)row1[lx1] * fx) >> FP_SHIFT;
        uint8_t gray = (uint8_t)((top * fyInv + bot * fy) >> FP_SHIFT);

        const uint8_t dithered = quantize(gray, outX, outY);
        pw.writePixel(outX, dithered);
        if (caching) cw.writePixel(outX, dithered);
      }
    }
    return 1;
  }

  // === Nearest-neighbor (downscale: fineScale < 1.0) ===
  for (int dstY = dstYStart; dstY < dstYEnd; dstY++) {
    const int outY = cfgY + dstY;
    pw.beginRow(outY);
    if (caching) cw.beginRow(outY, cacheOriginY);
    const int32_t srcFyFP = dstY * invScaleFPY;
    int ly = (srcFyFP >> FP_SHIFT) - blockY;
    if (ly < 0) ly = 0;
    if (ly >= blockH) ly = blockH - 1;
    const uint8_t* row = &pixels[ly * stride];

    for (int dstX = dstXStart; dstX < dstXEnd; dstX++) {
      const int outX = cfgX + dstX;
      const int32_t srcFxFP = dstX * invScaleFPX;
      int lx = (srcFxFP >> FP_SHIFT) - blockX;
      if (lx < 0) lx = 0;
      if (lx >= validW) lx = validW - 1;
      uint8_t gray = row[lx];

      const uint8_t dithered = quantize(gray, outX, outY);
      pw.writePixel(outX, dithered);
      if (caching) cw.writePixel(outX, dithered);
    }
  }

  return 1;
}

int jpegDrawCallback(JPEGDRAW* draw) {
  // JPEGDEC emits tightly packed 8-bit grayscale; iWidthUsed is the clipped width.
  return drawGrayBlock(static_cast<JpegContext*>(draw->pUser), draw->x, draw->y, draw->iWidth, draw->iWidthUsed,
                       draw->iHeight, reinterpret_cast<const uint8_t*>(draw->pPixels));
}

#if defined(BOARD_HAS_PSRAM) && !defined(SIMULATOR)
// Keep a separate, bounded PSRAM buffer so a malformed or interrupted
// progressive decode cannot leave a partial image in the framebuffer/cache.
struct ProgressiveImage {
  HeapByteBuffer pixels;
  FsFile file;
  const RenderConfig& config;
  size_t inputOffset{0};
  uint32_t lastYieldMs{millis()};
  int width{0};
  int height{0};
  int rowsWritten{0};
};

int readProgressive(void* user, uint8_t* buffer, size_t size) {
  auto& image = *static_cast<ProgressiveImage*>(user);
  if (!image.config.sourceData) return image.file.read(buffer, size);
  const auto length = std::min(size, image.config.sourceSize - image.inputOffset);
  memcpy(buffer, image.config.sourceData + image.inputOffset, length);
  image.inputOffset += length;
  return static_cast<int>(length);
}

void writeProgressiveRow(void* user, int y, int width, const uint8_t* rgb) {
  auto& image = *static_cast<ProgressiveImage*>(user);
  if (width != image.width || y != image.rowsWritten || y >= image.height) return;
  ++image.rowsWritten;
  uint8_t* row = image.pixels.get() + static_cast<size_t>(y) * width;
  for (int x = 0; x < width; ++x, rgb += 3) {
    row[x] = static_cast<uint8_t>((77 * rgb[0] + 150 * rgb[1] + 29 * rgb[2]) >> 8);
  }
}

bool decodeProgressive(const std::string& path, ProgressiveImage& image, int srcWidth, int srcHeight, int dstWidth,
                       int dstHeight) {
  constexpr size_t MAX_MEMORY = 4 * 1024 * 1024;
  constexpr size_t PSRAM_RESERVE = 1024 * 1024;
  const auto pool = byteHeapSnapshot(MemoryPool::Psram);
  if (pool.free <= PSRAM_RESERVE) return false;
  const auto budget = std::min(MAX_MEMORY, pool.free - PSRAM_RESERVE);
  if (!image.config.sourceData && !Storage.openFileForRead("JPG", path, image.file)) return false;

  lowzag_cfg_t options{};
  options.struct_size = sizeof(options);
  options.target_w = std::min(srcWidth, dstWidth);
  options.target_h = std::min(srcHeight, dstHeight);
  options.mem_limit = budget;
  options.read = readProgressive;
  options.read_ctx = &image;
  options.row = writeProgressiveRow;
  options.row_ctx = &image;
  options.alloc = [](void*, size_t size) -> void* {
    return makeAlignedByteBufferNoThrow(size, MemoryPool::Psram).release();
  };
  options.free = [](void*, void* ptr) { HeapByteBuffer owner(static_cast<uint8_t*>(ptr)); };
  options.cancel = [](void* user) {
    auto& image = *static_cast<ProgressiveImage*>(user);
    ImageToFramebufferDecoder::yieldDuringDecode(image.lastYieldMs);
    return 0;
  };
  options.cancel_ctx = &image;
  // The frame header is normally near the beginning. Unusually large
  // metadata ahead of it keeps the established JPEGDEC fallback.
  constexpr size_t MAX_HEADER_BYTES = 64 * 1024;
  HeapByteBuffer header;
  const uint8_t* headerData = image.config.sourceData;
  size_t headerSize = image.config.sourceSize;
  if (!headerData) {
    header = makeAlignedByteBufferNoThrow(MAX_HEADER_BYTES, MemoryPool::Psram);
    if (!header) return false;
    const int bytesRead = image.file.read(header.get(), MAX_HEADER_BYTES);
    if (bytesRead <= 0) return false;
    headerSize = static_cast<size_t>(bytesRead);
    headerData = header.get();
  }

  lowzag_estimate_t estimate{};
  estimate.struct_size = sizeof(estimate);
  int firstScale = 1;
  for (const int scale : {2, 4}) {
    if ((srcWidth + scale - 1) / scale >= options.target_w && (srcHeight + scale - 1) / scale >= options.target_h) {
      firstScale = scale;
    }
  }
  for (int denom = firstScale; denom <= 4; denom *= 2) {
    options.force_scale = denom;
    const auto status = lowzag_estimate(&options, headerData, headerSize, &estimate);
    if (status == LOWZAG_ERR_NOMEM) continue;
    if (status != LOWZAG_OK) return false;
    const size_t pixels = static_cast<size_t>(estimate.out_w) * estimate.out_h;
    if (estimate.scale == denom && estimate.alloc_bytes > 0 && pixels <= pool.largest &&
        estimate.total_bytes <= budget && pixels <= budget - estimate.total_bytes) {
      image.pixels = makeAlignedByteBufferNoThrow(pixels, MemoryPool::Psram);
      if (image.pixels) {
        image.width = estimate.out_w;
        image.height = estimate.out_h;
        // Lowzag's limit excludes the working state; include it in our ceiling.
        options.mem_limit = budget - pixels - estimate.working_bytes;
        break;
      }
    }
  }
  header.reset();
  if (!image.pixels) return false;
  image.inputOffset = 0;
  if (!image.config.sourceData && !image.file.seek(0)) return false;
  lowzag_info_t info{};
  info.struct_size = sizeof(info);
  if (lowzag_decode(&options, &info) != LOWZAG_OK || image.rowsWritten != image.height ||
      info.rows_delivered != image.height || info.out_w != image.width || info.out_h != image.height) {
    image.pixels.reset();
    return false;
  }
  LOG_INF("JPG", "Progressive JPEG decoded at %dx%d (1/%d; %u bytes peak PSRAM)", info.out_w, info.out_h, info.scale,
          static_cast<unsigned>(estimate.total_bytes + static_cast<size_t>(image.width) * image.height));
  return true;
}
#endif

}  // namespace

bool JpegToFramebufferConverter::getDimensionsStatic(const std::string& imagePath, ImageDimensions& out) {
  HeapObject<JPEGDEC> jpeg;
  if (!initJpegDecoder(jpeg, imagePath.c_str())) {
    LOG_ERR("JPG", "Failed to allocate JPEG decoder for dimensions");
    return false;
  }

  // JPEGDEC does not close a file when JPEGInit rejects a malformed header,
  // and close() is not idempotent. Keep exactly one close after every attempt.
  const auto closeJpeg = ScopedCleanup{[&jpeg] { jpeg->close(); }};
  int rc = jpeg->open(imagePath.c_str(), jpegOpen, jpegClose, jpegRead, jpegSeek, nullptr);
  if (rc != 1) {
    LOG_ERR("JPG", "Failed to open JPEG for dimensions (err=%d): %s", jpeg->getLastError(), imagePath.c_str());
    return false;
  }

  out.width = jpeg->getWidth();
  out.height = jpeg->getHeight();

  return true;
}

bool JpegToFramebufferConverter::decodeToFramebuffer(const std::string& imagePath, GfxRenderer& renderer,
                                                     const RenderConfig& config) {
  if (!config.validOutput()) return false;
  HeapObject<JPEGDEC> jpeg;
  if (!initJpegDecoder(jpeg, imagePath.c_str())) {
    LOG_ERR("JPG", "Failed to allocate JPEG decoder");
    return false;
  }

  JpegContext ctx;
  ctx.renderer = &renderer;
  ctx.config = &config;
  ctx.screenWidth = config.offscreen() ? config.maxWidth : renderer.getScreenWidth();
  ctx.screenHeight = config.offscreen() ? config.maxHeight : renderer.getScreenHeight();

  // Keep exactly one close after every attempted open, including malformed
  // JPEGs where JPEGDEC returns from JPEGInit without closing its file handle.
  bool jpegOpenAttempted = false;
  const auto closeJpeg = ScopedCleanup{[&] {
    if (jpegOpenAttempted) jpeg->close();
  }};
  const auto openJpeg = [&] {
    jpegOpenAttempted = true;
    return config.sourceData ? jpeg->openRAM(const_cast<uint8_t*>(config.sourceData),
                                             static_cast<int>(config.sourceSize), jpegDrawCallback)
                             : jpeg->open(imagePath.c_str(), jpegOpen, jpegClose, jpegRead, jpegSeek, jpegDrawCallback);
  };
  int rc = openJpeg();
  if (rc != 1) {
    LOG_ERR("JPG", "Failed to open JPEG (err=%d): %s", jpeg->getLastError(), imagePath.c_str());
    return false;
  }

  int srcWidth = jpeg->getWidth();
  int srcHeight = jpeg->getHeight();

  if (srcWidth <= 0 || srcHeight <= 0) {
    LOG_ERR("JPG", "Invalid JPEG dimensions: %dx%d", srcWidth, srcHeight);
    return false;
  }

  const bool isProgressive = jpeg->getJPEGType() == JPEG_MODE_PROGRESSIVE;

  // Calculate overall target scale
  float targetScale;
  int destWidth, destHeight;

  if (config.useExactDimensions && config.maxWidth > 0 && config.maxHeight > 0) {
    destWidth = config.maxWidth;
    destHeight = config.maxHeight;
    targetScale = (float)destWidth / srcWidth;
  } else {
    float scaleX = (config.maxWidth > 0 && srcWidth > config.maxWidth) ? (float)config.maxWidth / srcWidth : 1.0f;
    float scaleY = (config.maxHeight > 0 && srcHeight > config.maxHeight) ? (float)config.maxHeight / srcHeight : 1.0f;
    targetScale = (scaleX < scaleY) ? scaleX : scaleY;
    if (targetScale > 1.0f) targetScale = 1.0f;

    destWidth = (int)(srcWidth * targetScale);
    destHeight = (int)(srcHeight * targetScale);
  }

  // At half scale or smaller, JPEGDEC streams at most 4096 decoded columns from an 8192-wide source.
  const int maxSourceWidth = targetScale <= 0.5f ? 2 * MAX_JPEG_SOURCE_WIDTH : MAX_JPEG_SOURCE_WIDTH;
  if (!validateImageDimensions(srcWidth, srcHeight, "JPEG", maxSourceWidth)) {
    return false;
  }

  // Choose JPEGDEC built-in scaling for coarse downscaling.
  // Progressive JPEGs: JPEGDEC forces JPEG_SCALE_EIGHTH internally (DC-only
  // decode produces 1/8 resolution). We must match this to avoid the if/else
  // priority chain in DecodeJPEG selecting a different scale.
  int jpegScaleOption;
  int jpegScaleDenom;
  if (isProgressive) {
    jpegScaleOption = JPEG_SCALE_EIGHTH;
    jpegScaleDenom = 8;
  } else {
    jpegScaleDenom = chooseJpegScale(targetScale, jpegScaleOption);
  }

  if (destWidth <= 0 || destHeight <= 0) {
    LOG_ERR("JPG", "Degenerate output dimensions %dx%d for %s, skipping render", destWidth, destHeight,
            imagePath.c_str());
    return false;
  }

  bool fullProgressive = false;
  bool attemptedProgressive = false;
  ctx.scaledSrcWidth = (srcWidth + jpegScaleDenom - 1) / jpegScaleDenom;
  ctx.scaledSrcHeight = (srcHeight + jpegScaleDenom - 1) / jpegScaleDenom;
#if defined(BOARD_HAS_PSRAM) && !defined(SIMULATOR)
  ProgressiveImage progressive{.config = config};
  if (isProgressive && psramHeapAvailable()) {
    attemptedProgressive = true;
    // Don't keep JPEGDEC's input open across a second reader or the cache writer.
    jpeg->close();
    jpegOpenAttempted = false;
    fullProgressive = decodeProgressive(imagePath, progressive, srcWidth, srcHeight, destWidth, destHeight);
    if (!config.sourceData) progressive.file.close();
    if (!fullProgressive && openJpeg() != 1) {
      LOG_ERR("JPG", "Failed to reopen progressive JPEG for fallback (err=%d)", jpeg->getLastError());
      return false;
    }
  }
  if (fullProgressive) {
    ctx.scaledSrcWidth = progressive.width;
    ctx.scaledSrcHeight = progressive.height;
  }
#endif
  if (isProgressive && !fullProgressive) LOG_INF("JPG", "Using progressive JPEG DC-only fallback");
  ctx.dstWidth = destWidth;
  ctx.dstHeight = destHeight;
  if (ctx.scaledSrcWidth <= 0 || ctx.scaledSrcHeight <= 0) {
    LOG_ERR("JPG", "Invalid scaled JPEG dimensions: src=%dx%d scaled=%dx%d dst=%dx%d", srcWidth, srcHeight,
            ctx.scaledSrcWidth, ctx.scaledSrcHeight, destWidth, destHeight);
    return false;
  }

  ctx.fineScaleFPX = (int32_t)((int64_t)destWidth * FP_ONE / ctx.scaledSrcWidth);
  ctx.fineScaleFPY = (int32_t)((int64_t)destHeight * FP_ONE / ctx.scaledSrcHeight);
  ctx.invScaleFPX = (int32_t)((int64_t)ctx.scaledSrcWidth * FP_ONE / destWidth);
  ctx.invScaleFPY = (int32_t)((int64_t)ctx.scaledSrcHeight * FP_ONE / destHeight);

  // Set pixel type to 8-bit grayscale (must be after open())
  if (!fullProgressive) {
    jpeg->setPixelType(EIGHT_BIT_GRAYSCALE);
    jpeg->setUserPointer(&ctx);
  }

  // Start streaming the pixel cache to disk. The band only needs to hold the
  // tallest single decode block: a JPEGDEC MCU cell is at most 16 scaled-source
  // rows tall, which our fine scale maps to this many output rows.
  // A temporary PSRAM shortage should not leave a blocky image in the
  // detailed JPEG cache. C3 retains its original cache behavior.
  ctx.caching = config.pixels || (!config.cachePath.empty() && (!attemptedProgressive || fullProgressive));
  if (config.pixels) {
    ctx.cache.beginExternal(config.pixels, destWidth, destHeight);
  } else if (ctx.caching) {
    const int maxBlockDstRows = (int)(((int64_t)16 * ctx.fineScaleFPY) >> FP_SHIFT) + 2;
    if (config.cacheOnly) {
      const size_t rows = std::min(destHeight, std::max(PixelCache::MIN_BAND_ROWS, maxBlockDstRows + 2));
      const size_t bytes = (rows + 1) * ((destWidth + 3) / 4);
      if (!MemoryBudget::canAllocateInternal(bytes, MemoryBudget::IMAGE_DECODER_HEADROOM)) return false;
    }
    if (!ctx.cache.begin(config.cachePath, destWidth, destHeight, config.x, config.y, maxBlockDstRows,
                         config.cacheOnly)) {
      LOG_ERR("JPG", "Failed to start cache stream, continuing without caching");
      ctx.caching = false;
    }
  }

#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
  if (!config.offscreen() && config.useGrayscale && !config.finalMonochrome && !renderer.isDisplayInverted() &&
      (renderer.getOrientation() == GfxRenderer::Portrait ||
       renderer.getOrientation() == GfxRenderer::PortraitInverted)) {
    const int visibleWidth = std::min(ctx.screenWidth, config.x + destWidth) - std::max(0, config.x);
    ctx.packedScratch.reserve(visibleWidth);
  }
#endif
  ctx.lastYieldMs = millis();
  const uint32_t decodeStarted = millis();
#if defined(BOARD_HAS_PSRAM) && !defined(SIMULATOR)
  if (fullProgressive) {
    for (int y = 0; y < progressive.height; y += 16) {
      const int end = std::min(y + 16, progressive.height);
      // Keep the next row for interpolation, but leave its output to the next band.
      const bool overlap = end < progressive.height;
      drawGrayBlock(&ctx, 0, y, progressive.width, progressive.width, end - y + overlap,
                    progressive.pixels.get() + static_cast<size_t>(y) * progressive.width, overlap);
    }
    rc = 1;
  } else
#endif
  {
    rc = jpeg->decode(0, 0, jpegScaleOption);
  }
  LOG_DBG("JPG", "Decoded %s: ok=%d time=%ums", imagePath.c_str(), rc == 1,
          static_cast<unsigned>(millis() - decodeStarted));

  if (rc != 1) {
    LOG_ERR("JPG", "Decode failed (rc=%d, lastError=%d)", rc, jpeg->getLastError());
    if (ctx.caching) ctx.cache.abort();
    return false;
  }

  // Finalize the streamed cache file. Note: a flush failure mid-decode clears
  // ctx.caching (the partial file is dropped), so re-read the flag here.
  const bool cacheComplete = ctx.caching && ctx.cache.finalize();
  return !config.cacheOnly || cacheComplete;
}

bool JpegToFramebufferConverter::supportsFormat(const std::string& extension) {
  return FsHelpers::hasJpgExtension(extension);
}
