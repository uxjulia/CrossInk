#pragma once

#include <cstdint>

class GfxRenderer;

enum class ReaderOpeningNotice : uint8_t { Immediate, Delayed, Disabled };

// Passed by value through the loader/reader handoff. Check only between loading
// stages, while the framebuffer is available and before painting page contents.
class BookLoadingFeedback {
  ReaderOpeningNotice notice = ReaderOpeningNotice::Disabled;
  uint32_t startedAt = 0;

 public:
  void start(ReaderOpeningNotice mode = ReaderOpeningNotice::Immediate);
  void finish() { notice = ReaderOpeningNotice::Disabled; }
  bool showIfPending(GfxRenderer& renderer);
  void showIndexing(GfxRenderer& renderer);
};
