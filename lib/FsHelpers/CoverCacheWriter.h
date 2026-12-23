#pragma once

#include <HalStorage.h>
#include <Logging.h>
#include <Print.h>

#include <mutex>
#include <string>

// New, disposable cover caches are published only after every write and the
// output close succeed. The final name is never opened for writing. Serialize
// writers so an interrupted stage can be truncated safely by the next attempt.
class CoverCacheWriter final : public Print {
  inline static std::mutex mutex;
  std::lock_guard<std::mutex> lock{mutex};
  const char* tag;
  std::string destination;
  std::string stage;
  HalFile file;
  bool opened = false;
  bool failed = false;
  bool committed = false;
  bool wroteData = false;

 public:
  CoverCacheWriter(const char* tag, const std::string& destination)
      : tag(tag), destination(destination), stage(destination + ".cover.tmp") {}

  ~CoverCacheWriter() {
    if (opened) file.close();
    if (!committed && Storage.exists(stage.c_str())) Storage.remove(stage.c_str());
  }
  CoverCacheWriter(const CoverCacheWriter&) = delete;
  CoverCacheWriter& operator=(const CoverCacheWriter&) = delete;

  bool open() {
    opened = Storage.openFileForWrite(tag, stage.c_str(), file);
    if (!opened) LOG_ERR(tag, "Could not stage cover BMP");
    return opened;
  }

  size_t write(uint8_t value) override { return write(&value, 1); }
  size_t write(const uint8_t* data, size_t size) override {
    if (!opened || failed) return 0;
    const size_t written = file.write(data, size);
    failed = written != size;
    wroteData |= written != 0;
    return written;
  }

  bool publish(bool complete) {
    if (!opened) return false;
    const bool closed = file.close();
    opened = false;
    if (!complete || failed || !closed || !wroteData) {
      LOG_ERR(tag, "Failed to complete staged cover BMP");
      return false;
    }
    // Another caller may have published the cover since the initial cache
    // lookup. Keep that final file instead of removing a usable cache.
    if (Storage.exists(destination.c_str())) return true;
    if (!Storage.rename(stage.c_str(), destination.c_str())) {
      LOG_ERR(tag, "Failed to publish cover BMP");
      return false;
    }
    committed = true;
    return true;
  }
};
