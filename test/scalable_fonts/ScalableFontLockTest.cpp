#include <HalScalableFont.h>

#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
// Everything drawing a word asks of a font, folded into one number.
uint64_t readLetters(const EpdFontData* data, const std::string& word) {
  uint64_t sum = 1469598103934665603ull;
  const auto add = [&sum](uint64_t value) { sum = (sum ^ value) * 1099511628211ull; };
  uint32_t previous = 0;
  for (const char letter : word) {
    const auto cp = static_cast<uint32_t>(letter);
    const auto* found = data->dynamicGlyphHandler(data->glyphMissCtx, cp);
    assert(found);
    const EpdGlyph glyph = *found;
    add(glyph.advanceX);
    if (previous) add(static_cast<uint8_t>(data->kerningHandler(data->glyphMissCtx, previous, cp)));
    const auto* pixels = data->bitmapHandler(data->glyphMissCtx, &glyph);
    assert(pixels);
    for (size_t i = 0; i < (size_t(glyph.width) * glyph.height + 3) / 4; ++i) add(pixels[i]);
    previous = cp;
  }
  return sum;
}
}  // namespace

int main(int argc, char** argv) {
  assert(argc == 2);
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  HalScalableFont font;
  assert(font.openMemory(bytes.data(), bytes.size()));
  const auto* data = font.atSize(12)->data;
  const std::vector<std::string> words = {"reading", "AVATAR", "quickly", "Wolves", "jumped"};
  std::vector<uint64_t> expected;
  for (const auto& word : words) expected.push_back(readLetters(data, word));

  CountedMutex mutex;
  ScalableFontAccess::configure(&mutex);

  // A scope with nothing outside it takes the lock and gives it back.
  {
    ScalableFontAccess access;
    assert(mutex.holder.load() == xTaskGetCurrentTaskHandle());
  }
  assert(!mutex.holder.load());

  // Letters inside a scope cost no further lock calls, and leave it held.
  lockCalls = 0;
  {
    ScalableFontAccess access;
    const int outer = lockCalls;
    assert(outer == 2);  // who holds it, then take it
    for (size_t i = 0; i < words.size(); ++i) assert(readLetters(data, words[i]) == expected[i]);
    assert(lockCalls == outer);
    assert(mutex.holder.load() == xTaskGetCurrentTaskHandle());
  }
  assert(lockCalls == 3);
  assert(!mutex.holder.load());

  // A task that already has the render lock borrows it and does not give it back.
  xSemaphoreTake(&mutex, portMAX_DELAY);
  assert(readLetters(data, words[0]) == expected[0]);
  assert(mutex.holder.load() == xTaskGetCurrentTaskHandle());
  xSemaphoreGive(&mutex);

  // Another task has to wait, even while this one is deep in nested scopes.
  {
    auto access = std::make_unique<ScalableFontAccess>();
    auto nested = std::make_unique<ScalableFontAccess>();
    std::atomic<bool> entered{false};
    std::thread other([&] {
      ScalableFontAccess theirs;
      entered = true;
    });
    nested.reset();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    assert(!entered);
    access.reset();
    other.join();
    assert(entered);
  }

  // Tasks sharing one font see the same letters as one task alone. The font's
  // caches are not thread-safe, so this fails if a scope ever skips the lock.
  std::vector<std::thread> tasks;
  for (size_t task = 0; task < 4; ++task) {
    tasks.emplace_back([&, task] {
      for (size_t round = 0; round < 400; ++round) {
        const size_t i = (round + task) % words.size();
        if (task % 2) {
          ScalableFontAccess access;
          assert(readLetters(data, words[i]) == expected[i]);
        } else {
          xSemaphoreTake(&mutex, portMAX_DELAY);
          assert(readLetters(data, words[i]) == expected[i]);
          xSemaphoreGive(&mutex);
        }
      }
    });
  }
  for (auto& task : tasks) task.join();
  assert(!mutex.holder.load());

  ScalableFontAccess::configure(nullptr);
  std::puts("Font lock: nested scopes free, four tasks agree");
}
