#pragma once

class FontCacheManager {
 public:
  void beginSdLayoutKerning(int) {}
  void releaseSdLayoutKerning() {}
  void releaseSdFontCaches() {}
  void releaseSdFontCachesKeepingAdvances(int) {}
};
