#include <BoardConfig.h>
#include <MetalioEInk4PlusBoard.h>
#include <Wire.h>
#include <freertos/queue.h>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <limits>

#define private public
#include <InputManager.h>
#undef private

#include "BufferedTouchInput.h"
#include "TouchRegistry.h"

namespace {
void sample(InputManager& input, uint8_t count, uint8_t event = 2) {
  constexpr unsigned x = 120, y = 200, id = 3;
  Wire.touch = {count, uint8_t((event << 6) | (x >> 8)), uint8_t(x), uint8_t((id << 4) | (y >> 8)), uint8_t(y)};
  fakeNow += 10;
  input.captureTouchSample();
}

void testBufferedEdges() {
  std::fill(std::begin(gpioLevels), std::end(gpioLevels), HIGH);
  InputManager input;
  input.begin();
  input.touchQueue = xQueueCreate(InputManager::TOUCH_QUEUE_LENGTH, sizeof(InputManager::BufferedTouchSample));
  const auto tick = [&] { buffered_touch_input::updateFrame<true>(input, delay); };
  float x, y;

  // A touch release and a new physical button share one main-loop update.
  // The historical immediate debounce repoll lost this tap.
  sample(input, 1, 0);
  sample(input, 1, 2);
  sample(input, 1, 1);
  tick();
  assert(input.wasTouchPressed());
  input.polledPlusKeys.store(1u << freeink::metalioplus::PIN_VOLUME_UP);
  buffered_touch_input::updateFrame<false>(input, delay);  // baseline
  assert(input.wasPressed(InputManager::BTN_UP));
  assert(!input.wasTouchTap(x, y));  // observed baseline loss

  input.polledPlusKeys.store(0);
  fakeNow += 10;
  tick();
  fakeNow += 10;
  tick();
  sample(input, 1, 0);
  sample(input, 1, 2);
  sample(input, 1, 1);
  tick();
  assert(input.wasTouchPressed());
  input.polledPlusKeys.store(1u << freeink::metalioplus::PIN_VOLUME_UP);
  tick();  // new production path exposes the tap before repolling
  assert(input.wasTouchTap(x, y));
  assert(input.isDebouncePending());
  fakeNow += 10;
  tick();
  assert(input.wasPressed(InputManager::BTN_UP));
  assert(!input.wasTouchTap(x, y));

  // Exit to Home: long/old contact must never activate the new screen,
  // but a distinct next tap must still be queued and serviced.
  sample(input, 1, 0);
  tick();
  input.suppressTouchContact();
  input.discardBufferedTouch();
  sample(input, 1, 2);
  sample(input, 0);
  sample(input, 1, 0);
  sample(input, 1, 2);
  sample(input, 1, 1);
  tick();
  assert(input.wasTouchPressed());
  tick();
  assert(input.wasTouchTap(x, y));
  tick();
  assert(!input.wasTouchTap(x, y));

  // A complete brief tap captured during the old 50ms idle wait wakes the
  // application in the first 10ms slice instead.
  const uint32_t start = fakeNow;
  unsigned waits = 0;
  const bool woke = buffered_touch_input::wait(
      50, [] { return uint32_t(fakeNow); },
      [&](uint32_t duration) {
        assert(duration == 10);
        ++waits;
        sample(input, 1, 0);
        return false;
      },
      [&] { return input.touchContactPending(); });
  assert(woke && waits == 1 && fakeNow - start == 10);
}

void testWaitBudget() {
  // millis rollover, untouched reader sleeps the full original budget.
  uint32_t now = std::numeric_limits<uint32_t>::max() - 14;
  const uint32_t start = now;
  unsigned waits = 0;
  assert(!buffered_touch_input::wait(
      53, [&] { return now; },
      [&](uint32_t duration) {
        assert(duration > 0 && duration <= 10);
        ++waits;
        now += duration;
        return false;
      },
      [] { return false; }));
  assert(now - start == 53 && waits == 6);
  assert(buffered_touch_input::wait(50, [&] { return now; }, [](uint32_t) { return true; }, [] { return false; }));
}

void testVisibleTargets() {
  auto& registry = TouchRegistry::getInstance();
  registry.setEnabled(true);
  int id = -1;
  registry.beginFrame();
  registry.add(Rect{0, 0, 20, 20}, 1, TouchRegistry::Item);
  registry.publish();
  assert(registry.hitTest(5, 5, TouchRegistry::Item, id) && id == 1);

  // Reader -> Home: invalidate the old screen and don't route a tap while
  // the new target rects aren't yet visible.
  registry.clear();
  registry.beginFrame();
  registry.add(Rect{0, 0, 20, 20}, 2, TouchRegistry::Item);
  assert(!registry.hitTest(5, 5, TouchRegistry::Item, id));
  registry.publish();
  assert(registry.hitTest(5, 5, TouchRegistry::Item, id) && id == 2);

  // Extra offscreen carousel work after Home appears must not pollute or
  // overwrite its visible hit table on the render task's final publish.
  registry.add(Rect{0, 0, 20, 20}, 3, TouchRegistry::Item);
  registry.publish();
  assert(registry.hitTest(5, 5, TouchRegistry::Item, id) && id == 2);

  // A navigation request invalidating an in-flight outgoing render must
  // prevent a subsequent stale publish.
  registry.beginFrame();
  registry.add(Rect{0, 0, 20, 20}, 4, TouchRegistry::Item);
  registry.clear();
  registry.publish();
  assert(!registry.hitTest(5, 5, TouchRegistry::Item, id));
  registry.beginFrame();
  registry.add(Rect{0, 0, 20, 20}, 5, TouchRegistry::Item);
  registry.publish();
  assert(registry.hitTest(5, 5, TouchRegistry::Item, id) && id == 5);
}
}  // namespace

int main() {
  testBufferedEdges();
  testWaitBudget();
  testVisibleTargets();
}
