#pragma once
#include <HalStorage.h>
#include <Memory.h>

#include <memory>
#include <string>

#include "Block.h"

struct ImageDimensions;

class ImageBlock final : public Block {
 public:
  ImageBlock(std::string imagePath, std::string sourcePath, int16_t width, int16_t height);
  // Zoom targets retain the source and dimensions. The first-draw buffer belongs to the page.
  ImageBlock(const ImageBlock& other) : ImageBlock(other.imagePath, other.sourcePath, other.width, other.height) {}
  ImageBlock(ImageBlock&&) = default;
  ~ImageBlock() override = default;

  const std::string& getImagePath() const { return imagePath; }
  ImageBlock zoomSource() const;
  int16_t getWidth() const { return width; }
  int16_t getHeight() const { return height; }

  // Full-resolution access for the zoom viewer. Pixels are packed 2-bit rows of (width + 3) / 4 bytes.
  bool getSourceDimensions(ImageDimensions& dimensions) const;
  bool decodePixels(GfxRenderer& renderer, int targetWidth, int targetHeight, uint8_t* pixels, size_t capacity) const;
  static void drawPixels(GfxRenderer& renderer, const uint8_t* pixels, int pixelWidth, int pixelHeight, int x, int y,
                         bool grayscale);

  void prepareCache(bool grayscale) const;
  bool hasValidCache(bool grayscale) const;
  bool prepareZoomCache(GfxRenderer& renderer, const std::string& path, int w, int h) const;
  static bool drawZoomCache(GfxRenderer& renderer, const std::string& path, int x, int y, int w, int h, bool grayscale);
  bool drawFittedImage(GfxRenderer& renderer, int x, int y, int w, int h) const;
  bool needsDecode(bool grayscale) const;
  void renderPlaceholder(GfxRenderer& renderer, int x, int y, bool foregroundBlack) const;
  static void clearSessionRenderFailures();
  static bool hasRenderFailures();
  static void releaseSessionPixelCache();

  // The section builder only reads image headers. The reader supplies this
  // allocation-free callback pair to seed a bundled pixel cache or extract the
  // original image on its first render.
  using ExtractFn = bool (*)(void* context, const char* sourcePath, const char* destinationPath);
  using SeedCacheFn = bool (*)(void* context, const char* sourcePath, int width, int height,
                               const char* destinationPath, Print* preview);
  using LoadFn = HeapByteBuffer (*)(void*, const char*, size_t&);
  static void setExtractor(void* context, ExtractFn extract, SeedCacheFn seedCache, LoadFn load = nullptr);

  BlockType getType() override { return IMAGE_BLOCK; }
  bool isEmpty() override { return false; }

  bool render(GfxRenderer& renderer, const int x, const int y, const bool foregroundBlack, bool imageGrayscale = true);
  bool serialize(Print& file);
  static std::unique_ptr<ImageBlock> deserialize(FsFile& file);

 private:
  bool ensureSourceFile() const;

  mutable HeapByteBuffer firstBase;
  std::string imagePath;
  std::string sourcePath;
  int16_t width;
  int16_t height;

  static void* extractContext;
  static ExtractFn extractFn;
  static SeedCacheFn seedCacheFn;
  static LoadFn loadFn;
};
