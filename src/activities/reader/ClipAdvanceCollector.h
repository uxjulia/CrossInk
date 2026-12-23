#pragma once

#include <Epub/Page.h>
#include <GfxRenderer.h>
#include <Utf8.h>

#include <algorithm>
#include <string>

struct ClipAdvanceCollector {
  static constexpr uint8_t STYLE_COUNT = 4;
  static constexpr uint16_t CAPACITY = 256;
  uint32_t codepoints[STYLE_COUNT][CAPACITY]{};
  uint16_t counts[STYLE_COUNT]{};
  uint8_t truncatedStyles = 0;
  std::string rtlTokenScratch;
  std::string rtlVisualScratch;

  void reset() {
    std::fill(std::begin(counts), std::end(counts), 0);
    truncatedStyles = 0;
    rtlTokenScratch.clear();
    rtlVisualScratch.clear();
  }

  bool addCodepoint(const uint8_t style, const uint32_t codepoint) {
    auto& count = counts[style];
    auto* bucket = codepoints[style];
    if (std::find(bucket, bucket + count, codepoint) != bucket + count) return false;
    if (count >= CAPACITY) {
      truncatedStyles |= static_cast<uint8_t>(1U << style);
      return true;
    }
    bucket[count++] = codepoint;
    return false;
  }

  bool addLogicalText(const uint8_t style, const char* text) {
    const auto* p = reinterpret_cast<const unsigned char*>(text);
    uint32_t codepoint = 0;
    while ((codepoint = utf8NextCodepoint(&p))) {
      if (addCodepoint(style, codepoint)) return true;
    }
    return false;
  }
  void prepare(const Page& page, GfxRenderer& renderer, const int font) {
    reset();
    struct Context {
      ClipAdvanceCollector& collector;
      GfxRenderer& renderer;
    } context{*this, renderer};
    page.forEachTextLine(
        [](const PageTextLine& line, void* raw) {
          auto& ctx = *static_cast<Context*>(raw);
          auto& self = ctx.collector;
          const auto& block = *line.block;
          for (uint16_t i = 0; i < block.wordCount(); ++i) {
            const uint8_t style = static_cast<uint8_t>(block.wordStyle(i)) & 0x03;
            // Cppcheck 2.11 misidentifies this lambda-local value as unread; both calls below use it.
            // cppcheck-suppress unreadVariable
            const char* word = block.wordText(i);
            self.addLogicalText(style, word);
            if (!(self.truncatedStyles & (1U << style)) && ctx.renderer.collectSdCardFontShapedRtlCodepoints(
                                                               word, self.codepoints[style], self.counts[style],
                                                               CAPACITY, self.rtlTokenScratch, self.rtlVisualScratch)) {
              self.truncatedStyles |= static_cast<uint8_t>(1U << style);
            }
          }
          return true;
        },
        &context);
    for (uint8_t style = 0; style < STYLE_COUNT; ++style) {
      if (counts[style]) renderer.ensureSdCardFontReady(font, codepoints[style], counts[style], false, false, style);
    }
  }
};
