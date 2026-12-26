#pragma once
#include <EpdFontFamily.h>

#include <map>

class GfxRenderer {
 public:
  // The loader tests install fallback faces directly, without rendering text.
  void setFilenameFallbackPreparation(void (*)(GfxRenderer&, int, const char*, uint32_t, EpdFontFamily::Style)) {}
  const std::map<int, EpdFontFamily>& getFontMap() const { return fonts; }
  std::map<int, EpdFontFamily> fonts;
  unsigned bindings = 0;
  void clearFilenameFallbacks() { bindings = 0; }
  bool setFilenameFallback(int, int, const EpdFont* regular, const EpdFont*) {
    if (!regular) return false;
    ++bindings;
    return true;
  }
};
