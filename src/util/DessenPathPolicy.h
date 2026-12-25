#pragma once

#include "network/ProtectedPaths.h"

namespace dessenpath {

// Guest paths are interpreted by case-insensitive FAT. Reject ambiguous names
// rather than normalizing them into a potentially different, protected file.
inline bool canonical(std::string_view path, size_t maxLength = 255) {
  if (path.empty() || path.front() != '/' || path.size() > maxLength) return false;
  if (path == "/") return true;
  path.remove_prefix(1);
  while (!path.empty()) {
    const size_t slash = path.find('/');
    const auto part = path.substr(0, slash);
    if (part.empty() || part == "." || part == ".." || part.front() == ' ' || part.back() == ' ' ||
        part.back() == '.' || protectedpaths::isShortAlias(part.data(), part.data() + part.size()))
      return false;
    for (const unsigned char c : part) {
      if (c < 32 || c == 127 || std::string_view("\\:*?\"<>|").find(c) != std::string_view::npos) return false;
    }
    if (slash == std::string_view::npos) return true;
    if (slash + 1 == path.size()) return false;
    path.remove_prefix(slash + 1);
  }
  return false;
}

inline bool inDirectory(std::string_view path, std::string_view dir) {
  return path.size() > dir.size() && path[dir.size()] == '/' && strncasecmp(path.data(), dir.data(), dir.size()) == 0;
}

inline bool inSystemDirectory(const char* path) {
  const std::string_view value(path);
  for (const std::string_view root : {"/.crosspoint", "/.crossink", "/plugins", "/.plugins"}) {
    if ((value.size() == root.size() && !strncasecmp(value.data(), root.data(), root.size())) ||
        inDirectory(value, root))
      return true;
  }
  return protectedpaths::hasProtectedName(value, true);
}

// Apps may use their own storage and ordinary user-visible books, but not the
// settings, credential, cache, other plugin or installation metadata trees.
inline bool allowed(const char* path, std::string_view ownDir, bool writing, size_t maxLength = 255) {
  if (!path || !canonical(path, maxLength) || protectedpaths::isSensitivePath(path, writing)) return false;
  if (std::string_view(path) == "/") return !writing;
  if (!ownDir.empty() && std::string_view(path).size() == ownDir.size() &&
      !strncasecmp(path, ownDir.data(), ownDir.size()))
    return !writing;
  if (!ownDir.empty() && inDirectory(path, ownDir)) {
    const std::string_view rest(path + ownDir.size() + 1);
    if (writing &&
        (rest.front() == '.' || !strcasecmp(rest.data(), "app.bin") || !strcasecmp(rest.data(), "manifest.json") ||
         !strcasecmp(rest.data(), "device.json") || !strcasecmp(rest.data(), "plugin.js")))
      return false;
    return true;
  }
  return !inSystemDirectory(path) && !protectedpaths::hasProtectedName(path, false);
}

}  // namespace dessenpath
