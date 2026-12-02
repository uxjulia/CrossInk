#include "BookActions.h"

#include <BookKey.h>
#include <Epub.h>
#include <Epub/EpubRenderMode.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <KOReaderCredentialStore.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <Memory.h>
#include <SdCardFontSystem.h>
#include <StoragePaths.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <cstdio>

#include "BookmarkStore.h"
#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DeviceCapabilities.h"
#include "GlobalActions.h"
#include "RecentBookProgress.h"
#include "RecentBooksStore.h"
#include "activities/RenderLock.h"
#include "activities/boot_sleep/ImageFolderIndex.h"
#include "activities/network/StatsUploadActivity.h"
#include "activities/reader/BookReadingStats.h"
#include "activities/reader/BookStatsActivity.h"
#include "activities/reader/BookStatsTracking.h"
#include "activities/reader/EpubReaderActivity.h"
#include "activities/reader/GlobalReadingStats.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "activities/util/OptionSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "sync/BookSyncFile.h"
#include "sync/SyncPending.h"
#include "util/BookCacheUtils.h"
#include "util/BookMoveUtils.h"

namespace BookActions {
namespace {

bool hasReadingStats(const std::string& path) {
  return FsHelpers::hasEpubExtension(path) || FsHelpers::hasXtcExtension(path);
}

std::string bookStatsCachePath(const std::string& path) {
  if (FsHelpers::hasEpubExtension(path)) {
    return Epub(path, CROSSINK_STORAGE_ROOT).getCachePath();
  }
  if (FsHelpers::hasXtcExtension(path)) {
    return Xtc(path, CROSSINK_STORAGE_ROOT).getCachePath();
  }
  return "";
}

}  // namespace

std::vector<FileBrowserActionActivity::MenuItem> buildBookActionItems(const std::string& fullPath,
                                                                      const bool includeRemoveFromRecents) {
  std::vector<FileBrowserActionActivity::MenuItem> items;
  items.reserve(includeRemoveFromRecents ? 10 : 9);
  items.push_back({FileBrowserAction::Delete, StrId::STR_DELETE});
  if (hasClearableBookCache(fullPath)) {
    items.push_back({FileBrowserAction::DeleteCache, StrId::STR_DELETE_CACHE});
  }
  // XTC books have no KOReader position, but their reading stats still sync.
  if (FsHelpers::hasEpubExtension(fullPath) || FsHelpers::hasXtcExtension(fullPath)) {
    items.push_back({FileBrowserAction::SyncProgress, StrId::STR_SYNC_BOOK});
  }
  if (FsHelpers::hasEpubExtension(fullPath)) {
    items.push_back({FileBrowserAction::EpubRenderMode, StrId::STR_EPUB_RENDER_MODE});
    items.push_back({FileBrowserAction::ResetReaderSettings, StrId::STR_RESET_BOOK_READER_SETTINGS});
  }
  if (hasReadingStats(fullPath)) {
    if (SETTINGS.shouldTrackReadingStats()) {
      const bool bookEnabled = isBookStatsTrackingEnabled(fullPath);
      items.push_back({FileBrowserAction::ToggleBookStatsTracking, StrId::STR_TRACK_READING_STATS,
                       bookEnabled ? StrId::STR_ON : StrId::STR_OFF});
      if (bookEnabled) {
        items.push_back({FileBrowserAction::ReadingStats, StrId::STR_READING_STATS});
        items.push_back({FileBrowserAction::DeleteStats, StrId::STR_DELETE_BOOK_STATS});
      }
    }
    items.push_back({FileBrowserAction::ToggleCompleted,
                     isBookCompleted(fullPath) ? StrId::STR_MARK_UNFINISHED : StrId::STR_MARK_FINISHED});
  }
  if (includeRemoveFromRecents) {
    items.push_back({FileBrowserAction::RemoveFromRecents, StrId::STR_REMOVE_FROM_RECENTS_ACTION});
  }
  return items;
}

std::vector<FileBrowserActionActivity::MenuItem> buildFileActionItems(const std::string& fullPath) {
  auto items = buildBookActionItems(fullPath, false);
  items.insert(items.begin(), {FileBrowserAction::Rename, StrId::STR_RENAME});
  if (canSendNearby(fullPath)) {
    items.push_back({FileBrowserAction::SendNearby, StrId::STR_SEND_NEARBY_BOOK});
  }
  return items;
}

bool handleBookAction(Activity& owner, GfxRenderer& renderer, MappedInputManager& mappedInput,
                      const FileBrowserAction action, const std::string& fullPath, const std::string& title,
                      const std::function<void()>& onChanged) {
  switch (action) {
    case FileBrowserAction::ToggleBookStatsTracking: {
      bool enabled = false;
      {
        RenderLock lock(owner);
        if (!toggleBookStatsTracking(fullPath, enabled)) {
          const std::string error = std::string(tr(STR_TRACK_READING_STATS)) + " " + tr(STR_FAILED_LOWER);
          drawToast(renderer, error.c_str());
        } else {
          drawToast(renderer, tr(STR_TRACK_READING_STATS), enabled ? tr(STR_ENABLED) : tr(STR_DISABLED));
        }
      }
      delay(1000);
      onChanged();
      return true;
    }
    case FileBrowserAction::ReadingStats:
      if (auto stats = createReadingStatsActivity(renderer, mappedInput, fullPath, title)) {
        owner.startActivityForResult(std::move(stats), [onChanged](const ActivityResult&) { onChanged(); });
      } else {
        LOG_ERR("BookActions", "Failed to open reading stats for: %s", fullPath.c_str());
      }
      return true;
    case FileBrowserAction::EpubRenderMode: {
      const auto currentIndex = epubRenderModeDisplayIndex(EpubReaderActivity::loadBookRenderMode(fullPath));
      auto picker = makeUniqueNoThrow<OptionSelectionActivity>(renderer, mappedInput, "EpubRenderModeSelect",
                                                               StrId::STR_EPUB_RENDER_MODE, epubRenderModeOptions(),
                                                               currentIndex);
      if (!picker) {
        LOG_ERR("BookActions", "Cannot allocate render mode picker");
        return true;
      }
      owner.startActivityForResult(std::move(picker), [fullPath, onChanged](const ActivityResult& result) {
        if (!result.isCancelled) {
          const auto* selection = std::get_if<OptionSelectionResult>(&result.data);
          if (selection &&
              !EpubReaderActivity::saveBookRenderMode(fullPath, epubRenderModeForDisplayIndex(selection->index))) {
            LOG_ERR("BookActions", "Failed to save render mode for: %s", fullPath.c_str());
          }
        }
        onChanged();
      });
      return true;
    }
    default:
      break;
  }

  bool (*apply)(const std::string&) = nullptr;
  StrId label;
  StrId success;
  switch (action) {
    case FileBrowserAction::DeleteCache:
      apply = clearBookCache;
      label = StrId::STR_DELETE_CACHE;
      success = StrId::STR_BOOK_CACHE_DELETED;
      break;
    case FileBrowserAction::DeleteStats:
      apply = deleteBookStats;
      label = StrId::STR_DELETE_BOOK_STATS;
      success = StrId::STR_BOOK_STATS_DELETED;
      break;
    case FileBrowserAction::ResetReaderSettings:
      apply = resetBookReaderSettings;
      label = StrId::STR_RESET_BOOK_READER_SETTINGS;
      success = StrId::STR_BOOK_READER_SETTINGS_RESET;
      break;
    default:
      return false;
  }

  auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, confirmationHeading(label), title);
  if (!confirmation) {
    LOG_ERR("BookActions", "Cannot allocate book action confirmation");
    return true;
  }
  owner.startActivityForResult(std::move(confirmation),
                               [&renderer, fullPath, apply, label, success, onChanged](const ActivityResult& result) {
                                 if (result.isCancelled) return;
                                 if (apply(fullPath)) {
                                   {
                                     RenderLock lock;
                                     drawToast(renderer, I18N.get(success));
                                   }
                                   delay(1000);
                                 } else {
                                   LOG_ERR("BookActions", "%s failed for: %s", I18N.get(label), fullPath.c_str());
                                 }
                                 onChanged();
                               });
  return true;
}

void promptRenameFile(Activity& owner, GfxRenderer& renderer, MappedInputManager& mappedInput,
                      const std::string& fullPath, std::function<void(const std::string&)> onRenamed) {
  const auto entry = fullPath.substr(fullPath.find_last_of('/') + 1);
  const auto dot = entry.rfind('.');
  const auto extension = dot == std::string::npos ? std::string{} : entry.substr(dot);
  if (entry.size() <= extension.size() || extension.size() + 1 >= FILE_NAME_BUFFER_SIZE) {
    LOG_ERR("BookActions", "Invalid rename source: %s", entry.c_str());
    return;
  }
  const auto initialStem = utf8ComposeNfc(entry.substr(0, entry.size() - extension.size()));
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_RENAME), initialStem,
                                               FILE_NAME_BUFFER_SIZE - extension.size() - 1, InputType::Text, 1);
  if (!keyboard) {
    LOG_ERR("BookActions", "Cannot allocate rename keyboard");
    return;
  }
  owner.startActivityForResult(std::move(keyboard), [fullPath, entry, extension,
                                                     onRenamed = std::move(onRenamed)](const ActivityResult& result) {
    if (result.isCancelled) return;
    const auto* input = std::get_if<KeyboardResult>(&result.data);
    if (!input) {
      LOG_ERR("BookActions", "Rename returned an unexpected result");
      return;
    }
    const auto newEntry = input->text + extension;
    if (newEntry.size() >= FILE_NAME_BUFFER_SIZE || !FsHelpers::isSafePathComponent(newEntry)) {
      LOG_ERR("BookActions", "Invalid rename target: %s", newEntry.c_str());
      return;
    }
    if (newEntry == utf8ComposeNfc(entry)) return;

    const auto newPath = fullPath.substr(0, fullPath.find_last_of('/') + 1) + newEntry;
    if (Storage.exists(newPath.c_str())) {
      LOG_ERR("BookActions", "Rename target already exists: %s", newPath.c_str());
      return;
    }
    const auto migration = BookMoveUtils::renameFilePreservingBookState(fullPath, newPath);
    if (migration != BookMoveUtils::RenameMigrationResult::Success &&
        migration != BookMoveUtils::RenameMigrationResult::KeepRenamed) {
      LOG_ERR("BookActions", "Could not rename file while preserving reader state: %s -> %s", fullPath.c_str(),
              newPath.c_str());
      return;
    }
    if (migration == BookMoveUtils::RenameMigrationResult::KeepRenamed) {
      LOG_ERR("BookActions", "Rename kept new path after incomplete state rollback: %s", newPath.c_str());
    }
    library::invalidateLibraryIndex();
    ImageFolderIndex::invalidateForPath(fullPath.c_str());
    ImageFolderIndex::invalidateForPath(newPath.c_str());
    sdFontSystem.markRegistryDirtyForPath(fullPath.c_str());
    sdFontSystem.markRegistryDirtyForPath(newPath.c_str());
    onRenamed(newPath);
  });
}

bool deleteFile(const std::string& fullPath) {
  if (!Storage.remove(fullPath.c_str())) {
    LOG_ERR("BookActions", "Failed to delete file: %s", fullPath.c_str());
    return false;
  }
  library::invalidateLibraryIndex();
  clearFileMetadata(fullPath);
  SyncPending::removePath(fullPath);
  BookSyncFile::onDeleted(fullPath);
  ImageFolderIndex::invalidateForPath(fullPath.c_str());
  sdFontSystem.markRegistryDirtyForPath(fullPath.c_str());
  return true;
}

void syncProgress(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::string& fullPath,
                  PendingOverlayResume returnResume) {
  if (FsHelpers::hasXtcExtension(fullPath) && Storage.exists(fullPath.c_str())) {
    if (!KOREADER_STORE.hasCredentials()) {
      startGlobalSyncProgress();  // Opens account settings, same as for EPUB.
      return;
    }
    // No position to map and no reader to resume: send this book's stats in place.
    auto sync =
        makeUniqueNoThrow<StatsUploadActivity>(renderer, mappedInput, fullPath, StatsUploadActivity::Scope::Book);
    if (!sync) {
      LOG_ERR("BookActions", "Cannot allocate XTC sync: %s", fullPath.c_str());
      drawToast(renderer, tr(STR_SYNC_FAILED_MSG));
      return;
    }
    sync->setReturnTo(std::move(returnResume));
    activityManager.replaceActivity(std::move(sync));
    return;
  }
  if (!FsHelpers::hasEpubExtension(fullPath) || !Storage.exists(fullPath.c_str())) {
    LOG_ERR("BookActions", "Cannot sync missing or unsupported book: %s", fullPath.c_str());
    drawToast(renderer, tr(STR_SYNC_FAILED_MSG));
    return;
  }
  if (!KOREADER_STORE.hasCredentials()) {
    startGlobalSyncProgress();  // Opens account settings without changing the current book.
    return;
  }

  drawToast(renderer, tr(STR_LOADING));
  {
    // A never-opened book needs its spine/TOC cache for progress mapping.
    // Keep parsing off the network boot and release this fallible allocation
    // before TLS; no CSS, page layout, or resident location tables are needed.
    auto epub = makeUniqueNoThrow<Epub>(fullPath, CROSSINK_STORAGE_ROOT);
    if (!epub || !epub->load(true, true, Epub::XLocationLoadMode::Skip, true)) {
      LOG_ERR("BookActions", "Could not prepare sync metadata: %s", fullPath.c_str());
      drawToast(renderer, tr(STR_SYNC_FAILED_MSG));
      return;
    }
  }

  // The existing network reboot resumes from this saved path. Persist the
  // selected book before rebooting so a menu action never syncs the previous book.
  std::string previousPath = APP_STATE.openEpubPath;
  auto previousOverlay = std::move(APP_STATE.pendingOverlayResume);
  APP_STATE.openEpubPath = fullPath;
  APP_STATE.pendingOverlayResume = std::move(returnResume);
  if (!APP_STATE.saveToFile()) {
    APP_STATE.openEpubPath = std::move(previousPath);
    APP_STATE.pendingOverlayResume = std::move(previousOverlay);
    LOG_ERR("BookActions", "Could not save sync target: %s", fullPath.c_str());
    drawToast(renderer, tr(STR_SAVE_PROGRESS_FAILED));
    return;
  }
  startGlobalSyncProgress();
}

bool hasClearableBookCache(const std::string& path) {
  return FsHelpers::hasEpubExtension(path) || FsHelpers::hasXtcExtension(path);
}

bool canSendNearby(const std::string& path) {
  return FsHelpers::hasEpubExtension(path) || FsHelpers::hasTxtExtension(path) || FsHelpers::hasXtcExtension(path) ||
         FsHelpers::hasPngExtension(path) || FsHelpers::hasBmpExtension(path);
}

void clearFileMetadata(const std::string& fullPath) {
  if (FsHelpers::hasEpubExtension(fullPath)) {
    Epub(fullPath, CROSSINK_STORAGE_ROOT).clearCache();
    BookmarkStore::deleteForFilePath(fullPath, "epub");
    ClippingStore::deleteForFilePath(fullPath, "epub");
  } else if (FsHelpers::hasXtcExtension(fullPath)) {
    BookmarkStore::deleteForFilePath(fullPath, "xtc");
  } else if (FsHelpers::hasTxtExtension(fullPath) || FsHelpers::hasMarkdownExtension(fullPath)) {
    BookmarkStore::deleteForFilePath(fullPath, "txt");
  }
}

bool clearBookCache(const std::string& fullPath) {
  if (FsHelpers::hasEpubExtension(fullPath) || FsHelpers::hasXtcExtension(fullPath)) {
    return clearBookCachePreservingUserState(fullPath);
  }
  return false;
}

bool deleteBookStats(const std::string& fullPath) {
  const std::string cachePath = bookStatsCachePath(fullPath);
  if (cachePath.empty()) {
    return false;
  }
  return BookReadingStats::remove(cachePath);
}

std::unique_ptr<Activity> createReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     const std::string& fullPath, const std::string& title) {
  const std::string cachePath = bookStatsCachePath(fullPath);
  if (cachePath.empty() || !BookStatsTracking::isEnabled(cachePath)) {
    LOG_ERR("BookActions", "No reading stats for: %s", fullPath.c_str());
    return {};
  }
  if (!Storage.exists(cachePath.c_str()) && !Storage.mkdir(cachePath.c_str())) {
    LOG_ERR("BookActions", "Could not create stats cache for: %s", fullPath.c_str());
    return {};
  }

  const RecentBook book{fullPath, title, {}, {}};
  const float progress = FsHelpers::hasEpubExtension(fullPath) ? RecentBookProgress::loadCachedEpubPercent(book)
                                                               : RecentBookProgress::loadPercent(book);
  const BookReadingStats stats = BookReadingStats::load(cachePath);
  const GlobalReadingStats global = GlobalReadingStats::load();
  auto activity =
      GlobalReadingStats::hasSyncedStats()
          ? makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title, cachePath, stats, progress, false, 0,
                                                 global, GlobalReadingStats::loadAggregated(global))
          : makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title, cachePath, stats, progress, false, 0,
                                                 global);
  if (activity) activity->setSyncBookPath(fullPath);
  return activity;
}

bool resetBookReaderSettings(const std::string& fullPath) {
  if (!FsHelpers::hasEpubExtension(fullPath)) {
    return false;
  }
  return EpubReaderActivity::resetBookReaderSettings(fullPath);
}

std::vector<std::string> epubRenderModeOptions() {
  return {I18N.get(StrId::STR_RENDER_MODE_CROSSINK_DEFAULT), I18N.get(StrId::STR_RENDER_MODE_BALANCED),
          I18N.get(StrId::STR_RENDER_MODE_LIGHT)};
}

uint8_t epubRenderModeDisplayIndex(const uint8_t renderMode) {
  switch (static_cast<EpubRenderMode>(renderMode)) {
    case EpubRenderMode::Balanced:
      return 1;
    case EpubRenderMode::Light:
      return 2;
    case EpubRenderMode::CrossInkDefault:
    default:
      return 0;
  }
}

uint8_t epubRenderModeForDisplayIndex(const uint8_t displayIndex) {
  switch (displayIndex) {
    case 1:
      return static_cast<uint8_t>(EpubRenderMode::Balanced);
    case 2:
      return static_cast<uint8_t>(EpubRenderMode::Light);
    case 0:
    default:
      return static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);
  }
}

std::string confirmationHeading(const StrId actionLabelId) {
  return std::string(tr(STR_CONFIRM)) + ": " + std::string(I18N.get(actionLabelId));
}

bool isBookCompleted(const std::string& fullPath) {
  const std::string cachePath = bookStatsCachePath(fullPath);
  return !cachePath.empty() && BookReadingStats::load(cachePath).isCompleted;
}

bool isBookCompletedForList(const std::string& fullPath) {
  std::string cachePath;
  if (FsHelpers::hasEpubExtension(fullPath)) {
    // Epub's constructor may rename a legacy cache folder; list rendering
    // should only read, so probe the stable path and then the legacy one.
    cachePath = Epub::cachePathForFilePath(fullPath, CROSSINK_STORAGE_ROOT);
    if (!Storage.exists(cachePath.c_str())) {
      cachePath = CROSSINK_STORAGE_ROOT "/epub_" + std::to_string(std::hash<std::string>{}(fullPath));
      if (!Storage.exists(cachePath.c_str())) return false;
    }
  } else if (FsHelpers::hasXtcExtension(fullPath)) {
    cachePath = Xtc(fullPath, CROSSINK_STORAGE_ROOT).getCachePath();
    if (!Storage.exists(cachePath.c_str())) return false;
  } else {
    return false;
  }
  return BookReadingStats::peekCompleted(cachePath);
}

bool isBookStatsTrackingEnabled(const std::string& fullPath) {
  return BookStatsTracking::isBookEnabled(bookStatsCachePath(fullPath));
}

bool toggleBookStatsTracking(const std::string& fullPath, bool& enabled) {
  if (!hasReadingStats(fullPath) || !SETTINGS.shouldTrackReadingStats()) return false;
  const std::string cachePath = bookStatsCachePath(fullPath);
  enabled = !BookStatsTracking::isBookEnabled(cachePath);
  if (BookStatsTracking::setBookEnabled(cachePath, enabled)) return true;
  enabled = BookStatsTracking::isBookEnabled(cachePath);
  return false;
}

bool toggleBookCompleted(const std::string& fullPath, const std::string& displayName, bool& completed) {
  const bool isEpub = FsHelpers::hasEpubExtension(fullPath);
  const bool isXtc = FsHelpers::hasXtcExtension(fullPath);
  if (!isEpub && !isXtc) {
    return false;
  }

  Epub epub(fullPath, CROSSINK_STORAGE_ROOT);
  Xtc xtc(fullPath, CROSSINK_STORAGE_ROOT);
  std::string cachePath;
  if (isEpub) {
    epub.setupCacheDir();
    cachePath = epub.getCachePath();
  } else {
    if (!xtc.load()) {
      return false;
    }
    xtc.setupCacheDir();
    cachePath = xtc.getCachePath();
  }

  BookReadingStats stats = BookReadingStats::load(cachePath);
  completed = !stats.isCompleted;
  stats.isCompleted = completed;
  const bool trackStats = BookStatsTracking::isEnabled(cachePath);
  stats.ensureFinishedDate();

  if (!stats.save(cachePath)) {
    LOG_ERR("BookActions", "Could not save completion for: %s", fullPath.c_str());
    return false;
  }
  SyncPending::mark(fullPath, SyncPending::STATS_BIT);
  BookSyncFile::onFinishedChanged(fullPath, completed);
  if (trackStats) {
    GlobalReadingStats globalStats = GlobalReadingStats::load();
    if (completed) {
      globalStats.completedBooks++;
    } else if (globalStats.completedBooks > 0) {
      globalStats.completedBooks--;
    }
    globalStats.save();
  }

  // Changing completion status does not open a book. The reader adds it to
  // recents if it is opened again after being marked unfinished.
  if (SETTINGS.removeReadBooksFromRecents && completed) RECENT_BOOKS.removeByPath(fullPath);

  if (isEpub && completed && SETTINGS.moveFinishedToReadFolder && fullPath.rfind("/Read/", 0) != 0) {
    // This EPUB has not been opened by the reader, so getTitle()/getAuthor()
    // would be empty. Load only metadata before migrating the saved items.
    std::string title;
    std::string author;
    if (!epub.loadMetadata(title, author)) {
      LOG_ERR("BookActions", "Could not load metadata for completed book: %s", fullPath.c_str());
    }
    if (title.empty()) title = displayName.empty() ? fullPath.substr(fullPath.find_last_of('/') + 1) : displayName;
    const std::string oldCachePath = epub.getCachePath();
    const std::string dstPath = BookMoveUtils::buildReadFolderDestination(fullPath);
    LOG_INF("BookActions", "Moving completed epub: %s -> %s", fullPath.c_str(), dstPath.c_str());
    if (!bookkey::moveFile(fullPath, dstPath)) {
      LOG_ERR("BookActions", "Failed to move book to 'Read' folder");
      snprintf(APP_STATE.pendingAlertTitle, sizeof(APP_STATE.pendingAlertTitle), "%s",
               tr(STR_MOVE_TO_READ_FAILED_TITLE));
      snprintf(APP_STATE.pendingAlertBody, sizeof(APP_STATE.pendingAlertBody), tr(STR_MOVE_TO_READ_FAILED_BODY),
               displayName.c_str());
      APP_STATE.pendingAlertGoHomeOnBack.store(false, std::memory_order_relaxed);
      APP_STATE.hasPendingAlert.store(true, std::memory_order_release);
      return true;
    }

    BookMoveUtils::migrateMovedEpubState(fullPath, dstPath, oldCachePath, title, author,
                                         !SETTINGS.removeReadBooksFromRecents);
  }

  return true;
}

void drawToast(const GfxRenderer& renderer, const char* msg, const char* detail) {
  constexpr int toastPadX = 20;
  constexpr int toastPadY = 12;
  if (detail) {
    int top = 0, right = 0, bottom = 0, left = 0;
    renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
    const int maxWidth = renderer.getScreenWidth() - left - right - toastPadX * 2;
    // A rare, explicit toggle on touch devices: use the renderer's bounded
    // wrapping so longer translations stay inside calibrated screen edges.
    auto lines = renderer.wrappedText(UI_10_FONT_ID, detail, maxWidth, 4);
    const auto title = renderer.truncatedText(UI_10_FONT_ID, msg, maxWidth);
    int textWidth = renderer.getTextWidth(UI_10_FONT_ID, title.c_str());
    for (const auto& line : lines) textWidth = std::max(textWidth, renderer.getTextWidth(UI_10_FONT_ID, line.c_str()));
    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
    constexpr int detailGap = 8;
    const int width = textWidth + toastPadX * 2;
    const int height = lineHeight * (1 + static_cast<int>(lines.size())) + detailGap + toastPadY * 2;
    const int x = left + (renderer.getScreenWidth() - left - right - width) / 2;
    const int y = top + (renderer.getScreenHeight() - top - bottom - height) / 2;
    renderer.fillRect(x, y, width, height, true);
    const Rect textArea{x + toastPadX, y + toastPadY, textWidth, height - toastPadY * 2};
    UITheme::drawCenteredText(renderer, textArea, UI_10_FONT_ID, y + toastPadY, title.c_str(), false);
    int lineY = y + toastPadY + lineHeight + detailGap;
    for (const auto& line : lines) {
      UITheme::drawCenteredText(renderer, textArea, UI_10_FONT_ID, lineY, line.c_str(), false);
      lineY += lineHeight;
    }
    renderer.displayBuffer();
    return;
  }
  const int msgW = renderer.getTextWidth(UI_10_FONT_ID, msg);
  const int msgH = renderer.getLineHeight(UI_10_FONT_ID);
  const int toastW = msgW + toastPadX * 2;
  const int toastH = msgH + toastPadY * 2;
  const int toastX = (renderer.getScreenWidth() - toastW) / 2;
  const int toastY = (renderer.getScreenHeight() - toastH) / 2;
  renderer.fillRect(toastX, toastY, toastW, toastH, true);
  renderer.drawText(UI_10_FONT_ID, toastX + toastPadX, toastY + toastPadY, msg, false);
  renderer.displayBuffer();
}

void showTouchscreenToast(const GfxRenderer& renderer, const bool readerContext, const TouchscreenToggleSource source) {
  const bool globalLock = deviceUsesGlobalTouchscreenLock();
  const bool disabled = SETTINGS.disableReaderTouchscreen;
  const bool showRecoveryHint =
      source == TouchscreenToggleSource::FrontlightDrawer && globalLock && disabled && !readerContext;
  {
    RenderLock lock;
    const auto message =
        globalLock ? (disabled ? StrId::STR_TOUCHSCREEN_DISABLED_GLOBAL : StrId::STR_TOUCHSCREEN_ENABLED_GLOBAL)
                   : (disabled ? StrId::STR_TOUCHSCREEN_DISABLED : StrId::STR_TOUCHSCREEN_ENABLED);
    drawToast(renderer, I18N.get(message), showRecoveryHint ? tr(STR_TOUCHSCREEN_REENABLE_HINT) : nullptr);
  }
  delay(showRecoveryHint ? 2500 : 1000);
}

}  // namespace BookActions
