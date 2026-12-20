#include "BookReadingStats.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>
#include <optional>

#include "TwoSlotFile.h"
#include "util/StatsStorage.h"

namespace {
// Binary layout v1 (11 bytes):
//   [0]     version (= 1)
//   [1-2]   sessionCount        uint16_t LE
//   [3-6]   totalReadingSeconds uint32_t LE
//   [7-10]  totalPagesTurned    uint32_t LE
//
// Binary layout v2 (12 bytes):
//   [0]     version (= 2)
//   [1-2]   sessionCount        uint16_t LE
//   [3-6]   totalReadingSeconds uint32_t LE
//   [7-10]  totalPagesTurned    uint32_t LE
//   [11]    isCompleted         uint8_t
//
// Binary layout v3 (16 bytes):
//   [0]      version (= 3)
//   [1-2]    sessionCount              uint16_t LE
//   [3-6]    totalReadingSeconds       uint32_t LE
//   [7-10]   totalPagesTurned          uint32_t LE
//   [11]     isCompleted               uint8_t
//   [12-13]  avgSecondsPerForwardPage  uint16_t LE
//   [14-15]  paceSampleCount           uint16_t LE
//
// Binary layout v4 (69 bytes):
//   [0]      version (= 4)
//   [1-2]    sessionCount              uint16_t LE
//   [3-6]    totalReadingSeconds       uint32_t LE
//   [7-10]   totalPagesTurned          uint32_t LE
//   [11]     isCompleted               uint8_t
//   [12-13]  avgSecondsPerForwardPage  uint16_t LE
//   [14-15]  paceSampleCount           uint16_t LE
//   [16]     flags bit0=startDateManual bit1=finishedDateManual
//   [17-18]  startDate.year            uint16_t LE
//   [19]     startDate.month           uint8_t
//   [20]     startDate.day             uint8_t
//   [21-22]  finishedDate.year         uint16_t LE
//   [23]     finishedDate.month        uint8_t
//   [24]     finishedDate.day          uint8_t
//   [25-40]  timeOfDaySeconds[4]       uint32_t LE each
//   [41-68]  dayOfWeekSeconds[7]       uint32_t LE each
//
// Binary layout v5 (73 bytes):
//   [0-68]   v4 fields
//   [69-72]  estimatedTimeLeftSeconds  uint32_t LE, 0 means unavailable
// Binary layout v6 (75 bytes): v5 fields plus paceFractionMillis at [73-74].
// Binary layout v7 (91 bytes): v6 fields plus the counter ID at [75-90].
// Binary layout v8 (95 bytes): v7 fields plus the pace layout signature at [91-94].
// v9 (99 bytes) stored a rounded EPUB WPM with no sample totals.
// v10 replaces it with words [95-98], seconds [99-102], and samples [103-104].
static constexpr uint8_t STATS_FILE_VERSION = 10;
static constexpr uint8_t STATS_FILE_VERSION_V9 = 9;
static constexpr uint8_t STATS_FILE_VERSION_V8 = 8;
static constexpr uint8_t STATS_FILE_VERSION_V7 = 7;
static constexpr uint8_t STATS_FILE_VERSION_V6 = 6;
static constexpr uint8_t STATS_FILE_VERSION_V5 = 5;
static constexpr uint8_t STATS_FILE_VERSION_V2 = 2;
static constexpr uint8_t STATS_FILE_VERSION_V1 = 1;
static constexpr uint8_t STATS_FILE_VERSION_V3 = 3;
static constexpr uint8_t STATS_FILE_VERSION_V4 = 4;
static constexpr int STATS_FILE_SIZE_V1 = 11;
static constexpr int STATS_FILE_SIZE_V2 = 12;
static constexpr int STATS_FILE_SIZE_V3 = 16;
static constexpr int STATS_FILE_SIZE_V4 = 69;
static constexpr int STATS_FILE_SIZE_V5 = 73;
static constexpr int STATS_FILE_SIZE_V6 = 75;
static constexpr int STATS_FILE_SIZE_V7 = 91;
static constexpr int STATS_FILE_SIZE_V8 = 95;
static constexpr int STATS_FILE_SIZE_V9 = 99;
static constexpr int STATS_FILE_SIZE = 105;
static constexpr uint16_t MAX_PACE_SAMPLE_COUNT = 1000;
static constexpr uint8_t FLAG_START_DATE_MANUAL = 1u << 0;
static constexpr uint8_t FLAG_FINISHED_DATE_MANUAL = 1u << 1;
static constexpr uint8_t OLDEST_VERSIONED_STATS_FILE_VERSION = 4;
static constexpr const char* LEGACY_STATS_FILE_NAME = "stats.bin";

std::string statsFileNameForVersion(const uint8_t version) {
  char buf[16];
  snprintf(buf, sizeof(buf), "stats_v%u.bin", version);
  return std::string(buf);
}

constexpr int statsSizeForVersion(const uint8_t version) {
  return version == STATS_FILE_VERSION      ? STATS_FILE_SIZE
         : version == STATS_FILE_VERSION_V9 ? STATS_FILE_SIZE_V9
         : version == STATS_FILE_VERSION_V8 ? STATS_FILE_SIZE_V8
         : version == STATS_FILE_VERSION_V7 ? STATS_FILE_SIZE_V7
         : version == STATS_FILE_VERSION_V6 ? STATS_FILE_SIZE_V6
         : version == STATS_FILE_VERSION_V5 ? STATS_FILE_SIZE_V5
                                            : STATS_FILE_SIZE_V4;
}

uint16_t readLe16(const uint8_t* data, const int offset) {
  return static_cast<uint16_t>(data[offset]) | (static_cast<uint16_t>(data[offset + 1]) << 8);
}

bool validPaceFraction(const uint8_t* data) {
  const uint16_t fraction = readLe16(data, 73);
  return fraction < 1000 && (readLe16(data, 12) != UINT16_MAX || fraction == 0);
}

bool openRecoverableStatsFile(const std::string& path, FsFile& f, const uint8_t version) {
  const std::string local = StatsStorage::localPath(path);
  if (local.empty()) return false;
  const std::string selected = two_slot::preferredPath("STATS", local, statsSizeForVersion(version), true);
  if (Storage.openFileForRead("STATS", selected, f)) return true;

  for (const char* suffix : {".tmp", ".bak"}) {
    const std::string recoveryPath = local + suffix;
    if (!Storage.exists(recoveryPath.c_str())) continue;

    // A temp file is newer than the backup, but it is safe to prefer only
    // after the complete current payload reached storage. A partial temp falls
    // through to the older, known-good backup.
    if (strcmp(suffix, ".tmp") == 0) {
      FsFile candidate;
      if (!Storage.openFileForRead("STATS", recoveryPath, candidate)) continue;
      uint8_t data[STATS_FILE_SIZE] = {};
      const size_t fileSize = candidate.fileSize();
      const int n = candidate.read(data, STATS_FILE_SIZE);
      candidate.close();
      if (fileSize != static_cast<size_t>(statsSizeForVersion(version)) || n != statsSizeForVersion(version) ||
          data[0] != version || (version >= STATS_FILE_VERSION_V6 && !validPaceFraction(data)))
        continue;
    }

    if (Storage.rename(recoveryPath.c_str(), local.c_str())) {
      LOG_INF("STATS", "Recovered interrupted stats save: %s", path.c_str());
      const std::string restoredPath = two_slot::preferredPath("STATS", local, statsSizeForVersion(version), true);
      if (Storage.openFileForRead("STATS", restoredPath, f)) return true;
    }

    if (Storage.openFileForRead("STATS", recoveryPath, f)) {
      LOG_ERR("STATS", "Could not restore %s; reading recovery file directly", path.c_str());
      return true;
    }
  }
  return false;
}

int readStatsPayload(FsFile& f, uint8_t (&data)[STATS_FILE_SIZE]) {
  // Older versioned filenames may also contain checksum-protected slots.
  uint8_t version = 0;
  if (f.read(&version, 1) != 1 || !f.seekSet(0)) {
    f.close();
    return 0;
  }
  const size_t fileSize = two_slot::payloadLength(f, statsSizeForVersion(version));
  const int n = f.read(data, std::min(fileSize, sizeof(data)));
  f.close();
  if (n <= 0 || static_cast<size_t>(n) != fileSize || data[0] != version) {
    LOG_ERR("STATS", "Incomplete or oversized stats snapshot");
    return 0;
  }
  return n;
}

// Most active books have the current file. Only walk the directory if we
// need older names. An incomplete walk returns all slots for direct probing.
uint8_t statsSlots(const std::string& cachePath, uint8_t version, StatsStorage::BookFiles& files) {
  static_assert(STATS_FILE_VERSION < std::size(StatsStorage::BookFiles{}.slots));
  if (version == STATS_FILE_VERSION) return StatsStorage::BookFiles::All;
  if (version == STATS_FILE_VERSION - 1) files = StatsStorage::bookFiles(cachePath);
  return files.slots[version];
}

int readBookStats(const std::string& cachePath, uint8_t (&data)[STATS_FILE_SIZE]) {
  FsFile f;
  StatsStorage::BookFiles files;
  for (uint8_t version = STATS_FILE_VERSION; version >= OLDEST_VERSIONED_STATS_FILE_VERSION; --version) {
    if (!statsSlots(cachePath, version, files)) continue;
    const std::string name = statsFileNameForVersion(version);
    if (!openRecoverableStatsFile(cachePath + "/" + name, f, version)) continue;
    const int n = readStatsPayload(f, data);
    if (n != statsSizeForVersion(version) || data[0] != version ||
        (version >= STATS_FILE_VERSION_V6 && !validPaceFraction(data))) {
      LOG_ERR("STATS", "Ignoring invalid %s while looking for saved history", name.c_str());
      continue;
    }
    if (version != STATS_FILE_VERSION) LOG_DBG("STATS", "Reading older stats snapshot %s", name.c_str());
    return n;
  }

  if (!files.slots[0]) return 0;
  const std::string legacy = StatsStorage::localPath(cachePath + "/" + LEGACY_STATS_FILE_NAME);
  if (!legacy.empty() && Storage.openFileForRead("STATS", legacy, f)) {
    LOG_DBG("STATS", "Migrating legacy %s", LEGACY_STATS_FILE_NAME);
    return readStatsPayload(f, data);
  }

  return 0;
}

uint32_t readLe32(const uint8_t* data, const int offset) {
  return static_cast<uint32_t>(data[offset]) | (static_cast<uint32_t>(data[offset + 1]) << 8) |
         (static_cast<uint32_t>(data[offset + 2]) << 16) | (static_cast<uint32_t>(data[offset + 3]) << 24);
}

void readCommonStats(const uint8_t* data, BookReadingStats& stats) {
  stats.sessionCount = readLe16(data, 1);
  stats.totalReadingSeconds = readLe32(data, 3);
  stats.totalPagesTurned = readLe32(data, 7);
}

void writeLe16(uint8_t* data, const int offset, const uint16_t value) {
  data[offset] = value & 0xFF;
  data[offset + 1] = (value >> 8) & 0xFF;
}

void writeLe32(uint8_t* data, const int offset, const uint32_t value) {
  data[offset] = value & 0xFF;
  data[offset + 1] = (value >> 8) & 0xFF;
  data[offset + 2] = (value >> 16) & 0xFF;
  data[offset + 3] = (value >> 24) & 0xFF;
}

ReadingStatsDate readDate(const uint8_t* data, const int offset) {
  ReadingStatsDate date;
  date.year = readLe16(data, offset);
  date.month = data[offset + 2];
  date.day = data[offset + 3];
  if (!date.isValid()) {
    date.clear();
  }
  return date;
}

// Read each candidate once. Keep only the finished flag and slot sequence after
// validation so comparing primary and backup needs just one payload buffer at a time.
struct CompletionSlot {
  progress_record::Slot slot;
  std::optional<bool> finished;
};

CompletionSlot readCompletionSlot(const std::string& path, const uint8_t version, const bool temp = false) {
  uint8_t data[two_slot::MAX_FILE_BYTES];
  const auto read = two_slot::readSlot("STATS", path.c_str(), statsSizeForVersion(version), data);
  if (!read.present) return {};
  const auto n = read.size;
  const bool known = (n == STATS_FILE_SIZE_V2 && data[0] == STATS_FILE_VERSION_V2) ||
                     (n == STATS_FILE_SIZE_V3 && data[0] == STATS_FILE_VERSION_V3) ||
                     (n == STATS_FILE_SIZE_V4 && data[0] == STATS_FILE_VERSION_V4) ||
                     (n == STATS_FILE_SIZE_V5 && data[0] == STATS_FILE_VERSION_V5) ||
                     (n == STATS_FILE_SIZE_V6 && data[0] == STATS_FILE_VERSION_V6 && validPaceFraction(data)) ||
                     (n == STATS_FILE_SIZE_V7 && data[0] == STATS_FILE_VERSION_V7 && validPaceFraction(data)) ||
                     (n == STATS_FILE_SIZE_V8 && data[0] == STATS_FILE_VERSION_V8 && validPaceFraction(data)) ||
                     (n == STATS_FILE_SIZE_V9 && data[0] == STATS_FILE_VERSION_V9 && validPaceFraction(data)) ||
                     (n == STATS_FILE_SIZE && data[0] == STATS_FILE_VERSION && validPaceFraction(data));
  if (!known || (temp && (n != static_cast<size_t>(statsSizeForVersion(version)) || data[0] != version))) return {};
  return {read.slot, data[11] != 0};
}

}  // namespace

bool BookReadingStats::peekCompleted(const std::string& cachePath) {
  StatsStorage::BookFiles files;
  for (uint8_t version = STATS_FILE_VERSION; version >= OLDEST_VERSIONED_STATS_FILE_VERSION; --version) {
    const auto slots = statsSlots(cachePath, version, files);
    if (!slots) continue;
    const auto legacyPath = cachePath + "/" + statsFileNameForVersion(version);
    bool splitRecovery;
    const auto path = StatsStorage::bookReadPath(legacyPath, splitRecovery);
    if (path.empty()) return false;
    // Mirror migration's per-slot precedence without moving anything during rendering.
    const auto recoveryPath = [&](const char* suffix) {
      auto local = path + suffix;
      return splitRecovery && !Storage.exists(local.c_str()) ? legacyPath + suffix : local;
    };
    CompletionSlot primary, backup;
    if (slots & StatsStorage::BookFiles::Primary) primary = readCompletionSlot(path, version);
    if (slots & StatsStorage::BookFiles::Backup) backup = readCompletionSlot(recoveryPath(".bak"), version);
    // Among checksum-protected slots, prefer the newest valid sequence. Older
    // unsequenced saves use primary, valid temporary, then backup precedence.
    if (backup.slot.kind == progress_record::SlotKind::Versioned &&
        progress_record::newest(primary.slot, backup.slot) == progress_record::BACKUP)
      return *backup.finished;
    if (primary.finished.has_value()) return *primary.finished;
    if (slots & StatsStorage::BookFiles::Temp) {
      if (auto temp = readCompletionSlot(recoveryPath(".tmp"), version, true); temp.finished.has_value())
        return *temp.finished;
    }
    if (backup.finished.has_value()) return *backup.finished;
  }
  if (!(files.slots[0] & StatsStorage::BookFiles::Primary)) return false;
  const std::string legacy = StatsStorage::localPath(cachePath + "/" + LEGACY_STATS_FILE_NAME, false, true);
  return !legacy.empty() && readCompletionSlot(legacy, 0).finished.value_or(false);
}

BookReadingStats BookReadingStats::load(const std::string& cachePath) {
  BookReadingStats stats;
  if (!loadForUpload(cachePath, stats)) stats.counterId = StatsCounterId::create();
  return stats;
}

bool BookReadingStats::loadForUpload(const std::string& cachePath, BookReadingStats& stats) {
  stats = {};
  uint8_t data[STATS_FILE_SIZE] = {};
  const int n = readBookStats(cachePath, data);
  if (!n) return false;
  const uint8_t version = data[0];

  if (n == STATS_FILE_SIZE_V1 && data[0] == STATS_FILE_VERSION_V1) {
    readCommonStats(data, stats);
    return true;
  }

  if (n == STATS_FILE_SIZE_V2 && data[0] == STATS_FILE_VERSION_V2) {
    readCommonStats(data, stats);
    stats.isCompleted = data[11] != 0;
    return true;
  }

  if (n == STATS_FILE_SIZE_V3 && data[0] == STATS_FILE_VERSION_V3) {
    readCommonStats(data, stats);
    stats.isCompleted = data[11] != 0;
    stats.avgSecondsPerForwardPage = readLe16(data, 12);
    stats.paceSampleCount = readLe16(data, 14);
    return true;
  }

  if (version < STATS_FILE_VERSION_V4 || version > STATS_FILE_VERSION || n != statsSizeForVersion(version)) {
    LOG_DBG("STATS", "Stats missing or version mismatch, starting fresh");
    return false;
  }
  readCommonStats(data, stats);
  stats.isCompleted = data[11] != 0;
  stats.avgSecondsPerForwardPage = readLe16(data, 12);
  stats.paceSampleCount = readLe16(data, 14);
  const uint8_t flags = data[16];
  stats.startDateManual = (flags & FLAG_START_DATE_MANUAL) != 0;
  stats.finishedDateManual = (flags & FLAG_FINISHED_DATE_MANUAL) != 0;
  stats.startDate = readDate(data, 17);
  stats.finishedDate = readDate(data, 21);
  for (size_t i = 0; i < stats.timeOfDaySeconds.size(); ++i) {
    stats.timeOfDaySeconds[i] = readLe32(data, 25 + static_cast<int>(i) * 4);
  }
  for (size_t i = 0; i < stats.dayOfWeekSeconds.size(); ++i) {
    stats.dayOfWeekSeconds[i] = readLe32(data, 41 + static_cast<int>(i) * 4);
  }
  if (n >= STATS_FILE_SIZE_V5) {
    stats.estimatedTimeLeftSeconds = readLe32(data, 69);
  }
  if (n >= STATS_FILE_SIZE_V6) {
    const uint16_t fraction = readLe16(data, 73);
    if (!validPaceFraction(data)) {
      LOG_ERR("STATS", "Invalid fractional reading pace");
      stats = {};
      return false;
    }
    stats.paceFractionMillis = fraction;
  }
  if (n >= STATS_FILE_SIZE_V7)
    memcpy(stats.counterId.bytes.data(), data + STATS_FILE_SIZE_V6, stats.counterId.bytes.size());
  if (n >= STATS_FILE_SIZE_V8) stats.paceLayoutSignature = readLe32(data, STATS_FILE_SIZE_V7);
  // A v9 rate alone cannot be weighted, so older snapshots start at zero samples.
  if (n == STATS_FILE_SIZE) {
    const uint32_t words = readLe32(data, 95);
    const uint32_t seconds = readLe32(data, 99);
    const uint16_t samples = readLe16(data, 103);
    if (samples > 0 && samples <= BookReadingSpeed::minimumSamples && words >= 15U * samples && seconds >= samples) {
      stats.readingSpeed = {words, seconds, samples};
    }
  }
  return true;
}

void BookReadingStats::setCompleted(const bool completed) {
  if (isCompleted == completed) return;
  isCompleted = completed;
  if (!completed || finishedDateManual) return;

  // A previous completion is not a fallback for this one. If offline without
  // a clock, leave the date unset so sync can supply it later.
  finishedDate.clear();
  ensureFinishedDate();
}

bool BookReadingStats::ensureFinishedDate() {
  if (!isCompleted || finishedDate.isValid()) return false;

  ReadingStatsDateTime now;
  if (!getCurrentLocalReadingStatsDateTime(now) && !getCurrentLocalDailyReadingDateTime(now)) return false;

  finishedDate = now.date;
  finishedDateManual = false;
  return true;
}

uint32_t BookReadingStats::averageForwardPageMillis() const {
  return static_cast<uint32_t>(avgSecondsPerForwardPage) * 1000U + paceFractionMillis;
}

void BookReadingStats::setAverageForwardPageMillis(const uint32_t millis) {
  const uint32_t bounded = std::min<uint32_t>(millis, static_cast<uint32_t>(UINT16_MAX) * 1000U);
  avgSecondsPerForwardPage = bounded / 1000U;
  paceFractionMillis = bounded % 1000U;
}

void BookReadingStats::recordForwardPageRead(uint32_t seconds) {
  if (seconds == 0) {
    return;
  }
  if (seconds > UINT16_MAX) {
    seconds = UINT16_MAX;
  }

  const uint32_t sampleMillis = seconds * 1000U;
  if (paceSampleCount == 0 || averageForwardPageMillis() == 0) {
    setAverageForwardPageMillis(sampleMillis);
    paceSampleCount = 1;
    return;
  }

  const uint16_t weight = std::min(paceSampleCount, MAX_PACE_SAMPLE_COUNT);
  // Keep the fractional part across updates and reopen; round only at millisecond precision.
  const uint64_t total = static_cast<uint64_t>(averageForwardPageMillis()) * weight + sampleMillis;
  setAverageForwardPageMillis(static_cast<uint32_t>((total + (weight + 1U) / 2U) / (weight + 1U)));
  if (paceSampleCount < MAX_PACE_SAMPLE_COUNT) ++paceSampleCount;
}

void BookReadingStats::recordReadingSpan(const ReadingStatsDateTime& localStart, const uint32_t seconds) {
  recordReadingSpanIntoBuckets(timeOfDaySeconds, dayOfWeekSeconds, localStart, seconds);
}

void BookReadingStats::formatDuration(uint32_t seconds, char* buf, size_t len) {
  if (seconds < 60) {
    snprintf(buf, len, "%s", tr(STR_STATS_LESS_THAN_MIN));
    return;
  }
  const uint32_t hours = seconds / 3600;
  const uint32_t minutes = (seconds % 3600) / 60;
  if (hours == 0) {
    snprintf(buf, len, "%lu%s", static_cast<unsigned long>(minutes), tr(STR_STATS_MINUTE_SUFFIX));
  } else {
    snprintf(buf, len, "%luh %lu%s", static_cast<unsigned long>(hours), static_cast<unsigned long>(minutes),
             tr(STR_STATS_MINUTE_SUFFIX));
  }
}

bool BookReadingStats::save(const std::string& cachePath) const {
  const std::string statsFileName = statsFileNameForVersion(STATS_FILE_VERSION);
  const std::string statsPath = StatsStorage::localPath(cachePath + "/" + statsFileName);
  if (statsPath.empty()) return false;
  const std::string backupPath = statsPath + ".bak";

  uint8_t data[STATS_FILE_SIZE];
  memset(data, 0, sizeof(data));
  data[0] = STATS_FILE_VERSION;
  writeLe16(data, 1, sessionCount);
  writeLe32(data, 3, totalReadingSeconds);
  writeLe32(data, 7, totalPagesTurned);
  data[11] = isCompleted ? 1 : 0;
  writeLe16(data, 12, avgSecondsPerForwardPage);
  writeLe16(data, 14, paceSampleCount);
  data[16] = (startDateManual ? FLAG_START_DATE_MANUAL : 0u) | (finishedDateManual ? FLAG_FINISHED_DATE_MANUAL : 0u);
  writeLe16(data, 17, startDate.isValid() ? startDate.year : 0);
  data[19] = startDate.isValid() ? startDate.month : 0;
  data[20] = startDate.isValid() ? startDate.day : 0;
  writeLe16(data, 21, finishedDate.isValid() ? finishedDate.year : 0);
  data[23] = finishedDate.isValid() ? finishedDate.month : 0;
  data[24] = finishedDate.isValid() ? finishedDate.day : 0;
  for (size_t i = 0; i < timeOfDaySeconds.size(); ++i) {
    writeLe32(data, 25 + static_cast<int>(i) * 4, timeOfDaySeconds[i]);
  }
  for (size_t i = 0; i < dayOfWeekSeconds.size(); ++i) {
    writeLe32(data, 41 + static_cast<int>(i) * 4, dayOfWeekSeconds[i]);
  }
  writeLe32(data, 69, estimatedTimeLeftSeconds);
  writeLe16(data, 73, paceFractionMillis);
  memcpy(data + STATS_FILE_SIZE_V6, counterId.bytes.data(), counterId.bytes.size());
  writeLe32(data, STATS_FILE_SIZE_V7, paceLayoutSignature);
  writeLe32(data, 95, readingSpeed.words);
  writeLe32(data, 99, readingSpeed.seconds);
  writeLe16(data, 103, readingSpeed.samples);

  return two_slot::write("STATS", statsPath.c_str(), backupPath.c_str(), data, sizeof(data),
                         [](const uint8_t* bytes, size_t size) {
                           return size == STATS_FILE_SIZE && bytes[0] == STATS_FILE_VERSION && validPaceFraction(bytes);
                         });
}

bool BookReadingStats::remove(const std::string& cachePath) {
  const std::string statsFileName = statsFileNameForVersion(STATS_FILE_VERSION);
  const std::string statsPath = StatsStorage::localPath(cachePath + "/" + statsFileName);
  if (statsPath.empty()) return false;
  const std::string legacyStatsPath = StatsStorage::localPath(cachePath + "/" + LEGACY_STATS_FILE_NAME);
  if (legacyStatsPath.empty()) return false;
  bool ok = true;

  // Remove fallback sources from oldest to newest. Keeping the canonical file
  // until every fallback is gone prevents an interrupted reset from reviving
  // older stats on the next load.
  if (Storage.exists(legacyStatsPath.c_str()) && !Storage.remove(legacyStatsPath.c_str())) {
    LOG_ERR("STATS", "Could not delete %s", LEGACY_STATS_FILE_NAME);
    ok = false;
  }
  for (uint8_t version = OLDEST_VERSIONED_STATS_FILE_VERSION; version < STATS_FILE_VERSION; ++version) {
    const std::string previousPath = StatsStorage::localPath(cachePath + "/" + statsFileNameForVersion(version));
    if (previousPath.empty()) return false;
    // A previous firmware may have left a recoverable save behind.
    for (const char* suffix : {".tmp", ".bak", ""}) {
      const std::string path = previousPath + suffix;
      if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) {
        LOG_ERR("STATS", "Could not delete %s", path.c_str());
        ok = false;
      }
    }
  }
  const std::string newest = two_slot::preferredPath("STATS", statsPath, STATS_FILE_SIZE, true);
  const std::string older = newest == statsPath ? statsPath + ".bak" : statsPath;
  for (const auto& path : {statsPath + ".tmp", older}) {
    if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) {
      LOG_ERR("STATS", "Could not delete %s", path.c_str());
      ok = false;
    }
  }
  // Publish an empty snapshot atomically, like the global stats reset. Keeping
  // a local record prevents preserved legacy copies from migrating back later.
  // The newest valid slot remains recoverable if this reset write fails.
  BookReadingStats fresh;
  fresh.counterId = StatsCounterId::create();
  return ok && fresh.save(cachePath);
}
