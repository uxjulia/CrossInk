#pragma once

#include <ArduinoJson.h>

#include <string>
#include <string_view>

namespace plugincatalog {

inline bool hasCapability(std::string_view capabilities, std::string_view required) {
  while (!capabilities.empty()) {
    const auto comma = capabilities.find(',');
    if (capabilities.substr(0, comma) == required) return true;
    if (comma == std::string_view::npos) break;
    capabilities.remove_prefix(comma + 1);
  }
  return false;
}

// Missing means public. Only a bounded array of supported capability names
// is allowed; an explicitly malformed or unsupported requirement hides the list.
inline bool matchesListRequirements(JsonVariantConst requirements, std::string_view capabilities) {
  if (requirements.isUnbound()) return true;
  const auto required = requirements.as<JsonArrayConst>();
  if (required.isNull() || required.size() > 32) return false;
  for (JsonVariantConst value : required) {
    const char* capability = value.as<const char*>();
    if (!capability || !*capability || !hasCapability(capabilities, capability)) return false;
  }
  return true;
}

// Expand in one pass so placeholder text inside a remotely supplied id is literal.
inline void substituteListId(std::string& text, const std::string& id, std::string (*encode)(const std::string&)) {
  constexpr std::string_view raw = "{list_id}";
  constexpr std::string_view encoded = "{list_id_enc}";
  constexpr std::string_view prefix = "{list_id";
  std::string escaped;
  bool escapedReady = false;
  size_t pos = 0;
  while ((pos = text.find(prefix, pos)) != std::string::npos) {
    const std::string_view tail{text.data() + pos, text.size() - pos};
    if (tail.starts_with(encoded)) {
      if (!escapedReady) {
        escaped = encode(id);
        escapedReady = true;
      }
      text.replace(pos, encoded.size(), escaped);
      pos += escaped.size();
    } else if (tail.starts_with(raw)) {
      text.replace(pos, raw.size(), id);
      pos += id.size();
    } else {
      pos += prefix.size();
    }
  }
}

}  // namespace plugincatalog
