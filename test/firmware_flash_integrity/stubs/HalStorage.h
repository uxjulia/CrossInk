#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
class HalFile {
 public:
  std::vector<uint8_t>* data = nullptr;
  size_t offset = 0, stopAt = SIZE_MAX;
  explicit operator bool() const { return data != nullptr; }
  bool seek(size_t n) {
    offset = n;
    return data && n <= data->size();
  }
  int read(void* dst, size_t size) {
    if (!data || offset >= data->size() || offset >= stopAt) return 0;
    size = std::min({size, data->size() - offset, stopAt - offset});
    std::memcpy(dst, data->data() + offset, size);
    offset += size;
    return static_cast<int>(size);
  }
  size_t fileSize() const { return data->size(); }
  void close() { data = nullptr; }
};
struct FakeStorage {
  std::vector<uint8_t>* sd = nullptr;
  bool openFileForRead(const char*, const char*, HalFile& file) {
    file.data = sd;
    return sd != nullptr;
  }
};
inline FakeStorage Storage;
