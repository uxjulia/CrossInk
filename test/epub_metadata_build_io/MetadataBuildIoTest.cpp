#include <Utf8.h>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

constexpr size_t MAX_BUILD_ENTRY_STRING_BYTES = 16 * 1024;
constexpr char bookBinFile[] = "/book.bin";

struct FakeFile {
  std::vector<uint8_t> bytes;
  size_t cursor = 0;
  size_t failAt = std::numeric_limits<size_t>::max();
  size_t absoluteSeeks = 0;
  bool failSeek = false;
  bool active = true;

  explicit operator bool() const { return active; }
  size_t position() const { return cursor; }
  size_t size() const { return bytes.size(); }
  bool seek(size_t position) {
    if (!active || failSeek || position > bytes.size()) return false;
    ++absoluteSeeks;
    cursor = position;
    return true;
  }
  bool seekCur(size_t length) {
    if (!active || failSeek || cursor > bytes.size() || length > bytes.size() - cursor) return false;
    cursor += length;
    return true;
  }
  int read(void* destination, size_t length) {
    if (!active || cursor > bytes.size()) return -1;
    if (cursor == failAt) {
      const size_t shortLength = length == 0 ? 0 : length - 1;
      std::memcpy(destination, bytes.data() + cursor, shortLength);
      cursor += shortLength;
      return static_cast<int>(shortLength);
    }
    const size_t actual = std::min(length, bytes.size() - cursor);
    std::memcpy(destination, bytes.data() + cursor, actual);
    cursor += actual;
    return static_cast<int>(actual);
  }
  bool close() {
    active = false;
    return true;
  }
};

struct FakeStorage {
  unsigned removals = 0;
  FakeFile* cacheFile = nullptr;

  bool remove(const char* path) {
    assert(std::string(path) == "/cache/book.bin");
    assert(cacheFile && !cacheFile->active);
    ++removals;
    return true;
  }
} Storage;

#define LOG_ERR(...) ((void)0)
#define LOG_DBG(...) ((void)0)

class BookMetadataCache {
 public:
  struct SpineEntry {
    std::string href;
    uint32_t cumulativeSize = 0;
    int16_t tocIndex = -1;
  };
  struct TocEntry {
    std::string title;
    std::string href;
    std::string anchor;
    uint8_t level = 0;
    int16_t spineIndex = -1;
  };

  std::string cachePath = "/cache";
  uint32_t lutOffset = 4;
  uint16_t spineCount = 1;
  uint16_t tocCount = 1;
  bool loaded = true;
  FakeFile bookFile, spineFile;
  struct SpineHint {
    uint32_t hash, offset;
  };
  std::unique_ptr<SpineHint[]> spineHints;
  uint16_t hintedSpines = 0;
  uint32_t nextSpineOffset = 0;
  bool buildIoFailure = false;
  // Force collisions so the test catches hash-only matching.
  static uint64_t fnvHash64(const std::string& path) { return path.size(); }
  int16_t findShortSpine(const std::string& href);
  std::unique_ptr<uint32_t[]> cumulativeSizes;
  uint16_t cumulativeSizeCount = 0;

  bool cacheCumulativeSizes = true;
  void cacheSpineCumulativeSizes(bool (*interrupted)() = nullptr);
  SpineEntry getSpineEntry(int index);
  size_t getSpineCumulativeSize(int index);
  TocEntry getTocEntry(int index);
  bool readEntryBounds(bool spineEntry, int index, size_t& start, size_t& end, bool& ioFailure);
  void invalidateReadCache(bool discardCache);
};

constexpr uint16_t MAX_CACHED_CUMULATIVE_SIZES = 1024;
template <typename T>
auto makeUniqueNoThrow(size_t count) {
  return std::make_unique<T>(count);
}

#include "CheckedMetadataReads.inc"

struct BufferedLikeFile {
  FakeFile file;
  size_t position() const { return file.position(); }
  size_t read(uint8_t* destination, size_t length) { return static_cast<size_t>(file.read(destination, length)); }
};

template <typename T>
void append(FakeFile& file, const T value) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
  file.bytes.insert(file.bytes.end(), bytes, bytes + sizeof(T));
}

void appendString(FakeFile& file, const std::string& value) {
  append(file, static_cast<uint32_t>(value.size()));
  file.bytes.insert(file.bytes.end(), value.begin(), value.end());
}

void writeAt(FakeFile& file, size_t offset, uint32_t value) {
  std::memcpy(file.bytes.data() + offset, &value, sizeof(value));
}

void makeValidCache(BookMetadataCache& cache, const std::string& title = "Chapter One") {
  cache.bookFile.bytes.assign(4, 0);  // Metadata precedes the lookup table.
  append(cache.bookFile, uint32_t{0});
  append(cache.bookFile, uint32_t{0});
  const uint32_t spinePosition = cache.bookFile.bytes.size();
  appendString(cache.bookFile, "chapter.xhtml");
  append(cache.bookFile, uint32_t{4096});
  append(cache.bookFile, int16_t{0});
  const uint32_t tocPosition = cache.bookFile.bytes.size();
  appendString(cache.bookFile, title);
  appendString(cache.bookFile, "chapter.xhtml");
  appendString(cache.bookFile, "start");
  append(cache.bookFile, uint8_t{1});
  append(cache.bookFile, int16_t{0});
  writeAt(cache.bookFile, cache.lutOffset, spinePosition);
  writeAt(cache.bookFile, cache.lutOffset + sizeof(uint32_t), tocPosition);
  cache.bookFile.cursor = 0;
  cache.bookFile.active = true;
  Storage.removals = 0;
  Storage.cacheFile = &cache.bookFile;
}

void checkCumulativeScan(const uint16_t count, const bool withToc) {
  BookMetadataCache cache;
  cache.spineCount = count;
  cache.tocCount = withToc;
  auto& file = cache.bookFile;
  file.bytes.resize(cache.lutOffset + (count + cache.tocCount) * sizeof(uint32_t));
  for (uint16_t i = 0; i < count; ++i) {
    writeAt(file, cache.lutOffset + i * sizeof(uint32_t), file.bytes.size());
    appendString(file, "chapter.xhtml");
    append(file, uint32_t{23} * (i + 1));
    append(file, int16_t{-1});
  }
  if (withToc) {
    writeAt(file, cache.lutOffset + count * sizeof(uint32_t), file.bytes.size());
    append(file, uint8_t{0});
  }
  cache.cacheCumulativeSizes = false;
  cache.cacheSpineCumulativeSizes();
  assert(!cache.cumulativeSizes && file.absoluteSeeks == 0);
  cache.cacheCumulativeSizes = true;
  cache.cacheSpineCumulativeSizes([] { return true; });
  assert(!cache.cumulativeSizes && !cache.cumulativeSizeCount && file.active);
  file.absoluteSeeks = 0;
  cache.cacheSpineCumulativeSizes();
  if (count == 0 || count > MAX_CACHED_CUMULATIVE_SIZES) {
    assert(!cache.cumulativeSizes && file.absoluteSeeks == 0);
    return;
  }
  assert(cache.cumulativeSizeCount == count && file.absoluteSeeks == 2);
  for (uint16_t i = 0; i < count; ++i) assert(cache.getSpineCumulativeSize(i) == 23u * (i + 1));
  if (count > 1) {
    // A short read of the last record must discard the entire optional cache.
    uint32_t lastStart = 0;
    std::memcpy(&lastStart, file.bytes.data() + cache.lutOffset + (count - 1) * sizeof(uint32_t), sizeof(lastStart));
    file.failAt = lastStart;
    cache.cacheSpineCumulativeSizes();
    assert(!cache.cumulativeSizes && !cache.cumulativeSizeCount && file.active);
    file.failAt = std::numeric_limits<size_t>::max();
    assert(cache.getSpineCumulativeSize(count - 1) == 23u * count);
  }
}

void checkInvalidCumulativeScan() {
  BookMetadataCache cache;
  for (int fault = 0; fault < 6; ++fault) {
    makeValidCache(cache);
    auto& file = cache.bookFile;
    file.failAt = std::numeric_limits<size_t>::max();
    switch (fault) {
      case 0:
        file.failAt = cache.lutOffset;
        break;
      case 1:
        file.failAt = cache.lutOffset + 4;
        break;
      case 2:
        writeAt(file, cache.lutOffset, 1);
        break;
      case 3:
        writeAt(file, cache.lutOffset + 4, 12);
        break;
      case 4:
        writeAt(file, cache.lutOffset + 4, file.size() + 1);
        break;
      case 5:
        writeAt(file, 12, 1000);
        break;
    }
    cache.cacheSpineCumulativeSizes();
    assert(!cache.cumulativeSizes && !cache.cumulativeSizeCount && file.active && !Storage.removals);
  }
}

int main() {
  for (uint16_t count : {0, 1, 144, 1024, 1025}) {
    checkCumulativeScan(count, false);
    checkCumulativeScan(count, true);
  }
  checkInvalidCumulativeScan();
  for (bool useHints : {false, true}) {
    BookMetadataCache cache;
    cache.spineCount = 4;
    if (useHints) cache.spineHints = std::make_unique<BookMetadataCache::SpineHint[]>(4);
    for (const char* name : {"one", "two", "three", "one"}) {
      appendString(cache.spineFile, name);
      append(cache.spineFile, uint32_t{0});
      append(cache.spineFile, int16_t{-1});
    }
    assert(cache.findShortSpine("two") == 1);
    assert(cache.hintedSpines == (useHints ? 2 : 0));
    assert(cache.findShortSpine("three") == 2);
    assert(cache.findShortSpine("one") == 0);
    assert(cache.findShortSpine("missing") == -1 && !cache.buildIoFailure);
    cache.spineFile.failSeek = true;
    assert(cache.findShortSpine("one") == -1 && cache.buildIoFailure);
  }
  FakeFile spineFile;
  appendString(spineFile, "Text/chapter.xhtml");
  append(spineFile, uint32_t{4096});
  append(spineFile, int16_t{7});
  BookMetadataCache::SpineEntry spine;
  assert(readSpineEntryChecked(spineFile, spine, spineFile.bytes.size()));
  assert(spine.href == "Text/chapter.xhtml" && spine.cumulativeSize == 4096 && spine.tocIndex == 7);

  FakeFile shortRead;
  appendString(shortRead, "chapter.xhtml");
  shortRead.failAt = sizeof(uint32_t);
  BookMetadataCache::SpineEntry ignoredSpine;
  assert(!readSpineEntryChecked(shortRead, ignoredSpine, shortRead.bytes.size()));

  FakeFile shortPod;
  append(shortPod, uint32_t{17});
  shortPod.failAt = 0;
  BookMetadataCache::SpineEntry ignoredPod;
  assert(!readSpineEntryChecked(shortPod, ignoredPod, shortPod.bytes.size()));

  FakeFile impossibleLength;
  append(impossibleLength, uint32_t{std::numeric_limits<uint32_t>::max()});
  BookMetadataCache::SpineEntry oversized;
  assert(!readSpineEntryChecked(impossibleLength, oversized, impossibleLength.bytes.size()));
  assert(oversized.href.empty());

  FakeFile unreasonableLength;
  append(unreasonableLength, uint32_t{MAX_BUILD_ENTRY_STRING_BYTES + 1});
  BookMetadataCache::SpineEntry tooLarge;
  assert(!readSpineEntryChecked(unreasonableLength, tooLarge, unreasonableLength.bytes.size()));

  FakeFile tocFile;
  appendString(tocFile, "Chapter One");
  appendString(tocFile, "Text/chapter.xhtml");
  appendString(tocFile, "start");
  append(tocFile, uint8_t{2});
  append(tocFile, int16_t{0});
  BookMetadataCache::TocEntry toc;
  assert(readTocEntryChecked(tocFile, toc, tocFile.bytes.size()));
  assert(toc.title == "Chapter One" && toc.href == "Text/chapter.xhtml" && toc.anchor == "start");
  assert(toc.level == 2 && toc.spineIndex == 0);

  BufferedLikeFile buffered;
  appendString(buffered.file, "short");
  append(buffered.file, uint32_t{1});
  buffered.file.failAt = sizeof(uint32_t);
  BookMetadataCache::SpineEntry bufferedEntry;
  assert(!readSpineEntryChecked(buffered, bufferedEntry, buffered.file.bytes.size()));

  BookMetadataCache valid;
  makeValidCache(valid);
  auto validSpine = valid.getSpineEntry(0);
  assert(valid.loaded && validSpine.href == "chapter.xhtml" && validSpine.cumulativeSize == 4096);
  assert(valid.getSpineCumulativeSize(0) == 4096 && valid.loaded);
  auto validToc = valid.getTocEntry(0);
  assert(valid.loaded && validToc.title == "Chapter One" && validToc.spineIndex == 0);
  assert(Storage.removals == 0);

  // Both nav and NCX parsers go through composeTocTitle when creating entries.
  const std::string softHyphenTitle =
      "\xC2\xAD"
      "Ca\xC2\xAD\xC2\xAD"
      "p\xC3\xAD"
      "tu\xC2\xADlo 1: cafe\xC2\xAD\xCC\x81 - part two\xC2\xAD";
  const std::string cleanTitle = "Cap\xC3\xADtulo 1: caf\xC3\xA9 - part two";
  assert(composeTocTitle(softHyphenTitle) == cleanTitle);
  assert(composeTocTitle("\xC2\xAD\xC2\xAD").empty());
  assert(composeTocTitle("Chapter One: un-broken") == "Chapter One: un-broken");

  // Existing v10 cache entries keep their stored bytes, offsets, and link target.
  BookMetadataCache legacy;
  makeValidCache(legacy, softHyphenTitle);
  const auto legacyBytes = legacy.bookFile.bytes;
  const auto legacyEntry = legacy.getTocEntry(0);
  assert(legacy.loaded && Storage.removals == 0 && legacy.bookFile.bytes == legacyBytes);
  assert(legacyEntry.title == cleanTitle && legacyEntry.href == "chapter.xhtml" && legacyEntry.anchor == "start");
  assert(legacyEntry.level == 1 && legacyEntry.spineIndex == 0);
  assert(legacy.getSpineCumulativeSize(0) == 4096);

  BookMetadataCache truncated;
  makeValidCache(truncated);
  truncated.bookFile.bytes.pop_back();
  assert(truncated.getTocEntry(0).title.empty());
  assert(!truncated.loaded && Storage.removals == 1 && !truncated.bookFile.active);

  BookMetadataCache shortLiveRead;
  makeValidCache(shortLiveRead);
  shortLiveRead.bookFile.failAt = 12 + sizeof(uint32_t);
  assert(shortLiveRead.getSpineEntry(0).href.empty());
  assert(!shortLiveRead.loaded && Storage.removals == 0 && !shortLiveRead.bookFile.active);

  BookMetadataCache badLut;
  makeValidCache(badLut);
  writeAt(badLut.bookFile, badLut.lutOffset, 1000);
  assert(badLut.getSpineEntry(0).href.empty());
  assert(!badLut.loaded && Storage.removals == 1);

  BookMetadataCache failedSeek;
  makeValidCache(failedSeek);
  failedSeek.bookFile.failSeek = true;
  assert(failedSeek.getSpineEntry(0).href.empty());
  assert(!failedSeek.loaded && Storage.removals == 0);
}
