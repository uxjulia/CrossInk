#pragma once

#include <Epub.h>
#include <HalStorage.h>

#include <array>
#include <cstdint>
#include <optional>

#include "ProgressRecord.h"
#include "util/InPlaceFileWrite.h"

// A local hint for the gap between displaying a reflowed page and committing
// its chapter. The normal progress slots remain authoritative for sync.
struct EpubReflowCheckpoint {
  static constexpr uint16_t maxPages = 12;
  uint16_t paragraph;
  uint16_t page;
  uint32_t pageStart;

  struct Key {
    std::array<uint32_t, 3> layout;
    uint32_t offset;
    uint16_t spine;
    uint16_t oldPage;
    uint16_t oldCount;
  };

  bool save(const Epub& epub, const Key& key) const {
    auto bytes = record(key);
    progress_record::writeU16(bytes.data() + 22, paragraph);
    progress_record::writeU16(bytes.data() + 24, page);
    progress_record::writeU32(bytes.data() + 26, pageStart);
    progress_record::writeU32(bytes.data() + 30, progress_record::crc32(bytes.data(), 30));
    return writeFileInPlace("ERS", path(epub).c_str(), bytes.data(), bytes.size());
  }

  static bool clear(const Epub& epub) { return Storage.remove(path(epub).c_str()); }

  static std::optional<EpubReflowCheckpoint> load(const Epub& epub, const Key& key) {
    const auto filePath = path(epub);
    if (!Storage.exists(filePath.c_str())) return std::nullopt;
    auto file = Storage.open(filePath.c_str());
    Record bytes{};
    if (!file || file.fileSize() != bytes.size() ||
        file.read(bytes.data(), bytes.size()) != static_cast<int>(bytes.size()))
      return std::nullopt;
    const auto expected = record(key);
    if (memcmp(bytes.data(), expected.data(), 22) != 0 ||
        progress_record::readU32(bytes.data() + 30) != progress_record::crc32(bytes.data(), 30))
      return std::nullopt;
    EpubReflowCheckpoint saved{progress_record::readU16(bytes.data() + 22), progress_record::readU16(bytes.data() + 24),
                               progress_record::readU32(bytes.data() + 26)};
    if (!saved.paragraph || saved.page >= maxPages || saved.pageStart > key.offset) return std::nullopt;
    return saved;
  }

 private:
  using Record = std::array<uint8_t, 34>;
  static std::string path(const Epub& epub) { return epub.getCachePath() + "/layout/reflow-v1.bin"; }
  static Record record(const Key& key) {
    Record bytes{};
    for (size_t i = 0; i < key.layout.size(); ++i) progress_record::writeU32(bytes.data() + 4 * i, key.layout[i]);
    progress_record::writeU32(bytes.data() + 12, key.offset);
    progress_record::writeU16(bytes.data() + 16, key.spine);
    progress_record::writeU16(bytes.data() + 18, key.oldPage);
    progress_record::writeU16(bytes.data() + 20, key.oldCount);
    return bytes;
  }
};
