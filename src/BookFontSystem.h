#pragma once

#if CROSSINK_SCALABLE_FONTS
#include <HalScalableFont.h>

#include <array>
#include <memory>
#include <string>

class Epub;
class GfxRenderer;

// Owns publisher faces for one reader session; families load when layout requests them.
class BookFontSystem {
 public:
  void ensure(Epub& epub, GfxRenderer& renderer, bool enabled);
  void open(Epub& epub, GfxRenderer& renderer);
  void close();
  int resolve(uint32_t family, uint8_t points);
  bool hasLoadedFamily(uint32_t family) const;
  bool copyFamilyName(uint32_t family, char* name, size_t capacity);
  uint32_t requestedFaces() const { return requestedFaces_; }
  uint32_t loadedFaces() const;
  uint32_t previewFontLoadMs() const { return previewFontLoadMs_; }
  uint32_t faceSignature(uint32_t mask) const;
  bool restoreFaces(uint32_t mask, uint32_t loaded, uint32_t signature);
  uint32_t signature() const { return signature_; }
  // A preview may reopen verified cached families and register new sizes,
  // but must not extract fonts or change an existing glyph fallback.
  class RelayoutFontScope {
   public:
    explicit RelayoutFontScope(BookFontSystem& system, bool enabled = true)
        : system_(system), previous_(system.previewNeedsExact_) {
      if (enabled) system_.previewNeedsExact_ = &needsExact_;
    }
    ~RelayoutFontScope() { system_.previewNeedsExact_ = previous_; }
    RelayoutFontScope(const RelayoutFontScope&) = delete;
    RelayoutFontScope& operator=(const RelayoutFontScope&) = delete;
    bool needsExact() const { return needsExact_; }

   private:
    BookFontSystem& system_;
    bool* previous_;
    bool needsExact_ = false;
  };
  bool relayoutFontsNeedExact() const { return previewNeedsExact_ && *previewNeedsExact_; }
  bool usesResidentRelayoutFonts() const { return previewNeedsExact_ != nullptr; }

 private:
  static constexpr size_t MaxFaces = 32;
  struct Face {
    uint32_t family = 0;
    uint8_t style = 0;
    bool attempted = false;
    bool registered = false;
    bool temporaryExtraction = false;
    uint64_t registeredSizes = 0;
    std::string href;
    std::unique_ptr<HalScalableFont> font;
  };
  std::array<Face, MaxFaces> faces_{};
  GfxRenderer* renderer_ = nullptr;
  size_t faceCount_ = 0;
  uint32_t signature_ = 0;
  Epub* book_ = nullptr;
  std::string cachePath_;
  size_t remainingBytes_ = 4U * 1024U * 1024U;
  uint32_t requestedFaces_ = 0;
  uint32_t previewFontLoadMs_ = 0;
  bool* previewNeedsExact_ = nullptr;
  int resolvePreviewFamily(uint32_t family, uint8_t points);
  std::string publisherFontPath(size_t index, const char* suffix) const;
  void loadFace(size_t index, bool cacheOnly = false);
  bool registerFamily(uint32_t family, uint8_t points);
  bool registerPointSize(uint32_t family, size_t regular, uint8_t points);
  void loadFamily(uint32_t family);
  static int fontId(uint32_t family, uint8_t points);
};
extern BookFontSystem bookFontSystem;
#endif
