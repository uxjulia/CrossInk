#include <gtest/gtest.h>

#include "AutoPageTurnInterval.h"
#include "EpubReaderMenuModel.h"
#include "FrontlightPanelModel.h"
#include "PendingOverlayResume.h"
#include "TxtLineSpacingFit.h"
#include "components/SliderValue.h"

TEST(ReaderDrawerModel, TabOrderMatchesTouchDesign) {
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Font), 0);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Layout), 1);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::More), 2);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Location), 3);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Settings), 4);
}

TEST(ReaderDrawerModel, ButtonTabsWrapAtBothEnds) {
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::Settings, true), ReaderDrawerTab::Font);
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::Font, false), ReaderDrawerTab::Settings);
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::More, true), ReaderDrawerTab::Location);
}

TEST(ReaderDrawerModel, ButtonSliderFocusEditAndBackAreExplicit) {
  ReaderButtonSliderState state;
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Next), ReaderButtonSliderAction::None);
  EXPECT_EQ(state.focus, 1);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Confirm), ReaderButtonSliderAction::None);
  EXPECT_TRUE(state.editing);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Next), ReaderButtonSliderAction::Increase);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Previous), ReaderButtonSliderAction::Decrease);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Back), ReaderButtonSliderAction::None);
  EXPECT_FALSE(state.editing);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Previous), ReaderButtonSliderAction::None);
  EXPECT_EQ(state.focus, 0);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Back), ReaderButtonSliderAction::LeavePane);
}

TEST(ReaderDrawerModel, TapSlidersSnapArbitraryValuesToTheNearestFive) {
  EXPECT_EQ(snapSliderTapValue(82, 70, 200, 5), 80);   // Line Spacing
  EXPECT_EQ(snapSliderTapValue(83, 70, 200, 5), 85);   // Line Spacing
  EXPECT_EQ(snapSliderTapValue(8, 5, 150, 5), 10);     // Screen Margin
  EXPECT_EQ(snapSliderTapValue(43, 0, 100, 5), 45);    // Go to %
  EXPECT_EQ(snapSliderTapValue(118, 5, 120, 5), 120);  // Auto Page Turn
  EXPECT_EQ(snapSliderTapValue(43, 0, 100, 1), 43);    // Fixed values stay exact
  EXPECT_EQ(snapSliderTapValue(3, 0, 4, 1), 3);        // Word spacing levels stay numeric and exact
}

TEST(ReaderDrawerModel, DrawerStateRoundTripsWithoutLosingScrollOrFontPreview) {
  ReaderDrawerState original;
  original.tab = ReaderDrawerTab::Location;
  original.pane = ReaderDrawerPane::EnumOptions;
  original.selectedIndex = 17;
  original.rootTopIndex = {2, 4, 6, 8, 10};
  original.paneTopIndex = 13;
  original.pendingFontIndex = 5;

  const ReaderDrawerState restored = original;
  EXPECT_EQ(restored.tab, ReaderDrawerTab::Location);
  EXPECT_EQ(restored.pane, ReaderDrawerPane::EnumOptions);
  EXPECT_EQ(restored.selectedIndex, 17);
  EXPECT_EQ(restored.rootTopIndex, (std::array<int16_t, READER_DRAWER_TAB_COUNT>{2, 4, 6, 8, 10}));
  EXPECT_EQ(restored.paneTopIndex, 13);
  EXPECT_EQ(restored.pendingFontIndex, 5);
}

TEST(ReaderDrawerModel, ResumeRestoresScrollToTheActiveRootOrPane) {
  ReaderDrawerState root;
  root.tab = ReaderDrawerTab::Settings;
  root.pane = ReaderDrawerPane::Root;
  restoreReaderDrawerScroll(root, 7);
  EXPECT_EQ(root.rootTopIndex[static_cast<size_t>(ReaderDrawerTab::Settings)], 7);
  EXPECT_EQ(root.paneTopIndex, 0);

  ReaderDrawerState pane;
  pane.tab = ReaderDrawerTab::Location;
  pane.pane = ReaderDrawerPane::EnumOptions;
  restoreReaderDrawerScroll(pane, 11);
  EXPECT_EQ(pane.paneTopIndex, 11);
  EXPECT_EQ(pane.rootTopIndex[static_cast<size_t>(ReaderDrawerTab::Location)], 0);
}

TEST(ReaderDrawerModel, CatalogOrderAndConditionalRowsMatchTouchDesign) {
  const ReaderDrawerCatalog minimal = makeReaderDrawerCatalog({});
  const auto& font = minimal[static_cast<size_t>(ReaderDrawerTab::Font)];
#if CROSSINK_SCALABLE_FONTS
  constexpr int publisherFontRow = 1;
#else
  constexpr int publisherFontRow = 0;
#endif
#if FREEINK_DEVICE_EEGO_A4
  constexpr int extraToneRow = 1;
  EXPECT_EQ(font.items[5 + publisherFontRow], ReaderDrawerCatalogItem::TwoToneTextAa);
#else
  constexpr int extraToneRow = 0;
#endif
  EXPECT_EQ(font.count, 9 + publisherFontRow + extraToneRow);
  EXPECT_EQ(font.items[0], ReaderDrawerCatalogItem::ReaderFont);
  EXPECT_EQ(font.items[2 + publisherFontRow], ReaderDrawerCatalogItem::Spacing);
  EXPECT_EQ(font.items[3 + publisherFontRow], ReaderDrawerCatalogItem::AutoFitLineSpacing);
  EXPECT_EQ(font.items[4 + publisherFontRow], ReaderDrawerCatalogItem::TextAa);
  EXPECT_EQ(font.items[5 + publisherFontRow + extraToneRow], ReaderDrawerCatalogItem::TextDarkness);
  EXPECT_EQ(font.items[6 + publisherFontRow + extraToneRow], ReaderDrawerCatalogItem::Focus);
  EXPECT_EQ(font.items[7 + publisherFontRow + extraToneRow], ReaderDrawerCatalogItem::GuideDots);
  EXPECT_EQ(font.items[8 + publisherFontRow + extraToneRow], ReaderDrawerCatalogItem::RuledLines);

  const auto& layout = minimal[static_cast<size_t>(ReaderDrawerTab::Layout)];
  EXPECT_EQ(layout.count, 9);
  EXPECT_EQ(layout.items[0], ReaderDrawerCatalogItem::Margins);
  EXPECT_EQ(layout.items[3], ReaderDrawerCatalogItem::Images);
  EXPECT_EQ(layout.items[4], ReaderDrawerCatalogItem::Hyphenation);

  const auto& minimalMore = minimal[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(minimalMore.count, 4);
  EXPECT_EQ(minimalMore.items[0], ReaderDrawerCatalogItem::SelectChapter);
  EXPECT_EQ(minimalMore.items[2], ReaderDrawerCatalogItem::SearchBook);
  EXPECT_EQ(minimalMore.items[3], ReaderDrawerCatalogItem::AutoPageTurn);

  ReaderDrawerAvailability stableAvailable{};
  stableAvailable.hasStablePageNumbers = true;
  const ReaderDrawerCatalog stableCatalog = makeReaderDrawerCatalog(stableAvailable);
  const auto& stableMore = stableCatalog[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(stableMore.count, 5);
  EXPECT_EQ(stableMore.items[1], ReaderDrawerCatalogItem::GoToPercent);
  EXPECT_EQ(stableMore.items[2], ReaderDrawerCatalogItem::GoToStablePage);

  const auto& minimalLocation = minimal[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(minimalLocation.count, 4);
  EXPECT_EQ(minimalLocation.items[0], ReaderDrawerCatalogItem::BookmarkToggle);
  EXPECT_EQ(minimalLocation.items[3], ReaderDrawerCatalogItem::DisplayQr);

  const ReaderDrawerCatalog complete = makeReaderDrawerCatalog({true, true, true, true, true, true});
  const auto& more = complete[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(more.count, 8);
  EXPECT_EQ(more.items[0], ReaderDrawerCatalogItem::Lookup);
  EXPECT_EQ(more.items[1], ReaderDrawerCatalogItem::LookupHistory);
  EXPECT_EQ(more.items[2], ReaderDrawerCatalogItem::SelectChapter);
  EXPECT_EQ(more.items[3], ReaderDrawerCatalogItem::GoToPercent);
  EXPECT_EQ(more.items[4], ReaderDrawerCatalogItem::GoToStablePage);
  EXPECT_EQ(more.items[5], ReaderDrawerCatalogItem::SearchBook);
  EXPECT_EQ(more.items[6], ReaderDrawerCatalogItem::AutoPageTurn);

  const auto& location = complete[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(location.count, 7);
  EXPECT_EQ(location.items[0], ReaderDrawerCatalogItem::BookmarkToggle);
  EXPECT_EQ(location.items[1], ReaderDrawerCatalogItem::ViewBookmarks);
  EXPECT_EQ(location.items[2], ReaderDrawerCatalogItem::DeleteBookmarks);
  EXPECT_EQ(location.items[3], ReaderDrawerCatalogItem::SaveClipping);
  EXPECT_EQ(location.items[4], ReaderDrawerCatalogItem::ViewClippings);
  EXPECT_EQ(location.items[5], ReaderDrawerCatalogItem::Screenshot);
  EXPECT_EQ(location.items[6], ReaderDrawerCatalogItem::DisplayQr);

  const auto& settings = complete[static_cast<size_t>(ReaderDrawerTab::Settings)];
  EXPECT_EQ(settings.count, 11);
  EXPECT_EQ(settings.items[0], ReaderDrawerCatalogItem::StatusBar);
  EXPECT_EQ(settings.items[1], ReaderDrawerCatalogItem::Controls);
  EXPECT_EQ(settings.items[6], ReaderDrawerCatalogItem::TrackBookStats);
  EXPECT_EQ(settings.items[7], ReaderDrawerCatalogItem::ResetReadingPace);
  EXPECT_EQ(settings.items[10], ReaderDrawerCatalogItem::ResetBookReaderSettings);
}

TEST(ReaderDrawerModel, IndexingChoiceOnlyAvailableWithoutPsram) {
  ReaderDrawerAvailability available{};
  for (const bool canSelect : {false, true}) {
    available.fullSectionIndexingAvailable = canSelect;
    const auto catalog = makeReaderDrawerCatalog(available);
    const auto& settings = catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
    bool found = false;
    for (size_t i = 0; i < settings.count; ++i) {
      found |= settings.items[i] == ReaderDrawerCatalogItem::IndexingMethod;
    }
    EXPECT_EQ(found, canSelect);
  }
}

TEST(ReaderDrawerModel, StatsRowsFollowGlobalAndBookTrackingChoices) {
  ReaderDrawerAvailability available{};
  available.buttonDevice = true;
  available.bookStatsEnabled = false;
  auto catalog = makeReaderDrawerCatalog(available);
  EXPECT_EQ(catalog[static_cast<size_t>(ReaderDrawerTab::More)].count, 4);
  const auto& settings = catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
  EXPECT_EQ(settings.items[6], ReaderDrawerCatalogItem::TrackBookStats);
  EXPECT_EQ(settings.items[settings.count - 1], ReaderDrawerCatalogItem::ResetBookReaderSettings);

  available.globalStatsEnabled = false;
  catalog = makeReaderDrawerCatalog(available);
  const auto& globalOffSettings = catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
  for (uint8_t i = 0; i < globalOffSettings.count; ++i) {
    EXPECT_NE(globalOffSettings.items[i], ReaderDrawerCatalogItem::TrackBookStats);
    EXPECT_NE(globalOffSettings.items[i], ReaderDrawerCatalogItem::DeleteStats);
  }
}

TEST(ReaderDrawerModel, PromotionAppearsAfterResetOnlyWhenTheBookHasOverrides) {
  for (const bool buttonDevice : {false, true}) {
    ReaderDrawerAvailability available{};
    available.buttonDevice = buttonDevice;
    available.showReadingPaceReset = true;
    const auto inherited = makeReaderDrawerCatalog(available)[static_cast<size_t>(ReaderDrawerTab::Settings)];
    ASSERT_GT(inherited.count, 0);
    EXPECT_EQ(inherited.items[inherited.count - 1], ReaderDrawerCatalogItem::ResetBookReaderSettings);

    available.hasBookReaderOverrides = true;
    const auto customized = makeReaderDrawerCatalog(available)[static_cast<size_t>(ReaderDrawerTab::Settings)];
    ASSERT_EQ(customized.count, inherited.count + 1);
    EXPECT_EQ(customized.items[customized.count - 2], ReaderDrawerCatalogItem::ResetBookReaderSettings);
    EXPECT_EQ(customized.items[customized.count - 1], ReaderDrawerCatalogItem::SetBookReaderSettingsAsDefault);
  }
}

TEST(ReaderDrawerModel, ButtonDevicesRestoreStatsAndTransfersInTheirTabs) {
  ReaderDrawerAvailability available{};
  available.buttonDevice = true;
  const ReaderDrawerCatalog catalog = makeReaderDrawerCatalog(available);
  const auto& more = catalog[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(more.count, 5);
  EXPECT_EQ(more.items[4], ReaderDrawerCatalogItem::ReadingStats);

  const auto& location = catalog[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(location.count, 7);
  EXPECT_EQ(location.items[2], ReaderDrawerCatalogItem::SyncProgress);
  EXPECT_EQ(location.items[3], ReaderDrawerCatalogItem::NearbyPositionSync);
  EXPECT_EQ(location.items[4], ReaderDrawerCatalogItem::SendNearbyBook);
  EXPECT_EQ(location.items[5], ReaderDrawerCatalogItem::Screenshot);
  EXPECT_EQ(location.items[6], ReaderDrawerCatalogItem::DisplayQr);

  available.hasBookmarks = true;
  available.hasClippings = true;
  const ReaderDrawerCatalog fullCatalog = makeReaderDrawerCatalog(available);
  const auto& fullLocation = fullCatalog[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(fullLocation.count, 10);
  EXPECT_EQ(fullLocation.items[5], ReaderDrawerCatalogItem::SyncProgress);
}

TEST(ReaderDrawerModel, ChangeMaskSeparatesPreviewRelayoutAndOrientation) {
  const auto mask =
      ReaderSettingsChangeMask::Preview | ReaderSettingsChangeMask::Relayout | ReaderSettingsChangeMask::Orientation;
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Preview));
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Relayout));
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Orientation));
  EXPECT_FALSE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::NonLayout));
}

TEST(FrontlightPanelModel, ChoosesCurrentThenLastThenDeviceStats) {
  EXPECT_EQ(chooseFrontlightBookSource(true, true, true), FrontlightBookSource::CurrentBook);
  EXPECT_EQ(chooseFrontlightBookSource(false, false, true), FrontlightBookSource::LastBook);
  EXPECT_EQ(chooseFrontlightBookSource(true, false, true), FrontlightBookSource::LastBook);
  EXPECT_EQ(chooseFrontlightBookSource(false, false, false), FrontlightBookSource::DeviceOnly);
}

TEST(FrontlightPanelModel, ActiveReaderBookRequiresReaderAndExistingBook) {
  EXPECT_TRUE(hasFrontlightActiveReaderBook(true, true));
  EXPECT_FALSE(hasFrontlightActiveReaderBook(false, true));
  EXPECT_FALSE(hasFrontlightActiveReaderBook(true, false));
}

TEST(FrontlightPanelModel, ReaderDetailsRequireAnOpenReaderWithoutFrontlight) {
  EXPECT_TRUE(shouldShowReaderDetails(false, true));
  EXPECT_FALSE(shouldShowReaderDetails(true, true));
  EXPECT_FALSE(shouldShowReaderDetails(false, false));
  EXPECT_FALSE(shouldShowReaderDetails(true, false));
}

TEST(FrontlightPanelModel, ReaderTopDrawerRequiresTouchAndUsefulContent) {
  EXPECT_FALSE(supportsReaderTopDrawer(false, true, true));
  EXPECT_FALSE(supportsReaderTopDrawer(false, true, false));
  EXPECT_FALSE(supportsReaderTopDrawer(false, false, true));
  EXPECT_TRUE(supportsReaderTopDrawer(true, true, false));
  EXPECT_TRUE(supportsReaderTopDrawer(true, true, true));
  // A touch device with a Home key but no light must not expose brightness
  // controls from Home/Settings. The Home key does not decide drawer content.
  EXPECT_FALSE(supportsReaderTopDrawer(true, false, false));
  EXPECT_TRUE(supportsReaderTopDrawer(true, false, true));
}

TEST(ReaderDrawerModel, PercentStepsDoNotBecomeSettingsChanges) {
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::Spacing));
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::Margins));
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::AutoPageTurn));
  EXPECT_FALSE(readerDrawerStepChangesSettings(ReaderDrawerPane::Percent));
  EXPECT_TRUE(readerDrawerSliderPreviewsText(ReaderDrawerPane::Spacing));
  EXPECT_TRUE(readerDrawerSliderPreviewsText(ReaderDrawerPane::Margins));
  EXPECT_FALSE(readerDrawerSliderPreviewsText(ReaderDrawerPane::AutoPageTurn));
  EXPECT_FALSE(readerDrawerSliderPreviewsText(ReaderDrawerPane::Percent));
  EXPECT_FALSE(readerDrawerSliderPreviewsText(ReaderDrawerPane::StablePage));
}

TEST(ReaderDrawerModel, AntiAliasingOnlyRunsWhenTheReaderPreviewWasRedrawn) {
  EXPECT_TRUE(shouldRenderReaderDrawerAntiAliasing(true, true, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(false, true, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(true, false, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(true, true, false));
}

TEST(ReaderDrawerModel, TouchModeDoesNotRenderPhysicalButtonFocus) {
  EXPECT_FALSE(isReaderDrawerRowFocused(false, 0, 0));
  EXPECT_EQ(readerDrawerFocusedWindowIndex(false, 7, 5), -1);

  EXPECT_TRUE(isReaderDrawerRowFocused(true, 0, 0));
  EXPECT_FALSE(isReaderDrawerRowFocused(true, 0, 1));
  EXPECT_EQ(readerDrawerFocusedWindowIndex(true, 7, 5), 2);
}

TEST(ReaderDrawerModel, RootRowsUseStandardDrawerCadence) { EXPECT_EQ(readerDrawerVisibleRows(260, 52, 8), 4); }

TEST(ReaderDrawerModel, LandscapeRootHeightReservesFourRealRows) {
  EXPECT_EQ(readerDrawerListHeightForRows(4, 52, 8), 232);
}

TEST(ReaderDrawerModel, TallLandscapeSheetCoversDualSlidersAndTheKeypadPanes) {
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Spacing));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Margins));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Percent));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::StablePage));
  EXPECT_FALSE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Root));
  EXPECT_FALSE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::AutoPageTurn));
}

TEST(ReaderDrawerModel, DirtyPreviewCanReplaceAStaleExternalBackdrop) {
  EXPECT_FALSE(readerDrawerNeedsExternalBackdrop(true, true, false));
  EXPECT_FALSE(readerDrawerNeedsExternalBackdrop(true, false, true));
  EXPECT_TRUE(readerDrawerNeedsExternalBackdrop(false, true, true));
  EXPECT_TRUE(readerDrawerNeedsExternalBackdrop(true, false, false));
}

TEST(PendingOverlayResume, ConsumptionIsOneShot) {
  PendingOverlayResume stored;
  stored.origin = PendingOverlayOrigin::Reader;
  stored.overlay = PendingOverlayType::FrontlightDrawer;
  stored.selectedIndex = 3;
  stored.bookPath = "/books/test.epub";
  stored.readerOrientation = 0;
  stored.preserveReaderOrientation = true;

  PendingOverlayResume consumed;
  EXPECT_TRUE(consumePendingOverlayResumeOnce(stored, consumed));
  EXPECT_FALSE(stored.valid());
  EXPECT_EQ(consumed.origin, PendingOverlayOrigin::Reader);
  EXPECT_EQ(consumed.overlay, PendingOverlayType::FrontlightDrawer);
  EXPECT_EQ(consumed.selectedIndex, 3);
  EXPECT_EQ(consumed.bookPath, "/books/test.epub");
  EXPECT_EQ(consumed.readerOrientation, 0);
  EXPECT_TRUE(consumed.preserveReaderOrientation);

  PendingOverlayResume second;
  EXPECT_FALSE(consumePendingOverlayResumeOnce(stored, second));
}

TEST(ReaderDrawerModel, SamplePreviewCoversLiveTextSettingsOnly) {
  using Pane = ReaderDrawerPane;
  using Tab = ReaderDrawerTab;
  using Row = ReaderDrawerCatalogItem;
  EXPECT_TRUE(readerDrawerShowsSamplePreview(Pane::Root, Tab::Font, Row::FontSize));
  for (const auto pane : {Pane::ReaderFont, Pane::FontFamily, Pane::Spacing, Pane::Margins})
    EXPECT_TRUE(readerDrawerShowsSamplePreview(pane, Tab::Layout, Row::FontSize));
  for (const auto row : {Row::FontSize, Row::Alignment, Row::RuledLines})
    EXPECT_TRUE(readerDrawerShowsSamplePreview(Pane::EnumOptions, Tab::Layout, row));
  for (const auto tab : {Tab::Layout, Tab::More, Tab::Location, Tab::Settings})
    EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::Root, tab, Row::FontSize));
  for (const auto row : {Row::Orientation, Row::DictionaryFontFamily, Row::DictionaryFontSize, Row::Images})
    EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::EnumOptions, Tab::Layout, row));
  EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::DictionaryFont, Tab::Font, Row::FontSize));
}

TEST(PendingOverlayResume, FileBrowserReturnPreservesLargeListPosition) {
  PendingOverlayResume stored;
  stored.origin = PendingOverlayOrigin::FileBrowser;
  EXPECT_FALSE(stored.valid());
  stored.fileBrowserPath = "/books";
  stored.selectedIndex = 40000;
  stored.scrollPosition = 39990;

  PendingOverlayResume consumed;
  ASSERT_TRUE(consumePendingOverlayResumeOnce(stored, consumed));
  EXPECT_EQ(consumed.fileBrowserPath, "/books");
  EXPECT_EQ(consumed.selectedIndex, 40000);
  EXPECT_EQ(consumed.scrollPosition, 39990);
  EXPECT_FALSE(stored.valid());
  EXPECT_TRUE(stored.fileBrowserPath.empty());
}

TEST(ReaderDrawerModel, LandscapePreviewPanesPlaceSamplePreviewBesideControls) {
  EXPECT_TRUE(readerDrawerSamplePreviewBesideControls(true));
  EXPECT_FALSE(readerDrawerSamplePreviewBesideControls(false));
}

TEST(ReaderDrawerModelTest, CharacterSpacingReservesPreviewAndUsesSliderInput) {
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::CharacterSpacing));
  EXPECT_TRUE(readerDrawerShowsSamplePreview(ReaderDrawerPane::CharacterSpacing, ReaderDrawerTab::Font,
                                             ReaderDrawerCatalogItem::CharacterSpacing));
  EXPECT_TRUE(readerDrawerSliderPreviewsText(ReaderDrawerPane::CharacterSpacing));
}

TEST(ReaderDrawerModel, AutoPageTurnOffKeepsEveryExistingIntervalSelectable) {
  using namespace autoPageTurnInterval;
  EXPECT_EQ(slotFor(0), 0);
  EXPECT_EQ(secondsFor(0), 0);
  EXPECT_EQ(secondsFor(-1), 0);
  EXPECT_EQ(secondsFor(1), MIN_SECONDS);
  EXPECT_EQ(secondsFor(slotFor(MIN_SECONDS) - 1), 0);
  for (uint16_t seconds = MIN_SECONDS; seconds <= MAX_SECONDS; ++seconds) {
    EXPECT_GT(slotFor(seconds), 0);
    EXPECT_EQ(secondsFor(slotFor(seconds)), seconds);
  }
  EXPECT_EQ(secondsFor(LAST_SLOT), MAX_SECONDS);
  EXPECT_EQ(secondsFor(LAST_SLOT + 1), MAX_SECONDS);
}

TEST(AutoPageTurnDwell, GivesAnInProgressGestureAndItsReleasePriorityOverTheTimer) {
  constexpr unsigned long interval = 5000;
  AutoPageTurnDwell dwell;
  dwell.noteTouch(1000);
  EXPECT_FALSE(dwell.isDue(6099, interval, 1000, 1100));
  EXPECT_TRUE(dwell.isDue(6100, interval, 1000, 1100));

  // The auto deadline hits between the beginning and end of a right swipe.
  dwell.noteTouch(6050);
  dwell.noteTouch(6100);
  EXPECT_FALSE(dwell.isDue(6100, interval, 1000, 1100));
  dwell.noteTouch(6200);

  // Even an unrecognized release does not produce an immediate auto turn.
  EXPECT_FALSE(dwell.isDue(11199, interval, 1000, 1100));
  EXPECT_TRUE(dwell.isDue(11200, interval, 1000, 1100));
  // A manual turn and the subsequent repaint can move the deadline further.
  EXPECT_FALSE(dwell.isDue(11549, interval, 6200, 6550));
  EXPECT_TRUE(dwell.isDue(11550, interval, 6200, 6550));
}

TEST(AutoPageTurnDwell, SurvivesMillisWraparound) {
  constexpr auto beforeWrap = ~0UL - 50;
  AutoPageTurnDwell dwell;
  dwell.noteTouch(beforeWrap);
  EXPECT_FALSE(dwell.isDue(48, 100, beforeWrap - 100, beforeWrap - 100));
  EXPECT_TRUE(dwell.isDue(49, 100, beforeWrap - 100, beforeWrap - 100));
}

TEST(TxtLineSpacingFit, FitsOnlyFullPagesWithSmallPositiveGap) {
  using txt_line_spacing::gap;
  EXPECT_EQ(gap(601, 588, 20, 25, true), 13);
  EXPECT_EQ(gap(601, 588, 20, 25, false), 0);  // EOF or short chunk
  EXPECT_EQ(gap(601, 561, 20, 25, true), 0);   // at least another row of space
  EXPECT_EQ(gap(601, 601, 20, 25, true), 0);
  EXPECT_EQ(gap(601, 605, 20, 25, true), 0);  // ink already reaches the footer
  EXPECT_EQ(gap(601, 588, 20, 1, true), 0);
}

TEST(TxtLineSpacingFit, DistributesRemainderWithoutMovingTheFirstLineOrGrowingLastRow) {
  using txt_line_spacing::extraAfter;
  EXPECT_EQ(extraAfter(0, 4, 8), 2);
  EXPECT_EQ(extraAfter(1, 4, 8), 3);
  EXPECT_EQ(extraAfter(2, 4, 8), 3);
  EXPECT_EQ(extraAfter(3, 4, 8), 0);
}

TEST(ReaderDrawerModel, TransientPreviewHidesBookSearch) {
  ReaderDrawerAvailability available{};
  available.canSearchBook = false;
  const auto catalog = makeReaderDrawerCatalog(available);
  const auto& more = catalog[static_cast<size_t>(ReaderDrawerTab::More)];
  for (size_t i = 0; i < more.count; ++i) EXPECT_NE(more.items[i], ReaderDrawerCatalogItem::SearchBook);
}

TEST(ReaderDrawerModel, ZoomImageAppearsFirstOnlyForZoomableVisiblePages) {
  for (const bool buttonDevice : {false, true}) {
    ReaderDrawerAvailability available{};
    available.buttonDevice = buttonDevice;
    available.hasDictionary = true;
    available.hasFootnotes = true;
    available.hasStablePageNumbers = true;
    const auto tab = static_cast<size_t>(ReaderDrawerTab::More);
    const auto textPage = makeReaderDrawerCatalog(available)[tab];
    for (size_t i = 0; i < textPage.count; ++i) EXPECT_NE(textPage.items[i], ReaderDrawerCatalogItem::ZoomImage);

    available.canZoomImage = true;
    const auto imagePage = makeReaderDrawerCatalog(available)[tab];
    ASSERT_EQ(imagePage.count, textPage.count + 1);
    EXPECT_EQ(imagePage.items[0], ReaderDrawerCatalogItem::ZoomImage);
    for (size_t i = 0; i < textPage.count; ++i) EXPECT_EQ(imagePage.items[i + 1], textPage.items[i]);

    available.canZoomImage = false;
    const auto nextPage = makeReaderDrawerCatalog(available)[tab];
    EXPECT_EQ(nextPage.count, textPage.count);
    EXPECT_EQ(nextPage.items, textPage.items);
  }
}
