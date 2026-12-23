#include <Arduino.h>

#include <cassert>
#include <initializer_list>

#include "BookLoadingFeedback.h"
#include "components/UITheme.h"

TestTheme GUI;

int main() {
  GfxRenderer renderer;
  BookLoadingFeedback feedback;
  assert(!feedback.showIfPending(renderer));  // Direct reader construction is quiet.

  feedback.start();
  assert(!feedback.showIfPending(renderer));  // The normal open path is quiet until due.
  testMillis += 299;
  assert(!feedback.showIfPending(renderer));
  ++testMillis;
  renderer.available = false;
  assert(!feedback.showIfPending(renderer));  // Never touch lent build scratch.
  renderer.available = true;
  assert(feedback.showIfPending(renderer));
  assert(GUI.draws == 1);
  assert(renderer.clears == 1);
  assert(!feedback.showIfPending(renderer));  // One refresh per open.

  feedback.start();
  feedback.finish();  // Failure or an existing Indexing popup.
  assert(!feedback.showIfPending(renderer));

  feedback.start();
  BookLoadingFeedback handedOff = feedback;
  testMillis += 300;
  assert(handedOff.showIfPending(renderer));  // Pending feedback survives the reader handoff.
  assert(GUI.draws == 2);
  BookLoadingFeedback afterPopup = handedOff;
  assert(!afterPopup.showIfPending(renderer));

  // Indexing replaces an already visible Loading notice and cancels future Loading.
  feedback.start();
  feedback.showIndexing(renderer);
  assert(GUI.draws == 3);
  assert(renderer.clears == 3);
  assert(!feedback.showIfPending(renderer));
  feedback.showIndexing(renderer);
  assert(GUI.draws == 4);
  assert(renderer.clears == 4);

  // Never clear a framebuffer lent to EPUB parsing, even when indexing starts.
  feedback.start();
  renderer.available = false;
  feedback.showIndexing(renderer);
  assert(renderer.clears == 4);
  renderer.available = true;
  assert(!feedback.showIfPending(renderer));

  // Carry the original start time through the reader handoff, including rollover.
  testMillis = UINT32_MAX - 200;
  feedback.start(ReaderOpeningNotice::Delayed);
  testMillis += 299;
  assert(!feedback.showIfPending(renderer));
  BookLoadingFeedback wakeHandoff = feedback;
  ++testMillis;
  assert(wakeHandoff.showIfPending(renderer));  // Includes rollover and handoff.
  assert(!wakeHandoff.showIfPending(renderer));
  assert(GUI.draws == 5);

  feedback.start(ReaderOpeningNotice::Delayed);
  feedback.showIndexing(renderer);
  testMillis += 300;
  assert(!feedback.showIfPending(renderer));  // Never replace Indexing with Loading.
  assert(GUI.draws == 6);

  feedback.start(ReaderOpeningNotice::Disabled);
  testMillis += 300;
  assert(!feedback.showIfPending(renderer));  // Quick Resume leaves its restored page intact.

  feedback.start(ReaderOpeningNotice::IndexingOnly);
  testMillis += 1000;
  assert(!feedback.showIfPending(renderer));  // EPUB cache lookup can take longer than the generic delay.
  feedback.showIndexing(renderer);
  feedback.showIndexing(renderer);
  assert(GUI.draws == 7);  // One refresh covers both opening the book and laying out the first chapter.
  assert(!feedback.showIfPending(renderer));
  feedback.finish();
  feedback.showIndexing(renderer);
  assert(GUI.draws == 8);  // Later chapter changes can still show Indexing.

  feedback.start(ReaderOpeningNotice::DelayedIndexing);
  assert(feedback.defersFirstOpenWork());
  assert(feedback.isQuietEpubEntry());
  assert(!feedback.hasDrawnOpeningNotice());
  assert(!feedback.showIndexing(renderer));
  testMillis += 449;
  assert(!feedback.showIndexing(renderer));
  assert(GUI.draws == 8);
  auto fastOpen = feedback;
  fastOpen.finish();
  ++testMillis;
  assert(!fastOpen.defersFirstOpenWork());
  assert(!fastOpen.isQuietEpubEntry());
  assert(feedback.showIndexing(renderer));
  assert(!feedback.showIndexing(renderer));
  assert(GUI.draws == 9);
  assert(feedback.hasDrawnOpeningNotice());
  auto afterIndexingCopy = feedback;
  assert(afterIndexingCopy.hasDrawnOpeningNotice());
  assert(!afterIndexingCopy.isQuietEpubEntry());
  assert(!fastOpen.hasDrawnOpeningNotice());
  assert(!feedback.showIfPending(renderer));
  assert(!afterIndexingCopy.showCachedEpubLoading(renderer));

  // The retained page takes precedence over a late cached Loading notice, but
  // a real rebuild can still report Indexing in either EPUB opening mode.
  for (const auto mode : {ReaderOpeningNotice::DelayedIndexing, ReaderOpeningNotice::IndexingOnly}) {
    feedback.start(mode, true);
    testMillis += 3000;
    auto restoredReader = feedback;
    assert(!restoredReader.showSlowCachedEpubLoading(renderer));
    assert(!restoredReader.showCachedEpubLoading(renderer));
    assert(!restoredReader.hasDrawnOpeningNotice());
    assert(!restoredReader.isQuietEpubEntry());
    assert(restoredReader.showIndexing(renderer));
    assert(!restoredReader.showIndexing(renderer));

    feedback.start(mode);
    testMillis += 1499;
    assert(!feedback.showSlowCachedEpubLoading(renderer));
    assert(!feedback.hasDrawnOpeningNotice());
    auto rebuild = feedback;
    assert(rebuild.showIndexing(renderer));
    ++testMillis;
    assert(feedback.showSlowCachedEpubLoading(renderer));
    assert(!feedback.isQuietEpubEntry());
    assert(!feedback.showSlowCachedEpubLoading(renderer));

    feedback.start(mode);
    testMillis += 299;
    assert(!feedback.showCachedEpubLoading(renderer));
    ++testMillis;
    assert(feedback.showCachedEpubLoading(renderer));
    assert(feedback.hasDrawnOpeningNotice());
    auto cachedHandoff = feedback;
    assert(!cachedHandoff.showCachedEpubLoading(renderer));
    assert(!cachedHandoff.showIndexing(renderer));
  }
}
