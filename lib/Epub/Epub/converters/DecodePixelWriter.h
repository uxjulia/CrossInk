#pragma once

#include "DirectPixelWriter.h"

#if defined(ARDUINO) || defined(ESP_PLATFORM) || defined(CROSSINK_ACCELERATED_IMAGES)
#include <ImagePackedWriter.h>
#endif

#if defined(CROSSINK_ACCELERATED_IMAGES) && CROSSINK_ACCELERATED_IMAGES
#include <Memory.h>

#include <optional>

// Buffers only the already quantized destination span, so decoders retain
// their sampling, tone mapping, error handling, and persistent cache format.
struct DecodePixelScratch {
  std::unique_ptr<uint8_t[]> storage;
  size_t bytes = 0;

  void reserve(int width) {
    if (width <= 0 || width > 2048) return;
    // One staging row and one eight-row portrait tile.
    bytes = static_cast<size_t>((width + 3) / 4) * 9;
    storage = makeUniqueNoThrow<uint8_t[]>(bytes);
  }
};

class DecodePixelWriter {
 public:
  ~DecodePixelWriter() { finishRow(); }

  void init(GfxRenderer& renderer, bool bufferOnly, bool grayscale, bool mono, int x0, int x1, int y0, int y1,
            DecodePixelScratch* scratch = nullptr) {
    scalar.init(renderer, grayscale, mono);
    // Buffer-only decodes feed DirectCacheWriter. Disable both the scalar and packed framebuffer paths.
    if (bufferOnly) {
      scalar.clipRows = 0;
      return;
    }
    x0_ = x0;
    width_ = x1 - x0;
    if (!scalar.grayscale || scalar.finalMonochrome || width_ <= 0 || width_ > 2048 || scalar.phyXStepX != 0 ||
        y0 >= y1)
      return;
    const size_t rowBytes = (width_ + 3) / 4;
    // JPEG callbacks reuse a workspace for the entire image. If the single
    // allocation failed, don't retry it for every decoder block.
    if (scratch && (!scratch->storage || scratch->bytes < rowBytes * 9)) return;
    const std::span<uint8_t> tileStorage =
        scratch ? std::span<uint8_t>(scratch->storage.get() + rowBytes, rowBytes * 8) : std::span<uint8_t>();
    const auto plane = scalar.mode == GfxRenderer::GRAYSCALE_LSB   ? glyphBitmap::Plane::GrayLSB
                       : scalar.mode == GfxRenderer::GRAYSCALE_MSB ? glyphBitmap::Plane::GrayMSB
                                                                   : glyphBitmap::Plane::BW;
    packed.emplace(glyphBitmap::Target{scalar.fb,
                                       renderer.getDisplayWidth(),
                                       scalar.displayWidthBytes,
                                       scalar.originY,
                                       scalar.clipRows,
                                       {scalar.phyXBase, scalar.phyYBase + x0 * scalar.phyYStepX, scalar.phyXStepX,
                                        scalar.phyYStepX, scalar.phyXStepY, scalar.phyYStepY}},
                   width_, 0, width_, y0, y1, plane, scalar.absoluteGray, false, true, tileStorage);
    if (!packed->isActive()) return;
    if (scratch) {
      row = scratch->storage.get();
    } else {
      ownedRow = makeUniqueNoThrow<uint8_t[]>(rowBytes);
      row = ownedRow.get();
    }
  }

  void beginRow(int y) {
    finishRow();
    scalar.beginRow(y);
    screenY_ = y;
    sequential_ = static_cast<bool>(row);
  }

  void writePixel(int x, uint8_t value) {
    if (!sequential_ || x != x0_ + count_ || count_ >= width_) {
      finishRow();
      if (sequential_) packed->flush();
      sequential_ = false;
      scalar.writePixel(x, value);
      return;
    }
    const int lane = count_ & 3;
    auto& byte = row[count_++ >> 2];
    if (lane == 0) byte = 0;
    byte |= (value & 3u) << (6 - 2 * lane);
  }

 private:
  void finishRow() {
    if (count_ == 0) return;
    if (count_ == width_) {
      packed->writeRow(row, screenY_);
    } else {
      // A decoder can stop halfway through a row. Preserve only written
      // pixels, and flush preceding whole rows before drawing scalar output.
      packed->flush();
      for (int i = 0; i < count_; ++i) {
        scalar.writePixel(x0_ + i, (row[i >> 2] >> (6 - 2 * (i & 3))) & 3);
      }
    }
    count_ = 0;
  }

  DirectPixelWriter scalar;
  std::optional<imagePacked::Writer> packed;
  std::unique_ptr<uint8_t[]> ownedRow;
  uint8_t* row = nullptr;
  int x0_ = 0, width_ = 0, screenY_ = 0, count_ = 0;
  bool sequential_ = false;
};
#else
struct DecodePixelWriter : DirectPixelWriter {
  void init(GfxRenderer& renderer, bool bufferOnly, bool grayscale, bool mono, int, int, int, int) {
    DirectPixelWriter::init(renderer, grayscale, mono);
    if (bufferOnly) clipRows = 0;
  }
};
#endif
