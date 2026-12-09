#pragma once

#include <cstddef>
#include <cstdint>

class Print;

enum class ZipStreamStatus { More, Done, Error };

// The section-persistence fixtures supply XHTML directly, not a ZIP archive.
class ZipFileStreamReader {
 public:
  ZipStreamStatus pump(Print&, size_t) { return ZipStreamStatus::Error; }
  void abort() {}
  size_t expectedSize() const { return 0; }
  uint32_t expectedCrc() const { return 0; }
};
