#include <gtest/gtest.h>

#include "ReaderProgressSaveDebouncer.h"

TEST(ReaderProgressSaveDebouncer, MetadataChangeQueuesSamePosition) {
  ReaderProgressSaveDebouncer debouncer;
  constexpr uint32_t position = (3U << 16) | 50U;

  EXPECT_FALSE(debouncer.observe(position, 100));
  debouncer.markPersisted(position, 100);
  EXPECT_FALSE(debouncer.hasPending());

  EXPECT_FALSE(debouncer.observe(position, 120));
  EXPECT_TRUE(debouncer.hasPending());
  EXPECT_EQ(debouncer.lastObservedPosition(), position);
  EXPECT_EQ(debouncer.lastObservedMetadata(), 120U);
}

TEST(ReaderProgressSaveDebouncer, StaleMetadataSaveDoesNotClearPendingState) {
  ReaderProgressSaveDebouncer debouncer;
  constexpr uint32_t position = (3U << 16) | 50U;

  debouncer.observe(position, 100);
  debouncer.markPersisted(position, 100);
  debouncer.observe(position, 120);

  debouncer.markPersisted(position, 100);
  EXPECT_TRUE(debouncer.hasPending());

  debouncer.markPersisted(position, 120);
  EXPECT_FALSE(debouncer.hasPending());
}

TEST(ReaderProgressSaveDebouncer, MetadataChangeDoesNotCountAsPageTurn) {
  ReaderProgressSaveDebouncer debouncer;
  constexpr uint32_t initialPosition = (3U << 16) | 50U;

  debouncer.observe(initialPosition, 100);
  debouncer.markPersisted(initialPosition, 100);
  EXPECT_FALSE(debouncer.observe(initialPosition, 120));

  for (uint32_t page = 51; page < 60; ++page) {
    EXPECT_FALSE(debouncer.observe((3U << 16) | page, 120));
  }
  EXPECT_TRUE(debouncer.observe((3U << 16) | 60U, 120));
}

TEST(ReaderProgressSaveDebouncer, PositionOnlyCallersKeepExistingBehavior) {
  ReaderProgressSaveDebouncer debouncer;

  EXPECT_FALSE(debouncer.observe(7));
  debouncer.markPersisted(7);
  EXPECT_FALSE(debouncer.hasPending());
  EXPECT_FALSE(debouncer.observe(8));
  EXPECT_TRUE(debouncer.hasPending());
  EXPECT_EQ(debouncer.lastObservedMetadata(), 0U);
}

TEST(ReaderProgressSaveDebouncer, UnreadableFallbackRemainsProtectedUntilSuccessfulSave) {
  ReaderProgressSaveDebouncer debouncer;
  constexpr uint32_t first = 3U << 16;
  debouncer.protectFallback(first);
  EXPECT_TRUE(debouncer.preservesFallback(first));
  debouncer.observe(first, 100);
  // A metadata update, rerender, or pending flush is not reader navigation.
  debouncer.observe(first, 120);
  EXPECT_TRUE(debouncer.preservesFallback(first));
  EXPECT_TRUE(debouncer.hasUnreadableProgress());
  debouncer.observe(first + 1, 120);
  EXPECT_FALSE(debouncer.preservesFallback(first + 1));
  EXPECT_TRUE(debouncer.hasUnreadableProgress());
  debouncer.markPersisted(first + 1, 120);
  EXPECT_FALSE(debouncer.hasUnreadableProgress());
  EXPECT_FALSE(debouncer.preservesFallback(first));
}

TEST(ReaderProgressSaveDebouncer, ExplicitRemoteRecoveryClearsFallbackProtection) {
  ReaderProgressSaveDebouncer debouncer;
  debouncer.protectFallback(0);
  EXPECT_TRUE(debouncer.hasUnreadableProgress());
  debouncer.observe(0, 20);
  EXPECT_TRUE(debouncer.hasPending());
  // Applying remote progress explicitly saved a new position and retires
  // the old pending fallback, even before the first remote page is shown.
  debouncer = {};
  debouncer.markPersisted(5, 20);
  EXPECT_FALSE(debouncer.hasPending());
  EXPECT_FALSE(debouncer.preservesFallback(0));
  EXPECT_EQ(debouncer.lastObservedPosition(), 5U);
}
