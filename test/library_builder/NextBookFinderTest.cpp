#include <gtest/gtest.h>

#include "CrossPointSettings.h"
#include "HalStorage.h"
#include "NextBookFinder.h"

namespace {
class NextBookFinderTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    SETTINGS.showHiddenFiles = false;
  }
};

TEST_F(NextBookFinderTest, RootReportsAreNotSuggestedEvenWhenHiddenFilesAreShown) {
  fake::add("/!current.epub");
  fake::add("/.hidden.txt");
  fake::add("/My CLIPPINGS.txt");
  fake::add("/Crash_Report.txt");
  fake::add("/next.epub");

  EXPECT_EQ(NextBookFinder::findNextBooks("/!current.epub", 4), (std::vector<std::string>{"next.epub"}));
  SETTINGS.showHiddenFiles = true;
  EXPECT_EQ(NextBookFinder::findNextBooks("/!current.epub", 4), (std::vector<std::string>{".hidden.txt", "next.epub"}));
}

TEST_F(NextBookFinderTest, NestedNamesRemainEligibleUnlessInsideARootResourceDirectory) {
  fake::add("/books/fonts/!current.epub");
  fake::add("/books/fonts/My Clippings.txt");
  fake::add("/books/fonts/crash_report.txt");
  fake::add("/FoNtS/!current.epub");
  fake::add("/FoNtS/license.txt");

  EXPECT_EQ(NextBookFinder::findNextBooks("/books/fonts/!current.epub", 4),
            (std::vector<std::string>{"My Clippings.txt", "crash_report.txt"}));
  EXPECT_TRUE(NextBookFinder::findNextBooks("/FoNtS/!current.epub", 4).empty());
  EXPECT_EQ(fake::directoryOpensByPath["/FoNtS"], 0u);
}
}  // namespace
