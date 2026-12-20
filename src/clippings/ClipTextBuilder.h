#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "activities/ActivityResult.h"
#include "activities/reader/WordRef.h"

namespace ClipTextBuilder {

struct AllocationBudget {
  size_t textCapacity = 0;

  bool fits(size_t freeBytes, size_t largestBlockBytes) const {
    return largestBlockBytes > textCapacity && freeBytes > textCapacity + 1024;
  }
};

AllocationBudget allocationBudget(const ClipWordStore& wordStore, const uint16_t* wordOrder, int fromOrder, int toOrder,
                                  uint16_t tableSelection = UINT16_MAX);

struct SelectionBounds {
  uint8_t firstPageIdx = 0;
  uint16_t firstPageWordOrdinal = 0;
  uint16_t firstWordByteOffset = 0;
  uint8_t lastPageIdx = 0;
  uint16_t lastPageWordOrdinal = 0;
  uint16_t lastWordByteEndOffset = 0;
};

// Incremental save path: carries only one previous word across page-cache reads.
class Stream {
 public:
  explicit Stream(size_t limit);
  bool append(const WordRef& word, std::string_view text);
  ClippingResult finish(int startPageInSection, int sectionPageCount, uint16_t tableSelection = UINT16_MAX);

 private:
  const size_t limit;
  ClippingResult result;
  WordRef previous{};
  int firstPage = 0;
  bool previousEndsWithHyphen = false;
  bool previousInsertedHyphen = false;
  bool knownSource = true;
  uint32_t sourceStart = UINT32_MAX;
  uint32_t sourceEnd = 0;
};

ClippingResult build(const ClipWordStore& wordStore, const uint16_t* wordOrder, int fromOrder, int toOrder,
                     int startPageInSection, int sectionPageCount, const SelectionBounds* selectionBounds = nullptr,
                     uint16_t tableSelection = UINT16_MAX);

}  // namespace ClipTextBuilder
