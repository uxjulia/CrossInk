#pragma once

#include <Epub.h>
#include <HalStorage.h>
#include <Logging.h>

#include <cstdint>
#include <optional>
#include <string>

#include "ProgressRecord.h"
#include "sync/ProgressBookIterator.h"
#include "util/InPlaceFileWrite.h"

namespace EpubReaderUtils {

struct Progress {
  int spineIndex = 0;
  int pageNumber = 0;
  int pageCount = 0;
  bool hasPageCount = false;
  uint32_t visibleTextOffset = 0;
  bool hasVisibleTextOffset = false;
};

inline progress_record::Slot readProgressSlot(const char* moduleName, const std::string& path) {
  if (!Storage.exists(path.c_str())) return {};
  FsFile file;
  if (!Storage.openFileForRead(moduleName, path, file)) return {};
  uint8_t data[progress_record::RECORD_BYTES] = {};
  const size_t size = file.fileSize();
  const size_t wanted = std::min(size, sizeof(data));
  const int n = file.read(data, wanted);
  file.close();
  if (n < 0 || static_cast<size_t>(n) != wanted) return {};
  return progress_record::decode(data, size);
}

inline bool copyProgress(const progress_record::Slot& slot, Progress& progress) {
  if (slot.kind == progress_record::SlotKind::Invalid) return false;
  const auto& f = slot.fields;
  progress = {f.spineIndex,        f.pageNumber == UINT16_MAX ? 0 : f.pageNumber,
              f.pageCount,         f.hasPageCount,
              f.visibleTextOffset, f.hasVisibleTextOffset};
  return true;
}

// Read one explicit file (used when importing a legacy snapshot).
inline bool readProgressFile(const char* moduleName, const std::string& path, Progress& progress) {
  return copyProgress(readProgressSlot(moduleName, path), progress);
}

inline bool loadProgressPath(const std::string& path, Progress& progress, const char* moduleName = "ERS") {
  const auto primary = readProgressSlot(moduleName, path);
  const auto backup = readProgressSlot(moduleName, path + ".bak");
  const auto newest = progress_record::newest(primary, backup);
  return newest != progress_record::NONE &&
         copyProgress(newest == progress_record::PRIMARY ? primary : backup, progress);
}

inline bool loadProgress(const Epub& epub, Progress& progress, const char* moduleName = "ERS") {
  return loadProgressPath(epub.getCachePath() + "/progress.bin", progress, moduleName);
}

// On reader entry only, recover a compatible CrossPoint position without
// adopting its layout cache or touching its files. Existing CrossInk slots
// (even damaged ones) are not replaced by an older external snapshot here.
inline bool loadProgressForReader(const Epub& epub, Progress& progress) {
  const auto& cachePath = epub.getCachePath();
  const std::string nativePath = cachePath + "/progress.bin";
  if (loadProgressPath(nativePath, progress)) return true;
  if (Storage.exists(nativePath.c_str()) || Storage.exists((nativePath + ".bak").c_str())) return false;

  const auto slash = cachePath.rfind('/');
  if (slash == std::string::npos) return false;

  auto source = Storage.open(epub.getPath().c_str());
  if (!source) return false;
  const auto size = source.fileSize64();
  const auto modified = source.modificationTime();
  source.close();
  // CrossPoint #4766/#4789 uses this exact path hash, size and packed FAT
  // timestamp. Do not scan for older versions of a same-name EPUB or trust
  // the suffix when the file's identity could not be read.
  if (size == 0 || modified == 0) return false;
  const std::string legacyPath = cachePath.substr(0, slash + 1) + "epub_" +
                                 std::to_string(Epub::legacyCachePathHash(epub.getPath())) + "_" +
                                 std::to_string(size) + "_" + std::to_string(modified) + "/progress.bin";
  const auto slot = readProgressSlot("ERS", legacyPath);
  const int spineCount = epub.getSpineItemsCount();
  if (slot.kind != progress_record::SlotKind::Legacy || spineCount <= 0 || slot.fields.spineIndex > spineCount)
    return false;

  LOG_INF("ERS", "Resuming from CrossPoint EPUB position");
  return copyProgress(slot, progress);
}

// Persists reader progress for an EPUB to its cache directory. Returns true on success.
inline bool saveProgress(const Epub& epub, int spineIndex, int pageNumber, int pageCount,
                         const std::optional<uint32_t> visibleTextOffset = std::nullopt) {
  if (spineIndex < 0 || spineIndex > 0xFFFF || pageNumber < 0 || pageNumber > 0xFFFF || pageCount < 0 ||
      pageCount > 0xFFFF) {
    LOG_ERR("ERS", "Progress values out of range: spine=%d page=%d count=%d", spineIndex, pageNumber, pageCount);
    return false;
  }
  const std::string path = epub.getCachePath() + "/progress.bin";
  const std::string backupPath = path + ".bak";
  const auto primary = readProgressSlot("ERS", path);
  const auto backup = readProgressSlot("ERS", backupPath);
  progress_record::Fields fields{static_cast<uint16_t>(spineIndex), static_cast<uint16_t>(pageNumber),
                                 static_cast<uint16_t>(pageCount),  true,
                                 visibleTextOffset.value_or(0),     visibleTextOffset.has_value()};
  const auto newest = progress_record::newest(primary, backup);
  if (newest != progress_record::NONE &&
      progress_record::sameFields(newest == progress_record::PRIMARY ? primary.fields : backup.fields, fields))
    return true;
  uint8_t record[progress_record::RECORD_BYTES];
  progress_record::encode(fields, progress_record::nextSeq(primary, backup), record);
  const auto& target = progress_record::target(primary, backup) == progress_record::PRIMARY ? path : backupPath;
  if (!writeFileInPlace("ERS", target.c_str(), record, sizeof(record))) return false;
  ProgressBookIterator::rememberPath(epub.getPath(), epub.getCachePath());
  return true;
}

}  // namespace EpubReaderUtils
