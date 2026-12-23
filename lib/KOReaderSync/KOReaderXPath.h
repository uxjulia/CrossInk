#pragma once

#include <string>
#include <string_view>

// CREngine DOM 20260812 emits explicit first-sibling indices on the two EPUB body steps.
inline void normalizeEpubBodies(std::string& xpath) {
  constexpr std::string_view indexedRoot = "/body[1]/DocFragment[";
  constexpr std::string_view root = "/body/DocFragment[";
  if (xpath.starts_with(indexedRoot)) xpath.erase(5, 3);
  if (!xpath.starts_with(root)) return;

  const auto close = xpath.find(']', root.size());
  constexpr std::string_view indexedBody = "/body[1]";
  if (close == std::string::npos || xpath.compare(close + 1, indexedBody.size(), indexedBody) != 0) return;
  const auto suffix = close + 1 + indexedBody.size();
  if (suffix == xpath.size() || xpath[suffix] == '/' || xpath[suffix] == '.') xpath.erase(suffix - 3, 3);
}
