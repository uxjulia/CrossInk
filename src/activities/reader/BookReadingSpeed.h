#pragma once

#include <cstdint>
#include <string_view>

// Per-book totals from eligible pages, with no per-page history.
struct BookReadingSpeed {
  static constexpr uint16_t minimumSamples = 3;
  static constexpr uint32_t minimumWords = 300;
  uint32_t words = 0;
  uint32_t seconds = 0;
  uint16_t samples = 0;  // Saturates at the minimum required for display.

  void record(uint32_t pageWords, uint32_t pageSeconds) {
    // Skip headings and image-dominated pages with only a short caption.
    if (pageWords < 15 || pageSeconds == 0 || pageWords > UINT32_MAX - words || pageSeconds > UINT32_MAX - seconds)
      return;
    words += pageWords;
    seconds += pageSeconds;
    if (samples < minimumSamples) ++samples;
  }

  uint32_t wordsPerMinute() const {
    if (samples < minimumSamples || words < minimumWords || seconds == 0) return 0;
    const uint64_t rounded = (uint64_t{words} * 60 + seconds / 2) / seconds;
    return rounded > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(rounded > 0 ? rounded : 1);
  }
};

struct ReadingSpeedPageWords {
  uint32_t words = 0;
  bool endsWithInsertedHyphen = false;
};

// Layout may split a word at an inline style boundary or insert a hyphen
// when wrapping it. Count the word's start, not each visible fragment.
class ReadingSpeedWordCounter {
  ReadingSpeedPageWords result_;
  bool inWord_;

 public:
  explicit ReadingSpeedWordCounter(bool continuesWord = false) : inWord_(continuesWord) {
    result_.endsWithInsertedHyphen = continuesWord;
  }
  void beginLine() {
    if (!result_.endsWithInsertedHyphen) inWord_ = false;
  }
  void addToken(bool separated, bool hasWord, bool insertedHyphen) {
    if (separated) inWord_ = false;
    if (!hasWord) return;
    if (!inWord_) ++result_.words;
    inWord_ = true;
    result_.endsWithInsertedHyphen = insertedHyphen;
  }
  ReadingSpeedPageWords result() const { return result_; }
};

// These scripts need segmentation beyond the layout-token heuristic.
inline bool readingSpeedHasWordBoundaries(std::string_view language) {
  if (language.size() < 2 || (language.size() > 2 && language[2] != '-' && language[2] != '_')) return true;
  const auto primary = language.substr(0, 2);
  return primary != "zh" && primary != "ja" && primary != "th" && primary != "lo" && primary != "km" && primary != "my";
}

inline bool readingSpeedNeedsSegmentation(uint32_t cp) {
  return (cp >= 0x0E00 && cp <= 0x0EFF) || (cp >= 0x1000 && cp <= 0x109F) || (cp >= 0x1780 && cp <= 0x17FF) ||
         (cp >= 0x3040 && cp <= 0x30FF) || (cp >= 0x3100 && cp <= 0x312F) || (cp >= 0x31A0 && cp <= 0x31FF) ||
         (cp >= 0x3400 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF66 && cp <= 0xFF9F) ||
         (cp >= 0x20000 && cp <= 0x323AF);
}
