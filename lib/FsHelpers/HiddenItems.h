#pragma once

#include <initializer_list>
#include <string_view>

namespace FsHelpers {

// SdFat compares these system names case-insensitively. Match complete names
// so ordinary folders and book filenames with these prefixes remain visible.
inline constexpr bool isHiddenItem(const std::string_view name) {
  for (const std::string_view item : {std::string_view{"System Volume Information"}, std::string_view{"XTCache"}}) {
    if (name.size() != item.size()) continue;
    bool matches = true;
    for (size_t i = 0; i < name.size(); ++i) {
      const char c = name[i] >= 'A' && name[i] <= 'Z' ? name[i] + ('a' - 'A') : name[i];
      const char e = item[i] >= 'A' && item[i] <= 'Z' ? item[i] + ('a' - 'A') : item[i];
      if (c != e) {
        matches = false;
        break;
      }
    }
    if (matches) return true;
  }
  return false;
}

}  // namespace FsHelpers
