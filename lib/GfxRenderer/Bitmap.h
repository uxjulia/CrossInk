#pragma once

#include <HalStorage.h>

#include <cstdint>
#include <memory>

#include "BitmapHelpers.h"

#pragma pack(push, 1)
struct BmpHeader {
  struct {
    uint16_t bfType;
    uint32_t bfSize;
    uint16_t bfReserved1;
    uint16_t bfReserved2;
    uint32_t bfOffBits;
  } fileHeader;
  struct {
    uint32_t biSize;
    int32_t biWidth;
    int32_t biHeight;
    uint16_t biPlanes;
    uint16_t biBitCount;
    uint32_t biCompression;
    uint32_t biSizeImage;
    int32_t biXPelsPerMeter;
    int32_t biYPelsPerMeter;
    uint32_t biClrUsed;
    uint32_t biClrImportant;
  } infoHeader;
  struct RgbQuad {
    uint8_t rgbBlue;
    uint8_t rgbGreen;
    uint8_t rgbRed;
    uint8_t rgbReserved;
  };
  RgbQuad colors[2];
};
#pragma pack(pop)

enum class BmpReaderError : uint8_t {
  Ok = 0,
  FileInvalid,
  SeekStartFailed,

  NotBMP,
  DIBTooSmall,

  BadPlanes,
  UnsupportedBpp,
  UnsupportedCompression,

  BadDimensions,
  ImageTooLarge,
  PaletteTooLarge,

  SeekPixelDataFailed,
  BufferTooSmall,
  OomRowBuffer,
  ShortReadRow,
};

class Bitmap {
 public:
  static const char* errorToString(BmpReaderError err);

  explicit Bitmap(HalFile& file, bool dithering = false, ImageToneProfile toneProfile = ImageToneProfile::Legacy)
      : file(file), dithering(dithering), toneProfile(toneProfile) {}
  ~Bitmap();
  BmpReaderError parseHeaders();
  BmpReaderError readNextRow(uint8_t* data, uint8_t* rowBuffer) const;
  BmpReaderError rewindToData() const;
  // Unprocessed luminance of display-order row y (0 = top), without changing dither state.
  BmpReaderError readRowGray(int y, uint8_t* gray, size_t grayCapacity, uint8_t* rowBuffer, size_t rowCapacity) const;
  int getSourceWidth() const { return width; }
  int getSourceHeight() const { return height; }
  bool hasNativePalette() const { return nativePalette; }
  // Downsample high-color images before error diffusion. This is intentionally
  // limited to smaller output dimensions; the renderer still handles upscale.
  bool setDitheredOutputSize(int targetWidth, int targetHeight);
  ImageToneProfile getToneProfile() const { return toneProfile; }
  int getWidth() const { return outputWidth; }
  int getHeight() const { return outputHeight; }
  bool isTopDown() const { return topDown; }
  bool hasGreyscale() const { return bpp > 1; }
  int getRowBytes() const { return rowBytes; }
  bool is1Bit() const { return bpp == 1; }
  uint16_t getBpp() const { return bpp; }

 private:
  static uint16_t readLE16(HalFile& f);
  static uint32_t readLE32(HalFile& f);
  uint8_t pixelLuminance(const uint8_t* row, int x) const;
  BmpReaderError readAveragedRow(uint8_t* rowBuffer) const;

  HalFile& file;
  bool dithering = false;
  ImageToneProfile toneProfile = ImageToneProfile::Legacy;
  int width = 0;
  int height = 0;
  bool topDown = false;
  uint32_t bfOffBits = 0;
  uint16_t bpp = 0;
  uint32_t colorsUsed = 0;
  bool nativePalette = false;  // true if all palette entries map to native gray levels
  int rowBytes = 0;
  int outputWidth = 0;
  int outputHeight = 0;
  std::unique_ptr<uint32_t[]> resampleSums;
  uint8_t paletteLum[256] = {};

  // Dithering state (mutable for const methods)
  mutable int16_t* errorCurRow = nullptr;
  mutable int16_t* errorNextRow = nullptr;
  mutable int sourceRowsRead = 0;
  mutable int outputRowsRead = 0;

  mutable AtkinsonDitherer* atkinsonDitherer = nullptr;
  mutable FloydSteinbergDitherer* fsDitherer = nullptr;
};
