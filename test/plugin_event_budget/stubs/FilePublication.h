#pragma once
#include <HalStorage.h>

#include <string>
namespace FilePublication {
// Model successful filesystem publication; fault handling for the real
// journal is covered by the existing HttpDownloader tests.
inline bool recover() { return true; }
inline bool stagePath(const std::string& dest, const char*, std::string& scratch) {
  scratch = dest + ".stage";
  return true;
}
inline bool publish(const char* stage, const char* dest) {
  if (!Storage.exists(stage)) return false;
  Storage.remove(dest);
  return Storage.rename(stage, dest);
}
}  // namespace FilePublication
