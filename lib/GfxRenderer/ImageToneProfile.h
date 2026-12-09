#pragma once

#include <cstdint>
#include <string>

enum class MonoDither : uint8_t { Atkinson, PreserveTones };

// Separate from the other Home thumbnails: existing cached output cannot be reused.
inline std::string coverGridThumbnailPath(std::string path) {
  if (path.size() < 4 || path.compare(path.size() - 4, 4, ".bmp") != 0) return {};
  path.insert(path.size() - 4, "_grid_v1");
  return path;
}

enum class ImageToneProfile : uint8_t { Legacy, Even, PiccoCover };

constexpr ImageToneProfile imageToneProfile(bool evenLevels) {
  return evenLevels ? ImageToneProfile::Even : ImageToneProfile::Legacy;
}

constexpr const char* coverToneSuffix(ImageToneProfile profile) {
  switch (profile) {
    case ImageToneProfile::Legacy:
      return "";
    case ImageToneProfile::Even:
      return "_absolute";
    case ImageToneProfile::PiccoCover:
      return "_picco_image";
  }
  return "";
}
