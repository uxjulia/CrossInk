#pragma once

#include <Utf8.h>

#include <cstddef>
#include <string_view>

namespace VisibleTextUtils {

inline size_t countCodepoints(const char* data, int len) {
  if (!data || len <= 0) return 0;
  const auto* ptr = reinterpret_cast<const unsigned char*>(data);
  const auto* end = ptr + len;
  size_t count = 0;
  while (ptr < end) {
    utf8NextCodepoint(&ptr);
    ++count;
  }
  return count;
}

inline bool equalsTag(std::string_view name, std::string_view tag) {
  if (name.size() != tag.size()) return false;
  for (size_t i = 0; i < name.size(); ++i) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
    if (lower(name[i]) != lower(tag[i])) return false;
  }
  return true;
}

// Keep the existing CrossInk exclusion of ruby annotation text.
inline bool isNonVisibleElement(std::string_view name) {
  return equalsTag(name, "head") || equalsTag(name, "style") || equalsTag(name, "script") || equalsTag(name, "title") ||
         equalsTag(name, "rp") || equalsTag(name, "rt");
}

}  // namespace VisibleTextUtils
