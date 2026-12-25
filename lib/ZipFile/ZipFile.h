#pragma once
#include <HalStorage.h>
#include <InflateStream.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include "ZipDirectoryCache.h"

enum class ZipStreamStatus {
  More,
  Done,
  Error,
};

struct ZipStreamInflateCtx {
  InflateStream reader;
  HalFile* file = nullptr;
  size_t fileRemaining = 0;
  uint8_t* readBuf = nullptr;
  size_t readBufSize = 0;
};

class ZipFileStreamReader {
 public:
  ZipFileStreamReader() = default;
  ~ZipFileStreamReader();
  ZipFileStreamReader(const ZipFileStreamReader&) = delete;
  ZipFileStreamReader& operator=(const ZipFileStreamReader&) = delete;

  bool begin(const std::string& zipPath, const char* filename, size_t chunkSize,
             ZipDirectoryCache* directoryCache = nullptr, bool ownedVerifiedStream = false);
  ZipStreamStatus pump(Print& out, size_t maxOutputBytes = 0);
  void abort();
  size_t produced() const { return totalProduced; }
  size_t expectedSize() const { return uncompressedSize; }
  uint32_t expectedCrc() const { return entryCrc; }

 private:
  std::string zipPath;
  uint16_t method = 0;
  uint32_t dataOffset = 0;
  uint32_t compressedSize = 0;
  uint32_t uncompressedSize = 0;
  uint32_t entryCrc = 0;
  size_t chunkSize = 0;
  size_t totalProduced = 0;
  size_t compressedConsumed = 0;
  uint8_t* readBuffer = nullptr;
  uint8_t* outputBuffer = nullptr;
  ZipStreamInflateCtx inflateCtx;
  bool active = false;
};

class ZipFile {
  friend class ZipFileStreamReader;

 public:
  struct FileStatSlim {
    uint16_t method;             // Compression method
    uint32_t compressedSize;     // Compressed size
    uint32_t uncompressedSize;   // Uncompressed size
    uint32_t localHeaderOffset;  // Offset of local file header
  };

  struct ZipDetails {
    uint32_t centralDirOffset;
    uint32_t centralDirSize;
    size_t eocdOffset;
    uint16_t totalEntries;
    bool isSet;
  };

  // Target for batch uncompressed size lookup (sorted by hash, then len)
  struct SizeTarget {
    uint64_t hash;   // FNV-1a 64-bit hash of normalized path
    uint16_t len;    // Length of path for collision reduction
    uint16_t index;  // Caller's index (e.g. spine index)
  };

  // Target and result for batch central-directory identity lookup. The full
  // path check prevents a hash collision from treating unrelated files as
  // byte-identical.
  struct EntryTarget {
    uint64_t hash;
    uint16_t len;
    uint16_t index;
    const char* path;
  };

  struct EntryIdentity {
    uint32_t crc32 = 0;
    uint32_t compressedSize = 0;
    uint32_t uncompressedSize = 0;
    bool found = false;
  };

  // FNV-1a 64-bit hash computed from char buffer (no std::string allocation)
  static uint64_t fnvHash64(const char* s, size_t len) {
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < len; i++) {
      hash ^= static_cast<uint8_t>(s[i]);
      hash *= 1099511628211ull;
    }
    return hash;
  }

 private:
  const std::string& filePath;
  HalFile file;
  ZipDetails zipDetails = {};
  ZipDirectoryCache* directoryCache = nullptr;
  bool prepareDirectoryCache();
  // The cached directory, only when walking it gives the same result as the SD scan.
  const ZipDirectoryCache* exactDirectory();
  bool sequentialSizes = false;
  std::unordered_map<std::string, FileStatSlim> fileStatSlimCache;

  // Cursor for sequential central-dir scanning optimization
  uint32_t lastCentralDirPos = 0;
  bool lastCentralDirPosValid = false;

  bool loadFileStatSlim(const char* filename, FileStatSlim* fileStat, uint32_t* crc = nullptr,
                        bool (*cancel)(void*) = nullptr, void* context = nullptr);
  long getDataOffset(const FileStatSlim& fileStat);
  bool loadZipDetails();
  bool streamMember(const char* filename, const FileStatSlim& member, Print& out, size_t chunkSize, bool allowEarlyStop,
                    uint32_t started);
  bool enumerateFilePathsImpl(void* context, void (*callback)(void*, std::string_view));

 public:
  explicit ZipFile(const std::string& filePath, ZipDirectoryCache* cache = nullptr)
      : filePath(filePath), directoryCache(cache) {}
  ~ZipFile() = default;
  // Zip file can be opened and closed by hand in order to allow for quick calculation of inflated file size
  // It is NOT recommended to pre-open it for any kind of inflation due to memory constraints
  bool isOpen() const { return !!file; }
  bool open();
  bool close();
  // Fingerprints member names and their ZIP CRCs without inflating book content.
  bool directoryFingerprint(uint64_t& hash, bool (*cancel)(void*) = nullptr, void* context = nullptr);
  bool loadAllFileStatSlims();
  // For a dedicated, open archive during spine indexing. The cache must outlive this scan.
  bool useCachedSpineDirectory(ZipDirectoryCache& cache);
  // The same, reading the directory into the cache first when it is empty.
  bool loadSpineDirectory(ZipDirectoryCache& cache);
  bool getInflatedFileSize(const char* filename, size_t* size);
  // A size/read pair for one member of an explicitly open archive. Search in
  // archive order, even when the central directory can't be cached in RAM.
  bool findFirstOpenMember(const char* filename, FileStatSlim& member);
  // Use only a member just found on this still-open archive.
  bool readOpenMemberToStream(const char* filename, const FileStatSlim& member, Print& out, size_t chunkSize,
                              bool allowEarlyStop = false);
  // Batch lookup: scan ZIP central dir once and fill sizes for matching targets.
  // targets must be sorted by (hash, len). sizes[target.index] receives uncompressedSize.
  // Returns number of targets matched.
  int fillUncompressedSizes(const SizeTarget* targets, size_t targetCount, uint32_t* sizes, size_t sizeCount);
  // Batch lookup for duplicate detection. Targets must be sorted by (hash,
  // len); identities[target.index] receives the ZIP entry's CRC and sizes.
  // Returns matches, or -1 on open/header/directory read failure. For callers
  // that must preserve the cursor's duplicate-name behavior, a nonzero
  // exactScanEntryLimit requires a complete bounded scan and rejects duplicate
  // matches or embedded-NUL names.
  int fillEntryIdentities(const EntryTarget* targets, size_t targetCount, EntryIdentity* identities,
                          size_t identityCount, size_t exactScanEntryLimit = 0, size_t exactScanByteLimit = 64 * 1024);
  // Due to the memory required to run each of these, it is recommended to not preopen the zip file for multiple
  // These functions will open and close the zip as needed
  uint8_t* readFileToMemory(const char* filename, size_t* size = nullptr, bool trailingNullByte = false);
  bool readStoredFileToStream(const char* filename, Print& out);
  bool readFileToStream(const char* filename, Print& out, size_t chunkSize, bool allowEarlyStop = false,
                        bool (*cancel)(void*) = nullptr, void* context = nullptr);
  std::unique_ptr<ZipFileStreamReader> openFileStream(const char* filename, size_t chunkSize);

  template <typename F>
  bool enumerateFilePaths(F&& callback) {
    // Stack-only adapter preserves capturing and const callbacks without
    // std::function or another copy of the central-directory parser.
    auto visit = [&callback](std::string_view path) { callback(path); };
    return enumerateFilePathsImpl(
        &visit, [](void* context, std::string_view path) { (*static_cast<decltype(visit)*>(context))(path); });
  }
};
