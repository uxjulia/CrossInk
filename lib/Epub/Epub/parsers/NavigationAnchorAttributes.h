#pragma once

#include <cstring>

// EPUBs converted from older HTML may use <a name="..."> instead of id.
// Keep CSS identity separate: a legacy name is a navigation target, not an id selector.
struct NavigationAnchorAttributes {
  const char* id = nullptr;
  const char* legacyName = nullptr;

  const char* primary() const { return id && *id ? id : legacyName; }
  bool matches(const char* target) const {
    return target && *target &&
           ((id && std::strcmp(id, target) == 0) || (legacyName && std::strcmp(legacyName, target) == 0));
  }
};

inline NavigationAnchorAttributes navigationAnchorAttributes(const char* tag, const char** attributes) {
  NavigationAnchorAttributes anchors;
  const bool isAnchor = std::strcmp(tag, "a") == 0;
  for (int i = 0; attributes && attributes[i]; i += 2) {
    if (std::strcmp(attributes[i], "id") == 0) {
      anchors.id = attributes[i + 1];
    } else if (isAnchor && std::strcmp(attributes[i], "name") == 0 && attributes[i + 1] && *attributes[i + 1]) {
      anchors.legacyName = attributes[i + 1];
    }
  }
  return anchors;
}
