#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace library {
// Normalize only leading root aliases, not nested user folder names.
inline std::string_view normalizeLibraryRootAliases(std::string_view path) {
  while (!path.empty()) {
    const auto end = path.find('/');
    const auto part = path.substr(0, end);
    if (!part.empty() && part != ".") break;
    if (end == std::string_view::npos) return {};
    path.remove_prefix(end + 1);
  }
  return path;
}

// FAT names are case-insensitive; do not use the current locale to fold ASCII.
inline bool matchesFoldedLibraryName(const std::string_view value, const std::string_view lowercaseName) {
  if (value.size() != lowercaseName.size()) return false;
  for (size_t i = 0; i < value.size(); ++i) {
    const char c = value[i] >= 'A' && value[i] <= 'Z' ? value[i] + ('a' - 'A') : value[i];
    if (c != lowercaseName[i]) return false;
  }
  return true;
}

inline bool isClippingsExportName(const std::string_view name) {
  return matchesFoldedLibraryName(name, "my clippings.txt");
}

inline bool isGeneratedLibraryFileName(const std::string_view name) {
  return isClippingsExportName(name) || matchesFoldedLibraryName(name, "crash_report.txt");
}

// Accept both the reader's canonical path and the scan's root aliases without joining strings.
inline bool isRootGeneratedLibraryFile(const std::string_view path) {
  return isGeneratedLibraryFileName(normalizeLibraryRootAliases(path));
}

inline bool isRootClippingsExport(const std::string_view path) {
  return isClippingsExportName(normalizeLibraryRootAliases(path));
}

// Root-only resource folders stay accessible in File Browser. No allocations.
inline bool isLibraryResourceDirectory(std::string_view path) {
  path = normalizeLibraryRootAliases(path);
  const auto root = path.substr(0, path.find('/'));
  static constexpr std::array names = {std::string_view("fonts"), std::string_view("dictionaries"),
                                       std::string_view("plugins"), std::string_view("sleep"),
                                       std::string_view("sleep-overlay")};
  return std::any_of(names.begin(), names.end(),
                     [root](const std::string_view name) { return matchesFoldedLibraryName(root, name); });
}
}  // namespace library
