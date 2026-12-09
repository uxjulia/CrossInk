#pragma once

#include <cstdint>

class GfxRenderer;

enum class ReaderOpeningNotice : uint8_t { Delayed, Disabled, IndexingOnly, DelayedIndexing };

// Passed by value through the loader/reader handoff. Check only between loading
// stages, while the framebuffer is available and before painting page contents.
class BookLoadingFeedback {
  ReaderOpeningNotice notice = ReaderOpeningNotice::Disabled;
  uint32_t startedAt = 0;
  bool openingIndexingShown = false;

 public:
  void start(ReaderOpeningNotice mode = ReaderOpeningNotice::Delayed);
  void finish() { notice = ReaderOpeningNotice::Disabled; }
  bool showIfPending(GfxRenderer& renderer);
  bool showIndexing(GfxRenderer& renderer);
  bool defersFirstOpenWork() const { return notice == ReaderOpeningNotice::DelayedIndexing; }
  bool hasDrawnOpeningIndexing() const { return openingIndexingShown; }
};
