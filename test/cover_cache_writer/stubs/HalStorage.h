#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
inline std::map<std::string, std::vector<uint8_t>> files;
inline bool failOpen = false, failClose = false, failRename = false, shortWrite = false;
class HalFile {
  std::string path;

 public:
  bool open(const char* p) {
    if (failOpen) return false;
    path = p;
    files[path].clear();
    return true;
  }
  size_t write(const uint8_t* data, size_t size) {
    if (shortWrite && size) --size;
    auto& out = files[path];
    out.insert(out.end(), data, data + size);
    return size;
  }
  bool close() {
    path.clear();
    return !failClose;
  }
};
struct StorageMock {
  bool exists(const char* path) { return files.contains(path); }
  bool remove(const char* path) { return files.erase(path); }
  bool openFileForWrite(const char*, const char* path, HalFile& file) { return file.open(path); }
  bool rename(const char* from, const char* to) {
    if (failRename || !exists(from) || exists(to)) return false;
    files[to] = std::move(files[from]);
    files.erase(from);
    return true;
  }
};
inline StorageMock Storage;
