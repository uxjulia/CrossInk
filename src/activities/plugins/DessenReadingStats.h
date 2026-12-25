#pragma once

#include <CrossPointSettings.h>
#include <sdk/dessen_abi.h>

#include <cstring>

#include "activities/reader/DailyReadingStats.h"
#include "activities/reader/GlobalReadingStats.h"

// Capture once per app launch so repeated guest calls cannot trigger repeated SD scans.
class DessenReadingStats {
 public:
  static constexpr const char* PATH = "/.crossink/reading-stats-v1";

  int read(uint8_t* out, uint32_t cap) {
    if (!SETTINGS.shouldTrackReadingStats()) return DSN_ERR_DENIED;
    if (cap < sizeof(snapshot)) return DSN_ERR_TOO_BIG;
    if (!out) return DSN_ERR_INVALID;
    if (!status) status = capture();
    if (status < 0) return status;
    memcpy(out, &snapshot, sizeof(snapshot));
    return sizeof(snapshot);
  }

 private:
  // All supported targets are little endian. Guest buffers can be unaligned.
  struct Snapshot {
    uint16_t year;
    uint8_t month, day, weekday, previousMonthDays;
    uint16_t current, best, reserved;
    uint32_t seconds[28];
  } snapshot{};
  static_assert(sizeof(Snapshot) == 124 && offsetof(Snapshot, seconds) == 12);
  int status = 0;

  int capture() {
    ReadingStatsDateTime now;
    if (!getCurrentLocalDailyReadingDateTime(now)) return DSN_ERR_UNAVAILABLE;
    const auto& date = now.date;
    const uint32_t today = readingStatsDayIndex(date);
    constexpr size_t days = sizeof(snapshot.seconds) / sizeof(snapshot.seconds[0]);
    if (today < days - 1) return DSN_ERR_UNAVAILABLE;
    if (!DailyReadingStats::secondsForRange(today - (days - 1), snapshot.seconds, days)) return DSN_ERR_IO;

    const auto stats = GlobalReadingStats::load();
    if (GlobalReadingStats::recoveryRequired()) return DSN_ERR_IO;
    snapshot.year = date.year;
    snapshot.month = date.month;
    snapshot.day = date.day;
    snapshot.weekday = readingStatsDayOfWeekIndex(date);
    snapshot.previousMonthDays = date.month == 1 ? 31 : daysInMonth(date.year, date.month - 1);
    snapshot.current = stats.currentReadingStreak(&date);
    snapshot.best = stats.displayLongestReadingStreak();
    return sizeof(snapshot);
  }
};
