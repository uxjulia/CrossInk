#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace device_info {

// Use SI units for display only. Keep the underlying snapshots in raw bytes.
inline void formatDecimalByteSize(char* buffer, size_t size, uint64_t bytes) {
  constexpr const char* units[] = {"B", "KB", "MB", "GB"};
  size_t unit = 0;
  uint64_t divisor = 1;
  while (unit + 1 < sizeof(units) / sizeof(units[0]) && bytes >= divisor * 1000 - divisor / 200) {
    ++unit;
    divisor *= 1000;
  }

  auto whole = static_cast<unsigned long long>(bytes / divisor);
  // Round to hundredths without overflowing on large SD capacities.
  auto fraction = static_cast<unsigned>(((bytes % divisor) * 100 + divisor / 2) / divisor);
  if (fraction == 100) {
    ++whole;
    fraction = 0;
  }
  if (fraction) {
    snprintf(buffer, size, "%llu.%02u %s", whole, fraction, units[unit]);
  } else {
    snprintf(buffer, size, "%llu %s", whole, units[unit]);
  }
}

}  // namespace device_info
