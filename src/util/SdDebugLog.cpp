#include "SdDebugLog.h"

#include <HalStorage.h>
#include <Logging.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "AppVersion.h"
#include "Memory.h"

namespace SdDebugLog {
namespace {

constexpr char path[] = "/crossink-debug.log";
constexpr size_t limit = 256u * 1024;
constexpr size_t batchSize = 2048;
constexpr uint32_t awakeLimitMs = 30u * 60 * 1000;
constexpr uint32_t flushIntervalMs = 5000;

// Allocate both batches once, only during recording. Never hold the producer
// lock over filesystem I/O (HAL may emit logs of its own).
struct Batches {
  char bytes[2][batchSize];
  size_t used = 0;
  unsigned current = 0;
  bool accepting = true;
};

std::mutex mutex;
std::unique_ptr<Batches> batches;
std::atomic<bool> recording{false};
std::atomic<unsigned> dropped{0};
uint32_t startedAt = 0;
uint32_t lastFlush = 0;
uint32_t allowanceMs = 0;
// Checked and consumed only after an actual deep-sleep or USB-sleep wake.
// No persistent preference, so a normal restart never silently records.
RTC_NOINIT_ATTR uint32_t sleepBudget;
RTC_NOINIT_ATTR uint32_t sleepBudgetCheck;
constexpr uint32_t sleepStamp = 0x43494C47;

enum class WriteResult { Ok, Full, Error };

void capture(const char* line, size_t len) {
  if (!recording.load(std::memory_order_relaxed) || len == 0) return;
  // Some messages are longer than the formatter's buffer and lose their newline.
  const bool addNewline = line[len - 1] != '\n';
  std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
  if (!lock.owns_lock() || (batches && len + addNewline > batchSize - batches->used)) {
    dropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (!batches || !batches->accepting) return;
  auto* dest = batches->bytes[batches->current] + batches->used;
  memcpy(dest, line, len);
  if (addNewline) dest[len] = '\n';
  batches->used += len + addNewline;
}

WriteResult append(const char* first, size_t firstLen, const char* second = nullptr, size_t secondLen = 0) {
  if (!Storage.ready()) return WriteResult::Error;
  auto file = Storage.open(path, O_WRONLY | O_CREAT | O_APPEND);
  if (!file) return WriteResult::Error;
  const auto size = file.fileSize64();
  if (size >= limit || firstLen + secondLen > limit - size) {
    file.close();
    return WriteResult::Full;
  }
  const bool wrote = (!firstLen || file.write(first, firstLen) == firstLen) &&
                     (!secondLen || file.write(second, secondLen) == secondLen);
  const bool synced = wrote && file.sync();
  const bool closed = file.close();
  return synced && closed ? WriteResult::Ok : WriteResult::Error;
}

void disable() {
  recording.store(false, std::memory_order_relaxed);
  setLogObserver(nullptr);
  const std::lock_guard<std::mutex> lock(mutex);
  batches.reset();
}

bool begin(uint32_t duration, const char* reason) {
  if (active()) return true;
  auto allocation = makeUniqueNoThrow<Batches>();
  if (!allocation) {
    LOG_ERR("SDLOG", "Not enough memory to record");
    return false;
  }
  char marker[192];
  const int len =
      snprintf(marker, sizeof(marker), "\n--- CrossInk %s (%s, git %.12s, SDK %.12s): %s ---\n", AppVersion::version(),
               BoardConfig::ACTIVE.name, AppVersion::gitSha(), AppVersion::sdkSha(), reason);
  if (len <= 0 || static_cast<size_t>(len) >= sizeof(marker) ||
      append(marker, static_cast<size_t>(len)) != WriteResult::Ok) {
    LOG_ERR("SDLOG", "Cannot open or append to the debug log");
    return false;
  }
  {
    const std::lock_guard<std::mutex> lock(mutex);
    batches = std::move(allocation);
  }
  dropped.store(0, std::memory_order_relaxed);
  allowanceMs = duration;
  startedAt = lastFlush = millis();
  recording.store(true, std::memory_order_relaxed);
  setLogObserver(capture);
  return true;
}

bool flush() {
  if (!active()) return true;
  const char* data;
  size_t count;
  {
    const std::lock_guard<std::mutex> lock(mutex);
    data = batches->bytes[batches->current];
    count = batches->used;
    batches->current ^= 1;
    batches->used = 0;
  }
  char loss[64];
  const auto missed = dropped.exchange(0, std::memory_order_relaxed);
  const int lossLen = missed ? snprintf(loss, sizeof(loss), "[SDLOG] Dropped %u messages\n", missed) : 0;
  if (count == 0 && lossLen == 0) return true;
  const auto result = append(data, count, loss, static_cast<size_t>(lossLen));
  if (result == WriteResult::Ok) return true;
  disable();
  LOG_INF("SDLOG", "Recording stopped: %s", result == WriteResult::Full ? "file size limit" : "SD write failed");
  return false;
}

uint32_t remaining() {
  const auto elapsed = static_cast<uint32_t>(millis()) - startedAt;
  return elapsed < allowanceMs ? allowanceMs - elapsed : 0;
}

}  // namespace

bool active() { return recording.load(std::memory_order_relaxed); }

bool start() { return begin(awakeLimitMs, "recording started"); }

bool stop() {
  if (!active()) return true;
  // Unsubscribe before draining, including if HAL logs an error while writing.
  setLogObserver(nullptr);
  {
    const std::lock_guard<std::mutex> lock(mutex);
    batches->accepting = false;
  }
  const bool saved = flush();
  disable();
  return saved;
}

void poll() {
  if (!active() || !Storage.ready()) return;
  const auto now = static_cast<uint32_t>(millis());
  if (remaining() == 0) {
    stop();
  } else if (now - lastFlush >= flushIntervalMs) {
    lastFlush = now;
    flush();
  }
}

void resumeAfterSleep(bool sleepWake) {
  const auto budget =
      sleepWake && sleepBudget <= awakeLimitMs && sleepBudgetCheck == (sleepBudget ^ sleepStamp) ? sleepBudget : 0;
  sleepBudget = sleepBudgetCheck = 0;
  if (budget) begin(budget, "resumed after sleep");
}

void beforeSleep() {
  const auto budget = active() ? remaining() : 0;
  // Do not end a live session if normal sleep teardown fails and returns to Home.
  if (budget && flush()) {
    sleepBudget = budget;
    sleepBudgetCheck = budget ^ sleepStamp;
  } else {
    sleepBudget = sleepBudgetCheck = 0;
  }
}

void beforeUsbDrive() {
  // USB Drive owns the raw card and exits by rebooting. Only flush while
  // firmware still owns the mount; do not resume this session after that reboot.
  stop();
}

}  // namespace SdDebugLog
