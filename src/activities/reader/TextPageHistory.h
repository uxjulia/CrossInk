#pragma once

#include <Memory.h>

#include <cstring>
#include <optional>

#include "DeferredGrayscale.h"

namespace ReaderUtils {
// Keep clean text for the two most recent pages. Status, clipping marks and
// rules are drawn again by the reader. A partially drawn page is never a hit.
template <typename Key>
class TextPageHistory {
  struct Slot {
    HeapByteBuffer pixels;
    size_t bytes = 0;
    std::optional<Key> key;
  };
  Slot slots[2];
  unsigned next = 0;
  bool capturing = false;

 public:
  void clear() {
    capturing = false;
    for (auto& slot : slots) slot = {};
  }

  void begin(const Key& key, const uint8_t* bw, const size_t bytes) {
    capturing = false;
    // Turning forward again after Back must not evict the page just left.
    for (unsigned i = 0; i < 2; ++i) {
      if (slots[i].key == key && slots[i].bytes == bytes) {
        next = i ^ 1;
        return;
      }
    }
    auto& slot = slots[next];
    slot.key.reset();
    if (!bytes || !bw) return;
    if (slot.bytes != bytes) {
      slot = {};
      const auto heap = byteHeapSnapshot(MemoryPool::Psram);
      if (heap.largest < 3 * bytes || heap.free < 3 * bytes + 1024 * 1024) return;
      slot.pixels = makePsramByteBufferNoThrow(3 * bytes);
      if (!slot.pixels) return;
      slot.bytes = bytes;
    }
    memcpy(slot.pixels.get(), bw, bytes);
    capturing = true;
  }

  void finish(const Key& key, const DeferredGrayscalePlanes& planes) {
    auto& slot = slots[next];
    if (!capturing || slot.bytes != planes.bytes) return;
    capturing = false;
    memcpy(slot.pixels.get() + slot.bytes, planes.lsb.get(), slot.bytes);
    memcpy(slot.pixels.get() + 2 * slot.bytes, planes.msb.get(), slot.bytes);
    slot.key = key;
    next ^= 1;
  }

  const uint8_t* restore(const Key& key, DeferredGrayscalePlanes& planes) const {
    for (const auto& slot : slots) {
      if (!slot.key || *slot.key != key || slot.bytes != planes.bytes) continue;
      memcpy(planes.lsb.get(), slot.pixels.get() + slot.bytes, slot.bytes);
      memcpy(planes.msb.get(), slot.pixels.get() + 2 * slot.bytes, slot.bytes);
      return slot.pixels.get();
    }
    return nullptr;
  }
};
}  // namespace ReaderUtils
