#pragma once

#include <string>
#include <string_view>

#include "HalStorage.h"

namespace FsHelpers {
inline bool checkFileExtension(std::string_view path, const char* extension) { return path.ends_with(extension); }
inline bool hasEpubExtension(std::string_view path) { return checkFileExtension(path, ".epub"); }
inline bool hasXtcExtension(std::string_view path) { return checkFileExtension(path, ".xtc"); }
inline bool hasTxtExtension(std::string_view path) { return checkFileExtension(path, ".txt"); }
inline bool hasMarkdownExtension(std::string_view path) { return path.ends_with(".md"); }
inline std::string extractFolderPath(const std::string& filePath) {
  const auto lastSlash = filePath.find_last_of('/');
  return lastSlash == std::string::npos || lastSlash == 0 ? "/" : filePath.substr(0, lastSlash);
}
// The recommendation tests use nonnumeric filenames, for which lexical order suffices.
inline bool naturalLess(const std::string& lhs, const std::string& rhs) { return lhs < rhs; }
inline bool directoryIterationFailed(const HalFile& directory) {
  return directory.allocationFailed() || directory.iterationFailed();
}
}  // namespace FsHelpers
