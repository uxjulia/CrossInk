#pragma once

#include <cstdint>

class GfxRenderer;

enum class ReaderOpeningNotice : uint8_t { Delayed, Disabled, IndexingOnly, DelayedIndexing };

// Passed by value through the loader/reader handoff. Check only between loading
// stages, while the framebuffer is available and before painting page contents.
class BookLoadingFeedback {
  ReaderOpeningNotice notice = ReaderOpeningNotice::Disabled;
  uint32_t startedAt = 0;
  enum class EpubOpeningPath : uint8_t { Undecided, CachedLoading, Indexing };
  EpubOpeningPath epubOpeningPath = EpubOpeningPath::Undecided;
  bool openingIndexingShown = false;
  bool restoredPageVisible = false;

 public:
  void start(ReaderOpeningNotice mode = ReaderOpeningNotice::Delayed, bool restoredPage = false);
  void finish() { notice = ReaderOpeningNotice::Disabled; }
  bool showIfPending(GfxRenderer& renderer);
  bool showCachedEpubLoading(GfxRenderer& renderer);
  bool showSlowCachedEpubLoading(GfxRenderer& renderer);
  bool showIndexing(GfxRenderer& renderer);
  bool defersFirstOpenWork() const { return notice == ReaderOpeningNotice::DelayedIndexing; }
  bool isQuietEpubEntry() const { return defersFirstOpenWork() && !restoredPageVisible && !hasDrawnOpeningNotice(); }
  bool hasDrawnOpeningNotice() const {
    return openingIndexingShown || epubOpeningPath == EpubOpeningPath::CachedLoading;
  }
};
