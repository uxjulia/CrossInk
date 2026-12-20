#include "RecentBookProgress.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <OwnedFileSwap.h>
#include <Serialization.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "RecentBooksStore.h"
#include "activities/reader/EpubReaderUtils.h"
#include "util/EpubDisplayProgress.h"
#include "util/FileContentEquals.h"

namespace {
constexpr uint32_t EPUB_PERCENT_CACHE_MAGIC = 0x45505250;  // "EPRP"
constexpr uint8_t EPUB_PERCENT_CACHE_VERSION = 2;
constexpr char EPUB_PERCENT_CACHE_FILE[] = "/progress_percent.bin";
constexpr uint32_t TXT_CACHE_MAGIC = 0x54585449;  // "TXTI"
constexpr uint8_t TXT_CACHE_VERSION = 9;

float clampProgressPercent(const float progress) { return std::clamp(progress, 0.0f, 100.0f); }

std::string epubPercentCachePath(const std::string& cachePath) { return cachePath + EPUB_PERCENT_CACHE_FILE; }

float loadCachedEpubPercentFromCachePath(const std::string& cachePath) {
  if (cachePath.empty()) {
    return -1.0f;
  }

  FsFile file;
  if (!Storage.openFileForRead("RBPR", epubPercentCachePath(cachePath), file)) {
    return -1.0f;
  }

  uint32_t magic = 0;
  uint8_t version = 0;
  uint16_t basisPoints = 0;
  const bool readOk = serialization::tryReadPod(file, magic) && serialization::tryReadPod(file, version) &&
                      serialization::tryReadPod(file, basisPoints);
  file.close();
  if (!readOk || magic != EPUB_PERCENT_CACHE_MAGIC || (version != 1 && version != EPUB_PERCENT_CACHE_VERSION) ||
      basisPoints > 10000) {
    return -1.0f;
  }

  // A legacy scalar can round up to 100 without ever visiting the final page.
  return EpubDisplayProgress::percent(static_cast<float>(basisPoints) / 100.0f,
                                      version == EPUB_PERCENT_CACHE_VERSION && basisPoints == 10000, 0);
}

void saveCachedEpubPercentToCachePath(const std::string& cachePath, const float progress,
                                      const bool confirmedFinal = false) {
  if (cachePath.empty() || progress < 0.0f) {
    return;
  }

  const float clamped = EpubDisplayProgress::percent(progress, confirmedFinal, 2);
  const uint16_t basisPoints = static_cast<uint16_t>((clamped * 100.0f) + 0.5f);

  // Keep the existing packed seven-byte format, without struct padding.
  uint8_t data[sizeof(EPUB_PERCENT_CACHE_MAGIC) + sizeof(EPUB_PERCENT_CACHE_VERSION) + sizeof(basisPoints)];
  memcpy(data, &EPUB_PERCENT_CACHE_MAGIC, sizeof(EPUB_PERCENT_CACHE_MAGIC));
  data[sizeof(EPUB_PERCENT_CACHE_MAGIC)] = EPUB_PERCENT_CACHE_VERSION;
  memcpy(data + sizeof(EPUB_PERCENT_CACHE_MAGIC) + sizeof(EPUB_PERCENT_CACHE_VERSION), &basisPoints,
         sizeof(basisPoints));
  const std::string path = epubPercentCachePath(cachePath);
  if (fileContentEquals("RBPR", path.c_str(), data, sizeof(data))) return;

  FsFile file;
  if (!Storage.openFileForWrite("RBPR", path, file)) {
    LOG_ERR("RBPR", "failed to open EPUB percent cache for write: %s", cachePath.c_str());
    return;
  }

  const bool writeOk = file.write(data, sizeof(data)) == sizeof(data) && file.sync();
  file.close();
  if (!writeOk) {
    LOG_ERR("RBPR", "failed to write EPUB percent cache: %s", cachePath.c_str());
  }
}

float loadEpubSizeProgressPercentFromCachePath(const std::string& cachePath) {
  EpubReaderUtils::Progress progress;
  if (!EpubReaderUtils::loadProgressPath(cachePath + "/progress.bin", progress, "RBPR")) {
    return -1.0f;
  }
  if (!progress.hasPageCount || progress.pageCount <= 0) {
    return -1.0f;
  }

  float progressPercent = -1.0f;
  {
    BookMetadataCache metadata(cachePath);
    if (!metadata.load()) {
      return -1.0f;
    }
    if (progress.spineIndex < 0 || progress.spineIndex >= metadata.getSpineCount()) {
      return -1.0f;
    }

    const size_t bookSize = metadata.getSpineCumulativeSize(metadata.getSpineCount() - 1);
    if (bookSize == 0) {
      return -1.0f;
    }

    const size_t prevChapterSize =
        progress.spineIndex >= 1 ? metadata.getSpineCumulativeSize(progress.spineIndex - 1) : 0;
    const size_t currentChapterSize = metadata.getSpineCumulativeSize(progress.spineIndex) - prevChapterSize;
    const float chapterProgress = EpubDisplayProgress::pageEndFraction(progress.pageNumber, progress.pageCount);
    const float totalProgress =
        static_cast<float>(prevChapterSize) + (static_cast<float>(currentChapterSize) * chapterProgress);
    progressPercent = clampProgressPercent((totalProgress / static_cast<float>(bookSize)) * 100.0f);
  }
  // Browsing computes a missing percentage in memory; the reader persists it on save.
  return EpubDisplayProgress::percent(progressPercent, false, 0);
}

float loadEpubProgressPercent(const RecentBook& book) {
  Epub epub(book.path, "/.crosspoint");
  if (!epub.loadCachedProgressMetadata()) {
    return -1.0f;
  }

  EpubReaderUtils::Progress progress;
  if (!EpubReaderUtils::loadProgress(epub, progress, "RBPR") || !progress.hasPageCount) {
    return -1.0f;
  }

  if (progress.pageCount <= 0) {
    return 0.0f;
  }

  const float chapterProgress = EpubDisplayProgress::pageEndFraction(progress.pageNumber, progress.pageCount);
  const float progressPercent =
      clampProgressPercent(epub.calculateProgress(progress.spineIndex, chapterProgress) * 100.0f);
  // Leave percentage-cache writes to the reader.
  // Without a current reader observation, a saved page count may be estimated.
  const bool confirmedFinal = progress.spineIndex == epub.getSpineItemsCount() - 1 &&
                              progress.pageNumber == progress.pageCount - 1 && progressPercent >= 99.5f &&
                              loadCachedEpubPercentFromCachePath(epub.getCachePath()) == 100.0f;
  return EpubDisplayProgress::percent(progressPercent, confirmedFinal, 0);
}

float loadXtcProgressPercent(const RecentBook& book) {
  Xtc xtc(book.path, "/.crosspoint");
  if (!xtc.load()) {
    return -1.0f;
  }

  FsFile file;
  if (!OwnedFileSwap::recover(xtc.getCachePath() + "/progress.bin") ||
      !Storage.openFileForRead("RBPR", xtc.getCachePath() + "/progress.bin", file)) {
    return -1.0f;
  }

  uint8_t data[4];
  const int bytesRead = file.read(data, sizeof(data));
  file.close();
  if (bytesRead != 4) {
    return -1.0f;
  }

  const uint32_t currentPage = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
                               (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
  return clampProgressPercent(static_cast<float>(xtc.calculateProgress(currentPage)));
}

float loadTxtProgressPercent(const RecentBook& book) {
  Txt txt(book.path, "/.crosspoint");
  if (!txt.load()) {
    return -1.0f;
  }

  FsFile progressFile;
  if (!OwnedFileSwap::recover(txt.getCachePath() + "/progress.bin") ||
      !Storage.openFileForRead("RBPR", txt.getCachePath() + "/progress.bin", progressFile)) {
    return -1.0f;
  }

  // A six-byte progress record also carries the byte offset. It is the
  // only progress available if the reader exited during initial indexing.
  uint8_t progressData[6]{};
  const int progressBytes = progressFile.read(progressData, sizeof(progressData));
  progressFile.close();
  if (progressBytes < 4) return -1.0f;

  const uint16_t currentPage = static_cast<uint16_t>(progressData[0]) | (static_cast<uint16_t>(progressData[1]) << 8);

  FsFile indexFile;
  if (!Storage.openFileForRead("RBPR", txt.getCachePath() + "/index.bin", indexFile)) {
    const uint32_t offset = uint32_t(progressData[2]) | (uint32_t(progressData[3]) << 8) |
                            (uint32_t(progressData[4]) << 16) | (uint32_t(progressData[5]) << 24);
    if (progressBytes != 6 || offset >= txt.getFileSize() || (!offset && currentPage)) return -1.0f;
    return clampProgressPercent(100.0f * offset / txt.getFileSize());
  }

  uint32_t magic = 0;
  uint8_t version = 0;
  uint32_t fileSize = 0;
  int8_t characterSpacing = 0;
  int32_t cachedWidth = 0;
  int32_t cachedLines = 0;
  int32_t fontId = 0;
  int32_t verticalMargin = 0;
  int32_t horizontalMargin = 0;
  uint8_t alignment = 0;
  uint32_t totalPages = 0;
  const bool readOk =
      serialization::tryReadPod(indexFile, magic) && serialization::tryReadPod(indexFile, version) &&
      serialization::tryReadPod(indexFile, fileSize) && serialization::tryReadPod(indexFile, characterSpacing) &&
      serialization::tryReadPod(indexFile, cachedWidth) && serialization::tryReadPod(indexFile, cachedLines) &&
      serialization::tryReadPod(indexFile, fontId) && serialization::tryReadPod(indexFile, verticalMargin) &&
      serialization::tryReadPod(indexFile, horizontalMargin) && serialization::tryReadPod(indexFile, alignment) &&
      serialization::tryReadPod(indexFile, totalPages);
  indexFile.close();
  if (!readOk) {
    return -1.0f;
  }
  (void)characterSpacing;
  (void)cachedWidth;
  (void)cachedLines;
  (void)fontId;
  (void)verticalMargin;
  (void)horizontalMargin;
  (void)alignment;

  if (magic != TXT_CACHE_MAGIC || (version < 5 || version > TXT_CACHE_VERSION) || fileSize != txt.getFileSize() ||
      totalPages == 0) {
    return -1.0f;
  }

  return clampProgressPercent((static_cast<float>(currentPage + 1) / static_cast<float>(totalPages)) * 100.0f);
}
}  // namespace

float RecentBookProgress::loadPercent(const RecentBook& book) {
  if (FsHelpers::hasEpubExtension(book.path)) {
    return loadEpubProgressPercent(book);
  }
  if (FsHelpers::hasXtcExtension(book.path)) {
    return loadXtcProgressPercent(book);
  }
  if (FsHelpers::hasTxtExtension(book.path) || FsHelpers::hasMarkdownExtension(book.path)) {
    return loadTxtProgressPercent(book);
  }
  return -1.0f;
}

float RecentBookProgress::loadCachedEpubPercent(const RecentBook& book) {
  if (!FsHelpers::hasEpubExtension(book.path)) {
    return -1.0f;
  }
  const std::string cachePath = Epub::resolveCachePathForFilePath(book.path, "/.crosspoint");
  const float cachedProgress = loadCachedEpubPercentFromCachePath(cachePath);
  if (cachedProgress >= 0.0f) {
    return cachedProgress;
  }
  return loadEpubSizeProgressPercentFromCachePath(cachePath);
}

void RecentBookProgress::saveCachedEpubPercent(const std::string& cachePath, const float progress) {
  saveCachedEpubPercentToCachePath(cachePath, progress);
}

void RecentBookProgress::saveCachedEpubPercent(const Epub& epub, const int spineIndex, const int currentPage,
                                               const int pageCount, const bool confirmedFinal) {
  if (pageCount <= 0) {
    return;
  }

  const float chapterProgress = EpubDisplayProgress::pageEndFraction(currentPage, pageCount);
  const float progressPercent = clampProgressPercent(epub.calculateProgress(spineIndex, chapterProgress) * 100.0f);
  saveCachedEpubPercentToCachePath(epub.getCachePath(), progressPercent, confirmedFinal);
}

bool RecentBookProgress::hasPercent(const float progress) { return progress >= 0.0f; }

std::string RecentBookProgress::formatPercent(const float progress) {
  if (!hasPercent(progress)) {
    return "";
  }
  char buffer[8];
  snprintf(buffer, sizeof(buffer), "%.0f%%", clampProgressPercent(progress));
  return buffer;
}
