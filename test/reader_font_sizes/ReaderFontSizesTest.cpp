#include <cassert>
#include <iterator>

#include "../../src/ReaderFontSizeStep.h"
#include "../../src/util/FontFamilyLabel.h"

int main() {
#if CROSSINK_SCALABLE_FONTS
#if defined(SIMULATOR_DEVICE_METALIO_EINK4_PLUS)
  constexpr uint8_t maximum = 33;
  static_assert(DEFAULT_READER_POINT_SIZE == 19);
  assert(fontFamilyLabel("Bitter", BUILTIN_FONT_POINT_SIZE_RANGE) == "Bitter (8-33pt)");
#else
  constexpr uint8_t maximum = 22;
  static_assert(DEFAULT_READER_POINT_SIZE == 14);
  assert(fontFamilyLabel("Bitter", BUILTIN_FONT_POINT_SIZE_RANGE) == "Bitter (8-22pt)");
#endif
  assert(std::size(BUILTIN_READER_FONT_SIZES) == maximum - 7);
  for (uint8_t points = 8; points <= maximum; ++points) {
    assert(closestBuiltinReaderPointSize(points) == points);
    uint8_t selected = points;
    const bool changed =
        changeReaderFontSizeStep(std::data(BUILTIN_READER_FONT_SIZES), std::size(BUILTIN_READER_FONT_SIZES), selected,
                                 true, FontSizeStepMode::Clamp);
    assert(changed == (points < maximum));
    assert(selected == (points < maximum ? points + 1 : maximum));
  }
  assert(closestBuiltinReaderPointSize(0) == 8);
  assert(closestBuiltinReaderPointSize(255) == maximum);
#else
  assert(fontFamilyLabel("Bitter", BUILTIN_FONT_POINT_SIZE_RANGE) == "Bitter (10-16pt)");
  assert(std::size(BUILTIN_READER_FONT_SIZES) == 4);
  assert(closestBuiltinReaderPointSize(8) == 10);
  assert(closestBuiltinReaderPointSize(15) == 14);
  assert(closestBuiltinReaderPointSize(22) == 16);
#endif
  uint8_t selected = BUILTIN_READER_FONT_SIZES[0];
  assert(!changeReaderFontSizeStep(std::data(BUILTIN_READER_FONT_SIZES), std::size(BUILTIN_READER_FONT_SIZES), selected,
                                   false, FontSizeStepMode::Clamp));
  assert(changeReaderFontSizeStep(std::data(BUILTIN_READER_FONT_SIZES), std::size(BUILTIN_READER_FONT_SIZES), selected,
                                  false));
  assert(selected == BUILTIN_READER_FONT_SIZES[std::size(BUILTIN_READER_FONT_SIZES) - 1]);
}
