#pragma once
#include <string>
namespace obfuscation {
enum class DecodeStatus { INVALID, EMPTY, LEGACY, VALIDATED, TOO_LONG };
inline std::string obfuscateToBase64(const std::string& value) { return value.empty() ? "" : "~" + value; }
inline std::string deobfuscateFromBase64(const char* value, DecodeStatus* status) {
  *status = *value ? DecodeStatus::VALIDATED : DecodeStatus::EMPTY;
  return *value == '~' ? value + 1 : value;
}
}  // namespace obfuscation
namespace obfuscation {
inline std::string deobfuscateFromBase64(const char* value, size_t maxLength, DecodeStatus* status) {
  auto decoded = deobfuscateFromBase64(value, status);
  if (decoded.size() <= maxLength) return decoded;
  *status = DecodeStatus::TOO_LONG;
  return {};
}
}  // namespace obfuscation
