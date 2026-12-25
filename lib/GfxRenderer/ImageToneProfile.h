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

enum class ImageToneProfile : uint8_t { Legacy, Even, PiccoCover, Native16, Panel };

constexpr ImageToneProfile imageToneProfile(bool evenLevels) {
  return evenLevels ? ImageToneProfile::Even : ImageToneProfile::Legacy;
}

constexpr const char* coverToneSuffix(ImageToneProfile profile) {
  switch (profile) {
    case ImageToneProfile::Legacy:
      return "";
    case ImageToneProfile::Even:
      return "_absolute";
    case ImageToneProfile::Native16:
      return "_native16";
    case ImageToneProfile::Panel:
      return "_panel";
    case ImageToneProfile::PiccoCover:
      return "_picco_image";
  }
  return "";
}

// Published once during display initialization, before any rendering starts.
// Reject nonmonotonic or malformed measurements and retain evenly spaced tones.
namespace imageTone {
inline constexpr uint8_t defaultGrayLevels[4]{0, 85, 170, 255};
inline uint8_t panelGrayLevels[4]{0, 85, 170, 255};

inline void setPanelGrayLevels(const uint8_t levels[4]) {
  const bool valid =
      levels[0] == 0 && levels[0] < levels[1] && levels[1] < levels[2] && levels[2] < levels[3] && levels[3] == 255;
  const auto* selected = valid ? levels : defaultGrayLevels;
  for (int i = 0; i < 4; ++i) panelGrayLevels[i] = selected[i];
}

inline bool usesPanelGrayLevels(ImageToneProfile profile) {
  return profile == ImageToneProfile::Panel || profile == ImageToneProfile::PiccoCover;
}

inline std::string cacheSuffix(ImageToneProfile profile) {
  std::string suffix = coverToneSuffix(profile);
  if (!usesPanelGrayLevels(profile) ||
      (panelGrayLevels[1] == defaultGrayLevels[1] && panelGrayLevels[2] == defaultGrayLevels[2]))
    return suffix;
  constexpr char LEVEL_HEX_DIGITS[] = "0123456789abcdef";
  suffix += "_lv";
  for (auto gray : panelGrayLevels) {
    suffix += LEVEL_HEX_DIGITS[gray >> 4];
    suffix += LEVEL_HEX_DIGITS[gray & 0x0f];
  }
  return suffix;
}
}  // namespace imageTone
