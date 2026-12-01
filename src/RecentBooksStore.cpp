#include "RecentBooksStore.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Serialization.h>
#include <StoragePaths.h>
#include <Xtc.h>

#include <algorithm>
#include <iterator>
#include <utility>

namespace {
constexpr uint8_t RECENT_BOOKS_FILE_VERSION = 3;
constexpr char RECENT_BOOKS_FILE_BIN[] = CROSSINK_STORAGE_ROOT "/recent.bin";
constexpr char RECENT_BOOKS_FILE_BAK[] = CROSSINK_STORAGE_ROOT "/recent.bin.bak";

void refreshCoverPath(RecentBook& book) {
  if (book.coverBmpPath.empty()) return;
  if (FsHelpers::hasEpubExtension(book.path)) {
    // Artwork references are disposable; history and the book path stay intact.
    book.coverBmpPath = Epub(book.path, CROSSINK_STORAGE_ROOT).getThumbBmpPath();
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    book.coverBmpPath = Xtc(book.path, CROSSINK_STORAGE_ROOT).getThumbBmpPath();
  }
}
}  // namespace

void RecentBooksStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& book : recentBooks) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = book.path;
    obj["title"] = book.title;
    obj["author"] = book.author;
    obj["coverBmpPath"] = book.coverBmpPath;
    obj["coverState"] = static_cast<uint8_t>(book.coverState);
  }
}

bool RecentBooksStore::fromJson(JsonVariantConst doc) {
  // Tolerate a missing/invalid 'books' key (treat as empty list); only a
  // JSON parse error is fatal. A null JsonArray iterates zero times.
  recentBooks.clear();
  JsonArrayConst arr = doc["books"].as<JsonArrayConst>();
  recentBooks.reserve(std::min(arr.size(), static_cast<size_t>(MAX_RECENT_BOOKS)));
  for (JsonObjectConst obj : arr) {
    if (recentBooks.size() >= static_cast<size_t>(MAX_RECENT_BOOKS)) break;
    RecentBook book;
    book.path = obj["path"] | "";
    book.title = obj["title"] | "";
    book.author = obj["author"] | "";
    book.coverBmpPath = obj["coverBmpPath"] | "";
    const int storedCoverState = obj["coverState"] | 0;
    if (storedCoverState == static_cast<int>(RecentBook::CoverState::Missing)) {
      book.coverState = RecentBook::CoverState::Missing;
    }
    refreshCoverPath(book);
    recentBooks.push_back(book);
  }

  return true;
}

bool RecentBooksStore::saveToFile() const {
  std::lock_guard<std::mutex> lock(storeMutex);
  JsonDocument doc;
  toJson(doc);
  return PersistableStoreBase::writeDocToFileAtomically(getFilePath(), doc);
}

void RecentBooksStore::addOrUpdateBook(const std::string& path, const std::string& title, const std::string& author,
                                       const std::string& coverBmpPath, const RecentBook::CoverState coverState) {
  ensureLoaded();

  // No-op write suppression adapted from Sichroteph/YACP commit
  // 20af8aee8d3e1d560456753b08d1f52e5488621f (MIT), preserving CrossInk's
  // cover-state metadata.
  bool changed = pruneMissing();

  // Remove existing entry if present
  auto it =
      std::find_if(recentBooks.begin(), recentBooks.end(), [&](const RecentBook& book) { return book.path == path; });
  if (it != recentBooks.end()) {
    changed = changed || it->title != title || it->author != author || it->coverBmpPath != coverBmpPath ||
              it->coverState != coverState;
    it->title = title;
    it->author = author;
    it->coverBmpPath = coverBmpPath;
    it->coverState = coverState;
    if (it != recentBooks.begin()) {
      RecentBook book = std::move(*it);
      recentBooks.erase(it);
      recentBooks.insert(recentBooks.begin(), std::move(book));
      changed = true;
    }
  } else {
    recentBooks.insert(recentBooks.begin(), {path, title, author, coverBmpPath, coverState});
    changed = true;
    if (recentBooks.size() > MAX_RECENT_BOOKS) {
      recentBooks.resize(MAX_RECENT_BOOKS);
    }
  }
  if (changed) saveToFile();
}

bool RecentBooksStore::updateBook(const std::string& path, const std::string& title, const std::string& author,
                                  const std::string& coverBmpPath, const RecentBook::CoverState coverState) {
  ensureLoaded();

  auto it =
      std::find_if(recentBooks.begin(), recentBooks.end(), [&](const RecentBook& book) { return book.path == path; });
  if (it == recentBooks.end()) {
    return false;
  }
  RecentBook& book = *it;
  if (book.title == title && book.author == author && book.coverBmpPath == coverBmpPath &&
      book.coverState == coverState) {
    return true;
  }
  book.title = title;
  book.author = author;
  book.coverBmpPath = coverBmpPath;
  book.coverState = coverState;
  saveToFile();
  return true;
}

bool RecentBooksStore::removeByPath(const std::string& path) {
  ensureLoaded();

  auto it =
      std::find_if(recentBooks.begin(), recentBooks.end(), [&](const RecentBook& book) { return book.path == path; });
  if (it == recentBooks.end()) {
    return false;
  }
  recentBooks.erase(it);
  if (!saveToFile()) {
    LOG_ERR("RBS", "Failed to persist removal of recent book: %s", path.c_str());
  }
  return true;
}

bool RecentBooksStore::updatePath(const std::string& oldPath, const std::string& newPath,
                                  const std::string& oldCachePath, const std::string& newCachePath) {
  ensureLoaded();

  auto it = std::find_if(recentBooks.begin(), recentBooks.end(),
                         [&](const RecentBook& book) { return book.path == oldPath; });
  if (it == recentBooks.end()) {
    return true;
  }
  const RecentBook original = *it;
  it->path = newPath;
  if (!oldCachePath.empty() && !it->coverBmpPath.empty() && it->coverBmpPath.rfind(oldCachePath, 0) == 0) {
    it->coverBmpPath = newCachePath + it->coverBmpPath.substr(oldCachePath.size());
  }
  if (!saveToFile()) {
    *it = original;
    LOG_ERR("RBS", "Failed to persist recent book path update: %s -> %s", oldPath.c_str(), newPath.c_str());
    return false;
  }
  return true;
}

bool RecentBooksStore::isMissing(const RecentBook& book) { return !Storage.exists(book.path.c_str()); }

bool RecentBooksStore::pruneMissing() {
  ensureLoaded();

  const size_t before = recentBooks.size();
  recentBooks.erase(std::remove_if(recentBooks.begin(), recentBooks.end(), &isMissing), recentBooks.end());
  return recentBooks.size() != before;
}

RecentBook RecentBooksStore::getDataFromBook(std::string path) const {
  std::string lastBookFileName = "";
  const size_t lastSlash = path.find_last_of('/');
  if (lastSlash != std::string::npos) {
    lastBookFileName = path.substr(lastSlash + 1);
  }

  // If epub, try to load the metadata for title/author and cover.
  // Use buildIfMissing=false to avoid heavy epub loading on boot; getTitle()/getAuthor() may be
  // blank until the book is opened, and entries with missing title are omitted from recent list.
  if (FsHelpers::hasEpubExtension(lastBookFileName)) {
    Epub epub(path, CROSSINK_STORAGE_ROOT);
    epub.load(false, true, Epub::XLocationLoadMode::Skip);
    return RecentBook{path, epub.getTitle(), epub.getAuthor(), epub.getThumbBmpPath()};
  } else if (FsHelpers::hasXtcExtension(lastBookFileName)) {
    // Handle XTC file
    Xtc xtc(path, CROSSINK_STORAGE_ROOT);
    if (xtc.load()) {
      return RecentBook{path, xtc.getTitle(), xtc.getAuthor(), xtc.getThumbBmpPath()};
    }
  } else if (FsHelpers::hasTxtExtension(lastBookFileName) || FsHelpers::hasMarkdownExtension(lastBookFileName)) {
    return RecentBook{path, lastBookFileName, "", ""};
  }
  return RecentBook{path, "", "", ""};
}

bool RecentBooksStore::loadFromFile() {
  if (PersistableStore<RecentBooksStore>::loadFromFile()) {
    return true;
  }
  if (hasStoreFile(getFilePath())) {
    return false;
  }

  if (Storage.exists(RECENT_BOOKS_FILE_BIN)) {
    if (loadFromBinaryFile()) {
      saveToFile();
      Storage.rename(RECENT_BOOKS_FILE_BIN, RECENT_BOOKS_FILE_BAK);
      LOG_DBG("RBS", "Migrated recent.bin to recent.json");
      return true;
    }
  }

  return false;
}

bool RecentBooksStore::loadFromBinaryFile() {
  HalFile inputFile;
  if (!Storage.openFileForRead("RBS", RECENT_BOOKS_FILE_BIN, inputFile)) {
    return false;
  }

  uint8_t version;
  serialization::readPod(inputFile, version);
  if (version == 1 || version == 2) {
    // Old version, just read paths
    uint8_t count;
    serialization::readPod(inputFile, count);
    recentBooks.clear();
    recentBooks.reserve(count);
    for (uint8_t i = 0; i < count; i++) {
      std::string path;
      serialization::readString(inputFile, path);

      // load book to get missing data
      RecentBook book = getDataFromBook(path);
      if (book.title.empty() && book.author.empty() && version == 2) {
        // Fall back to loading what we can from the store
        std::string title, author;
        serialization::readString(inputFile, title);
        serialization::readString(inputFile, author);
        recentBooks.push_back({path, title, author, ""});
      } else {
        recentBooks.push_back(book);
      }
    }
  } else if (version == RECENT_BOOKS_FILE_VERSION) {
    uint8_t count;
    serialization::readPod(inputFile, count);

    recentBooks.clear();
    recentBooks.reserve(count);
    uint8_t omitted = 0;

    for (uint8_t i = 0; i < count; i++) {
      std::string path, title, author, coverBmpPath;
      serialization::readString(inputFile, path);
      serialization::readString(inputFile, title);
      serialization::readString(inputFile, author);
      serialization::readString(inputFile, coverBmpPath);

      // Omit books with missing title (e.g. saved before metadata was available)
      if (title.empty()) {
        omitted++;
        continue;
      }

      RecentBook book{path, title, author, coverBmpPath};
      refreshCoverPath(book);
      recentBooks.push_back(std::move(book));
    }

    if (omitted > 0) {
      LOG_DBG("RBS", "Omitted %u recent book(s) with missing title", omitted);
      return true;
    }
  } else {
    LOG_ERR("RBS", "Deserialization failed: Unknown version %u", version);
    return false;
  }

  return true;
}
