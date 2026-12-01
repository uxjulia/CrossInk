#pragma once

#include <strings.h>

#include <cstring>

#include "StoragePaths.h"

namespace storagepaths {
// SdFat also opens a name by its generated 8.3 alias (".crossink" is
// CROSSI~1), which no spelling check can map back to the long name.
inline bool isShortAlias(const char* first, const char* last) {
  const char* tilde = static_cast<const char*>(memchr(first, '~', static_cast<size_t>(last - first)));
  if (!tilde || tilde + 1 >= last) return false;
  const char* dot = static_cast<const char*>(memchr(first, '.', static_cast<size_t>(last - first)));
  const size_t base = static_cast<size_t>((dot ? dot : last) - first);
  const size_t ext = dot ? static_cast<size_t>(last - dot - 1) : 0;
  if (base > 8 || ext > 3) return false;
  if (tilde[1] >= '0' && tilde[1] <= '9') return true;
  // SdFat switches colliding long names to ~HHHH, where the first hex digit
  // need not be numeric (FatFile::makeUniqueSfn). Keep ordinary a~b names valid.
  const char* suffixEnd = dot ? dot : last;
  if (suffixEnd - tilde != 5) return false;
  for (const char* c = tilde + 1; c < suffixEnd; ++c) {
    if (!((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'F') || (*c >= 'a' && *c <= 'f'))) return false;
  }
  return true;
}

// SdFat accepts mixed case, relative components, trailing dots/spaces and
// generated short names. Ordinary app paths use the long, absolute spelling.
inline bool legacyOrAmbiguousRoot(const char* path) {
  if (!path) return true;
  unsigned depth = 0;
  for (const char* part = path; *part;) {
    while (*part == '/') ++part;
    const char* end = part;
    while (*end && *end != '/') ++end;
    const char* first = part;
    while (first < end && *first == ' ') ++first;
    const char* last = end;
    while (last > first && last[-1] == ' ') --last;
    const size_t len = static_cast<size_t>(last - first);
    if (len == 2 && !memcmp(first, "..", 2)) {
      if (depth) --depth;
    } else if (len && !(len == 1 && *first == '.')) {
      while (last > first && (last[-1] == '.' || last[-1] == ' ')) --last;
      const size_t n = static_cast<size_t>(last - first);
      if (!depth && ((n == sizeof(CROSSINK_LEGACY_STORAGE_ROOT) - 2 &&
                      !strncasecmp(first, &CROSSINK_LEGACY_STORAGE_ROOT[1], n)) ||
                     (n >= 4 && !strncasecmp(first, "cro", 3) && isShortAlias(first, last))))
        return true;
      if (n) ++depth;
    }
    part = end;
  }
  return false;
}
}  // namespace storagepaths
