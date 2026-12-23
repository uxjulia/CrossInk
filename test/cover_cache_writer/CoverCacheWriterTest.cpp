#include <cassert>

#include "CoverCacheWriter.h"

int main() {
  constexpr char target[] = "cover.bmp";
  constexpr char staged[] = "cover.bmp.cover.tmp";
  const uint8_t expected[] = {10, 20, 30, 40};
  {
    CoverCacheWriter writer("TEST", target);
    assert(writer.open());
    assert(writer.write(expected, sizeof(expected)) == sizeof(expected));
    assert(!Storage.exists(target));
    assert(writer.publish(true));
  }
  assert(files[target] == std::vector<uint8_t>(expected, expected + sizeof(expected)));
  assert(!Storage.exists(staged));
  // Existing final cache is never modified, even if a second writer ran.
  {
    CoverCacheWriter writer("TEST", target);
    assert(writer.open());
    writer.write(static_cast<uint8_t>(7));
    assert(writer.publish(true));
  }
  assert(files[target] == std::vector<uint8_t>(expected, expected + sizeof(expected)));
  assert(!Storage.exists(staged));

  files.clear();
  // Interrupted prior attempt is discarded when opening the stage.
  files[staged] = {1, 2};
  {
    CoverCacheWriter writer("TEST", target);
    assert(writer.open());
    assert(writer.write(expected, sizeof(expected)) == sizeof(expected));
    assert(!Storage.exists(target));
    assert(writer.publish(true));
  }
  assert(files[target] == std::vector<uint8_t>(expected, expected + sizeof(expected)));
  for (int scenario = 0; scenario < 5; ++scenario) {
    files.clear();
    failOpen = scenario == 0;
    shortWrite = scenario == 1;
    failClose = scenario == 2;
    failRename = scenario == 3;
    const bool conversionComplete = scenario != 4;
    {
      CoverCacheWriter writer("TEST", target);
      const bool opened = writer.open();
      assert(opened == !failOpen);
      if (opened) writer.write(expected, sizeof(expected));
      assert(!writer.publish(conversionComplete));
    }
    assert(!Storage.exists(target));
    assert(!Storage.exists(staged));
  }
}
