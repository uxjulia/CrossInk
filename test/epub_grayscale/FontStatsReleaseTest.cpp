#include <FontDecompressor.h>
#include <gtest/gtest.h>

TEST(FontStatsRelease, UncompressedGlyphsDoNotAccumulateDiagnostics) {
  // Release builds still return the same bytes but do not record per-glyph
  // diagnostics. The debug-mode real-rendering tests cover counted accesses.
  constexpr uint8_t bitmap[] = {0x12, 0x34};
  EpdFontData font{};
  font.bitmap = bitmap;
  EpdGlyph glyph{};
  glyph.dataOffset = 1;
  FontDecompressor decoder;
  for (int i = 0; i < 10; ++i) {
    ASSERT_EQ(decoder.getBitmap(&font, &glyph, 0), bitmap + 1);
  }
  EXPECT_EQ(decoder.getStats().getBitmapCalls, 0u);
  EXPECT_EQ(decoder.getStats().getBitmapTimeUs, 0u);
}
