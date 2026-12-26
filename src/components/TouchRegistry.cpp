#include "TouchRegistry.h"

#if CROSSINK_APP_CAP_TOUCH

namespace {
bool contains(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}
}  // namespace

TouchRegistry& TouchRegistry::getInstance() {
  static TouchRegistry instance;
  return instance;
}

void TouchRegistry::beginFrame() {
  frameOpen_ = enabled_.load();
  if (!frameOpen_) return;
  frameState_ = live_.load(std::memory_order_acquire);
  building_ = static_cast<uint8_t>((frameState_ & INDEX) ^ INDEX);
  counts_[building_] = 0;
}

void TouchRegistry::add(const Rect& rect, const int id, const Kind kind) {
  if (!frameOpen_) return;
  size_t& count = counts_[building_];
  if (count >= CAPACITY) return;
  buffers_[building_][count] = Target{rect, static_cast<int16_t>(id), static_cast<uint8_t>(kind)};
  ++count;
}

void TouchRegistry::publish() {
  if (!frameOpen_) return;
  frameOpen_ = false;
  // Home can publish its visible targets just after panel transfer, then
  // paint offscreen artwork caches before render() returns. Ignore those
  // extra registrations and the render task's final publish for this frame.
  uint32_t expected = frameState_;
  const uint32_t next = (frameState_ & ~(INDEX | VALID)) | building_ | VALID;
  live_.compare_exchange_strong(expected, next, std::memory_order_acq_rel);
}

void TouchRegistry::clear() {
  uint32_t old = live_.load(std::memory_order_acquire);
  while (!live_.compare_exchange_weak(old, (old & ~VALID) + EPOCH_STEP, std::memory_order_acq_rel)) {
  }
}

bool TouchRegistry::hitTest(const int x, const int y, const Kind kind, int& outId) const {
  if (!enabled_.load()) return false;
  const uint32_t frame = live_.load(std::memory_order_acquire);
  if (!(frame & VALID)) return false;
  const uint8_t bufferIndex = static_cast<uint8_t>(frame & INDEX);
  const size_t count = counts_[bufferIndex];
  const auto& buffer = buffers_[bufferIndex];
  for (size_t i = count; i-- > 0;) {
    if (buffer[i].kind == kind && contains(buffer[i].rect, x, y)) {
      if (live_.load(std::memory_order_acquire) != frame) return false;
      outId = buffer[i].id;
      return true;
    }
  }
  return false;
}
#endif
