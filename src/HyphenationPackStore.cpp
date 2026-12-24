#include "HyphenationPackStore.h"

#include <Arduino.h>
#include <AssetCacheReadSession.h>
#include <AssetCacheStorage.h>
#include <AssetFlashLayout.h>
#include <HalStorage.h>
#include <LanguageCache.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace HyphenationPackStore {
namespace {
AssetCacheStorage flash;
AssetCacheStorage::Mapping mapping;
hyphenation_pack::Store store;
bool initialized = false;

// Only defer on the independently wired X4 Pro / Classic path. C3 needs the
// eager reservation for the separate Indic shaping flash cache, even for books
// that do not use external hyphenation. Mirror these profiles in the simulator.
#if (defined(SIMULATOR) && (defined(SIMULATOR_DEVICE_X4_PRO) || defined(SIMULATOR_DEVICE_X4_CLASSIC))) || \
    (defined(ESP_PLATFORM) && FREEINK_SD_SDMMC && (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC))
constexpr bool deferInitialization = true;
using StoreMutex = std::mutex;
#else
constexpr bool deferInitialization = false;
struct StoreMutex {
  void lock() {}
  void unlock() {}
};
#endif
StoreMutex storeMutex;
[[maybe_unused]] bool initializationAttempted = false;

// Same partition, separate ownership: the last two slots belong to UI I18n.
size_t capacity() {
  return flash.size() < 2 * language_cache::SLOT_SIZE ? 0 : language_cache::slotOffset(flash.size(), 0);
}
bool contains(size_t offset, size_t size) { return offset <= capacity() && size <= capacity() - offset; }
bool readFlash(void*, size_t offset, void* bytes, size_t size) {
  return contains(offset, size) && flash.read(offset, bytes, size);
}
bool writeFlash(void*, size_t offset, const void* bytes, size_t size) {
  return contains(offset, size) && flash.write(offset, bytes, size);
}
bool eraseFlash(void*, size_t offset, size_t size) { return contains(offset, size) && flash.erase(offset, size); }
bool supported(const char* code, uint8_t prefix, uint8_t suffix) {
  const auto* language = findLanguageEntry(code);
  return language && !language->hyphenator && !isSupplementalHyphenationCode(code) && prefix == 2 && suffix == 2;
}
bool localSupported(const char* code, uint8_t prefix, uint8_t suffix) {
  // Read community packs written by release as well, so an unknown pack
  // cannot make the other entries from that release bank disappear.
  return code && code[0] >= 'a' && code[0] <= 'z' && code[1] >= 'a' && code[1] <= 'z' && !code[2] &&
         std::strcmp(code, "en") && prefix == 2 && suffix == 2;
}
// Call under storeMutex. Installed bank metadata and its mappings remain
// immutable after initialization; writes publish the inactive bank for reboot.
bool initialize(bool create, const bool storageReady = false) {
  if constexpr (deferInitialization) initializationAttempted = true;
  // Simulator read-only initialization can represent an erased, unprovisioned
  // image. Only an explicit install may create its backing storage later.
  if (initialized) return !create || flash.begin(true);
  if (!storageReady && !flash.begin(create)) return false;
  AssetCacheReadSession reads(flash);
  if (!reads) {
    LOG_ERR("HYPH", "Cannot read installed pack cache");
    return false;
  }
  const hyphenation_pack::Flash region{nullptr, capacity(), readFlash, writeFlash, eraseFlash, [] { delay(1); }};
  size_t reservedTail = 0;
#if CROSSINK_SHAPING_FLASH_CACHE
  const size_t proposedReserve = asset_flash_layout::shapingReserve(capacity());
  // An older full bank stays editable until its next rewrite frees the tail.
  // FlashBlobCache makes the same check and refuses that occupied region.
  if (!flash.usesSd() && proposedReserve &&
      hyphenation_pack::tailAvailable(region, capacity() / 2, capacity() / 2, proposedReserve))
    reservedTail = proposedReserve;
#endif
  const auto result = store.begin(region, supported, reservedTail, localSupported);
  if (result != hyphenation_pack::Result::Ok && result != hyphenation_pack::Result::Unchanged) {
    LOG_ERR("HYPH", "%s", hyphenation_pack::resultName(result));
    return false;
  }
  asset_flash_layout::confirmShapingReservation(store.reservedTailBytes());
  if (store.count() && !flash.map(store.bankOffset(), store.usedBytes(), mapping)) {
    LOG_ERR("HYPH", "Cannot map installed patterns");
    return false;
  }
  initialized = true;
  LOG_INF("HYPH", "Mapped %u packs (%u bytes)", unsigned(store.count()), unsigned(mapping.size));
  return true;
}
bool ensureReadInitialized() {
  if constexpr (deferInitialization) {
    // A failed read stays failed for the boot, as before. Do not rescan both
    // banks on every section identity check if a card or partition is broken.
    // Explicit install, validation and removal can still retry initialization.
    if (!initializationAttempted) return initialize(false);
  }
  return initialized;
}
bool sourcePath(const char* code, char (&path)[64]) {
  if (!localSupported(code, 2, 2)) return false;
  std::snprintf(path, sizeof(path), "%s/hyph-%s.cphyph", DIRECTORY, code);
  return true;
}
bool readInput(void* context, size_t offset, void* bytes, size_t size) {
  auto* file = static_cast<FsFile*>(context);
  return file->seek(offset) && file->read(bytes, size) == static_cast<int>(size);
}
bool compatibleSource(HalFile& file, const char* code) {
  hyphenation_pack::Entry entry;
  return hyphenation_pack::inspect({&file, file.size(), readInput}, localSupported, code, entry) ==
         hyphenation_pack::Result::Ok;
}
}  // namespace

bool begin() {
  std::lock_guard guard(storeMutex);
  setExternalHyphenationLookup(lookup);
  if constexpr (deferInitialization) {
    // Probe the actual backing once. An SD cache must take its potentially
    // large PSRAM snapshot before other reader allocations fragment that heap.
    // A compatible flash partition needs only a later mmap, not a copy.
    if (!flash.begin(false)) {
      initializationAttempted = true;
      return false;
    }
    if (!flash.usesSd()) return true;
    return initialize(false, true);
  }
  return initialize(false);
}
bool lookup(const char* code, ExternalHyphenationPatterns& out) {
  std::lock_guard guard(storeMutex);
  hyphenation_pack::Entry entry;
  if (!ensureReadInitialized() || !mapping.data || !store.find(code, entry)) return false;
  out.patterns = {entry.rootOffset, mapping.data + entry.offset, entry.size};
  out.identity = hyphenation_pack::identity(entry);
  return true;
}
bool isInstalled(const char* code) {
  ExternalHyphenationPatterns found{};
  return lookup(code, found);
}
bool hasSource(const char* code) {
  char path[64];
  if (!sourcePath(code, path)) return false;
  if (supported(code, 2, 2)) return Storage.exists(path);
  auto file = Storage.open(path);
  if (!file) return false;
  const bool compatible = !file.isDirectory() && compatibleSource(file, code);
  file.close();
  return compatible;
}
size_t listLocalPacks(LocalPack* out, size_t capacity) {
  if (!out || !capacity) return 0;
  size_t count = 0;
  {
    std::lock_guard guard(storeMutex);
    if (ensureReadInitialized()) {
      for (size_t i = 0; i < store.count() && count < capacity; ++i) {
        hyphenation_pack::Entry entry;
        if (store.entryAt(i, entry) && !findLanguageEntry(entry.code))
          out[count++] = {{entry.code[0], entry.code[1], 0}, true};
      }
    }
  }
  auto dir = Storage.open(DIRECTORY);
  if (dir && dir.isDirectory()) {
    // The menu has a fixed-size result. Cap filesystem work as well, even on
    // cards with large unrelated directories.
    constexpr size_t MAX_DIRECTORY_ENTRIES = 512;
    for (size_t seen = 0; seen < MAX_DIRECTORY_ENTRIES && count < capacity; ++seen) {
      if (seen && !(seen % 32)) delay(1);
      auto file = dir.openNextFile();
      if (!file) break;
      char name[32] = {};
      // Require the exact canonical filename including case and extension.
      const bool canonicalName = !file.isDirectory() && file.getName(name, sizeof(name)) == 14 &&
                                 !std::strncmp(name, "hyph-", 5) && !std::strcmp(name + 7, ".cphyph");
      const char code[3] = {name[5], name[6], 0};
      if (canonicalName && localSupported(code, 2, 2) && !findLanguageEntry(code) &&
          std::none_of(out, out + count, [&](const LocalPack& pack) { return !std::strcmp(pack.code, code); }) &&
          compatibleSource(file, code)) {
        out[count++] = {{code[0], code[1], 0}, false};
      }
      file.close();
    }
  }
  if (dir) dir.close();
  std::sort(out, out + count, [](const LocalPack& a, const LocalPack& b) {
    return a.installed != b.installed ? a.installed : std::strcmp(a.code, b.code) < 0;
  });
  return count;
}
hyphenation_pack::Result validateSource(const char* path, const char* code, void* context,
                                        bool (*continueWork)(void*)) {
  using hyphenation_pack::Result;
  const auto* language = findLanguageEntry(code);
  if (!language || language->hyphenator) return Result::Unsupported;
  size_t maxPayloadSize;
  {
    std::lock_guard guard(storeMutex);
    if (!initialize(false)) return Result::Unavailable;
    maxPayloadSize = store.availablePayloadBytes(code);
  }
  FsFile file;
  if (!Storage.openFileForRead("HYPH", path, file)) return Result::Io;
  hyphenation_pack::ValidationOptions options;
  options.expectedCode = code;
  options.maxPayloadSize = maxPayloadSize;
  options.context = context;
  options.continueWork = continueWork;
  hyphenation_pack::Entry entry;
  const auto result = hyphenation_pack::validate({&file, file.size(), readInput}, localSupported, entry, options);
  file.close();
  if (result != Result::Ok) LOG_ERR("HYPH", "Download validation: %s", hyphenation_pack::resultName(result));
  return result;
}
hyphenation_pack::Result install(const char* code) {
  using hyphenation_pack::Result;
  char path[64];
  if (!sourcePath(code, path)) return Result::Unsupported;
  std::lock_guard guard(storeMutex);
  if (!initialize(true)) return Result::Unavailable;
  FsFile file;
  if (!Storage.openFileForRead("HYPH", path, file)) return Result::Io;
  // Require the header identity to match the selected filename. Never import
  // another language merely because its file was renamed on the SD card.
  char headerCode[2];
  if (!file.seek(5) || file.read(headerCode, sizeof(headerCode)) != sizeof(headerCode) ||
      std::memcmp(headerCode, code, sizeof(headerCode))) {
    file.close();
    LOG_ERR("HYPH", "Pack language does not match %s", path);
    return Result::Invalid;
  }
  const auto result = store.install({&file, file.size(), readInput});
  file.close();
  if (result != Result::Ok && result != Result::Unchanged)
    LOG_ERR("HYPH", "%s: %s", code, hyphenation_pack::resultName(result));
  return result;
}
hyphenation_pack::Result remove(const char* code) {
  // A legacy flash install may still be serving reads before the SD image exists.
  std::lock_guard guard(storeMutex);
  if constexpr (deferInitialization) {
    if (!initialize(false)) return hyphenation_pack::Result::Unavailable;
  }
  hyphenation_pack::Entry entry;
  if (initialized && mapping.data && store.find(code, entry) && !initialize(true))
    return hyphenation_pack::Result::Unavailable;
  const auto result = store.remove(code);
  if (result != hyphenation_pack::Result::Ok && result != hyphenation_pack::Result::Unchanged)
    LOG_ERR("HYPH", "%s: %s", code, hyphenation_pack::resultName(result));
  return result;
}
}  // namespace HyphenationPackStore
