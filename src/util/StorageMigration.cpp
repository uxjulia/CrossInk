#include "StorageMigration.h"

#include <Arduino.h>
#include <FilePublication.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <StoragePathGuard.h>
#include <StoragePaths.h>
#include <uzlib.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>

#include "PluginBundle.h"
#include "network/ProtectedPaths.h"

namespace {
constexpr char marker[] = CROSSINK_STORAGE_ROOT "/.storage-v1";
constexpr char decision[] = CROSSINK_STORAGE_ROOT "/.storage-v1.choice";
constexpr char deferred = 'D';
constexpr char started = 'S';
constexpr char deferredInterrupted = 'P';

bool saveChoice(char value) {
  if (!Storage.ensureDirectoryExists(CROSSINK_STORAGE_ROOT)) return false;
  auto file = Storage.open(decision, O_WRONLY | O_CREAT | O_TRUNC);
  const bool written = file && file.write(static_cast<uint8_t>(value)) == 1 && file.sync();
  return file.close() && written;
}
constexpr char staging[] = CROSSINK_STORAGE_ROOT "/.storage-v1.part";

template <size_t N>
bool listed(std::string_view name, const std::string_view (&names)[N]) {
  return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

bool bookFolder(std::string_view name) {
  if (name.starts_with("epub_"))
    name.remove_prefix(5);
  else if (name.starts_with("xtc_") || name.starts_with("txt_"))
    name.remove_prefix(4);
  else
    return false;
  return !name.empty() && name.find_first_not_of("0123456789") == name.npos;
}

bool importEntry(std::string_view folder, std::string_view name, bool directory) {
  // Keep recovery slots with their store. The owning readers validate the format
  // and pick the newest valid slot after the whole import has finished.
  auto base = name;
  if (base.ends_with(".bak") || base.ends_with(".tmp")) base.remove_suffix(4);
  if (folder.empty()) {
    if (directory) {
      static constexpr std::string_view trees[] = {"bookmarks",     "clippings",     "clipping-sync", "synced_stats",
                                                   "sync-prepared", "asset-sources", "plugins",       "bookmark-sync"};
      return listed(name, trees) || bookFolder(name) || name == "daily_reading" || name.starts_with("daily_reading_") ||
             name == "reading_sessions" || name.starts_with("reading_sessions_");
    }
    static constexpr std::string_view stores[] = {"crossink-settings.json",
                                                  "settings.json",
                                                  "settings.bin",
                                                  "state.json",
                                                  "state.bin",
                                                  "recent.json",
                                                  "recent.bin",
                                                  "wifi.json",
                                                  "wifi.bin",
                                                  "opds.json",
                                                  "koreader.json",
                                                  "ttf-rendering.json",
                                                  "language.bin",
                                                  "dictionary.bin",
                                                  "asset-cache.bin",
                                                  "stats_origin.bin",
                                                  "sync_ids.bin",
                                                  "sync_pending.bin",
                                                  "sync_pending.run",
                                                  "sync_parked.bin",
                                                  "sync_state.bin",
                                                  "library.idx"};
    return name == "library.bak" || listed(base, stores) || base == "global_stats.bin" ||
           base.starts_with("global_stats_") || base.starts_with("server_streak_") ||
           (bookFolder(name.substr(0, name.find('.'))) &&
            (name.find(".clear_preserve_") != name.npos || name.find(".upload_preserve_") != name.npos));
  }
  if (folder == "bookmark-sync") {
    // Both ends of an interrupted move must remain quarantined after import.
    if (name.ends_with(".moving")) base = name.substr(0, name.size() - 7);
    return !directory && !base.empty() && base.find_first_not_of("0123456789") == base.npos;
  }
  if (!bookFolder(folder)) return true;
  if (directory) return false;
  static constexpr std::string_view personal[] = {"progress.bin",      "reader_settings.bin",
                                                  "dictionary.bin",    "dictionary_history.txt",
                                                  "reading_stats_off", "sync.bin",
                                                  "links.bin",         "bookmarks.bin",
                                                  "stats.bin",         "stats_origin.bin",
                                                  "progress-path.bin", "progress_percent.bin"};
  return listed(base, personal) || (base.starts_with("stats") && base.ends_with(".bin"));
}

// One fallible allocation for the whole one-time walk. Close the parent before
// descending and resume at its saved FAT offset. Stack and open handles stay bounded.
struct Import {
  MigrationProgress& progress;
  MigrationCheckpoint checkpoint;
  void* context;
  Import(MigrationProgress& p, MigrationCheckpoint cb, void* ctx) : progress(p), checkpoint(cb), context(ctx) {}
  const char* currentFolder = "";
  // FAT allows 255 UTF-16 units, each up to three bytes when returned as UTF-8.
  char name[3 * 255 + 2]{};
  uint8_t bytes[512]{};
  size_t positions[32]{};

  bool writeContents(HalFile& source, HalFile& out) {
    uint64_t remaining = source.fileSize64();
    uint32_t chunks = 0;
    while (remaining) {
      const auto n = static_cast<size_t>(std::min<uint64_t>(remaining, sizeof(bytes)));
      if (source.read(bytes, n) != static_cast<int>(n) || out.write(bytes, n) != n) return false;
      remaining -= n;
      if (++chunks % 64 == 0) {
        checkpoint(context, progress, currentFolder);
        delay(1);
      }
    }
    return true;
  }

  // Comparing the CRC of a complete checksum-protected record is insufficient:
  // two different valid progress slots have the same CRC residue.
  bool sameContents(HalFile& source, const std::string& path, bool& equal) {
    auto other = Storage.open(path.c_str());
    if (!other || other.isDirectory() || !source.seekSet(0)) return false;
    uint64_t remaining = source.fileSize64();
    equal = remaining == other.fileSize64();
    constexpr size_t half = sizeof(bytes) / 2;
    uint32_t chunks = 0;
    bool ok = true;
    while (equal && remaining) {
      const auto n = static_cast<size_t>(std::min<uint64_t>(remaining, half));
      if (source.read(bytes, n) != static_cast<int>(n) || other.read(bytes + half, n) != static_cast<int>(n)) {
        ok = false;
        break;
      }
      equal = !memcmp(bytes, bytes + half, n);
      remaining -= n;
      if (++chunks % 128 == 0) {
        checkpoint(context, progress, currentFolder);
        delay(1);
      }
    }
    return other.close() && ok;
  }

  // CrossPoint v4 and CrossInk v4 share a header, but encode different
  // records. CrossInk names its stores by CRC32 of the path in that header.
  // Unknown or torn files stay on the source card. Fail the import on I/O.
  bool clippingBelongsHere(HalFile& file, std::string_view filename, bool& keep) {
    keep = false;
    const auto dot = filename.find(".bin");
    const auto split = filename.find('_');
    if (dot == filename.npos || split == filename.npos || split >= dot || file.fileSize64() < 3) return true;
    if (!file.seekSet(3)) return false;  // version and count
    for (unsigned field = 0; field < 3; ++field) {
      uint32_t length;
      if (file.fileSize64() - file.position() < sizeof(length)) return true;
      if (file.read(&length, sizeof(length)) != sizeof(length)) return false;
      if (length > 4096 || length > file.fileSize64() - file.position()) return true;
      if (field != 2) {
        if (!file.seekSet(file.position() + length)) return false;
        continue;
      }
      uint32_t crc = 0;
      while (length) {
        const size_t n = std::min<size_t>(length, sizeof(bytes));
        if (file.read(bytes, n) != static_cast<int>(n)) return false;
        crc = uzlib_crc32(bytes, n, crc);
        length -= n;
      }
      keep = filename.substr(split + 1, dot - split - 1) == std::to_string(crc);
    }
    return file.seekSet(0);
  }

  // A destination backup may be newer than its primary. Never mix a distinct
  // existing store with legacy slots. Equal siblings are copies from a partial
  // import, so a reboot may finish that family without a journal per file.
  bool canAddSlot(const std::string& relative, bool& add) {
    add = true;
    auto base = relative;
    if (base.ends_with(".bak") || base.ends_with(".tmp")) base.resize(base.size() - 4);
    if (!base.ends_with(".bin") && !base.ends_with(".json") && !base.starts_with("/bookmark-sync/")) return true;
    for (const char* suffix : {"", ".bak", ".tmp"}) {
      const auto sibling = base + suffix;
      if (sibling == relative) continue;
      const auto dest = CROSSINK_STORAGE_ROOT + sibling;
      if (!Storage.exists(dest.c_str())) continue;
      const auto old = CROSSINK_LEGACY_STORAGE_ROOT + sibling;
      if (!Storage.exists(old.c_str())) {
        add = false;
        return true;
      }
      auto source = Storage.open(old.c_str());
      const bool ok = source && !source.isDirectory() && sameContents(source, dest, add);
      if (!source.close() || !ok) return false;
      if (!add) return true;
    }
    return true;
  }

  bool copy(HalFile& source, const std::string& relative, const std::string& dest) {
    if (Storage.exists(dest.c_str())) {
      auto existing = Storage.open(dest.c_str());
      const bool file = existing && !existing.isDirectory();
      if (!existing.close() || !file) return false;
      ++progress.kept;
      return true;
    }
    bool add;
    if (!canAddSlot(relative, add)) return false;
    if (!add) {
      ++progress.kept;
      return true;
    }
    if (!publishCopy(source, dest)) return false;
    ++progress.copied;
    return true;
  }

  bool publishCopy(HalFile& source, const std::string& dest) {
    auto out = Storage.open(staging, O_WRONLY | O_CREAT | O_TRUNC);
    const bool ok = out && writeContents(source, out) && out.sync();
    bool equal = false;
    return out.close() && ok && sameContents(source, staging, equal) && equal && Storage.rename(staging, dest.c_str());
  }

  bool recoverLegacyPublication() {
    constexpr char transferDir[] = CROSSINK_LEGACY_STORAGE_ROOT "/xfer";
    constexpr char previous[] = CROSSINK_LEGACY_STORAGE_ROOT "/xfer/previous";
    constexpr char journal[] = CROSSINK_LEGACY_STORAGE_ROOT "/xfer/destination";
    bool hasTransferDir = false;
    if (!FilePublication::directoryContains(CROSSINK_LEGACY_STORAGE_ROOT, "xfer", hasTransferDir)) return false;
    if (!hasTransferDir) return true;

    bool hasPrevious = false;
    if (!FilePublication::directoryContains(transferDir, "previous", hasPrevious)) return false;
    if (!hasPrevious) return true;

    std::string destination;
    if (!Storage.readFileToString("MIGRATE", journal, 4096, destination) || destination.empty() ||
        destination.find('\0') != std::string::npos)
      return false;
    if (Storage.exists(destination.c_str())) return true;
    constexpr size_t legacyLength = sizeof(CROSSINK_LEGACY_STORAGE_ROOT) - 1;
    if (destination.size() > legacyLength && destination[legacyLength] == '/' &&
        !strncasecmp(destination.c_str(), CROSSINK_LEGACY_STORAGE_ROOT, legacyLength))
      destination.replace(0, legacyLength, CROSSINK_STORAGE_ROOT);
    if (!FilePublication::isSafeDestination(destination.c_str()) ||
        storagepaths::legacyOrAmbiguousRoot(destination.c_str()))
      return false;
    if (Storage.exists(destination.c_str())) return true;

    // Restore a parked original without changing the old transaction directory.
    auto source = Storage.open(previous);
    const bool restored = source && !source.isDirectory() && publishCopy(source, destination);
    return source.close() && restored;
  }

  bool walk(std::string relative = {}) {
    const bool wholeBundle = !relative.empty();
    auto dir = Storage.open((CROSSINK_LEGACY_STORAGE_ROOT + relative).c_str());
    size_t depth = 0;
    size_t entries = 0;
    while (dir && dir.isDirectory()) {
      currentFolder = relative.c_str();
      if (!checkpoint(context, progress, currentFolder)) {
        dir.close();
        return false;
      }
      if (++entries % 64 == 0) delay(1);
      auto entry = dir.openNextFile();
      if (!entry) {
        const bool complete = !dir.iterationFailed() && !dir.allocationFailed() && !entry.allocationFailed();
        if (!dir.close() || !complete) return false;
        if (!depth) {
          currentFolder = "";
          return true;
        }
        relative.erase(relative.rfind('/'));
        dir = Storage.open((CROSSINK_LEGACY_STORAGE_ROOT + relative).c_str());
        if (!dir || !dir.seekSet(positions[--depth])) return false;
        continue;
      }
      const size_t length = entry.getName(name, sizeof(name));
      if (!length || length >= sizeof(name) - 1) {
        entry.close();
        dir.close();
        return false;
      }
      const bool directory = entry.isDirectory();
      const auto folder = relative.empty() ? std::string_view{} : std::string_view(relative).substr(1);
      if (!wholeBundle && !importEntry(folder, name, directory)) {
        if (!entry.close()) return false;
        continue;
      }
      if (!wholeBundle && folder == "clippings" && !directory) {
        bool keep;
        if (!clippingBelongsHere(entry, name, keep)) return false;
        if (!keep) {
          if (!entry.close()) return false;
          continue;
        }
      }
      const auto child = relative + "/" + name;
      const auto dest = CROSSINK_STORAGE_ROOT + child;
      if (directory) {
        if (depth == std::size(positions) || !entry.close()) return false;
        positions[depth++] = dir.position();
        if (!dir.close()) return false;
        // Book folders with only foreign/rendered caches need no destination.
        if (!(folder.empty() && bookFolder(name)) && !Storage.ensureDirectoryExists(dest.c_str())) return false;
        relative = child;
        dir = Storage.open((CROSSINK_LEGACY_STORAGE_ROOT + relative).c_str());
      } else {
        const bool ok =
            (!bookFolder(folder) || Storage.ensureDirectoryExists((CROSSINK_STORAGE_ROOT + relative).c_str())) &&
            copy(entry, child, dest);
        if (!entry.close() || !ok) {
          LOG_ERR("MIGRATE", "Could not copy %s", child.c_str());
          dir.close();
          return false;
        }
      }
    }
    dir.close();
    return false;
  }

  // Hand off the committed transaction only. The normal boot recovery can then
  // retry rollback even after the storage migration marker has been published.
  bool importLegacyJournal() {
    constexpr char oldRoot[] = CROSSINK_LEGACY_STORAGE_ROOT;
    for (const char* journalName : {"plugin-install.txt", "plugin-install.txt.old"}) {
      bool present;
      if (!FilePublication::directoryContains(oldRoot, journalName, present)) return false;
      if (!present) continue;
      // Finish a newer transaction first so both journals get a recovery turn.
      if (!PluginBundle::recoverPending()) return false;
      std::string destination;
      if (!Storage.readFileToString("PLUG", std::string(oldRoot) + "/" + journalName, 240, destination)) return false;
      const bool privateBundle = destination.size() >= sizeof(oldRoot) && destination[sizeof(oldRoot) - 1] == '/' &&
                                 !strncasecmp(destination.c_str(), oldRoot, sizeof(oldRoot) - 1);
      if (privateBundle) destination.replace(0, sizeof(oldRoot) - 1, CROSSINK_STORAGE_ROOT);
      if (!protectedpaths::isPluginPath(destination)) return false;
      if (privateBundle) {
        // A catalog may install outside /plugins. Bring across the committed
        // directory and its parked original before recovery consumes the journal.
        const auto importDirectory = [&](const std::string& target) {
          const auto relative = target.substr(sizeof(CROSSINK_STORAGE_ROOT) - 1);
          const auto slash = relative.rfind('/');
          bool exists;
          if (!FilePublication::directoryContains((oldRoot + relative.substr(0, slash)).c_str(),
                                                  relative.c_str() + slash + 1, exists))
            return false;
          return !exists || (Storage.ensureDirectoryExists(target.c_str()) && walk(relative));
        };
        if (!importDirectory(destination) || !importDirectory(PluginBundle::backupPath(destination))) return false;
      }
      HalFile file;
      if (!Storage.openFileForWrite("PLUG", staging, file)) return false;
      const bool written = file.write(destination.data(), destination.size()) == destination.size() && file.sync();
      return file.close() && written && Storage.rename(staging, PluginBundle::JOURNAL);
    }
    return true;
  }
};
}  // namespace

MigrationStatus storageMigrationStatus() {
  if (Storage.exists(marker)) {
    auto file = Storage.open(marker);
    if (!file || file.isDirectory()) return MigrationStatus::Error;
    const int value = file.fileSize64() == 1 ? file.read() : 0;
    if (!file.close() || value < 0) return MigrationStatus::Error;
    if (value == 1) return MigrationStatus::Complete;
  }
  if (!Storage.exists(CROSSINK_LEGACY_STORAGE_ROOT)) {
    bool legacy = false;
    if (!FilePublication::directoryContains("/", &CROSSINK_LEGACY_STORAGE_ROOT[1], legacy))
      return MigrationStatus::Error;
    if (!legacy) return MigrationStatus::Unavailable;
  }
  if (!Storage.exists(decision)) return MigrationStatus::Offered;
  auto file = Storage.open(decision);
  if (!file || file.isDirectory()) return MigrationStatus::Error;
  const int value = file.fileSize64() == 1 ? file.read() : 0;
  if (!file.close() || value < 0) return MigrationStatus::Error;
  if (value == deferredInterrupted) return MigrationStatus::DeferredInterrupted;
  return value == deferred ? MigrationStatus::Deferred : MigrationStatus::Interrupted;
}

bool deferStorageMigration() {
  const auto status = storageMigrationStatus();
  if (status == MigrationStatus::Error || status == MigrationStatus::Unavailable) return false;
  return saveChoice(status == MigrationStatus::Interrupted || status == MigrationStatus::DeferredInterrupted
                        ? deferredInterrupted
                        : deferred);
}

bool migrateLegacyStorage(MigrationProgress& progress, MigrationCheckpoint checkpoint, void* context) {
  const auto status = storageMigrationStatus();
  if (status == MigrationStatus::Complete || status == MigrationStatus::Unavailable || status == MigrationStatus::Error)
    return false;
  if (!saveChoice(started)) return false;
  if (Storage.exists(marker) && !Storage.remove(marker)) return false;
  auto importer = makeUniqueNoThrow<Import>(progress, checkpoint, context);
  if (!importer) {
    LOG_ERR("MIGRATE", "Unable to allocate migration buffers");
    return false;
  }
  LOG_INF("MIGRATE", "Migrating legacy reading data");
  if (!importer->walk() || !importer->recoverLegacyPublication() || !importer->importLegacyJournal() ||
      !checkpoint(context, progress, ""))
    return false;
  // Same-volume rename publishes the marker only after all copies succeeded.
  auto file = Storage.open(staging, O_WRONLY | O_CREAT | O_TRUNC);
  const bool wrote = file && file.write(uint8_t{1}) == 1 && file.sync();
  return file.close() && wrote && Storage.rename(staging, marker);
}
