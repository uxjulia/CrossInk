#pragma once

#include <ArduinoJson.h>

#include <cstring>

namespace OptimizerSizing {
// Both boolean values are intentional. A missing or mistyped field is legacy.
enum class Result { Unreadable, Legacy, Specified };
inline Result parse(const uint8_t* bytes, size_t length) {
  JsonDocument filter;
  filter["format"] = true;
  filter["version"] = true;
  filter["features"]["normalizeBodyFontSize"] = true;
  JsonDocument doc;
  if (filter.overflowed() ||
      deserializeJson(doc, bytes, length, DeserializationOption::Filter(filter.as<JsonVariantConst>())))
    return Result::Unreadable;
  return !strcmp(doc["format"] | "", "crossink-optimizer") && (doc["version"] | 0) == 1 &&
                 doc["features"]["normalizeBodyFontSize"].is<bool>()
             ? Result::Specified
             : Result::Legacy;
}
}  // namespace OptimizerSizing
