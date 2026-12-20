#include "ReadingSyncUpload.h"

#include <ArduinoJson.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <I18n.h>
#include <KOReaderCredentialStore.h>
#include <KOReaderDocumentId.h>
#include <Memory.h>
#include <ProgressMapper.h>
#include <SyncLog.h>
#include <Xtc.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "ClippingStore.h"
#include "ClippingsUpload.h"
#include "CrossPointSettings.h"
#include "activities/reader/BookStatsTracking.h"
#include "activities/reader/DailyReadingStats.h"
#include "activities/reader/EpubReaderUtils.h"
#include "activities/reader/ReadingSessionJournal.h"
#include "activities/reader/ReadingStatsUtils.h"
#include "activities/reader/StatsUploadPayload.h"
#include "sync/BookSyncFile.h"
#include "sync/PreparedProgress.h"

bool ReadingSyncUpload::prepareProgress(const std::string& path, KOReaderProgress& progress, bool* localUnavailable,
                                        const bool cachedOnly) {
  if (localUnavailable) *localUnavailable = false;
  if (!FsHelpers::hasEpubExtension(path)) return false;
  // ProgressMapper requires shared ownership. Release the whole EPUB before TLS.
  std::shared_ptr<Epub> epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
  if (!epub) {
    LOG_ERR("ReadingSync", "Cannot allocate EPUB for saved progress");
    return false;
  }
  EpubReaderUtils::Progress saved;
  const bool loaded = EpubReaderUtils::loadProgress(*epub, saved);
  if (loaded && !epub->load(!cachedOnly, true, Epub::XLocationLoadMode::Immediate, true)) return false;
  if (!loaded || saved.spineIndex < 0 || saved.spineIndex >= epub->getSpineItemsCount() || !saved.hasPageCount ||
      saved.pageCount < 1 || saved.pageNumber < 0 || saved.pageNumber >= saved.pageCount) {
    if (localUnavailable) *localUnavailable = true;
    LOG_DBG("ReadingSync", "Skipping book without usable saved progress: %s", path.c_str());
    return false;
  }
  CrossPointPosition position{saved.spineIndex, saved.pageNumber, saved.pageCount};
  position.visibleTextOffset = saved.visibleTextOffset;
  position.hasVisibleTextOffset = saved.hasVisibleTextOffset;
  const auto method = KOREADER_STORE.getMatchMethod();
  const auto mapped =
      ProgressMapper::toKOReader(epub, position,
                                 method == DocumentMatchMethod::FILENAME ? PositionCoordinateSpace::SourceDocument
                                                                         : PositionCoordinateSpace::CurrentDocument);
  if (!mapped.valid || mapped.xpath.empty() || !std::isfinite(mapped.percentage) || mapped.percentage < 0 ||
      mapped.percentage > 1)
    return false;
  progress = {};
  progress.document = BookSyncFile::documentId(path);
  if (progress.document.empty()) return false;
  progress.progress = mapped.xpath;
  progress.percentage = mapped.percentage;
  progress.device = SETTINGS.getEffectiveDeviceName();
  if (KOREADER_STORE.getSendMetadata()) {
    progress.metadata.emplace();
    progress.metadata->filename = path.substr(path.find_last_of('/') + 1);
    progress.metadata->title = epub->getTitle();
    progress.metadata->authors = epub->getAuthor();
    progress.metadata->loadExtended(*epub);
  }
  if (KOREADER_STORE.supportsRichProgress()) {
    KOReaderRichPosition rich;
    rich.pctQ = static_cast<uint32_t>(mapped.percentage * 1000000.0f + 0.5f);
    rich.spineIndex = saved.spineIndex;
    rich.pageNumber = saved.pageNumber;
    rich.totalPages = saved.pageCount;
    rich.xpath = mapped.xpath;
    progress.position = std::move(rich);
  }
  return true;
}

namespace {
bool savedPosition(const std::string& path, PreparedProgress::Saved& out) {
  EpubReaderUtils::Progress saved;
  const auto cache = BookSyncFile::cachePathFor(path);
  if (cache.empty() || !EpubReaderUtils::loadProgressPath(cache + "/progress.bin", saved) || !saved.hasPageCount ||
      saved.pageCount < 1 || saved.pageNumber < 0 || saved.pageNumber >= saved.pageCount || saved.spineIndex < 0 ||
      saved.spineIndex > UINT16_MAX)
    return false;
  out = {uint16_t(saved.spineIndex), uint16_t(saved.pageNumber), uint16_t(saved.pageCount), saved.visibleTextOffset,
         saved.hasVisibleTextOffset};
  return true;
}
}  // namespace
bool ReadingSyncUpload::stageProgress(const std::string& path) {
  KOReaderProgress progress;
  PreparedProgress::Saved saved;
  // Preparation may migrate an old cache directory, so read its fingerprint afterward.
  return prepareProgress(path, progress) && savedPosition(path, saved) &&
         PreparedProgress::write(path, saved, progress);
}
bool ReadingSyncUpload::loadPreparedProgress(const std::string& path, KOReaderProgress& progress,
                                             PreparedProgress::Saved* savedOut) {
  PreparedProgress::Saved saved;
  if (!savedPosition(path, saved) || !PreparedProgress::read(path, saved, progress)) return false;
  if (savedOut) *savedOut = saved;
  if (KOREADER_STORE.supportsRichProgress()) {
    auto& rich = progress.position.emplace();
    rich.pctQ = static_cast<uint32_t>(progress.percentage * 1000000.0f + 0.5f);
    rich.spineIndex = saved.spine;
    rich.pageNumber = saved.page;
    rich.totalPages = saved.pages;
    rich.xpath = progress.progress;
  }
  return true;
}

namespace {
const char* globalStepLabel(const ReadingSyncUpload::GlobalStatsStep step) {
  using Step = ReadingSyncUpload::GlobalStatsStep;
  switch (step) {
    case Step::Setup:
      return tr(STR_SYNC_STATS_SETUP);
    case Step::Totals:
      return tr(STR_SYNC_STATS_TOTALS);
    case Step::Daily:
      return tr(STR_SYNC_STATS_DAILY);
    case Step::Sessions:
      return tr(STR_STATS_SESSIONS_LBL);
    case Step::Streak:
      return tr(STR_STATS_READING_STREAK_LBL);
    default:
      return "";
  }
}

StatsUploadClient::Result globalOutcome(const StatsUploadClient::Result result,
                                        const ReadingSyncUpload::GlobalStatsStep step,
                                        ReadingSyncUpload::GlobalStatsStep* failedStep) {
  const bool incomplete = !StatsUploadClient::settled(result);
  if (failedStep) *failedStep = incomplete ? step : ReadingSyncUpload::GlobalStatsStep::None;
  if (incomplete)
    SyncLog::record("STATS", "sync", StatsUploadClient::lastHttpCode,
                    step == ReadingSyncUpload::GlobalStatsStep::Totals     ? "totals-incomplete"
                    : step == ReadingSyncUpload::GlobalStatsStep::Daily    ? "daily-incomplete"
                    : step == ReadingSyncUpload::GlobalStatsStep::Sessions ? "sessions-incomplete"
                    : step == ReadingSyncUpload::GlobalStatsStep::Streak   ? "streak-incomplete"
                                                                           : "setup-incomplete");
  if (incomplete) LOG_ERR("ReadingSync", "All-time stats stopped: %s (result %d)", globalStepLabel(step), int(result));
  return result;
}
StatsUploadClient::Result uploadSessions(StatsUploadClient& client, char* payload, size_t capacity,
                                         const char* deviceId, size_t limit, bool (*cancel)(void*),
                                         void* cancelContext) {
  using Result = StatsUploadClient::Result;
  struct Context {
    StatsUploadClient& client;
    char* payload;
    size_t capacity;
    const char* deviceId;
    size_t remaining;
    bool (*cancel)(void*);
    void* cancelContext;
    bool paused = false;
    bool sent = false;
    Result result = Result::Ok;
  } ctx{client, payload, capacity, deviceId, limit, cancel, cancelContext};
  const bool complete = ReadingSessionJournal::uploadPending(
      [](void* opaque, const ReadingSessionJournal::Record& record) {
        auto& c = *static_cast<Context*>(opaque);
        if (c.cancel && c.cancel(c.cancelContext)) {
          c.result = Result::Cancelled;
          return false;
        }
        if (!c.remaining) {
          c.paused = true;
          return false;
        }
        const auto progressText = [](char (&out)[5], int16_t value) {
          if (value == ReadingSessionJournal::UNKNOWN_PROGRESS) {
            strcpy(out, "null");
          } else {
            snprintf(out, sizeof(out), "%u", static_cast<unsigned>(value));
          }
        };
        char start[5];
        char end[5];
        progressText(start, record.startProgressPermille);
        progressText(end, record.endProgressPermille);
        const int n =
            snprintf(c.payload, c.capacity,
                     "{\"device_id\":\"%s\",\"items\":[{\"session_id\":\"%s\",\"document\":\"%s\","
                     "\"started_at\":%llu,\"ended_at\":%llu,\"seconds\":%lu,\"utc_offset_minutes\":%d,"
                     "\"start_progress_permille\":%s,\"end_progress_permille\":%s",
                     c.deviceId, record.id, record.document, static_cast<unsigned long long>(record.startedAt),
                     static_cast<unsigned long long>(record.endedAt), static_cast<unsigned long>(record.seconds),
                     int(record.utcOffsetMinutes), start, end);
        if (n < 0 || size_t(n) >= c.capacity) {
          StatsUploadClient::lastHttpCode = 0;
          c.result = Result::InvalidResponse;
          return false;
        }
        size_t used = n;
        if (record.dailyProgressCount != 0) {
          constexpr char prefix[] = ",\"daily_progress\":[";
          if (c.capacity - used <= sizeof(prefix) - 1) {
            c.result = Result::InvalidResponse;
            return false;
          }
          memcpy(c.payload + used, prefix, sizeof(prefix) - 1);
          used += sizeof(prefix) - 1;
          for (uint8_t i = 0; i < record.dailyProgressCount; ++i) {
            const auto& point = record.dailyProgress[i];
            ReadingStatsDate date;
            if (!readingStatsDateFromDayIndex(point.day, date)) {
              c.result = Result::InvalidResponse;
              return false;
            }
            const int wrote =
                snprintf(c.payload + used, c.capacity - used,
                         "%s{\"date\":\"%04u-%02u-%02u\",\"start_progress_permille\":%d,\"end_progress_permille\":%d}",
                         i == 0 ? "" : ",", unsigned(date.year), unsigned(date.month), unsigned(date.day),
                         point.startPermille, point.endPermille);
            if (wrote < 0 || static_cast<size_t>(wrote) >= c.capacity - used) {
              c.result = Result::InvalidResponse;
              return false;
            }
            used += wrote;
          }
        }
        const char* suffix = record.dailyProgressCount ? "]}]}" : "}]}";
        if (strlen(suffix) >= c.capacity - used) {
          c.result = Result::InvalidResponse;
          return false;
        }
        memcpy(c.payload + used, suffix, strlen(suffix) + 1);
        c.result = c.client.put("/api/v1/stats/sessions", c.payload, 0, 0, record.id);
        if (c.result != Result::Ok) return false;
        --c.remaining;
        c.sent = true;
        return true;
      },
      &ctx);
  if (ctx.result != Result::Ok) return ctx.result;
  if (!complete && !ctx.paused) return Result::InvalidResponse;
  return ctx.sent ? Result::Ok : Result::Skipped;
}
}  // namespace

StatsUploadClient::Result ReadingSyncUpload::globalStats(GlobalStatsStep* failedStep, StatsUploadClient::Relay* relay) {
  StatsUploadClient::lastHttpCode = 0;
  using Result = StatsUploadClient::Result;
  if (failedStep) *failedStep = GlobalStatsStep::None;
  if (!SETTINGS.shouldTrackReadingStats()) return Result::Skipped;
  // Existing fixed 1536-byte upload buffer stays off the small task stack.
  auto payload = makeUniqueNoThrow<char[]>(StatsUploadPayload::CAPACITY);
  char deviceId[32];
  if (!payload || !StatsUploadClient::deviceId(deviceId, sizeof(deviceId)))
    return globalOutcome(Result::LowMemory, GlobalStatsStep::Setup, failedStep);
  StatsUploadClient client(relay);
  return globalStats(client, payload.get(), StatsUploadPayload::CAPACITY, deviceId, failedStep);
}

StatsUploadClient::Result ReadingSyncUpload::globalStats(StatsUploadClient& client, char* payload, size_t capacity,
                                                         const char* deviceId, GlobalStatsStep* failedStep) {
  StatsUploadClient::lastHttpCode = 0;
  using Result = StatsUploadClient::Result;
  if (failedStep) *failedStep = GlobalStatsStep::None;
  if (!SETTINGS.shouldTrackReadingStats()) return Result::Skipped;
  GlobalReadingStats global;
  if (!GlobalReadingStats::loadForUpload(global))
    return globalOutcome(client.downloadStreak(), GlobalStatsStep::Streak, failedStep);
  if (!StatsUploadPayload::global(payload, capacity, deviceId, global))
    return globalOutcome(Result::InvalidResponse, GlobalStatsStep::Totals, failedStep);
  auto result = client.put("/api/v1/stats/counters/global", payload, 0);
  if (result != Result::Ok) return globalOutcome(result, GlobalStatsStep::Totals, failedStep);
  struct UploadContext {
    StatsUploadClient& client;
    char* payload;
    size_t capacity;
    const char* deviceId;
    const GlobalReadingStats& global;
    StatsCounterId dailyId;
    Result result = Result::Ok;
  } context{client, payload, capacity, deviceId, global};
  if (!DailyReadingStats::counterId(context.dailyId)) {
    StatsUploadClient::lastHttpCode = 0;
    return globalOutcome(Result::InvalidResponse, GlobalStatsStep::Daily, failedStep);
  }
  const bool complete = DailyReadingStats::uploadPending(
      [](void* opaque, uint32_t day, uint32_t seconds) {
        auto& ctx = *static_cast<UploadContext*>(opaque);
        if (!StatsUploadPayload::global(ctx.payload, ctx.capacity, ctx.deviceId, ctx.global, day, seconds,
                                        ctx.dailyId)) {
          ctx.result = Result::InvalidResponse;
          return false;
        }
        ctx.result = ctx.client.put("/api/v1/stats/counters/global", ctx.payload, 0, 1);
        return ctx.result == Result::Ok;
      },
      &context);
  result = context.result;
  if (!complete && result == Result::Ok) {
    StatsUploadClient::lastHttpCode = 0;
    result = Result::InvalidResponse;
  }
  if (!complete) LOG_ERR("ReadingSync", "Daily counter upload incomplete");
  if (complete) {
    ReadingStatsDateTime local;
    if (getCurrentLocalDailyReadingDateTime(local) && !DailyReadingStats::pruneSyncedMonths(local.date))
      LOG_ERR("ReadingSync", "Synced monthly history cleanup deferred");
  }
  if (result != Result::Ok) return globalOutcome(result, GlobalStatsStep::Daily, failedStep);
  result = uploadSessions(client, payload, capacity, deviceId, SIZE_MAX, nullptr, nullptr);
  if (!StatsUploadClient::settled(result)) return globalOutcome(result, GlobalStatsStep::Sessions, failedStep);
  const auto downloaded = client.downloadStreak();
  if (StatsUploadClient::failed(downloaded)) return globalOutcome(downloaded, GlobalStatsStep::Streak, failedStep);
  return Result::Ok;
}

bool ReadingSyncUpload::loadBookStats(const std::string& path, BookReadingStats& stats) {
  if (!SETTINGS.shouldTrackReadingStats()) return false;
  // XTC books keep stats in their own cache folder; they have no KOReader position.
  const auto cache = FsHelpers::hasXtcExtension(path) ? Xtc(path, "/.crosspoint").getCachePath()
                                                      : Epub::resolveCachePathForFilePath(path, "/.crosspoint");
  return BookStatsTracking::isEnabled(cache) && BookReadingStats::loadForUpload(cache, stats);
}

bool ReadingSyncUpload::hasSyncableExtras(const std::string& path, bool* completed) {
  BookReadingStats stats;
  const bool hasStats = KOREADER_STORE.getSyncStats() && loadBookStats(path, stats);
  if (completed) *completed = hasStats && stats.isCompleted;
  return hasStats || (KOREADER_STORE.getSyncClippings() && FsHelpers::hasEpubExtension(path) &&
                      ClippingStore::hasStoredStateForFilePath(path, "epub"));
}

bool ReadingSyncUpload::canSyncReadingStats() {
  return KOREADER_STORE.hasCredentials() && KOREADER_STORE.getServerSupport() == SyncServerSupport::SUPPORTED &&
         KOREADER_STORE.getSyncStats() && SETTINGS.shouldTrackReadingStats();
}

bool ReadingSyncUpload::canSyncClippings() {
  return KOREADER_STORE.hasCredentials() && KOREADER_STORE.getServerSupport() == SyncServerSupport::SUPPORTED &&
         KOREADER_STORE.getSyncClippings();
}

StatsUploadClient::Result ReadingSyncUpload::sleepReadingTime(StatsUploadClient::Cancel cancel, void* context) {
  StatsUploadClient::lastHttpCode = 0;
  using Result = StatsUploadClient::Result;
  if (!KOREADER_STORE.hasCredentials() || !KOREADER_STORE.getSyncStats() || !SETTINGS.shouldTrackReadingStats())
    return Result::Skipped;
  if (cancel && cancel(context)) return Result::Cancelled;
  GlobalReadingStats global;
  if (!GlobalReadingStats::loadForUpload(global)) return Result::Skipped;

  // A session can cross midnight. Only read these two dates, never scan the
  // history on the way to sleep. A clock or SD failure needn't block totals.
  StatsUploadPayload::DailyCounter pending[2]{};
  size_t count = 0;
  StatsCounterId dailyId;
  ReadingStatsDateTime local;
  if (getCurrentLocalDailyReadingDateTime(local) && DailyReadingStats::flush() &&
      DailyReadingStats::counterId(dailyId)) {
    const uint32_t today = readingStatsDayIndex(local.date);
    for (uint32_t offset = 0; offset < 2 && offset <= today; ++offset) {
      const uint32_t day = today - offset;
      DailyReadingStats::Counter counter;
      if (DailyReadingStats::read(day, counter) && counter.seconds > counter.uploaded)
        pending[count++] = {day, counter.seconds};
    }
  }

  auto payload = makeUniqueNoThrow<char[]>(StatsUploadPayload::CAPACITY);
  char deviceId[32];
  if (!payload || !StatsUploadClient::deviceId(deviceId, sizeof(deviceId))) return Result::LowMemory;
  if (!StatsUploadPayload::globalWithDaily(payload.get(), StatsUploadPayload::CAPACITY, deviceId, global, pending,
                                           count, dailyId))
    return Result::InvalidResponse;
  StatsUploadClient client(nullptr, cancel, context, StatsUploadClient::SLEEP_TIMEOUT_MS);
  const auto result = client.put("/api/v1/stats/counters/global", payload.get(), 0, count);
  client.close();
  if (result != Result::Ok) return result;

  // Only acknowledge the exact totals sent, and keep any newer local seconds.
  bool saved = true;
  for (size_t i = 0; i < count; ++i) {
    DailyReadingStats::Counter counter;
    if (!DailyReadingStats::read(pending[i].day, counter) || counter.seconds < pending[i].seconds) {
      saved = false;
      continue;
    }
    if (counter.uploaded < pending[i].seconds) {
      counter.uploaded = pending[i].seconds;
      if (!DailyReadingStats::write(pending[i].day, counter)) saved = false;
    }
  }
  return saved ? Result::Ok : Result::InvalidResponse;
}

StatsUploadClient::Result ReadingSyncUpload::sessions(size_t maxRecords, bool (*cancel)(void*), void* context) {
  StatsUploadClient::lastHttpCode = 0;
  using Result = StatsUploadClient::Result;
  if (!maxRecords || !KOREADER_STORE.hasCredentials() || !KOREADER_STORE.getSyncStats() ||
      !SETTINGS.shouldTrackReadingStats())
    return Result::Skipped;
  if (cancel && cancel(context)) return Result::Cancelled;
  auto payload = makeUniqueNoThrow<char[]>(StatsUploadPayload::CAPACITY);
  char deviceId[32];
  if (!payload || !StatsUploadClient::deviceId(deviceId, sizeof(deviceId))) return Result::LowMemory;
  StatsUploadClient client(nullptr, cancel, context, StatsUploadClient::SLEEP_TIMEOUT_MS);
  return uploadSessions(client, payload.get(), StatsUploadPayload::CAPACITY, deviceId, maxRecords, cancel, context);
}

bool ReadingSyncUpload::canSendFinishedMetadata() {
  return KOREADER_STORE.getSendMetadata() && KOREADER_STORE.supportsRichProgress();
}

namespace {
bool resolveFinishedDateFromServer(const uint64_t utc, BookReadingStats& stats) {
  // Use the authenticated upload acknowledgment only when neither a saved date
  // nor a device clock exists. Convert UTC to the reader's configured day.
  constexpr uint64_t epoch2000 = 946684800;
  constexpr uint64_t epoch2100 = 4102444800;
  if (!stats.isCompleted || stats.finishedDate.isValid() || utc < epoch2000 || utc >= epoch2100 ||
      SETTINGS.clockUtcOffsetQ > 104)
    return false;
  const int64_t seconds =
      static_cast<int64_t>(utc - epoch2000) + (static_cast<int>(SETTINGS.clockUtcOffsetQ) - 48) * 15 * 60;
  ReadingStatsDate date;
  if (seconds < 0 || !readingStatsDateFromDayIndex(static_cast<uint32_t>(seconds / 86400), date)) return false;
  stats.finishedDate = date;
  stats.finishedDateManual = false;
  return true;
}

void persistFinishedDate(const std::string& path, const BookReadingStats& stats) {
  const auto cache = BookSyncFile::cachePathFor(path);
  if (cache.empty() || !stats.save(cache)) LOG_ERR("ReadingSync", "Could not persist the default finish date");
}
}  // namespace

void ReadingSyncUpload::resolveFinishedDate(const std::string& path, BookReadingStats& stats) {
  if (stats.ensureFinishedDate()) persistFinishedDate(path, stats);
}

StatsUploadClient::Result ReadingSyncUpload::finishedMetadata(const std::string& path, const std::string& document) {
  using Result = StatsUploadClient::Result;
  StatsUploadClient::lastHttpCode = 0;
  if (!canSendFinishedMetadata()) return Result::Skipped;
  std::string title, author;
  if (FsHelpers::hasEpubExtension(path)) {
    auto epub = makeUniqueNoThrow<Epub>(path, "/.crosspoint");
    if (!epub) return Result::LowMemory;
    epub->loadMetadata(title, author);
  } else if (FsHelpers::hasXtcExtension(path)) {
    Xtc book(path, "/.crosspoint");
    if (book.load()) {
      title = book.getTitle();
      author = book.getAuthor();
    }
  } else {
    return Result::Skipped;
  }
  auto payload = makeUniqueNoThrow<char[]>(StatsUploadPayload::CAPACITY);
  if (!payload) return Result::LowMemory;
  {
    // Reuse the server's metadata-only route; no position or reading counts
    // are named in this request. Keep the full directory private.
    JsonDocument message;
    auto item = message["items"].to<JsonArray>().add<JsonObject>();
    item["document"] = document;
    item["filename"] = path.substr(path.find_last_of('/') + 1);
    // Omit a missing title: the server can display the filename without
    // overwriting an existing title with a fallback.
    if (!title.empty()) item["title"] = title;
    if (!author.empty()) item["authors"] = author;
    const size_t size = measureJson(message);
    if (message.overflowed() || size >= StatsUploadPayload::CAPACITY ||
        serializeJson(message, payload.get(), StatsUploadPayload::CAPACITY) != size)
      return Result::InvalidResponse;
  }
  StatsUploadClient client;
  const auto result = client.put("/api/v1/documents", payload.get(), 1);
  // Treat a missing metadata endpoint as a named-sync failure for an opted-in
  // book, but do not disable the working reading stats API.
  return result == Result::Unsupported ? Result::Server : result;
}

StatsUploadClient::Result ReadingSyncUpload::stats(const std::string& path, const std::string& document,
                                                   StatsUploadClient::Relay* relay, StatsUploadClient::Cancel cancel,
                                                   void* context, const uint32_t timeoutMs,
                                                   const bool includeFinishedMetadata, const uint64_t serverUtc) {
  StatsUploadClient::lastHttpCode = 0;
  using Result = StatsUploadClient::Result;
  BookReadingStats book;
  if (!loadBookStats(path, book)) return Result::Skipped;
  resolveFinishedDate(path, book);
  if (resolveFinishedDateFromServer(serverUtc, book)) persistFinishedDate(path, book);
  auto payload = makeUniqueNoThrow<char[]>(StatsUploadPayload::CAPACITY);
  char deviceId[32];
  if (!payload || !StatsUploadClient::deviceId(deviceId, sizeof(deviceId))) return Result::LowMemory;
  if (!StatsUploadPayload::book(payload.get(), StatsUploadPayload::CAPACITY, deviceId, document.c_str(), book))
    return Result::InvalidResponse;
  StatsUploadClient client(relay, cancel, context, timeoutMs);
  auto result = client.put("/api/v1/stats/counters/books", payload.get(), 1);
  if (result == Result::Ok && timeoutMs == StatsUploadClient::FOREGROUND_TIMEOUT_MS &&
      resolveFinishedDateFromServer(client.acknowledgedAt(), book)) {
    persistFinishedDate(path, book);
    if (!StatsUploadPayload::book(payload.get(), StatsUploadPayload::CAPACITY, deviceId, document.c_str(), book))
      return Result::InvalidResponse;
    // The same counter ID makes the date-only correction idempotent.
    result = client.put("/api/v1/stats/counters/books", payload.get(), 1);
  }
  if (result != Result::Ok || !includeFinishedMetadata || !book.isCompleted || !canSendFinishedMetadata())
    return result;
  client.close();
  payload.reset();
  return finishedMetadata(path, document);
}

ReadingSyncUpload::ExtrasResult ReadingSyncUpload::extras(const std::string& path, const std::string& document,
                                                          bool (*cancel)(void*), void* context) {
  ExtrasResult result;
  if (KOREADER_STORE.getSyncStats()) {
    result.stats = stats(path, document, nullptr, cancel, context, StatsUploadClient::FOREGROUND_TIMEOUT_MS, true);
    result.statsHttpCode = StatsUploadClient::lastHttpCode;
  }
  // These independent snapshots must still be attempted after a stats failure.
  // Clippings are EPUB-only; XTC books never save any.
  if (KOREADER_STORE.getSyncClippings() && FsHelpers::hasEpubExtension(path)) {
    result.clippings = ClippingsUpload::sync(path, document, cancel, context);
    result.clippingsHttpCode = StatsUploadClient::lastHttpCode;
  }
  LOG_INF("ReadingSync", "Extras: stats=%d clippings=%d", static_cast<int>(result.stats),
          static_cast<int>(result.clippings));
  return result;
}

namespace {
const char* unavailableLabel(const bool clippings) {
  if (KOREADER_STORE.getServerSupport() == SyncServerSupport::UNSUPPORTED) return tr(STR_NOT_SUPPORTED);
  const bool enabled = clippings ? KOREADER_STORE.getSyncClippings() : KOREADER_STORE.getSyncStats();
  return enabled ? nullptr : tr(STR_OFF);
}
}  // namespace

const char* ReadingSyncUpload::statusLabel(const StatsUploadClient::Result result, const bool clippings) {
  const char* unavailable = unavailableLabel(clippings);
  return unavailable ? unavailable : StatsUploadClient::resultString(result);
}

const char* ReadingSyncUpload::statusLabel(char* buffer, const size_t capacity, const StatsUploadClient::Result result,
                                           const bool clippings, const int httpCode) {
  if (!(clippings ? KOREADER_STORE.getSyncClippings() : KOREADER_STORE.getSyncStats())) return tr(STR_OFF);
  // A later unsupported request must not hide an earlier failure.
  if (StatsUploadClient::failed(result)) return StatsUploadClient::formatResult(buffer, capacity, result, httpCode);
  const char* unavailable = unavailableLabel(clippings);
  return unavailable ? unavailable : StatsUploadClient::formatResult(buffer, capacity, result, httpCode);
}

const char* ReadingSyncUpload::globalStatusLabel(char* buffer, const size_t capacity,
                                                 const StatsUploadClient::Result result, const GlobalStatsStep step,
                                                 const int httpCode) {
  char detail[96];
  const char* status = statusLabel(detail, sizeof(detail), result, false, httpCode);
  if (step == GlobalStatsStep::None || StatsUploadClient::settled(result) || !KOREADER_STORE.getSyncStats())
    return statusLabel(buffer, capacity, result, false, httpCode);
  snprintf(buffer, capacity, tr(STR_SYNC_STATS_STEP_STATUS_FORMAT), globalStepLabel(step), status);
  return buffer;
}

const char* ReadingSyncUpload::countLabel(char* buffer, const size_t capacity, const uint32_t ok, const uint32_t failed,
                                          const bool clippings) {
  const char* unavailable = unavailableLabel(clippings);
  if (unavailable && failed == 0) return unavailable;
  if (failed == 0)
    snprintf(buffer, capacity, "%u", static_cast<unsigned>(ok));
  else
    snprintf(buffer, capacity, "%u (%u %s)", static_cast<unsigned>(ok), static_cast<unsigned>(failed),
             tr(STR_FAILED_LOWER));
  return buffer;
}

const char* ReadingSyncUpload::failureHeading(const bool progress, const bool stats, const bool clippings) {
  if (progress + stats + clippings != 1) return tr(STR_SYNC_FAILED_MSG);
  return progress ? tr(STR_PROGRESS_SYNC_FAILED) : stats ? tr(STR_STATS_SYNC_FAILED) : tr(STR_CLIPPINGS_SYNC_FAILED);
}

std::string ReadingSyncUpload::displayName(const std::string& bookPath) {
  const size_t start = bookPath.find_last_of('/') + 1;
  const size_t dot = bookPath.find_last_of('.');
  return bookPath.substr(start, dot != std::string::npos && dot > start ? dot - start : std::string::npos);
}
