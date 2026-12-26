#include <Epub/FootnoteEntry.h>
#include <Epub/PageCountEstimator.h>
#include <Epub/blocks/ImageBlock.h>
#include <Epub/blocks/TextBlock.h>
#include <Epub/converters/ImageDimsProbe.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#define class struct
#define private public
#include <Epub/Page.h>

#include "Epub/parsers/ChapterHtmlSlimParser.h"
#undef private
#undef class

#include <Epub.h>
#include <Epub/image/OptimizerFormat.h>
#include <MemoryBudget.h>

namespace {

TEST(ParagraphIndentTest, DoesNotInventIndentWithoutSourceCss) {
  ParsedText paragraph;
  EXPECT_EQ(paragraph.resolveFirstLineIndent(true, 480), 0);
}

class ChapterHtmlSlimParserTest : public ::testing::TestWithParam<const char*> {
 protected:
  std::string filepath = "unused.xhtml";
  Epub epub;
  GfxRenderer renderer;
  CssParser cssParser{"/tmp"};
  ChapterHtmlSlimParser parser{epub,  filepath, renderer, 0,  1.0f, false, false, 0, 480, 800,     false,
                               false, false,    0,        {}, true, "",    "",    0, {},  nullptr, &cssParser};
  std::array<ChapterHtmlSlimParser::StyleStackEntry, ChapterHtmlSlimParser::MAX_INLINE_STYLE_DEPTH> inlineStyles{};
  std::array<BlockStyle, ChapterHtmlSlimParser::MAX_BLOCK_STYLE_DEPTH> blockStyles{};

  void SetUp() override {
    Storage.files.clear();
    Storage.failNextSeekOnReadOpen = false;
    GfxRenderer::loanActive = false;
    GfxRenderer::fileProbeHadLoan = false;
    MemoryBudget::imageAllowed = true;
    parser.currentTextBlock = std::make_unique<ParsedText>(false);
    parser.inlineStyleBuf_ = inlineStyles.data();
    parser.blockStyleBuf_ = blockStyles.data();
    parser.blockStyleCount_ = 1;
  }

  struct TableCellInput {
    const char* text;
    const char* colSpan;
    bool header;
  };

  void appendTableCell(const TableCellInput& cell) {
    const char* attributes[] = {"colspan", cell.colSpan, nullptr};
    const char* tag = cell.header ? "th" : "td";
    ChapterHtmlSlimParser::startElement(&parser, tag, cell.colSpan ? attributes : nullptr);
    ChapterHtmlSlimParser::characterData(&parser, cell.text, std::strlen(cell.text));
    ChapterHtmlSlimParser::endElement(&parser, tag);
  }

  void parseMixedColspanTable(const bool streaming, const bool addRaggedRow = false) {
    static constexpr const char* longText = "abcdefghij klmnopqrst uvwxyzabcd efghijklmn";
    static constexpr TableCellInput firstRow[] = {{longText, "2", true},
                                                  {"v1", nullptr, false},
                                                  {"v2", nullptr, false},
                                                  {"v3", nullptr, false},
                                                  {"v4", nullptr, false}};
    static constexpr TableCellInput secondRow[] = {{longText, nullptr, true}, {"v1", nullptr, true},
                                                   {"v2", nullptr, false},    {"v3", nullptr, false},
                                                   {"v4", nullptr, false},    {"v5", nullptr, false}};
    static constexpr TableCellInput raggedRow[] = {
        {"r1", nullptr, false}, {"r2", nullptr, false}, {"r3", nullptr, false}};

    renderer.textAdvancePerChar = 4;
    ChapterHtmlSlimParser::startElement(&parser, "table", nullptr);
    ASSERT_NE(parser.currentTableBuffer, nullptr);
    parser.currentTableBuffer->streaming = streaming;
    parser.currentTableBuffer->columnPlan.count = 6;
    parser.currentTableBuffer->columnPlan.ends = {50, 100, 180, 260, 360, 480, 0, 0};
    auto appendRow = [&](const TableCellInput* cells, const size_t count) {
      ChapterHtmlSlimParser::startElement(&parser, "tr", nullptr);
      for (size_t i = 0; i < count; ++i) appendTableCell(cells[i]);
      ChapterHtmlSlimParser::endElement(&parser, "tr");
    };
    appendRow(firstRow, std::size(firstRow));
    appendRow(secondRow, std::size(secondRow));
    if (addRaggedRow) appendRow(raggedRow, std::size(raggedRow));
    ChapterHtmlSlimParser::endElement(&parser, "table");
  }

  std::vector<const PageTableFragment*> tableFragments() const {
    std::vector<const PageTableFragment*> fragments;
    if (!parser.currentPage) return fragments;
    for (const auto& element : parser.currentPage->elements) {
      if (element->getTag() == TAG_PageTableFragment) {
        fragments.push_back(static_cast<const PageTableFragment*>(element.get()));
      }
    }
    return fragments;
  }

  void expectWordAcrossLayoutThreshold(const std::string& first, const std::string& second) {
    // Stay just below the byte limit with complete words, then cross it mid-word.
    const size_t prefixBytes = parser.textRunBytesBeforeLayoutLimit() - 1;
    std::string prefix;
    for (size_t remaining = prefixBytes; remaining > 0;) {
      const size_t count = std::min(remaining, size_t{100});
      prefix += std::string(count, 'x') + " ";
      remaining -= count;
    }
    ChapterHtmlSlimParser::characterData(&parser, prefix.data(), prefix.size());
    ASSERT_EQ(parser.currentTextRunBytes, prefixBytes);
    ChapterHtmlSlimParser::characterData(&parser, first.data(), first.size());
    EXPECT_EQ(std::string(parser.partWordBuffer(), parser.partWordBufferIndex), first);
    const std::string tail = second + " ";
    ChapterHtmlSlimParser::characterData(&parser, tail.data(), tail.size());
    const auto& words = parser.currentTextBlock->words;
    EXPECT_EQ(std::count(words.begin(), words.end(), first + second), 1);
    EXPECT_EQ(std::count(words.begin(), words.end(), first), 0);
    EXPECT_EQ(std::count(words.begin(), words.end(), second), 0);
    EXPECT_EQ(parser.partWordBufferIndex, 0);
    EXPECT_FALSE(parser.lowMemoryAbort);
  }

  void expectChapterFigureLayout(CssTextAlign alignment, uint16_t imageHeight = 6, bool blockDisplay = false) {
    parser.paragraphAlignment = static_cast<uint8_t>(alignment);
    cssParser.rulesBySelector_["figure.inline_group"] =
        CssParser::parseInlineStyle("margin-top: 0.5em; margin-bottom: 3em; text-align: center");
    epub.optimizerImageAvailable = true;
    epub.optimizerImageWidth = 115;
    epub.optimizerImageHeight = imageHeight;
    const XML_Char* figureAttributes[] = {"class", "inline_group", nullptr};
    const XML_Char* imageAttributes[] = {"src", "ornament.jpg", "style", blockDisplay ? "display: block" : "", nullptr};

    ChapterHtmlSlimParser::startElement(&parser, "h1", nullptr);
    ChapterHtmlSlimParser::characterData(&parser, "1", 1);
    ChapterHtmlSlimParser::endElement(&parser, "h1");
    ChapterHtmlSlimParser::startElement(&parser, "figure", figureAttributes);
    const auto figureStyle = parser.currentTextBlock->getBlockStyle();
    EXPECT_EQ(figureStyle.alignment, CssTextAlign::Center);
    EXPECT_EQ(figureStyle.marginTop, 6);
    EXPECT_EQ(figureStyle.marginBottom, 0);  // Applied when the figure closes.
    ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
    ChapterHtmlSlimParser::endElement(&parser, "figure");
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment,
              alignment == CssTextAlign::None ? CssTextAlign::Justify : alignment);
    ChapterHtmlSlimParser::characterData(&parser, "Date", 4);
    parser.flushPartWordBuffer();
    parser.makePages();

    ASSERT_NE(parser.currentPage, nullptr);
    ASSERT_EQ(parser.currentPage->elements.size(), 3u);
    ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
    ASSERT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
    ASSERT_EQ(parser.currentPage->elements[2]->getTag(), TAG_PageLine);
    const auto& heading = static_cast<const PageLine&>(*parser.currentPage->elements[0]);
    const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements[1]);
    const auto& following = static_cast<const PageLine&>(*parser.currentPage->elements[2]);
    EXPECT_EQ(heading.getBlock()->wordCount(), 1u);
    EXPECT_EQ(image.xPos, (parser.viewportWidth - 115) / 2);
    EXPECT_GE(image.yPos, heading.yPos + renderer.getLineHeight(0) + 6);
    EXPECT_EQ(following.yPos, image.yPos + imageHeight + 36);
    EXPECT_EQ(parser.currentPageNextY, following.yPos + renderer.getLineHeight(0));
    EXPECT_EQ(following.getBlock()->wordCount(), 1u);
    EXPECT_TRUE(parser.pendingInlineImages.empty());
    EXPECT_EQ(parser.blockStyleCount_, 2u);  // Root and following paragraph only.
  }

  void expectNestedFigureClosingSpacing() {
    cssParser.rulesBySelector_["div"] = CssParser::parseInlineStyle("margin-top: 10px; margin-bottom: 12px");
    cssParser.rulesBySelector_["figure"] = CssParser::parseInlineStyle("margin-top: 6px; margin-bottom: 36px");
    epub.optimizerImageAvailable = true;
    epub.optimizerImageWidth = 115;
    epub.optimizerImageHeight = 60;
    const XML_Char* attributes[] = {"src", "art.jpg", nullptr};
    ChapterHtmlSlimParser::startElement(&parser, "div", nullptr);
    ChapterHtmlSlimParser::startElement(&parser, "figure", nullptr);
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
    ChapterHtmlSlimParser::endElement(&parser, "figure");
    ChapterHtmlSlimParser::endElement(&parser, "div");
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    ChapterHtmlSlimParser::characterData(&parser, "After", 5);
    parser.flushPartWordBuffer();
    parser.makePages();
    ASSERT_NE(parser.currentPage, nullptr);
    ASSERT_EQ(parser.currentPage->elements.size(), 2u);
    EXPECT_EQ(parser.currentPage->elements[0]->yPos, 10);
    EXPECT_EQ(parser.currentPage->elements[1]->yPos, 118);
    EXPECT_EQ(parser.currentPageNextY, 118 + renderer.getLineHeight(0));
  }

  void expectHeadingSpacing(bool decorated, bool sized, bool extraSpacing) {
    renderer.scalableBaseSize = sized ? 12 : 0;
    parser.extraParagraphSpacing = extraSpacing;
    // Structure and spacing from #913; no book text needed.
    const XML_Char* wrapper[] = {"style",
                                 decorated ? "margin:1em auto 1.5em auto;padding:0.3em 1em;background-color:#1A1A1A;"
                                             "border-top:2px solid;border-bottom:2px solid"
                                           : "margin:1em auto 1.5em auto;padding:0.3em 1em",
                                 nullptr};
    const XML_Char* heading[] = {"style", "margin:0.1em 0", nullptr};
    ChapterHtmlSlimParser::startElement(&parser, "div", wrapper);
    const int wrapperBottom = parser.blockStyleBuf_[parser.blockStyleCount_ - 1].bottomInset();
    ChapterHtmlSlimParser::startElement(&parser, "h2", heading);
    ChapterHtmlSlimParser::characterData(&parser, "Chapter", 7);
    ChapterHtmlSlimParser::endElement(&parser, "h2");
    ChapterHtmlSlimParser::endElement(&parser, "div");
    for (const char* word : {"First", "Second", "Third"}) {
      ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
      ChapterHtmlSlimParser::characterData(&parser, word, std::strlen(word));
      ChapterHtmlSlimParser::endElement(&parser, "p");
    }
    parser.makePages();
    ASSERT_TRUE(parser.currentPage);
    std::vector<int> positions;
    for (const auto& element : parser.currentPage->elements) {
      if (element->getTag() == TAG_PageLine) positions.push_back(element->yPos);
    }
    ASSERT_EQ(positions.size(), 4u);
    const int lineHeight = renderer.getLineHeight(0);
    EXPECT_GE(positions[1] - positions[0], lineHeight + wrapperBottom);
    const int paragraphStep = lineHeight + (extraSpacing ? lineHeight / 2 : 0);
    EXPECT_EQ(positions[2] - positions[1], paragraphStep);
    EXPECT_EQ(positions[3] - positions[2], paragraphStep);
  }

  BlockStyle parseParagraph(const char* className) {
    const XML_Char* attributes[] = {"class", className, nullptr};
    ChapterHtmlSlimParser::startElement(&parser, "p", attributes);
    const BlockStyle style = parser.currentTextBlock->getBlockStyle();
    ChapterHtmlSlimParser::characterData(&parser, "Text", 4);
    ChapterHtmlSlimParser::endElement(&parser, "p");
    return style;
  }
};

TEST_F(ChapterHtmlSlimParserTest, KeepsIndicConjunctAcrossPendingWordLimitAndXmlCallbacks) {
  std::string prefix;
  for (int i = 0; i < 65; ++i) prefix += "क";
  const std::string first = prefix + "र";
  ChapterHtmlSlimParser::characterData(&parser, first.data(), first.size());
  const std::string second = "्कक ";
  ChapterHtmlSlimParser::characterData(&parser, second.data(), second.size());
  const auto& words = parser.currentTextBlock->words;
  ASSERT_EQ(words.size(), 1u);
  EXPECT_EQ(words[0], prefix + "र्कक");
  EXPECT_FALSE(parser.lowMemoryAbort);
}

TEST_F(ChapterHtmlSlimParserTest, RetainsBengaliWordContextBeyondTokenLimit) {
  std::string word;
  for (int i = 0; i < 66; ++i) word += "ক";
  word += "কে";
  ChapterHtmlSlimParser::characterData(&parser, word.data(), word.size());
  ChapterHtmlSlimParser::characterData(&parser, " ", 1);
  const auto& words = parser.currentTextBlock->words;
  ASSERT_EQ(words.size(), 1u);
  EXPECT_EQ(words[0], word);
}

TEST_F(ChapterHtmlSlimParserTest, HeadingGroupSpacesBothTitleLinesTogether) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["hgroup.has-h2"] = CssParser::parseInlineStyle("margin: 4.5em 0; text-align: center");
  const XML_Char* groupClass[] = {"class", "has-h2", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "hgroup", groupClass);
  ChapterHtmlSlimParser::startElement(&parser, "h2", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "LI", 2);
  ChapterHtmlSlimParser::endElement(&parser, "h2");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Center);
  ChapterHtmlSlimParser::characterData(&parser, "Title", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::endElement(&parser, "hgroup");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Left);
  ChapterHtmlSlimParser::characterData(&parser, "Body", 4);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  const auto& lines = parser.currentPage->elements;
  const int margin = renderer.getFontAscenderSize(0) * 4.5f;
  EXPECT_EQ(lines[0]->yPos, margin);
  EXPECT_EQ(lines[1]->yPos - lines[0]->yPos, renderer.getLineHeight(0));
  EXPECT_EQ(lines[2]->yPos - lines[1]->yPos, renderer.getLineHeight(0) + margin);
}

// Regression cases adapted from yassine-cc's fix for CrossInk #886.
TEST_F(ChapterHtmlSlimParserTest, NestedQuotationKeepsPrecedingWordOutsideQuote) {
  cssParser.rulesBySelector_[".quote"] = CssParser::parseInlineStyle("margin-left: 3em");
  const XML_Char* quoteAttributes[] = {"class", "quote", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "div", nullptr);
  const std::string introduction = "Their hypothesis was remarkably straightforward:";
  ChapterHtmlSlimParser::characterData(&parser, introduction.data(), introduction.size());
  ChapterHtmlSlimParser::startElement(&parser, "div", quoteAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "i", nullptr);
  const std::string quotation = "If an MBA education";
  ChapterHtmlSlimParser::characterData(&parser, quotation.data(), quotation.size());
  ChapterHtmlSlimParser::endElement(&parser, "i");

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  const auto& introductionLine = static_cast<const PageLine&>(*parser.currentPage->elements[0]);
  EXPECT_EQ(introductionLine.getBlock()->wordCount(), 5u);
  EXPECT_EQ(introductionLine.xPos, 0);
  EXPECT_EQ(introductionLine.yPos, 0);

  ASSERT_EQ(parser.currentTextBlock->size(), 4u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "If");
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0), EpdFontFamily::ITALIC);
  EXPECT_FALSE(parser.currentTextBlock->wordContinues[0]);
  const int16_t quoteInset = parser.currentTextBlock->getBlockStyle().leftInset();
  EXPECT_GT(quoteInset, 0);
  ChapterHtmlSlimParser::endElement(&parser, "div");
  ChapterHtmlSlimParser::endElement(&parser, "div");
  parser.makePages();

  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, quoteInset);
  EXPECT_GT(parser.currentPage->elements[1]->yPos, introductionLine.yPos);
}

TEST_F(ChapterHtmlSlimParserTest, NestedHeadingDoesNotAbsorbSingleBufferedWord) {
  ChapterHtmlSlimParser::startElement(&parser, "div", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::startElement(&parser, "h2", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Heading", 7);
  ChapterHtmlSlimParser::endElement(&parser, "h2");
  ChapterHtmlSlimParser::endElement(&parser, "div");
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  for (const auto& element : parser.currentPage->elements) {
    ASSERT_EQ(element->getTag(), TAG_PageLine);
    EXPECT_EQ(static_cast<const PageLine&>(*element).getBlock()->wordCount(), 1u);
  }
}

TEST_F(ChapterHtmlSlimParserTest, UnstyledBlockquoteIndentsEachParagraphOnlyInsideTheQuote) {
  parser.cssParser = nullptr;
  const int quoteMargin = renderer.getFontAscenderSize(0);
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);
  for (int i = 0; i < 2; ++i) {
    const auto paragraph = parseParagraph("paraNoIndent");
    EXPECT_EQ(paragraph.leftInset(), quoteMargin);
    EXPECT_EQ(paragraph.rightInset(), quoteMargin);
  }
  ChapterHtmlSlimParser::endElement(&parser, "blockquote");
  const auto following = parseParagraph("plain");
  EXPECT_EQ(following.leftInset(), 0);
  EXPECT_EQ(following.rightInset(), 0);
}

TEST_F(ChapterHtmlSlimParserTest, BlockquotePublisherMarginsOverrideDefaultsPerSide) {
  cssParser.rulesBySelector_["blockquote"] = CssParser::parseInlineStyle("margin-left: 0");
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);
  const auto stylesheetOnly = parseParagraph("plain");
  EXPECT_EQ(stylesheetOnly.leftInset(), 0);
  EXPECT_EQ(stylesheetOnly.rightInset(), renderer.getFontAscenderSize(0));
  ChapterHtmlSlimParser::endElement(&parser, "blockquote");

  const XML_Char* attrs[] = {"style", "margin-right: 9px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", attrs);
  const auto paragraph = parseParagraph("plain");
  EXPECT_EQ(paragraph.leftInset(), 0);
  EXPECT_EQ(paragraph.rightInset(), 9);
}

TEST_F(ChapterHtmlSlimParserTest, BlockquoteUsesDefaultMarginsWithoutPublisherSpacing) {
  cssParser.rulesBySelector_["blockquote"] = CssParser::parseInlineStyle("margin: 0");
  for (const bool embeddedStyle : {true, false}) {
    parser.embeddedStyle = embeddedStyle;
    parser.renderMode = embeddedStyle ? EpubRenderMode::Light : EpubRenderMode::CrossInkDefault;
    ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);
    const auto paragraph = parseParagraph("plain");
    const int quoteMargin = renderer.getFontAscenderSize(0);
    EXPECT_EQ(paragraph.leftInset(), quoteMargin);
    EXPECT_EQ(paragraph.rightInset(), quoteMargin);
    ChapterHtmlSlimParser::endElement(&parser, "blockquote");
  }
}

TEST_F(ChapterHtmlSlimParserTest, NestedBlockquoteDefaultsLeaveRoomForText) {
  parser.viewportWidth = 64;
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);
  const auto paragraph = parseParagraph("plain");
  EXPECT_EQ(paragraph.leftInset(), 16);
  EXPECT_EQ(paragraph.rightInset(), 16);
}

TEST_F(ChapterHtmlSlimParserTest, BlockquoteParagraphsInheritItalicAndRestoreFollowingText) {
  cssParser.rulesBySelector_["blockquote"] =
      CssParser::parseInlineStyle("margin-left: 2em; margin-right: 1em; font-style: italic");
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);

  for (int i = 0; i < 2; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    ChapterHtmlSlimParser::characterData(&parser, "Quoted", 6);
    // Closing the paragraph must flush its final word before changing styles.
    ChapterHtmlSlimParser::endElement(&parser, "p");
    ASSERT_EQ(parser.currentTextBlock->size(), 1u);
    EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0), EpdFontFamily::ITALIC);
    EXPECT_TRUE(parser.effectiveItalic);
    EXPECT_EQ(parser.inlineStyleCount_, 1u);
  }

  ChapterHtmlSlimParser::endElement(&parser, "blockquote");
  EXPECT_EQ(parser.inlineStyleCount_, 0u);
  EXPECT_FALSE(parser.effectiveItalic);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Following", 9);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0), EpdFontFamily::REGULAR);
}

TEST_F(ChapterHtmlSlimParserTest, NestedBlocksOverrideAndRestoreInheritedBoldAndItalic) {
  const XML_Char* parentAttributes[] = {"style", "font-weight: bold; font-style: italic", nullptr};
  const XML_Char* normalAttributes[] = {"style", "font-weight: normal; font-style: normal", nullptr};
  const XML_Char* italicAttributes[] = {"style", "font-style: italic", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", parentAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "p", normalAttributes);
  ChapterHtmlSlimParser::characterData(&parser, "Normal ", 7);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0), EpdFontFamily::REGULAR);

  ChapterHtmlSlimParser::startElement(&parser, "span", italicAttributes);
  ChapterHtmlSlimParser::characterData(&parser, "Italic", 6);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ASSERT_EQ(parser.currentTextBlock->size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(1), EpdFontFamily::ITALIC);
  ChapterHtmlSlimParser::characterData(&parser, "Normal", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 3u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(2), EpdFontFamily::REGULAR);

  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Inherited", 9);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0),
            static_cast<EpdFontFamily::Style>(EpdFontFamily::BOLD | EpdFontFamily::ITALIC));
  ChapterHtmlSlimParser::endElement(&parser, "div");
  EXPECT_FALSE(parser.effectiveBold);
  EXPECT_FALSE(parser.effectiveItalic);
  EXPECT_EQ(parser.inlineStyleCount_, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, NestedHeadingAndListPreserveBlockFontInheritance) {
  const XML_Char* attributes[] = {"style", "font-style: italic", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", attributes);
  ChapterHtmlSlimParser::startElement(&parser, "h2", nullptr);
  EXPECT_TRUE(parser.effectiveItalic);
  ChapterHtmlSlimParser::characterData(&parser, "Heading", 7);
  ChapterHtmlSlimParser::endElement(&parser, "h2");
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0),
            static_cast<EpdFontFamily::Style>(EpdFontFamily::BOLD | EpdFontFamily::ITALIC));

  ChapterHtmlSlimParser::startElement(&parser, "ul", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Item", 4);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(1), EpdFontFamily::ITALIC);
  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::endElement(&parser, "ul");
  ChapterHtmlSlimParser::endElement(&parser, "blockquote");
  EXPECT_FALSE(parser.effectiveItalic);
  EXPECT_EQ(parser.inlineStyleCount_, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, TableCellBlocksInheritOverrideAndRestoreFontStyles) {
  const XML_Char* parentAttributes[] = {"style", "font-weight: bold; font-style: italic", nullptr};
  const XML_Char* normalAttributes[] = {"style", "font-weight: normal; font-style: normal", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "table", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "tr", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "td", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", parentAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Quoted", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0),
            static_cast<EpdFontFamily::Style>(EpdFontFamily::BOLD | EpdFontFamily::ITALIC));

  ChapterHtmlSlimParser::startElement(&parser, "p", normalAttributes);
  ChapterHtmlSlimParser::characterData(&parser, "Normal", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(1), EpdFontFamily::REGULAR);
  EXPECT_TRUE(parser.effectiveBold);
  EXPECT_TRUE(parser.effectiveItalic);

  ChapterHtmlSlimParser::endElement(&parser, "blockquote");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Following", 9);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_EQ(parser.currentTextBlock->size(), 3u);
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(2), EpdFontFamily::REGULAR);
  ChapterHtmlSlimParser::endElement(&parser, "td");
  EXPECT_EQ(parser.inlineStyleCount_, 0u);
  ChapterHtmlSlimParser::endElement(&parser, "tr");
  ChapterHtmlSlimParser::endElement(&parser, "table");
}

TEST_F(ChapterHtmlSlimParserTest, StreamingRichTableUsesLogicalColumnsForMixedColspans) {
  parseMixedColspanTable(true);

  const auto fragments = tableFragments();
  ASSERT_EQ(fragments.size(), 1u);
  ASSERT_EQ(fragments[0]->columnCount, 6u);
  ASSERT_EQ(fragments[0]->rows.size(), 2u);

  const auto& mergedHeading = fragments[0]->rows[0].cells;
  ASSERT_EQ(mergedHeading.size(), 5u);
  EXPECT_EQ(mergedHeading[0].colSpan, 2u);
  EXPECT_EQ(mergedHeading[0].rightEdge, 100u);
  EXPECT_EQ(mergedHeading[1].colSpan, 1u);
  EXPECT_EQ(mergedHeading[1].rightEdge, 180u);

  const auto& singleColumnHeading = fragments[0]->rows[1].cells;
  ASSERT_EQ(singleColumnHeading.size(), 6u);
  EXPECT_EQ(singleColumnHeading[0].colSpan, 1u);
  EXPECT_EQ(singleColumnHeading[0].rightEdge, 50u);
  EXPECT_EQ(singleColumnHeading[5].rightEdge, 480u);
  EXPECT_LT(mergedHeading[0].lines.size(), singleColumnHeading[0].lines.size());
}

TEST_F(ChapterHtmlSlimParserTest, BufferedRichTableUsesLogicalSpansAndPadsOrdinaryShortRows) {
  parseMixedColspanTable(false, true);

  const auto fragments = tableFragments();
  ASSERT_EQ(fragments.size(), 1u);
  ASSERT_EQ(fragments[0]->columnCount, 6u);
  ASSERT_EQ(fragments[0]->rows.size(), 3u);

  const auto& mergedHeading = fragments[0]->rows[0].cells;
  ASSERT_EQ(mergedHeading.size(), 5u);
  EXPECT_EQ(mergedHeading[0].colSpan, 2u);
  EXPECT_EQ(mergedHeading[0].rightEdge, 100u);
  const auto& singleColumnHeading = fragments[0]->rows[1].cells;
  ASSERT_EQ(singleColumnHeading.size(), 6u);
  EXPECT_EQ(singleColumnHeading[0].colSpan, 1u);
  EXPECT_EQ(singleColumnHeading[0].rightEdge, 50u);
  EXPECT_EQ(singleColumnHeading[5].rightEdge, 480u);
  EXPECT_LT(mergedHeading[0].lines.size(), singleColumnHeading[0].lines.size());

  const auto& paddedRaggedRow = fragments[0]->rows[2].cells;
  ASSERT_EQ(paddedRaggedRow.size(), 6u);
  EXPECT_EQ(paddedRaggedRow[5].colSpan, 1u);
  EXPECT_TRUE(paddedRaggedRow[5].lines.empty());
  EXPECT_EQ(paddedRaggedRow[2].rightEdge, 180u);
  EXPECT_EQ(paddedRaggedRow[3].rightEdge, 260u);
  EXPECT_EQ(paddedRaggedRow[4].rightEdge, 360u);
  EXPECT_EQ(paddedRaggedRow[5].rightEdge, 480u);
}

TEST_F(ChapterHtmlSlimParserTest, CompactSdFontTableBoundsLinesAcrossColspanFragmentsAndKeepsRowsAtomic) {
  std::vector<std::unique_ptr<Page>> pages;
  std::vector<uint32_t> visibleOffsets;
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t visibleOffset, uint32_t) {
    pages.push_back(std::move(page));
    visibleOffsets.push_back(visibleOffset);
  };
  parser.currentCompactTable = std::make_unique<CompactTableLayout>(renderer, 0, 480, 800, 16, 6, BlockStyle{});
  ASSERT_TRUE(parser.currentCompactTable->valid());
  parser.compactTablePageLineLimitEnabled = true;
  parser.compactTableTopSpacingApplied = true;
  parser.currentPage = std::make_unique<Page>();

  auto makeRow = [](const size_t cellCount, const size_t linesPerCell, const uint16_t height) {
    TableFragmentRow row;
    row.height = height;
    row.cells.resize(cellCount);
    for (auto& cell : row.cells) cell.lines.resize(linesPerCell);
    return row;
  };

  auto colspanHeading = makeRow(1, 1, 28);
  colspanHeading.cells[0].isHeader = true;
  colspanHeading.cells[0].colSpan = 8;
  ASSERT_TRUE(parser.emitCompactTableRow(colspanHeading, 10, 1, false));

  auto denseDataRow = makeRow(8, 6, 108);  // 48 line blocks across eight cells.
  ASSERT_TRUE(parser.emitCompactTableRow(denseDataRow, 20, 8, false));
  auto followingRow = makeRow(8, 1, 28);
  ASSERT_TRUE(parser.emitCompactTableRow(followingRow, 30, 8, false));

  // A row may exceed the normal page budget when it fits by itself. The next
  // row must then start a fresh page, keeping that oversized source row atomic.
  auto oversizedRow = makeRow(8, 7, 124);
  ASSERT_TRUE(parser.emitCompactTableRow(oversizedRow, 40, 8, false));
  auto rowAfterOversized = makeRow(8, 1, 28);
  ASSERT_TRUE(parser.emitCompactTableRow(rowAfterOversized, 50, 8, false));

  ASSERT_TRUE(parser.flushCompactTableFragment());
  parser.completeCurrentPage();
  ASSERT_EQ(pages.size(), 5u);
  EXPECT_EQ(visibleOffsets, (std::vector<uint32_t>{0, 20, 30, 40, 50}));

  auto fragmentForPage = [](const Page& page) -> const PageTableFragment& {
    EXPECT_EQ(page.elements.size(), 1u);
    EXPECT_EQ(page.elements[0]->getTag(), TAG_PageTableFragment);
    return *static_cast<const PageTableFragment*>(page.elements[0].get());
  };
  const auto& headingPage = fragmentForPage(*pages[0]);
  ASSERT_EQ(headingPage.rows.size(), 1u);
  ASSERT_EQ(headingPage.rows[0].cells.size(), 1u);
  EXPECT_EQ(headingPage.rows[0].cells[0].colSpan, 8u);
  EXPECT_EQ(headingPage.rows[0].cells[0].lines.size(), 1u);

  const auto& densePage = fragmentForPage(*pages[1]);
  ASSERT_EQ(densePage.rows.size(), 1u);
  ASSERT_EQ(densePage.rows[0].cells.size(), 8u);
  for (const auto& cell : densePage.rows[0].cells) EXPECT_EQ(cell.lines.size(), 6u);

  const auto& followingPage = fragmentForPage(*pages[2]);
  ASSERT_EQ(followingPage.rows.size(), 1u);
  ASSERT_EQ(followingPage.rows[0].cells.size(), 8u);
  const auto& oversizedPage = fragmentForPage(*pages[3]);
  ASSERT_EQ(oversizedPage.rows.size(), 1u);
  ASSERT_EQ(oversizedPage.rows[0].cells.size(), 8u);
  for (const auto& cell : oversizedPage.rows[0].cells) EXPECT_EQ(cell.lines.size(), 7u);
  const auto& lastPage = fragmentForPage(*pages[4]);
  ASSERT_EQ(lastPage.rows.size(), 1u);
  ASSERT_EQ(lastPage.rows[0].cells.size(), 8u);
}

TEST_F(ChapterHtmlSlimParserTest, BuiltInFontCompactTableKeepsExistingPageGeometry) {
  std::vector<std::unique_ptr<Page>> pages;
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
    pages.push_back(std::move(page));
  };
  parser.currentCompactTable = std::make_unique<CompactTableLayout>(renderer, 0, 480, 800, 16, 6, BlockStyle{});
  ASSERT_TRUE(parser.currentCompactTable->valid());
  parser.compactTablePageLineLimitEnabled = false;
  parser.compactTableTopSpacingApplied = true;
  parser.currentPage = std::make_unique<Page>();

  auto makeRow = [](const size_t cellCount, const size_t linesPerCell, const uint16_t height) {
    TableFragmentRow row;
    row.height = height;
    row.cells.resize(cellCount);
    for (auto& cell : row.cells) cell.lines.resize(linesPerCell);
    return row;
  };
  auto colspanHeading = makeRow(1, 1, 28);
  colspanHeading.cells[0].colSpan = 8;
  ASSERT_TRUE(parser.emitCompactTableRow(colspanHeading, 10, 1, false));
  auto denseDataRow = makeRow(8, 6, 108);
  ASSERT_TRUE(parser.emitCompactTableRow(denseDataRow, 20, 8, false));
  auto followingRow = makeRow(8, 1, 28);
  ASSERT_TRUE(parser.emitCompactTableRow(followingRow, 30, 8, false));

  ASSERT_TRUE(parser.flushCompactTableFragment());
  parser.completeCurrentPage();
  ASSERT_EQ(pages.size(), 1u);
  ASSERT_EQ(pages[0]->elements.size(), 2u);
  const auto* heading = static_cast<const PageTableFragment*>(pages[0]->elements[0].get());
  const auto* grid = static_cast<const PageTableFragment*>(pages[0]->elements[1].get());
  ASSERT_EQ(heading->rows.size(), 1u);
  EXPECT_EQ(heading->rows[0].cells[0].colSpan, 8u);
  ASSERT_EQ(grid->rows.size(), 2u);
  EXPECT_EQ(parser.compactTablePageLineCount, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, InheritsBodyTextIndentAndPreservesExplicitParagraphZero) {
  parser.cssParser->rulesBySelector_[".class-0"] =
      CssParser::parseInlineStyle("text-indent: 1.5em; text-align: justify");
  parser.cssParser->rulesBySelector_[".class_s4K-0"] = CssParser::parseInlineStyle("text-indent: 0");
  parser.cssParser->rulesBySelector_[".class_s4P-0"] = CssParser::parseInlineStyle("margin-top: 0; margin-bottom: 0");

  const XML_Char* bodyAttributes[] = {"class", "class-0", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", bodyAttributes);

  const BlockStyle openingParagraph = parseParagraph("class_s4K-0");
  EXPECT_TRUE(openingParagraph.textIndentDefined);
  EXPECT_EQ(openingParagraph.textIndent, 0);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 0);

  const BlockStyle followingParagraph = parseParagraph("class_s4P-0");
  EXPECT_TRUE(followingParagraph.textIndentDefined);
  EXPECT_EQ(followingParagraph.textIndent, 18);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 18);

  ChapterHtmlSlimParser::endElement(&parser, "body");
}

TEST_F(ChapterHtmlSlimParserTest, HtmlIndentFlowsThroughBodyAndBodyIndentOverridesIt) {
  parser.cssParser->rulesBySelector_[".html-indent"] = CssParser::parseInlineStyle("text-indent: 1em");
  parser.cssParser->rulesBySelector_[".body-indent"] = CssParser::parseInlineStyle("text-indent: 1.5em");
  parser.cssParser->rulesBySelector_[".plain"] = CssParser::parseInlineStyle("margin: 0");

  const XML_Char* htmlAttributes[] = {"class", "html-indent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "html", htmlAttributes);
  EXPECT_EQ(parser.blockStyleBuf_[0].textIndent, 12);

  const XML_Char* bodyAttributes[] = {"class", "body-indent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", bodyAttributes);

  const BlockStyle inheritedParagraph = parseParagraph("plain");
  EXPECT_TRUE(inheritedParagraph.textIndentDefined);
  EXPECT_EQ(inheritedParagraph.textIndent, 18);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 18);

  ChapterHtmlSlimParser::endElement(&parser, "body");
  ChapterHtmlSlimParser::endElement(&parser, "html");
}

TEST_F(ChapterHtmlSlimParserTest, InheritsTextIndentFromDivAndKeepsParagraphOverride) {
  parser.cssParser->rulesBySelector_[".ancestor-indent"] = CssParser::parseInlineStyle("text-indent: 1.5em");
  parser.cssParser->rulesBySelector_[".plain"] = CssParser::parseInlineStyle("margin: 0");
  parser.cssParser->rulesBySelector_[".zero"] = CssParser::parseInlineStyle("text-indent: 0");

  const XML_Char* divAttributes[] = {"class", "ancestor-indent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", divAttributes);

  const BlockStyle inheritedParagraph = parseParagraph("plain");
  EXPECT_TRUE(inheritedParagraph.textIndentDefined);
  EXPECT_EQ(inheritedParagraph.textIndent, 18);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 18);

  const BlockStyle zeroParagraph = parseParagraph("zero");
  EXPECT_TRUE(zeroParagraph.textIndentDefined);
  EXPECT_EQ(zeroParagraph.textIndent, 0);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 0);

  ChapterHtmlSlimParser::endElement(&parser, "div");
}

TEST_F(ChapterHtmlSlimParserTest, BodyIndentIsIndependentOfSpacingAndAutoFillsZero) {
  parser.cssParser->rulesBySelector_[".body-indent"] = CssParser::parseInlineStyle("text-indent: 1.5em");
  parser.cssParser->rulesBySelector_[".plain"] = CssParser::parseInlineStyle("margin: 0");
  parser.cssParser->rulesBySelector_[".zero"] = CssParser::parseInlineStyle("text-indent: 0");
  const XML_Char* bodyAttributes[] = {"class", "body-indent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", bodyAttributes);

  parser.extraParagraphSpacing = true;
  parser.currentTextBlock = std::make_unique<ParsedText>();
  const BlockStyle spacedParagraph = parseParagraph("plain");
  EXPECT_EQ(spacedParagraph.textIndent, 18);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 18);

  parser.extraParagraphSpacing = false;
  const BlockStyle unspacedParagraph = parseParagraph("plain");
  EXPECT_EQ(unspacedParagraph.textIndent, 18);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 18);

  parser.paragraphIndentation = 1;
  const BlockStyle forcedZeroParagraph = parseParagraph("zero");
  EXPECT_EQ(forcedZeroParagraph.textIndent, renderer.getFontAscenderSize(0));
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth),
            renderer.getFontAscenderSize(0));

  ChapterHtmlSlimParser::endElement(&parser, "body");
}

TEST_F(ChapterHtmlSlimParserTest, ParagraphIndentationOverridesInheritedWidthsButPreservesHangingIndents) {
  renderer.spaceAdvance = 6;
  cssParser.rulesBySelector_[".body-indent"] = CssParser::parseInlineStyle("text-indent: 1.5em");
  cssParser.rulesBySelector_[".hanging"] = CssParser::parseInlineStyle("text-indent: -1em");
  cssParser.rulesBySelector_[".plain"] = CssParser::parseInlineStyle("margin: 0");
  const XML_Char* body[] = {"class", "body-indent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", body);
  parser.paragraphIndentation = 1;
  EXPECT_EQ(parseParagraph("plain").textIndent, 18);
  for (uint8_t spaces = 0; spaces <= 5; ++spaces) {
    parser.paragraphIndentation = 2 + spaces;
    EXPECT_EQ(parseParagraph("plain").textIndent, spaces * 6);
    EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(false, 480), 0);
    EXPECT_EQ(parseParagraph("hanging").textIndent, -12);
  }
  parser.embeddedStyle = false;
  parser.wordSpacing = 1;
  parser.paragraphIndentation = 4;
  EXPECT_EQ(parseParagraph("plain").textIndent, 32);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, 32), 0);
  parser.currentTextBlock->setContinuation(true);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, 480), 0);
  ChapterHtmlSlimParser::endElement(&parser, "body");
}

TEST_F(ChapterHtmlSlimParserTest, RootIndentIsIgnoredWhenEmbeddedStyleIsOff) {
  parser.embeddedStyle = false;
  parser.cssParser->rulesBySelector_[".body-indent"] = CssParser::parseInlineStyle("text-indent: 1.5em");
  parser.cssParser->rulesBySelector_[".plain"] = CssParser::parseInlineStyle("margin: 0");
  const XML_Char* bodyAttributes[] = {"class", "body-indent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", bodyAttributes);

  const BlockStyle plainParagraph = parseParagraph("plain");
  EXPECT_FALSE(plainParagraph.textIndentDefined);
  EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, parser.viewportWidth), 0);

  ChapterHtmlSlimParser::endElement(&parser, "body");
}

TEST_P(ChapterHtmlSlimParserTest, KeepsCssVerticalAlignAndInternalLinkMetadata) {
  const char* verticalAlign = GetParam();
  const char* expectedHref = "#note-target";
  const XML_Char* attributes[] = {"href", expectedHref, "style", verticalAlign, nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "a", attributes);
  ChapterHtmlSlimParser::characterData(&parser, "1", 1);
  ChapterHtmlSlimParser::endElement(&parser, "a");

  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  const auto style = parser.currentTextBlock->getWordStyleAt(0);
  const auto expectedStyle =
      std::string(verticalAlign).find("super") != std::string::npos ? EpdFontFamily::SUP : EpdFontFamily::SUB;
  EXPECT_NE(static_cast<uint8_t>(style) & static_cast<uint8_t>(expectedStyle), 0u);

  ASSERT_EQ(parser.pendingFootnotes.size(), 1u);
  const FootnoteEntry& footnote = parser.pendingFootnotes.front().second;
  EXPECT_STREQ(footnote.href, expectedHref);
  ASSERT_NE(footnote.linkId, 0u);
  ASSERT_EQ(parser.currentTextBlock->wordBackgroundBlack.size(), 1u);
  const uint8_t wordLinkId =
      static_cast<uint8_t>((parser.currentTextBlock->wordBackgroundBlack.front() & TextBlock::WORD_FLAG_LINK_ID_MASK) >>
                           TextBlock::WORD_FLAG_LINK_ID_SHIFT);
  EXPECT_EQ(wordLinkId, footnote.linkId);
}

INSTANTIATE_TEST_SUITE_P(CssVerticalAlign, ChapterHtmlSlimParserTest,
                         ::testing::Values("vertical-align: super", "vertical-align: sub"));

TEST_F(ChapterHtmlSlimParserTest, PreservesEmptyInlinePaddingBeforeDialogueText) {
  parser.cssParser->rulesBySelector_[".spacey"] = CssParser::parseInlineStyle("padding-left: 2em");
  ChapterHtmlSlimParser::characterData(&parser, "EERO:", 5);
  const XML_Char* attributes[] = {"class", "spacey", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "Kappusiwai!", 11);
  parser.flushPartWordBuffer();

  ASSERT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "EERO:");
  EXPECT_EQ(parser.currentTextBlock->words[1], "Kappusiwai!");
  ASSERT_EQ(parser.currentTextBlock->inlinePaddings.size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->inlinePaddings[0].wordIndex, 1u);
  EXPECT_EQ(parser.currentTextBlock->inlinePaddings[0].pixels, 24);
  EXPECT_TRUE(parser.currentTextBlock->wordContinues[1]);

  std::shared_ptr<TextBlock> renderedLine;
  ASSERT_TRUE(parser.currentTextBlock->layoutAndExtractLines(
      renderer, 0, 480,
      [&renderedLine](std::shared_ptr<TextBlock> line, uint32_t, uint32_t) { renderedLine = std::move(line); }));
  ASSERT_NE(renderedLine, nullptr);
  ASSERT_EQ(renderedLine->wordCount(), 2u);
  EXPECT_EQ(renderedLine->wordXpos(0), 0);
  EXPECT_EQ(renderedLine->wordXpos(1), 24);
}

// SOF header of a 800 x 200 JPEG. The real streaming dimension parser is linked.
static const std::vector<uint8_t> jpegHeader = {0xff, 0xd8, 0xff, 0xc0, 0, 7, 8, 0, 200, 3, 32};

TEST_F(ChapterHtmlSlimParserTest, OrdinaryImageHeaderDoesNotLoanWhenHeapProbeSucceeds) {
  epub.probeBytes = jpegHeader;
  const XML_Char* attributes[] = {"src", "wide.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  EXPECT_EQ(epub.streamReadCount, 1u);
  EXPECT_EQ(epub.extractCount, 0u);
  EXPECT_EQ(renderer.loans, 0u);
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
}

TEST_F(ChapterHtmlSlimParserTest, RetriesImageHeaderWithLoanAndKeepsLazySource) {
  epub.probeBytes = jpegHeader;
  epub.requireLoan = true;
  const XML_Char* attributes[] = {"src", "wide.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  EXPECT_EQ(epub.streamReadCount, 2u);
  EXPECT_EQ(epub.extractCount, 0u);
  EXPECT_EQ(renderer.loans, 1u);
  EXPECT_TRUE(renderer.hasFrameBuffer());
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 480);
  EXPECT_EQ(image.getHeight(), 120);
}

TEST_F(ChapterHtmlSlimParserTest, FailedOrMalformedProbeLoansExtractionAndReturnsBuffer) {
  for (const bool streamFails : {false, true}) {
    epub.probeBytes = streamFails ? jpegHeader : std::vector<uint8_t>{0xff, 0xd8, 0x00};
    epub.streamFails = streamFails;
    epub.streamReadCount = epub.extractCount = 0;
    renderer.loans = 0;
    const XML_Char* attributes[] = {"src", "broken.jpg", nullptr};
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    EXPECT_EQ(epub.streamReadCount, 2u);
    EXPECT_EQ(epub.extractCount, 1u);
    EXPECT_TRUE(epub.extractHadLoan);
    EXPECT_EQ(renderer.loans, 2u);
    EXPECT_TRUE(renderer.hasFrameBuffer());
    EXPECT_TRUE(!parser.currentPage || parser.currentPage->elements.empty());
    ChapterHtmlSlimParser::endElement(&parser, "img");
  }
}

TEST_F(ChapterHtmlSlimParserTest, FullFileFallbackReturnsLoanBeforeDecoder) {
  epub.probeBytes = {0xff, 0xd8, 0};
  epub.extractSucceeds = true;
  const XML_Char* attributes[] = {"src", "unusual.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  EXPECT_EQ(epub.extractCount, 1u);
  EXPECT_TRUE(epub.extractHadLoan);
  EXPECT_FALSE(GfxRenderer::fileProbeHadLoan);
  EXPECT_TRUE(renderer.hasFrameBuffer());
  ASSERT_NE(parser.currentPage, nullptr);
  EXPECT_EQ(parser.currentPage->elements.size(), 1u);
}

TEST_F(ChapterHtmlSlimParserTest, ImageAdmissionStillRejectsBeforeAnyProbeOrLoan) {
  MemoryBudget::imageAllowed = false;
  epub.probeBytes = jpegHeader;
  epub.requireLoan = true;
  const XML_Char* attributes[] = {"src", "wide.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  EXPECT_EQ(epub.streamReadCount, 0u);
  EXPECT_EQ(epub.extractCount, 0u);
  EXPECT_EQ(renderer.loans, 0u);
  EXPECT_TRUE(parser.lowMemoryImageFallback);
}

TEST_F(ChapterHtmlSlimParserTest, NestedProbeLoanDoesNotReturnOuterStorage) {
  epub.probeBytes = {0xff, 0xd8, 0};
  const XML_Char* attributes[] = {"src", "broken.jpg", nullptr};
  {
    GfxRenderer::FrameBufferLoan outer(renderer);
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    EXPECT_FALSE(renderer.hasFrameBuffer());
    EXPECT_EQ(renderer.loans, 1u);
  }
  EXPECT_TRUE(renderer.hasFrameBuffer());
}

TEST_F(ChapterHtmlSlimParserTest, UsesOptimizerImageDimensionsWithoutReadingTheCompressedImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 800;
  epub.optimizerImageHeight = 7;
  const XML_Char* attributes[] = {"src", "wide.jpg", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);

  EXPECT_EQ(epub.streamReadCount, 0u);
  EXPECT_EQ(renderer.loans, 0u);
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 480);
  EXPECT_EQ(image.getHeight(), 4);
  EXPECT_FALSE(static_cast<const PageImage&>(*parser.currentPage->elements.front()).isInlineImage());
}

TEST_F(ChapterHtmlSlimParserTest, FitsChapterArtworkWithinMixedStylesheetAndInlineBounds) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 537;
  epub.optimizerImageHeight = 440;
  HalFile stylesheet;
  stylesheet.setContents("img { height: 100%; }");
  ASSERT_TRUE(cssParser.loadFromStream(stylesheet));
  stylesheet.close();
  const XML_Char* attrs[] = {"src", "chapter.jpg", "style", "width:70%", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "img", attrs);

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 336);
  EXPECT_EQ(image.getHeight(), 275);
}

TEST_F(ChapterHtmlSlimParserTest, FitsPortraitArtworkToHeightWhenBothBoundsAreSet) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 440;
  epub.optimizerImageHeight = 880;
  const XML_Char* attrs[] = {"src", "chapter.jpg", "style", "width: 80%; height: 70%", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "img", attrs);

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 280);
  EXPECT_EQ(image.getHeight(), 560);
}

TEST_F(ChapterHtmlSlimParserTest, FitsCoverToViewportHeightAndKeepsProportions) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 522;
  epub.optimizerImageHeight = 800;
  const XML_Char* imageAttributes[] = {"src", "cover.jpg", "style", "height: 100vh; width: auto", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 480);
  EXPECT_EQ(image.getHeight(), 736);
}

TEST_F(ChapterHtmlSlimParserTest, UsesAutomaticChapterImageWidthInsteadOfEarlierFullWidth) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 357;
  epub.optimizerImageHeight = 552;
  HalFile stylesheet;
  stylesheet.setContents(".picture img { width: 100%; } .chapter-art img { height: 90vh; width: auto; }");
  ASSERT_TRUE(cssParser.loadFromStream(stylesheet));
  stylesheet.close();
  const XML_Char* chapterAttributes[] = {"class", "chapter-art", nullptr};
  const XML_Char* pictureAttributes[] = {"class", "picture", nullptr};
  const XML_Char* imageAttributes[] = {"src", "chapter.jpg", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "div", chapterAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "div", pictureAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 466);
  EXPECT_EQ(image.getHeight(), 720);
}

TEST_F(ChapterHtmlSlimParserTest, CentersChapterFigureWithJustifiedParagraphs) {
  expectChapterFigureLayout(CssTextAlign::Justify);
}

TEST_F(ChapterHtmlSlimParserTest, CentersChapterFigureWithLeftAlignedParagraphs) {
  expectChapterFigureLayout(CssTextAlign::Left);
}

TEST_F(ChapterHtmlSlimParserTest, CentersChapterFigureWithScalableFontsAndBookStyle) {
  renderer.scalableBaseSize = 12;
  expectChapterFigureLayout(CssTextAlign::None);
}

TEST_F(ChapterHtmlSlimParserTest, BlockSizedFigureImageConsumesMarginsOnce) {
  expectChapterFigureLayout(CssTextAlign::Justify, 60);
}

TEST_F(ChapterHtmlSlimParserTest, ScalableBlockFigureImageConsumesMarginsOnce) {
  renderer.scalableBaseSize = 12;
  expectChapterFigureLayout(CssTextAlign::Justify, 60);
}

TEST_F(ChapterHtmlSlimParserTest, ExplicitBlockFigureImageConsumesMarginsOnce) {
  expectChapterFigureLayout(CssTextAlign::Justify, 6, true);
}

TEST_F(ChapterHtmlSlimParserTest, BlockFigureImagesKeepBottomSpacingAfterTheLastImage) {
  cssParser.rulesBySelector_["figure"] = CssParser::parseInlineStyle("margin-top: 6px; margin-bottom: 36px");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 115;
  epub.optimizerImageHeight = 60;
  const XML_Char* attributes[] = {"src", "art.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "figure", nullptr);
  for (int i = 0; i < 2; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
  }
  ChapterHtmlSlimParser::endElement(&parser, "figure");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 6);
  EXPECT_EQ(parser.currentPage->elements[1]->yPos, 66);
  EXPECT_EQ(parser.currentPage->elements[2]->yPos, 162);
  EXPECT_EQ(parser.currentPageNextY, 178);
}

TEST_F(ChapterHtmlSlimParserTest, NestedFigureImageConsumesEachContainersClosingSpacingOnce) {
  expectNestedFigureClosingSpacing();
}

TEST_F(ChapterHtmlSlimParserTest, ScalableNestedFigureImageConsumesClosingSpacingOnce) {
  renderer.scalableBaseSize = 12;
  expectNestedFigureClosingSpacing();
}

TEST_F(ChapterHtmlSlimParserTest, BlockFigureImageKeepsCaptionBeforeClosingSpacing) {
  cssParser.rulesBySelector_["figure"] = CssParser::parseInlineStyle("margin-top: 6px; margin-bottom: 36px");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 115;
  epub.optimizerImageHeight = 60;
  const XML_Char* attributes[] = {"src", "art.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "figure", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::startElement(&parser, "figcaption", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Caption", 7);
  ChapterHtmlSlimParser::endElement(&parser, "figcaption");
  ChapterHtmlSlimParser::endElement(&parser, "figure");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 6);
  EXPECT_EQ(parser.currentPage->elements[1]->yPos, 66);
  EXPECT_EQ(parser.currentPage->elements[2]->yPos, 118);
  EXPECT_EQ(parser.currentPageNextY, 134);
}

TEST_F(ChapterHtmlSlimParserTest, FigureWithoutEmbeddedStylesKeepsBlockBoundary) {
  parser.embeddedStyle = false;
  cssParser.rulesBySelector_["figure.inline_group"] =
      CssParser::parseInlineStyle("margin-top: 0.5em; margin-bottom: 3em; text-align: center");
  const XML_Char* attributes[] = {"class", "inline_group", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "figure", attributes);
  const auto& style = parser.currentTextBlock->getBlockStyle();
  EXPECT_EQ(style.alignment, CssTextAlign::Justify);
  EXPECT_EQ(style.topInset(), 0);
  ChapterHtmlSlimParser::characterData(&parser, "Figure", 6);
  ChapterHtmlSlimParser::endElement(&parser, "figure");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  for (const auto& element : parser.currentPage->elements) {
    ASSERT_EQ(element->getTag(), TAG_PageLine);
    EXPECT_EQ(static_cast<const PageLine&>(*element).getBlock()->wordCount(), 1u);
  }
}

// Perfidia's scene break: a 27x25 image nested in a French span in a centered p.
TEST_F(ChapterHtmlSlimParserTest, ExistingAlignmentChoicesApplyOnlyToProse) {
  const auto fixture = R"EPUB(
<html xmlns:epub="http://www.idpf.org/2007/ops"><body class="body">
  <p>Prose</p>
  <h2 class="edge">Heading</h2>
  <p class="center">Subtitle</p>
  <div class="edge"><p>Inherited</p></div>
  <p class="prose">Following</p>
  <figure class="center">
    <img src="art.jpg"/>
    <figcaption>Inherited Caption</figcaption>
    <figcaption class="left">Caption</figcaption>
  </figure>
  <p epub:type="verse" class="left">Verse<br/>Second</p>
  <aside epub:type="epigraph" class="left"><p>Epigraph</p></aside>
  <div dir="rtl"><p class="edge">עברית</p><p class="left">שירה</p></div>
</body></html>)EPUB";
  for (const auto align : {CssTextAlign::Justify, CssTextAlign::Left, CssTextAlign::Center, CssTextAlign::Right}) {
    SCOPED_TRACE(static_cast<int>(align));
    std::vector<std::unique_ptr<Page>> pages;
    parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
      pages.push_back(std::move(page));
    };
    parser.paragraphAlignment = static_cast<uint8_t>(align);
    cssParser.rulesBySelector_[".body"] = CssParser::parseInlineStyle("text-align: center");
    cssParser.rulesBySelector_[".edge"] = CssParser::parseInlineStyle("text-align: right");
    cssParser.rulesBySelector_[".left"] = CssParser::parseInlineStyle("text-align: left");
    cssParser.rulesBySelector_[".center"] = CssParser::parseInlineStyle("text-align: center");
    cssParser.rulesBySelector_[".prose"] = CssParser::parseInlineStyle("text-align: justify");
    Storage.files[filepath] = fixture;
    epub.optimizerImageAvailable = true;
    epub.optimizerImageWidth = 27;
    epub.optimizerImageHeight = 25;

    // Use a new parse session for each full chapter so no depth/cache state
    // or picture from a previous alignment can affect the next assertion.
    ChapterHtmlSlimParser session{epub,
                                  filepath,
                                  renderer,
                                  0,
                                  1.0f,
                                  false,
                                  false,
                                  static_cast<uint8_t>(align),
                                  480,
                                  800,
                                  false,
                                  false,
                                  false,
                                  0,
                                  parser.completePageFn,
                                  true,
                                  "",
                                  "",
                                  0,
                                  {},
                                  nullptr,
                                  &cssParser};
    ASSERT_TRUE(session.parseAndBuildPages());
    ASSERT_EQ(pages.size(), 1u);
    const std::array expected{align,
                              CssTextAlign::Right,
                              CssTextAlign::Center,
                              CssTextAlign::Right,
                              align,
                              CssTextAlign::Center,
                              CssTextAlign::Left,
                              CssTextAlign::Left,
                              CssTextAlign::Left,
                              CssTextAlign::Left,
                              align,
                              CssTextAlign::Left};
    size_t line = 0;
    size_t images = 0;
    for (const auto& element : pages[0]->elements) {
      if (element->getTag() == TAG_PageImage) {
        EXPECT_EQ(element->xPos, (session.viewportWidth - 27) / 2);
        ++images;
      } else if (element->getTag() == TAG_PageLine) {
        ASSERT_LT(line, expected.size());
        const auto& style = static_cast<const PageLine&>(*element).getBlock()->getBlockStyle();
        EXPECT_EQ(style.alignment, expected[line]) << "line " << line;
        if (line >= expected.size() - 2) EXPECT_TRUE(style.isRtl);
        ++line;
      }
    }
    EXPECT_EQ(images, 1u);
    EXPECT_EQ(line, expected.size());
  }
}

TEST_F(ChapterHtmlSlimParserTest, BookStyleAndEmbeddedStylesOffRetainExistingAlignment) {
  const XML_Char* center[] = {"style", "text-align: center", nullptr};
  const XML_Char* justify[] = {"style", "text-align: justify", nullptr};
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::None);
  ChapterHtmlSlimParser::startElement(&parser, "p", center);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Center);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", justify);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Justify);
  ChapterHtmlSlimParser::endElement(&parser, "p");

  parser.embeddedStyle = false;
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Right);
  ChapterHtmlSlimParser::startElement(&parser, "p", center);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Right);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "h2", justify);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Center);
}

TEST_F(ChapterHtmlSlimParserTest, HonorsPublisherCenterForImageOnlyParagraphWithReaderJustification) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Justify);
  parser.paragraphIndentation = 1;
  cssParser.rulesBySelector_[".MsoNormalCxSpFirst"] = CssParser::parseInlineStyle(
      "display: block; font-size: 1.33333em; margin: 0; text-align: center; text-indent: 0");
  cssParser.rulesBySelector_[".calibre9"] = CssParser::parseInlineStyle("width: 27; height: 25");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* paragraphAttributes[] = {"class", "MsoNormalCxSpFirst", nullptr};
  const XML_Char* spanAttributes[] = {"lang", "FR", nullptr};
  const XML_Char* imageAttributes[] = {"src", "image007.jpg", "class", "calibre9", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", paragraphAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "span", spanAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::endElement(&parser, "p");
  // End-element cleanup must not lose the source alignment before layout.
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Justify);
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, (parser.viewportWidth - 27) / 2);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageLine);
  EXPECT_EQ(static_cast<const PageLine&>(*parser.currentPage->elements[1]).getBlock()->getBlockStyle().alignment,
            CssTextAlign::Justify);
}

TEST_F(ChapterHtmlSlimParserTest, InheritsPublisherAlignmentForImageOnlyParagraph) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["div"] = CssParser::parseInlineStyle("text-align: right");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* imageAttributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, parser.viewportWidth - 27);
}

TEST_F(ChapterHtmlSlimParserTest, MixedImageParagraphKeepsReaderAlignment) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("text-align: center");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* imageAttributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, ImageOnlyAlignmentWorksAcrossReadingModesAndReaderPreferences) {
  for (const auto mode : {EpubRenderMode::CrossInkDefault, EpubRenderMode::Balanced, EpubRenderMode::Light}) {
    for (const auto readerAlignment :
         {CssTextAlign::Justify, CssTextAlign::Left, CssTextAlign::Right, CssTextAlign::None}) {
      for (const auto sourceAlignment : {"left", "center", "right"}) {
        SCOPED_TRACE(std::string(sourceAlignment) + ":" + std::to_string(int(mode)) + ":" +
                     std::to_string(int(readerAlignment)));
        parser.renderMode = mode;
        parser.paragraphAlignment = static_cast<uint8_t>(readerAlignment);
        cssParser.rulesBySelector_["p"] = CssParser::parseInlineStyle(std::string("text-align: ") + sourceAlignment);
        epub.optimizerImageAvailable = true;
        epub.optimizerImageWidth = 27;
        epub.optimizerImageHeight = 25;
        const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};
        ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
        ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
        ChapterHtmlSlimParser::endElement(&parser, "img");
        ChapterHtmlSlimParser::endElement(&parser, "p");
        parser.makePages();
        ASSERT_NE(parser.currentPage, nullptr);
        ASSERT_EQ(parser.currentPage->elements.back()->getTag(), TAG_PageImage);
        const int expected = std::string(sourceAlignment) == "center"  ? (parser.viewportWidth - 27) / 2
                             : std::string(sourceAlignment) == "right" ? parser.viewportWidth - 27
                                                                       : 0;
        EXPECT_EQ(parser.currentPage->elements.back()->xPos, expected);
        parser.currentPage.reset();
        parser.currentPageNextY = 0;
        parser.currentTextBlock.reset();
      }
    }
  }
}

TEST_F(ChapterHtmlSlimParserTest, ImageOnlyTailAfterFlushedProseKeepsReaderAlignment) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("text-align: center");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* imageAttributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before ", 7);
  parser.flushLongTextRunIfNeeded(true, true);
  ASSERT_GT(parser.wordsExtractedInBlock, 0);
  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.back()->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements.back()->xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, InheritsBodyAlignmentAndRespectsExplicitParagraphOverride) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("text-align: center");
  cssParser.rulesBySelector_["p.left"] = CssParser::parseInlineStyle("text-align: left");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* imageAttributes[] = {"src", "icon.jpg", nullptr};
  const XML_Char* leftAttributes[] = {"class", "left", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  for (int i = 0; i < 2; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "p", i == 0 ? nullptr : leftAttributes);
    ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, (parser.viewportWidth - 27) / 2);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, CentersMultipleImagesTogetherWithinPublisherInsets) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["p"] =
      CssParser::parseInlineStyle("text-align: center; margin-left: 10px; margin-right: 20px");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  for (int i = 0; i < 2; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
  }
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  const int expected = 10 + (parser.viewportWidth - 30 - 54) / 2;
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, expected);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, expected + 27);
}

TEST_F(ChapterHtmlSlimParserTest, ImageAfterLineBreakInMixedParagraphKeepsReaderAlignment) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("text-align: center");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::startElement(&parser, "br", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "br");
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, ImageBeforeLineBreakAndCaptionKeepsReaderAlignment) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("text-align: center");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::startElement(&parser, "br", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "br");
  ChapterHtmlSlimParser::characterData(&parser, "Caption", 7);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, ImageAfterPreservedNewlineKeepsPublisherAlignment) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  const XML_Char* paragraph[] = {"style", "text-align: center; white-space: pre-wrap", nullptr};
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", paragraph);
  ChapterHtmlSlimParser::characterData(&parser, "Before\n", 7);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, (parser.viewportWidth - 27) / 2);
}

TEST_F(ChapterHtmlSlimParserTest, ImageBeforePreservedNewlineAndCaptionKeepsPublisherAlignment) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  const XML_Char* paragraph[] = {"style", "text-align: center; white-space: pre-wrap", nullptr};
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", paragraph);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "\nCaption", 8);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, (parser.viewportWidth - 27) / 2);
}

TEST_F(ChapterHtmlSlimParserTest, ImageOnlyParagraphWithoutEmbeddedStylesKeepsReaderAlignment) {
  parser.embeddedStyle = false;
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  cssParser.rulesBySelector_["p"] = CssParser::parseInlineStyle("text-align: center");
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 27;
  epub.optimizerImageHeight = 25;
  const XML_Char* imageAttributes[] = {"src", "icon.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", imageAttributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements[0]->xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, FloatedOrnamentPrecedesFirstLetterDropCap) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("p::first-letter", CssParser::parseInlineStyle("initial-letter:2")));
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 12;
  const XML_Char* img[] = {"src", "arrow.jpg", "style", "float:left", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "Opening words", 13);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  const auto& elements = parser.currentPage->elements;
  ASSERT_GE(elements.size(), 3u);
  ASSERT_EQ(elements[0]->getTag(), TAG_PageImage);
  EXPECT_FALSE(static_cast<const PageImage&>(*elements[0]).isInlineImage());
  ASSERT_EQ(elements[1]->getTag(), TAG_PageDropCap);
  EXPECT_STREQ(static_cast<const PageDropCap&>(*elements[1]).getText(), "O");
}

TEST_F(ChapterHtmlSlimParserTest, OrnamentWidthUsesNestedContainerAndRestoresSiblingWidth) {
  parser.viewportWidth = 240;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 200;
  epub.optimizerImageHeight = 40;
  const XML_Char* outer[] = {"style", "width:50%", nullptr};
  const XML_Char* inner[] = {"style", "width:50%", nullptr};
  const XML_Char* img[] = {"src", "arrow.jpg", "style", "display:block;width:100%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", outer);
  ChapterHtmlSlimParser::startElement(&parser, "p", inner);
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ASSERT_TRUE(parser.currentPage);
  const auto& elements = parser.currentPage->elements;
  ASSERT_EQ(elements.size(), 2u);
  ASSERT_EQ(elements[0]->getTag(), TAG_PageImage);
  ASSERT_EQ(elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(static_cast<const PageImage&>(*elements[0]).getImageBlock().getWidth(), 60);
  EXPECT_EQ(static_cast<const PageImage&>(*elements[1]).getImageBlock().getWidth(), 120);
}

TEST_F(ChapterHtmlSlimParserTest, ImageOnlyLinkAfterBreakKeepsItsDestination) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 24;
  const XML_Char* anchor[] = {"href", "#notes", nullptr};
  const XML_Char* img[] = {"src", "arrow.jpg", "alt", "Notes", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "a", anchor);
  ChapterHtmlSlimParser::startElement(&parser, "br", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "br");
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "a");
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->footnotes.size(), 1u);
  EXPECT_STREQ(parser.currentPage->footnotes[0].href, "#notes");
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements[0]);
  EXPECT_NE(image.getLinkId(), 0);
  EXPECT_EQ(image.getLinkId(), parser.currentPage->footnotes[0].linkId);
}

TEST_F(ChapterHtmlSlimParserTest, BlockImageLinkEndsOnTheImagePage) {
  parser.viewportHeight = 32;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 24;
  epub.optimizerImageHeight = 32;
  std::vector<std::unique_ptr<Page>> completed;
  parser.completePageFn = [&](std::unique_ptr<Page> page, auto...) { completed.push_back(std::move(page)); };
  const XML_Char* anchor[] = {"href", "#notes", nullptr};
  const XML_Char* img[] = {"src", "art.jpg", "alt", "Notes", "style", "display:block", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "a", anchor);
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::endElement(&parser, "a");
  ChapterHtmlSlimParser::characterData(&parser, "Plain", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_EQ(completed.size(), 1u);
  ASSERT_EQ(completed[0]->footnotes.size(), 1u);
  EXPECT_STREQ(completed[0]->footnotes[0].href, "#notes");
  ASSERT_TRUE(parser.currentPage);
  EXPECT_TRUE(parser.currentPage->footnotes.empty());
}

TEST_F(ChapterHtmlSlimParserTest, WideFirstOrnamentFitsIndentedLine) {
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 100;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 99;
  epub.optimizerImageHeight = 12;
  const XML_Char* para[] = {"style", "text-indent:12px;text-align:left", nullptr};
  const XML_Char* img[] = {"src", "arrow.jpg", "style", "display:inline", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", para);
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, " body", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  ASSERT_GE(parser.currentPage->elements.size(), 1u);
  const auto& image = *parser.currentPage->elements[0];
  ASSERT_EQ(image.getTag(), TAG_PageImage);
  EXPECT_EQ(image.xPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, BlockOrnamentClearsPrecedingCompressedText) {
  parser.lineCompression = 0.75f;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* img[] = {"src", "art.jpg", "style", "display:block", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "First", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ASSERT_TRUE(parser.currentPage);
  const auto& elements = parser.currentPage->elements;
  ASSERT_EQ(elements.size(), 2u);
  ASSERT_EQ(elements.back()->getTag(), TAG_PageImage);
  EXPECT_GE(elements.back()->yPos, elements.front()->yPos + renderer.getLineHeight(parser.fontId));
}

TEST_F(ChapterHtmlSlimParserTest, FirstLineWithLargeTopMarginFitsOnFirstPage) {
  parser.lineCompression = 0.75f;
  parser.viewportHeight = 32;
  const XML_Char* para[] = {"style", "margin-top:24px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", para);
  ChapterHtmlSlimParser::characterData(&parser, "First", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_EQ(parser.completedPageCount, 0);
  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, parser.viewportHeight - renderer.getLineHeight(parser.fontId));
}

TEST_F(ChapterHtmlSlimParserTest, TextBesideOrnamentFitsAbovePageFooter) {
  parser.lineCompression = 0.75f;
  parser.viewportHeight = 32;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  std::vector<std::unique_ptr<Page>> completed;
  parser.completePageFn = [&](std::unique_ptr<Page> page, auto...) { completed.push_back(std::move(page)); };
  const XML_Char* para[] = {"style", "margin-bottom:4px", nullptr};
  const XML_Char* img[] = {"src", "art.jpg", "style", "display:inline", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", para);
  ChapterHtmlSlimParser::characterData(&parser, "First", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "Next", 4);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_EQ(completed.size(), 1u);
  ASSERT_TRUE(parser.currentPage);
  const auto& elements = parser.currentPage->elements;
  ASSERT_EQ(elements.size(), 2u);
  EXPECT_LE(elements[0]->yPos + renderer.getLineHeight(parser.fontId), parser.viewportHeight);
}

TEST_F(ChapterHtmlSlimParserTest, OrnamentClearsPrecedingCompressedText) {
  parser.lineCompression = 0.75f;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 30;
  const XML_Char* img[] = {"src", "arrow.jpg", "style", "display:inline", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "First", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "img", img);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "Next", 4);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  const auto& elements = parser.currentPage->elements;
  ASSERT_EQ(elements.size(), 3u);
  ASSERT_EQ(elements.back()->getTag(), TAG_PageImage);
  EXPECT_GE(elements.back()->yPos, elements.front()->yPos + renderer.getLineHeight(parser.fontId));
}

TEST_F(ChapterHtmlSlimParserTest, PlacesSmallImageInsideTextLine) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  const auto& line = static_cast<const PageLine&>(*parser.currentPage->elements[0]);
  EXPECT_EQ(line.getBlock()->wordCount(), 2u);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements[1]);
  EXPECT_TRUE(image.isInlineImage());
  EXPECT_EQ(image.yPos, parser.currentPage->elements[0]->yPos);
  EXPECT_EQ(image.getImageBlock().getWidth(), 16);
  EXPECT_TRUE(parser.pendingInlineImages.empty());
}

TEST_F(ChapterHtmlSlimParserTest, WrapsTextAfterInlineImageWithoutSplittingTheImage) {
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 22;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "B", 1);
  parser.flushPartWordBuffer();
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[2]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, 4);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, parser.currentPage->elements[1]->yPos);
  EXPECT_EQ(parser.currentPage->elements[2]->yPos, 16);
}

TEST_F(ChapterHtmlSlimParserTest, AlignsTextWithTallerInlineImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 20;
  epub.optimizerImageHeight = 32;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  parser.makePages();

  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 16);
  EXPECT_EQ(parser.currentPage->elements[1]->yPos, 0);
  EXPECT_EQ(parser.currentPageNextY, 32);
}

TEST_F(ChapterHtmlSlimParserTest, HonorsExplicitBlockDisplayForSmallImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* attributes[] = {"src", "icon.jpg", "style", "display: block", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_GE(parser.currentPage->elements[1]->yPos, 16);
}

TEST_F(ChapterHtmlSlimParserTest, HonorsExplicitInlineDisplayForTallerImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 20;
  epub.optimizerImageHeight = 48;
  const XML_Char* attributes[] = {"src", "icon.jpg", "style", "display: inline", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  parser.makePages();

  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 32);
  EXPECT_EQ(parser.currentPage->elements[1]->yPos, 0);
  EXPECT_EQ(parser.currentPageNextY, 48);
}

TEST_F(ChapterHtmlSlimParserTest, BoundsPendingImagesInAnIconOnlyParagraph) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 1;
  epub.optimizerImageHeight = 1;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  for (int i = 0; i < 40; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
    EXPECT_LT(parser.pendingInlineImages.size(), parser.MAX_PENDING_INLINE_IMAGES);
  }
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  EXPECT_TRUE(parser.pendingInlineImages.empty());
  EXPECT_EQ(parser.currentPage->elements.size(), 40u);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenElementsSuppressContentAndResumeVisibleText) {
  for (const char* tag : {"p", "h1", "span", "div", "a", "table"}) {
    for (const char* value : {"hidden", "", "false"}) {
      const XML_Char* attributes[] = {"hidden", value, "style", "display: block", nullptr};
      ChapterHtmlSlimParser::startElement(&parser, tag, attributes);
      ChapterHtmlSlimParser::startElement(&parser, "span", nullptr);
      ChapterHtmlSlimParser::characterData(&parser, "HIDDEN ", 7);
      ChapterHtmlSlimParser::endElement(&parser, "span");
      ChapterHtmlSlimParser::endElement(&parser, tag);
      EXPECT_EQ(parser.currentTextBlock->size(), 0u);
      EXPECT_EQ(parser.partWordBufferIndex, 0);
    }
  }
  ChapterHtmlSlimParser::characterData(&parser, "Visible ", 8);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "Visible");
}

TEST_F(ChapterHtmlSlimParserTest, StablePageOffsetsCollapseClusteredWhitespace) {
  parser.trackReferenceCharacters = true;
  parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, 0, BlockStyle{}, true);

  constexpr char text[] = "  Alpha     Beta ";
  ChapterHtmlSlimParser::characterData(&parser, text, sizeof(text) - 1);
  parser.flushPartWordBuffer();

  ASSERT_EQ(parser.currentTextBlock->wordReferenceOffsets.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[0], 0u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[1], 6u);
  EXPECT_EQ(parser.referenceTextOffset, 10u);
  EXPECT_TRUE(parser.referenceWhitespacePending);
}

TEST_F(ChapterHtmlSlimParserTest, StablePageOffsetsResumeAfterNestedExcludedMarkup) {
  parser.trackReferenceCharacters = true;
  parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, 0, BlockStyle{}, true);

  ChapterHtmlSlimParser::startElement(&parser, "html", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "head", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "style", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "p { display: block; }", 21);
  ChapterHtmlSlimParser::endElement(&parser, "style");
  ChapterHtmlSlimParser::endElement(&parser, "head");
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "svg", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "metadata", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "not book text", 13);
  ChapterHtmlSlimParser::endElement(&parser, "metadata");
  ChapterHtmlSlimParser::endElement(&parser, "svg");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Visible text ", 13);
  parser.flushPartWordBuffer();

  EXPECT_EQ(parser.referenceExcludedUntilDepth, INT_MAX);
  EXPECT_EQ(parser.referenceTextOffset, 12u);
  ASSERT_EQ(parser.currentTextBlock->wordReferenceOffsets.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[0], 0u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[1], 8u);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenImageDoesNotReadImageDataWithoutCss) {
  parser.cssParser = nullptr;
  const XML_Char* attributes[] = {"hidden", "", "src", "missing.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  EXPECT_EQ(epub.streamReadCount, 0u);
  EXPECT_EQ(parser.currentPage, nullptr);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenIdsDoNotBecomeAnchorsOrTocPageBreaks) {
  parser.tocAnchors.push_back("hidden-chapter");
  const XML_Char* idFirst[] = {"id", "hidden-chapter", "hidden", "hidden", nullptr};
  const XML_Char* hiddenFirst[] = {"hidden", "", "id", "hidden-chapter", nullptr};
  for (auto* attributes : {idFirst, hiddenFirst}) {
    ChapterHtmlSlimParser::startElement(&parser, "h1", attributes);
    ChapterHtmlSlimParser::characterData(&parser, "Hidden", 6);
    ChapterHtmlSlimParser::endElement(&parser, "h1");
    EXPECT_TRUE(parser.pendingAnchorId.empty());
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    EXPECT_TRUE(parser.anchorData.empty());
    EXPECT_EQ(parser.completedPageCount, 0);
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
}

TEST_F(ChapterHtmlSlimParserTest, NumbersOrderedListsAndRestartsNestedCounters) {
  ChapterHtmlSlimParser::startElement(&parser, "ol", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "1.");

  ChapterHtmlSlimParser::startElement(&parser, "ol", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "1.");
  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::endElement(&parser, "ol");

  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "2.");
}

TEST_F(ChapterHtmlSlimParserTest, HonorsOrderedListStartAndItemValue) {
  const XML_Char* listAttributes[] = {"start", "5", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ol", listAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "5.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  const XML_Char* itemAttributes[] = {"value", "9", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "li", itemAttributes);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "9.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "10.");
}

TEST_F(ChapterHtmlSlimParserTest, SupportsNegativeOrderedListValues) {
  const XML_Char* listAttributes[] = {"start", "-2", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ol", listAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "-2.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "-1.");
}

TEST_F(ChapterHtmlSlimParserTest, SupportsMarkerFreeListsAndContainerInsets) {
  const XML_Char* listAttributes[] = {"style", "list-style-type: none; margin-left: 10px; padding-left: 5px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ul", listAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);

  EXPECT_TRUE(parser.currentTextBlock->isEmpty());
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 15);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenNestedListDoesNotResetOuterCounter) {
  ChapterHtmlSlimParser::startElement(&parser, "ol", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  EXPECT_EQ(parser.currentTextBlock->words[0], "1.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  const XML_Char* hidden[] = {"hidden", "", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ul", hidden);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::endElement(&parser, "ul");

  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "2.");
}

}  // namespace

namespace {
TEST_F(ChapterHtmlSlimParserTest, ScalableHeadingLevelsAndBodySizeCeiling) {
  renderer.scalableBaseSize = 12;
  const XML_Char* attrs[] = {nullptr};
  const uint8_t expected[] = {24, 18, 14, 12, 10, 8};
  for (int level = 1; level <= 6; ++level) {
    const char tag[] = {'h', static_cast<char>('0' + level), 0};
    ChapterHtmlSlimParser::startElement(&parser, tag, attrs);
    EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, expected[level - 1]);
    ChapterHtmlSlimParser::endElement(&parser, tag);
  }
  renderer.scalableBaseSize = 22;
  ChapterHtmlSlimParser::startElement(&parser, "h1", attrs);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 44);
}

TEST_F(ChapterHtmlSlimParserTest, BlockSizesInheritAndRestoreAcrossSiblings) {
  renderer.scalableBaseSize = 12;
  const XML_Char* parent[] = {"style", "font-size: 150%", nullptr};
  const XML_Char* child[] = {"style", "font-size: 0.5em", nullptr};
  const XML_Char* plain[] = {nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", parent);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
  ChapterHtmlSlimParser::startElement(&parser, "p", child);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 9);
  ChapterHtmlSlimParser::characterData(&parser, "Small", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
  ChapterHtmlSlimParser::characterData(&parser, "Parent", 6);
  ChapterHtmlSlimParser::startElement(&parser, "p", plain);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::endElement(&parser, "div");
  ChapterHtmlSlimParser::startElement(&parser, "p", plain);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 12);
}

TEST_F(ChapterHtmlSlimParserTest, TextAfterTableKeepsParentFontSize) {
  renderer.scalableBaseSize = 12;
  const XML_Char* parent[] = {"style", "font-size: 150%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", parent);
  ChapterHtmlSlimParser::startElement(&parser, "table", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "table");
  ASSERT_NE(parser.currentTextBlock, nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontScale, 384);
  ChapterHtmlSlimParser::characterData(&parser, "Parent", 6);
  ChapterHtmlSlimParser::endElement(&parser, "div");
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_FALSE(parser.currentPage->elements.empty());
  const auto& line = static_cast<const PageLine&>(*parser.currentPage->elements.back());
  EXPECT_EQ(line.getBlock()->getBlockStyle().fontSize, 18);
  EXPECT_EQ(line.getBlock()->getBlockStyle().lineHeight, 36);
}

TEST_F(ChapterHtmlSlimParserTest, SmallerBodyDeclarationsUseReaderSizeAfterCascade) {
  renderer.scalableBaseSize = 20;
  for (const char* value : {"90%", "0.9em", "0.9rem", "10pt", "14px"}) {
    const auto css = CssParser::parseInlineStyle(std::string("font-size: ") + value);
    BlockStyle style;
    EXPECT_TRUE(parser.applyBlockFontSize(css, "body", style)) << value;
    EXPECT_EQ(style.fontSize, 20) << value;
    EXPECT_EQ(style.fontScale, 256) << value;
  }
  for (const char* value : {"100%", "1em", "12pt", "16px", "120%", "1.5em"}) {
    const auto css = CssParser::parseInlineStyle(std::string("font-size: ") + value);
    BlockStyle style;
    EXPECT_FALSE(parser.applyBlockFontSize(css, "body", style)) << value;
    EXPECT_GE(style.fontSize, 20) << value;
  }
}

TEST_F(ChapterHtmlSlimParserTest, BodyNormalizationPreservesDirectTextAndDescendantHierarchy) {
  renderer.scalableBaseSize = 20;
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::None);
  cssParser.rulesBySelector_["body"] =
      CssParser::parseInlineStyle("font-size: 90%; text-align: right; text-indent: 10px; font-style: italic");
  ChapterHtmlSlimParser::startElement(&parser, "html", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 20);
  EXPECT_EQ(parser.effectiveInlineFontSize, 20);
  EXPECT_TRUE(parser.effectiveItalic);
  ChapterHtmlSlimParser::characterData(&parser, "Direct ", 7);
  const XML_Char* small[] = {"style", "font-size: 50%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", small);
  EXPECT_EQ(parser.effectiveInlineFontSize, 10);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  EXPECT_EQ(parser.effectiveInlineFontSize, 20);
  ChapterHtmlSlimParser::startElement(&parser, "div", nullptr);
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_FALSE(parser.currentPage->elements.empty());
  const auto& directLine = static_cast<const PageLine&>(*parser.currentPage->elements.front());
  EXPECT_EQ(directLine.getBlock()->wordFontSize(0), 20);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 20);
  EXPECT_EQ(parser.blockStyleBuf_[0].publisherAlignment, CssTextAlign::Right);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().textIndent, 10);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", small);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 10);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  const XML_Char* absolute[] = {"style", "font-size: 9pt", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", absolute);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 15);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "h2", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 30);
}

TEST_F(ChapterHtmlSlimParserTest, BodyInlineCascadeCanOverrideSmallerStylesheetDeclaration) {
  renderer.scalableBaseSize = 20;
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("font-size: 90%");
  const XML_Char* body[] = {"style", "font-size: 120%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", body);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 24);
}

TEST_F(ChapterHtmlSlimParserTest, SmallerInlineBodyOverridesLargerStylesheetWithoutChangingRootRem) {
  renderer.scalableBaseSize = 20;
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("font-size: 120%");
  const XML_Char* html[] = {"style", "font-size: 80%", nullptr};
  const XML_Char* body[] = {"style", "font-size: 0.9em", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "html", html);
  const auto root = parser.rootFontScale;
  ChapterHtmlSlimParser::startElement(&parser, "body", body);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 20);
  EXPECT_EQ(parser.effectiveInlineFontSize, 20);
  EXPECT_EQ(parser.rootFontScale, root);
  const XML_Char* rem[] = {"style", "font-size: 1rem", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", rem);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 16);
}

TEST_F(ChapterHtmlSlimParserTest, BodyNormalizationDoesNotClampRootOrUnchangedAndLargerDeclarations) {
  renderer.scalableBaseSize = 20;
  const XML_Char* html[] = {"style", "font-size: 80%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "html", html);
  for (const char* value : {"100%", "120%"}) {
    const auto css = CssParser::parseInlineStyle(std::string("font-size: ") + value);
    BlockStyle style;
    EXPECT_FALSE(parser.applyBlockFontSize(css, "body", style));
    EXPECT_LT(style.fontSize, 20);
  }
  BlockStyle inherited;
  EXPECT_FALSE(parser.applyBlockFontSize(CssStyle{}, "body", inherited));
  EXPECT_EQ(inherited.fontSize, 16);
  BlockStyle descendant;
  EXPECT_FALSE(parser.applyBlockFontSize(CssParser::parseInlineStyle("font-size: 90%"), "p", descendant));
  EXPECT_LT(descendant.fontSize, 16);
}

TEST_F(ChapterHtmlSlimParserTest, BodyNormalizationDoesNotAffectEmbeddedStyleOff) {
  renderer.scalableBaseSize = 20;
  parser.embeddedStyle = false;
  const XML_Char* body[] = {"style", "font-size: 90%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", body);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 20);
  EXPECT_EQ(parser.effectiveInlineFontSize, 0);
}

TEST_F(ChapterHtmlSlimParserTest, SmallMainTextUsesReaderSizeAndKeepsPublisherProportions) {
  // font-size: small (0.889) used to draw a 10 pt choice at 9 pt.
  const auto scale = static_cast<uint16_t>(0.889f * 256.0f + 0.5f);
  parser.setBodyTextScale(scale);
  const XML_Char* prose[] = {"style", "font-size: small", nullptr};
  const XML_Char* note[] = {"style", "font-size: x-small", nullptr};
  const XML_Char* inlineNote[] = {"style", "font-size: 80%", nullptr};
  for (uint8_t points = 8; points <= 22; ++points) {
    renderer.scalableBaseSize = points;
    ChapterHtmlSlimParser::startElement(&parser, "p", prose);
    EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, points);
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
  renderer.scalableBaseSize = 20;
  ChapterHtmlSlimParser::startElement(&parser, "p", note);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 17);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", prose);
  ChapterHtmlSlimParser::startElement(&parser, "span", inlineNote);
  EXPECT_EQ(parser.effectiveInlineFontSize, 16);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::startElement(&parser, "span", prose);
  EXPECT_EQ(parser.effectiveInlineFontSize, 20);
  ChapterHtmlSlimParser::endElement(&parser, "span");
}

struct BodyTextSizeTest : ChapterHtmlSlimParserTest {
  const std::string longText = std::string(900, 'x');
  const std::string shortText = std::string(200, 'y');

  EpubBodyTextSize measure(const std::string& body, const std::string& htmlStyle = "") {
    const std::string html =
        "<html style='" + htmlStyle + "'><head><title>T</title></head><body>" + body + "</body></html>";
    EpubBodyTextSize size;
    EXPECT_TRUE(ChapterHtmlSlimParser::measureBodyText(html, cssParser, size));
    return size;
  }

  void restart(const uint8_t points, const uint16_t scale) {
    parser.currentTextBlock = std::make_unique<ParsedText>(false);
    parser.inlineStyleCount_ = 0;
    parser.blockStyleCount_ = 1;
    parser.depth = 0;
    parser.rootFontScale = 256;
    parser.effectiveInlineFontSize = 0;
    blockStyles[0] = {};
    renderer.scalableBaseSize = points;
    parser.setBodyTextScale(scale);
  }

  // The size drawn for text inside these nested elements.
  int drawn(const std::vector<std::pair<const char*, const char*>>& elements) {
    for (const auto& [tag, style] : elements) {
      const XML_Char* attributes[] = {"style", style, nullptr};
      ChapterHtmlSlimParser::startElement(&parser, tag, attributes);
    }
    const int inlineSize = parser.effectiveInlineFontSize;
    return inlineSize ? inlineSize : parser.currentTextBlock->getBlockStyle().fontSize;
  }
};

TEST_F(BodyTextSizeTest, ConflictingChaptersNeedAgreement) {
  BodyTextSamples samples;
  EXPECT_EQ(samples.result(), 256);
  samples.add(230, 55);
  samples.add(220, 1100);
  EXPECT_EQ(samples.result(), 220);
  samples.add(244, 1000);
  EXPECT_EQ(samples.result(), 256);
  EXPECT_FALSE(samples.settled());
  auto agreed = samples;
  agreed.add(220, 1200);
  EXPECT_TRUE(agreed.settled());
  EXPECT_EQ(agreed.result(), 220);
  samples.add(280, 1200);
  EXPECT_EQ(samples.result(), 256);
}

TEST_F(BodyTextSizeTest, RightAlignedRtlProseCountsInBothModes) {
  const std::string text = "<p style='font-size:85%'>" + longText + "</p></div>";
  for (const auto* start :
       {"<div dir='rtl' style='text-align:right'>", "<div style='direction:rtl;text-align:right'>"}) {
    auto size = measure(start + text);
    EXPECT_EQ(size.scales[0], 218);
    EXPECT_EQ(size.scales[1], 218);
  }
  EXPECT_EQ(measure("<div dir='ltr' style='text-align:right'>" + text).bytes[0], 0u);
}

TEST_F(BodyTextSizeTest, EachModeMeasuresOnlyVisibleText) {
  cssParser.descendantRules_.push_back({".text", "p", CssParser::parseInlineStyle("display:none"), 257, 0, false});
  auto size = measure("<div class='text'><p style='font-size:85%'>" + longText + "</p></div><p>" + shortText + "</p>");
  EXPECT_EQ(size.scales[0], 256);
  EXPECT_EQ(size.scales[1], 218);
  EXPECT_LT(size.bytes[0], size.bytes[1]);
  size = measure("<div style='visibility:hidden'>" + longText + "<p style='visibility:visible;font-size:85%'>" +
                 shortText + "</p></div>");
  EXPECT_EQ(size.scales[0], 218);
  EXPECT_EQ(size.scales[1], 218);
}

TEST_F(BodyTextSizeTest, NeedsMostOfTheProse) {
  cssParser.rulesBySelector_[".prose"] = CssParser::parseInlineStyle("font-size: small");
  const std::string prose = "<p class='prose'>" + longText + "</p>";
  const std::string plain = "<p>" + longText + "</p>";
  const std::string note = "<p style='font-size: x-small'>" + shortText + "</p>";
  EXPECT_EQ(measure("<h1>" + longText + longText + "</h1>" + prose + note).scales[0], 228);
  EXPECT_EQ(measure(prose + note).bytes[0], 1100u);
  EXPECT_EQ(measure(plain + note).scales[0], 256);
  EXPECT_EQ(measure(prose + plain).scales[0], 256);  // No size covers more than half.
  EXPECT_EQ(measure("<blockquote>" + prose + "</blockquote>" + plain).scales[0], 256);
  EXPECT_EQ(measure("<div class='prose'>" + longText + "</div>").scales[0], 228);
  EXPECT_EQ(measure("<p><span class='prose'>" + longText + "</span></p>").scales[0], 228);
  EXPECT_EQ(measure("<h1>Title</h1>").bytes[0], 0u);
  // A smaller body rule is already ignored; only what the paragraphs add counts.
  cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle("font-size: 90%");
  EXPECT_EQ(measure(plain).scales[0], 256);
}

TEST_F(BodyTextSizeTest, SmallerPassagesInANormalBookStaySmaller) {
  // Some smaller words, some smaller paragraphs, and no size covering half.
  const std::string words = "<p>" + longText + "<span style='font-size: small'>" + shortText + "</span></p>";
  const std::string passage = "<p style='font-size: 80%'>" + shortText + "</p>";
  EXPECT_EQ(measure(words + passage + words).scales[0], 256);
  std::string mixed;
  for (const char* size : {"70%", "80%", "90%"}) mixed += "<p style='font-size: " + std::string(size) + "'>x y z</p>";
  // No majority, even though every size is smaller. Preserve the original proportions.
  EXPECT_EQ(measure(mixed).scales[0], 256);
  EXPECT_EQ(measure(mixed + "<p>x y z</p>").scales[0], 256);

  restart(10, 256);
  EXPECT_EQ(drawn({{"p", ""}}), 10);
  restart(10, 256);
  EXPECT_EQ(drawn({{"p", "font-size: 80%"}}), 8);
  restart(10, 256);
  EXPECT_EQ(drawn({{"p", ""}, {"span", "font-size: small"}}), 9);
}

TEST_F(BodyTextSizeTest, EveryUnitGivesTheChosenSize) {
  for (const char* style : {"font-size: small", "font-size: 85%", "font-size: 0.8em", "font-size: 0.75rem",
                            "font-size: 13px", "font-size: 10pt"}) {
    const std::string paragraph = "<p style='" + std::string(style) + "'>" + longText + "</p>";
    const std::string span = "<p><span style='" + std::string(style) + "'>" + longText + "</span></p>";
    const auto scale = measure(paragraph).scales[0];
    EXPECT_LT(scale, 256) << style;
    EXPECT_EQ(measure(span).scales[0], scale) << style;
    for (uint8_t points = 8; points <= 22; ++points) {
      restart(points, scale);
      EXPECT_EQ(drawn({{"p", style}}), points) << style;
      restart(points, scale);
      EXPECT_EQ(drawn({{"p", ""}, {"span", style}}), points) << style;
    }
  }
}

TEST_F(BodyTextSizeTest, SizesOnTransparentWrappersCountOnlyWhereLayoutUsesThem) {
  const std::string style = "font-size: 85%";
  const std::string text = "<p>" + longText + "</p>";
  for (const std::string tag : {"section", "article", "main"}) {
    EXPECT_EQ(measure("<" + tag + " style='" + style + "'>" + text + "</" + tag + ">").scales[0], 256) << tag;
    restart(10, 256);
    EXPECT_EQ(drawn({{tag.c_str(), style.c_str()}, {"p", ""}}), 10) << tag;
  }
  const auto scale = measure("<div style='" + style + "'>" + text + "</div>").scales[0];
  EXPECT_EQ(scale, 218);
  restart(10, scale);
  EXPECT_EQ(drawn({{"div", style.c_str()}, {"p", ""}}), 10);
}

TEST_F(BodyTextSizeTest, RemSizesFollowASmallRootAtEveryReaderSize) {
  const auto scale = measure("<p style='font-size: 1.4rem'>" + longText + "</p>", "font-size: 62.5%").scales[0];
  EXPECT_EQ(scale, 224 | EpubBodyTextSize::SMALL_ROOT);
  // Normal text in the same kind of book was never smaller, but the smallest size
  // was applied to html first, so every choice below 13 drew at 13.
  const auto normal = measure("<p style='font-size: 1.6rem'>" + longText + "</p>", "font-size: 62.5%").scales[0];
  EXPECT_EQ(normal, 256 | EpubBodyTextSize::SMALL_ROOT);
  for (uint8_t points = 8; points <= 22; ++points) {
    restart(points, scale);
    EXPECT_EQ(drawn({{"html", "font-size: 62.5%"}, {"body", ""}, {"p", "font-size: 1.4rem"}}), points);
    restart(points, normal);
    EXPECT_EQ(drawn({{"html", "font-size: 62.5%"}, {"body", ""}, {"p", "font-size: 1.6rem"}}), points);
  }
}

TEST_F(BodyTextSizeTest, LargerMainTextUsesReaderSizeToo) {
  const auto check = [this](const char* bodyStyle, const char* style) {
    cssParser.rulesBySelector_["body"] = CssParser::parseInlineStyle(bodyStyle);
    const std::string prose = "<p style='" + std::string(style) + "'>" + longText + "</p>";
    const auto scale = measure(prose).scales[0];
    EXPECT_GT(scale, 256) << bodyStyle << style;
    for (uint8_t points = 8; points <= 22; ++points) {
      restart(points, scale);
      EXPECT_EQ(drawn({{"html", ""}, {"body", ""}, {"p", style}}), points) << bodyStyle << style;
    }
  };
  check("", "font-size: 1.2em");
  check("", "font-size: 14pt");
  check("font-size: 120%", "");
  // Layout ignores the smaller body size, which left these paragraphs at 160%.
  check("font-size: 62.5%", "font-size: 1.6em");
  cssParser.rulesBySelector_.clear();

  // A heading keeps its proportion, and larger passages in a normal book stay larger.
  restart(10, measure("<p style='font-size: 1.2em'>" + longText + "</p>").scales[0]);
  EXPECT_EQ(drawn({{"html", ""}, {"body", ""}, {"h1", "font-size: 2.4em"}}), 20);
  const std::string passage = "<p style='font-size: 1.2em'>" + shortText + "</p>";
  EXPECT_EQ(measure("<p>" + longText + "</p>" + passage).scales[0], 256);
}

TEST_F(BodyTextSizeTest, DropCapsSpanTheSameLinesInEveryUnit) {
  const auto lines = [this](const char* rootStyle, const char* style, const char* capStyle) {
    const auto scale = measure("<p style='" + std::string(style) + "'>" + longText + "</p>", rootStyle).scales[0];
    restart(10, scale);
    parser.dropCap = {};
    EXPECT_EQ(drawn({{"html", rootStyle}, {"body", ""}, {"p", style}}), 10) << style;
    const XML_Char* cap[] = {"style", capStyle, nullptr};
    ChapterHtmlSlimParser::startElement(&parser, "span", cap);
    return static_cast<int>(parser.dropCap.lines);
  };
  EXPECT_EQ(lines("", "", "font-size: 3em"), 3);
  EXPECT_EQ(lines("", "", "font-size: 48px"), 3);
  EXPECT_EQ(lines("", "font-size: small", "font-size: 3em"), 3);
  EXPECT_EQ(lines("", "font-size: 1.4em", "font-size: 300%"), 3);
  EXPECT_EQ(lines("", "font-size: 13px", "font-size: 39px"), 3);
  EXPECT_EQ(lines("", "font-size: 20px", "font-size: 60px"), 3);
  EXPECT_EQ(lines("", "font-size: 9pt", "font-size: 27pt"), 3);
  EXPECT_EQ(lines("font-size: 62.5%", "font-size: 1.6rem", "font-size: 4.8rem"), 3);
  // Opening words that are the same size or a little larger are not drop caps.
  EXPECT_EQ(lines("font-size: 62.5%", "font-size: 1.6rem", "font-size: 1.6rem"), 0);
  EXPECT_EQ(lines("", "font-size: 20px", "font-size: 24px"), 0);
}

TEST_F(BodyTextSizeTest, SingleLettersAndWordsKeepTheirProportions) {
  // The main text is drawn at 20, whatever size the book gives it.
  for (const char* style : {"font-size: small", "font-size: 1.4em", "font-size: 13px"}) {
    const auto scale = measure("<p style='" + std::string(style) + "'>" + longText + "</p>").scales[0];
    for (const auto& [word, points] :
         {std::pair{"font-size: 75%", 15}, {"font-size: 1.25em", 25}, {"font-size: 2em", 40}}) {
      restart(20, scale);
      EXPECT_EQ(drawn({{"html", ""}, {"body", ""}, {"p", style}, {"b", word}}), points) << style << word;
    }
  }
}

TEST_F(BodyTextSizeTest, BuiltInFontSizesDoNotRoundSpanTextUp) {
  renderer.builtinSizesOnly = true;
  for (const char* style : {"font-size: 0.889em", "font-size: 0.9em", "font-size: 0.8em", "font-size: 75%"}) {
    const auto scale = measure("<p><span style='" + std::string(style) + "'>" + longText + "</span></p>").scales[0];
    for (const uint8_t points : {10, 12, 14, 16}) {
      restart(points, scale);
      EXPECT_EQ(drawn({{"p", ""}, {"span", style}}), points) << style;
    }
  }
}

TEST_F(BodyTextSizeTest, BalancedModeIsMeasuredWithTheRulesItUses) {
  cssParser.rulesBySelector_[".prose"] = CssParser::parseInlineStyle("font-size: 85%");
  auto size = measure("<p class='prose'>" + longText + "</p>");
  EXPECT_EQ(size.scales[EpubBodyTextSize::lookup(EpubRenderMode::CrossInkDefault)], 218);
  EXPECT_EQ(size.scales[EpubBodyTextSize::lookup(EpubRenderMode::Balanced)], 218);
  // Balanced ignores rules that depend on a parent, so its text is already the normal size.
  cssParser.rulesBySelector_.clear();
  cssParser.descendantRules_.push_back({".text", "p", CssParser::parseInlineStyle("font-size: 85%"), 257, 0, false});
  size = measure("<div class='text'><p>" + longText + "</p></div>");
  EXPECT_EQ(size.scales[EpubBodyTextSize::lookup(EpubRenderMode::CrossInkDefault)], 218);
  EXPECT_EQ(size.scales[EpubBodyTextSize::lookup(EpubRenderMode::Balanced)], 256);
}

TEST_F(ChapterHtmlSlimParserTest, RootRelativeSizesAndAbsoluteSizesRespectReaderZoom) {
  renderer.scalableBaseSize = 16;
  const XML_Char* html[] = {"style", "font-size: 125%", nullptr};
  const XML_Char* body[] = {"style", "font-size: 150%", nullptr};
  const XML_Char* rem[] = {"style", "font-size: 1rem", nullptr};
  const XML_Char* points[] = {"style", "font-size: 12pt", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "html", html);
  ChapterHtmlSlimParser::startElement(&parser, "body", body);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 30);
  ChapterHtmlSlimParser::startElement(&parser, "p", rem);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 20);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", points);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 16);
}

TEST_F(ChapterHtmlSlimParserTest, PublisherSizeOverridesHeadingDefaultAndInlineSizesStayUniform) {
  renderer.scalableBaseSize = 12;
  const XML_Char* heading[] = {"style", "font-size: 150%", nullptr};
  const XML_Char* span[] = {"style", "font-size: 300%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "h1", heading);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
  ChapterHtmlSlimParser::startElement(&parser, "span", span);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
}

TEST_F(ChapterHtmlSlimParserTest, BitmapAndLightModesKeepUniformSize) {
  const XML_Char* heading[] = {"style", "font-size: 200%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "h1", heading);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 0);
  ChapterHtmlSlimParser::endElement(&parser, "h1");
  renderer.scalableBaseSize = 12;
  parser.renderMode = EpubRenderMode::Light;
  ChapterHtmlSlimParser::startElement(&parser, "h1", heading);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 0);
}

TEST_F(ChapterHtmlSlimParserTest, DisabledPublisherStylingKeepsSemanticHeadings) {
  renderer.scalableBaseSize = 12;
  parser.embeddedStyle = false;
  const XML_Char* heading[] = {"style", "font-size: 300%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "h2", heading);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().fontSize, 18);
}

TEST_F(ChapterHtmlSlimParserTest, LargerHeadingsWrapAndReserveTheirActualHeight) {
  renderer.scalableBaseSize = 12;
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 100;
  const XML_Char* attrs[] = {nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "h1", attrs);
  const char* text = "four four four four four four four four";
  ChapterHtmlSlimParser::characterData(&parser, text, std::strlen(text));
  ChapterHtmlSlimParser::endElement(&parser, "h1");
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_GT(parser.currentPage->elements.size(), 2u);
  int previousY = -48;
  for (const auto& element : parser.currentPage->elements) {
    ASSERT_EQ(element->getTag(), TAG_PageLine);
    const auto& line = static_cast<const PageLine&>(*element);
    EXPECT_EQ(line.getBlock()->getBlockStyle().fontSize, 24);
    EXPECT_EQ(line.getBlock()->getBlockStyle().lineHeight, 48);
    EXPECT_GE(line.yPos - previousY, 48);
    previousY = line.yPos;
  }
}

TEST(CssFontSizeTest, StrictValuesAndCascade) {
  for (const char* value : {"12badpx", "12foorem", "10vw", "12", "nanem", "-2em", "0px"}) {
    EXPECT_FALSE(CssParser::parseInlineStyle(std::string("font-size: ") + value).hasFontSize()) << value;
  }
  for (const char* value : {"150%", "1.25em", "1rem", "12pt", "16px", "larger", "small", "inherit"}) {
    EXPECT_TRUE(CssParser::parseInlineStyle(std::string("font-size: ") + value).hasFontSize()) << value;
  }
  const auto style = CssParser::parseInlineStyle("font-size: 150%; font-size: nonsense");
  EXPECT_TRUE(style.hasFontSize());
  EXPECT_FLOAT_EQ(style.fontSize.value(), 150);
}
}  // namespace

TEST(CssBorderTest, SuppressionAndDeclarationOrder) {
  for (const char* declarations :
       {"border: none", "border: HIDDEN !important", "border: 0", "border: solid 0px black", "border-style: none",
        "border-width: 0rem", "border-width: 0 0px 0em 0pt", "border-style: none hidden",
        "border: solid; border-style: none", "border-width: 0; border-style: solid",
        "border: none; border-style: solid; border-width: 0",
        "border-top: none; border-right: 0; border-bottom: hidden; border-left-width: 0"}) {
    SCOPED_TRACE(declarations);
    const auto style = CssParser::parseInlineStyle(declarations);
    EXPECT_TRUE(style.defined.border);
    EXPECT_TRUE(style.suppressesHorizontalRule());
  }
  for (const char* declarations :
       {"", "border: solid", "border-style: dashed", "border-width: thin", "border-top: none",
        "border: none; border: 1px solid black", "border: none; border-top-style: solid", "border-width: 0 1px",
        "border: 0; border-width: 2px; border-style: solid", "border-style: none; border-style: solid"}) {
    EXPECT_FALSE(CssParser::parseInlineStyle(declarations).suppressesHorizontalRule()) << declarations;
  }
}

TEST(CssBorderTest, InvalidLonghandsDoNotOverrideSuppression) {
  for (const char* value : {"-1px", "1badpx", "nanpx", "2%", "2", "nonsense", "1px 1px 1px 1px 1px"}) {
    const auto style = CssParser::parseInlineStyle(std::string("border-width: 0; border-width: ") + value);
    EXPECT_TRUE(style.suppressesHorizontalRule()) << value;
  }
  EXPECT_TRUE(CssParser::parseInlineStyle("border-style: none; border-style: nonsense").suppressesHorizontalRule());
}

TEST(CssBorderTest, CascadeRestoresEdgesWithoutLosingZeroWidths) {
  auto style = CssParser::parseInlineStyle("border: none");
  style.applyOver(CssParser::parseInlineStyle("border-top-style: solid"));
  EXPECT_FALSE(style.suppressesHorizontalRule());
  style.applyOver(CssParser::parseInlineStyle("border-top-width: 0"));
  EXPECT_TRUE(style.suppressesHorizontalRule());
  style.applyOver(CssParser::parseInlineStyle("border-top-width: medium"));
  EXPECT_FALSE(style.suppressesHorizontalRule());
  style.reset();
  EXPECT_FALSE(style.defined.border);
  EXPECT_FALSE(style.suppressesHorizontalRule());
}

TEST_F(ChapterHtmlSlimParserTest, CackleTransitionKeepsOnlyPublisherOrnament) {
  cssParser.rulesBySelector_["hr.transition"] = CssParser::parseInlineStyle("display: block; border: none; margin: 0");
  cssParser.rulesBySelector_["div.ornament"] = CssParser::parseInlineStyle("text-align: center; margin: 0");
  const XML_Char* hrAttrs[] = {"class", "transition", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "hr", hrAttrs);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  EXPECT_EQ(parser.currentPageNextY, 0);
  const XML_Char* ornamentAttrs[] = {"class", "ornament", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", ornamentAttrs);
  ChapterHtmlSlimParser::characterData(&parser, "—", 3);
  ChapterHtmlSlimParser::endElement(&parser, "div");
  // Starting the following paragraph seals the ornament's text block.
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.depth, 1);
}

TEST_F(ChapterHtmlSlimParserTest, SuppressedRuleRetainsExplicitSpacing) {
  const XML_Char* attrs[] = {"style", "border: none; margin: 7px 0 9px; padding: 2px 0 3px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "hr", attrs);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  ASSERT_NE(parser.currentPage, nullptr);
  EXPECT_TRUE(parser.currentPage->elements.empty());
  EXPECT_EQ(parser.currentPageNextY, 21);
}

TEST_F(ChapterHtmlSlimParserTest, ImageBackedTransitionKeepsVisibleFallback) {
  // Publisher CSS from Monsters of Ohio, chapter 21 (two thematic breaks).
  cssParser.rulesBySelector_["hr.transition"] = CssParser::parseInlineStyle(
      "background: url(../images/asterisks.jpg) no-repeat center; height: 1em; border: none; margin: 1em 0");
  const XML_Char* attrs[] = {"class", "transition", nullptr};
  for (int i = 0; i < 2; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "hr", attrs);
    ChapterHtmlSlimParser::endElement(&parser, "hr");
  }
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  for (const auto& element : parser.currentPage->elements) EXPECT_EQ(element->getTag(), TAG_PageHorizontalRule);
}

TEST(CssBackgroundImageTest, BorderlessFallbackFollowsBackgroundCascade) {
  auto style = CssParser::parseInlineStyle("border: none; background: url(ornament.jpg) no-repeat center");
  EXPECT_FALSE(style.suppressesHorizontalRule());
  style.applyOver(CssParser::parseInlineStyle("background-color: white"));
  EXPECT_FALSE(style.suppressesHorizontalRule());
  style.applyOver(CssParser::parseInlineStyle("background-image: none"));
  EXPECT_TRUE(style.suppressesHorizontalRule());
  style.applyOver(CssParser::parseInlineStyle("background-image: URL( 'ornament.jpg' ) !important"));
  EXPECT_FALSE(style.suppressesHorizontalRule());
  style.applyOver(CssParser::parseInlineStyle("background: white"));
  EXPECT_TRUE(style.suppressesHorizontalRule());
  EXPECT_FALSE(
      CssParser::parseInlineStyle("border: none; background-image: url(ornament.jpg)").suppressesHorizontalRule());
  EXPECT_TRUE(CssParser::parseInlineStyle("border: none; background: none").suppressesHorizontalRule());
  style.reset();
  EXPECT_FALSE(style.defined.anySet());
}

TEST_F(ChapterHtmlSlimParserTest, HiddenImageBackedTransitionStaysHidden) {
  const XML_Char* attrs[] = {"style", "display: none; border: none; background-image: url(ornament.jpg)", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "hr", attrs);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  EXPECT_TRUE(!parser.currentPage || parser.currentPage->elements.empty());
}

TEST_F(ChapterHtmlSlimParserTest, ParentBackgroundDoesNotRevealBorderlessRule) {
  const XML_Char* parent[] = {"style", "background-image: url(ornament.jpg)", nullptr};
  const XML_Char* attrs[] = {"style", "border: none", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", parent);
  ChapterHtmlSlimParser::startElement(&parser, "hr", attrs);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  EXPECT_TRUE(!parser.currentPage || parser.currentPage->elements.empty());
}

TEST_F(ChapterHtmlSlimParserTest, PlainAndExplicitlyVisibleRulesStillRender) {
  ChapterHtmlSlimParser::startElement(&parser, "hr", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  const XML_Char* attrs[] = {"style", "border: none; border-top: 1px solid black", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "hr", attrs);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  for (const auto& element : parser.currentPage->elements) EXPECT_EQ(element->getTag(), TAG_PageHorizontalRule);
}

TEST_F(ChapterHtmlSlimParserTest, ParentBorderDoesNotHideChildRule) {
  const XML_Char* attrs[] = {"style", "border: none", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", attrs);
  ChapterHtmlSlimParser::startElement(&parser, "hr", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "hr");
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageHorizontalRule);
}

TEST_F(ChapterHtmlSlimParserTest, SoftFlushAppliesTopSpacingOnFirstEmittedLineOnly) {
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 40;
  BlockStyle style;
  style.marginTop = 7;
  style.paddingTop = 5;
  style.marginBottom = 9;
  style.paddingBottom = 3;
  style.textIndent = 8;
  style.textIndentDefined = true;
  parser.currentTextBlock->setBlockStyle(style);
  parser.currentTextBlock->addWord("one", EpdFontFamily::REGULAR);
  parser.flushLongTextRunIfNeeded(true);
  EXPECT_EQ(parser.wordsExtractedInBlock, 0);
  EXPECT_EQ(parser.currentPageNextY, 0);
  EXPECT_FALSE(parser.currentTextBlock->isContinuation());
  for (int i = 0; i < 8; ++i) parser.currentTextBlock->addWord("one", EpdFontFamily::REGULAR);
  parser.flushLongTextRunIfNeeded(true);
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_GT(parser.currentPage->elements.size(), 0u);
  EXPECT_EQ(parser.currentPage->elements.front()->yPos, 12);
  const int emitted = parser.currentPage->elements.size();
  EXPECT_EQ(parser.currentPageNextY, 12 + emitted * 16);
  EXPECT_TRUE(parser.currentTextBlock->isContinuation());
  parser.makePages();
  EXPECT_EQ(parser.currentPageNextY, 24 + int(parser.currentPage->elements.size()) * 16);
  for (size_t i = 0; i < parser.currentPage->elements.size(); ++i) {
    EXPECT_EQ(parser.currentPage->elements[i]->yPos, 12 + int(i) * 16);
  }
}

TEST_F(ChapterHtmlSlimParserTest, EmptyFinalFlushDoesNotConsumeTopSpacing) {
  BlockStyle style;
  style.marginTop = 7;
  style.paddingTop = 5;
  parser.currentTextBlock->setBlockStyle(style);
  parser.makePages();
  EXPECT_EQ(parser.currentPageNextY, 0);
  parser.currentTextBlock->addWord("one", EpdFontFamily::REGULAR);
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements.front()->yPos, 12);
}

TEST_F(ChapterHtmlSlimParserTest, FullyFlushedParagraphResetsSpacingForReusedBlock) {
  BlockStyle style;
  style.marginTop = 7;
  style.paddingTop = 5;
  parser.currentTextBlock->setBlockStyle(style);
  parser.currentTextBlock->addWord("one", EpdFontFamily::REGULAR);
  parser.flushLongTextRunIfNeeded(true, true);
  EXPECT_EQ(parser.currentPageNextY, 28);
  parser.currentTextBlock->addWord("two", EpdFontFamily::REGULAR);
  parser.flushLongTextRunIfNeeded(true, true);
  EXPECT_EQ(parser.currentPageNextY, 44);
  parser.startNewTextBlock(style);
  parser.currentTextBlock->addWord("three", EpdFontFamily::REGULAR);
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  EXPECT_EQ(parser.currentPage->elements.back()->yPos, 56);
}

TEST_F(ChapterHtmlSlimParserTest, LongParagraphKeepsWordAcrossCallbacksWhole) {
  expectWordAcrossLayoutThreshold("spli", "tword");
}

TEST_F(ChapterHtmlSlimParserTest, LongParagraphKeepsCyrillicWordAcrossCallbacksWhole) {
  expectWordAcrossLayoutThreshold("при", "мер");
}

TEST_F(ChapterHtmlSlimParserTest, LongParagraphKeepsCombiningMarkWithBaseAcrossCallbacks) {
  expectWordAcrossLayoutThreshold("क", "िताब");
}

TEST_F(ChapterHtmlSlimParserTest, ReadingAidByteLimitKeepsWordAcrossCallbacksWhole) {
  parser.focusReadingEnabled = true;
  expectWordAcrossLayoutThreshold("spli", "tword");
}

TEST_F(ChapterHtmlSlimParserTest, CombinedReadingAidByteLimitKeepsWordAcrossCallbacksWhole) {
  parser.focusReadingEnabled = true;
  parser.guideReadingEnabled = true;
  expectWordAcrossLayoutThreshold("spli", "tword");
}

TEST_F(ChapterHtmlSlimParserTest, FragmentAppendChecksBoundBeforeCallbackEnds) {
  renderer.textAdvancePerChar = 4;
  for (size_t i = 0; i < parser.bufferedWordsBeforeLayoutLimit() + 1; ++i) {
    std::strcpy(parser.partWordBuffer(), "word");
    parser.partWordBufferIndex = 4;
    parser.flushPartWordBuffer();
  }
  EXPECT_GT(parser.wordsExtractedInBlock, 0);
  EXPECT_LE(parser.currentTextBlock->size(), parser.bufferedWordsBeforeLayoutLimit());
}

TEST_F(ChapterHtmlSlimParserTest, HugeCjkCallbackDoesNotRetainWholeRunCapacity) {
  renderer.textAdvancePerChar = 4;
  std::string text;
  for (int i = 0; i < 6000; ++i) text += "\xE4\xB8\xAD";
  parser.completePageFn = [](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) {};
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  parser.flushPartWordBuffer();
  EXPECT_FALSE(parser.lowMemoryAbort);
  EXPECT_GT(parser.wordsExtractedInBlock, 5000);
  EXPECT_LT(parser.currentTextBlock->wordStyles.capacity(), 1024u);
  EXPECT_EQ(parser.visibleTextOffset, 6000u);
  EXPECT_EQ(parser.wordsExtractedInBlock + parser.currentTextBlock->size(), 6000u);
  if (!parser.currentTextBlock->isEmpty()) {
    EXPECT_EQ(parser.currentTextBlock->visibleOffsetAt(0), uint32_t(parser.wordsExtractedInBlock));
  }
}

TEST_F(ChapterHtmlSlimParserTest, FragmentFlushKeepsRubyGroupBuffered) {
  renderer.textAdvancePerChar = 4;
  parser.inRuby = true;
  for (size_t i = 0; i < parser.bufferedWordsBeforeLayoutLimit() + 1; ++i) {
    std::strcpy(parser.partWordBuffer(), "word");
    parser.partWordBufferIndex = 4;
    parser.flushPartWordBuffer();
  }
  EXPECT_EQ(parser.wordsExtractedInBlock, 0);
  EXPECT_EQ(parser.currentTextBlock->size(), parser.bufferedWordsBeforeLayoutLimit() + 1);
  parser.inRuby = false;
  parser.flushLongTextRunIfNeeded();
  EXPECT_GT(parser.wordsExtractedInBlock, 0);
}

TEST_F(ChapterHtmlSlimParserTest, FragmentFlushKeepsBufferedTableCellIntact) {
  renderer.textAdvancePerChar = 4;
  ChapterHtmlSlimParser::startElement(&parser, "table", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "tr", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "td", nullptr);
  ASSERT_NE(parser.currentTableBuffer, nullptr);
  for (size_t i = 0; i < parser.bufferedWordsBeforeLayoutLimit() + 1; ++i) {
    std::strcpy(parser.partWordBuffer(), "word");
    parser.partWordBufferIndex = 4;
    parser.flushPartWordBuffer();
  }
  EXPECT_EQ(parser.wordsExtractedInBlock, 0);
  EXPECT_EQ(parser.currentTextBlock->size(), parser.bufferedWordsBeforeLayoutLimit() + 1);
}

TEST_F(ChapterHtmlSlimParserTest, LegacyNamedEndnoteBuildsTargetedPreview) {
  parser.completePageFn = [](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) {};
  Storage.files[filepath] =
      "<html><body><div id='edn1'><p><a name='_edn1' href='chapter.xhtml#ref1'>1</a>First note.</p></div>"
      "<div id='edn2'><p><a name='_edn2' href='chapter.xhtml#ref2'>2</a>Second note.</p></div></body></html>";
  parser.previewAnchor = "_edn2";
  parser.previewMaxPages = 3;
  ASSERT_TRUE(parser.parseAndBuildPages());
  EXPECT_TRUE(parser.previewAnchorFound);
  const auto& anchors = parser.getAnchors();
  EXPECT_NE(std::find(anchors.begin(), anchors.end(), std::make_pair(std::string("_edn2"), uint16_t{0})),
            anchors.end());
  EXPECT_GT(parser.completedPageCount, 0);
}

TEST_F(ChapterHtmlSlimParserTest, NamedAnchorCanBeIndexedForNavigation) {
  parser.completePageFn = [](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) {};
  Storage.files[filepath] =
      "<html><body><p><a name='legacy' href='chapter.xhtml#ref'>1</a>Note text.</p>"
      "<p name='not-a-target'>Other text.</p></body></html>";
  ASSERT_TRUE(parser.parseAndBuildPages());
  const auto& anchors = parser.getAnchors();
  EXPECT_NE(std::find(anchors.begin(), anchors.end(), std::make_pair(std::string("legacy"), uint16_t{0})),
            anchors.end());
  EXPECT_EQ(std::find(anchors.begin(), anchors.end(), std::make_pair(std::string("not-a-target"), uint16_t{0})),
            anchors.end());
}

TEST_F(ChapterHtmlSlimParserTest, SingleHugeCallbackHonorsPreviewPageLimit) {
  renderer.textAdvancePerChar = 4;
  parser.viewportHeight = 48;
  parser.previewAnchor = "note";
  parser.previewMaxPages = 1;
  parser.previewAnchorFound = true;
  int pages = 0;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) { ++pages; };
  std::string text;
  for (int i = 0; i < 2000; ++i) text += "word ";
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  EXPECT_TRUE(parser.previewStopRequested);
  EXPECT_EQ(pages, 1);
  EXPECT_EQ(parser.completedPageCount, 1);
}

TEST_F(ChapterHtmlSlimParserTest, SoftFlushLeavesTrailingFootnotesForFinalization) {
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 40;
  for (int i = 0; i < 8; ++i) parser.currentTextBlock->addWord("word", EpdFontFamily::REGULAR);
  FootnoteEntry note{};
  std::strcpy(note.number, "1");
  std::strcpy(note.href, "#note");
  note.linkId = 1;
  parser.pendingFootnotes.push_back({8, note});
  parser.flushLongTextRunIfNeeded(true);
  EXPECT_EQ(parser.pendingFootnotes.size(), 1u);
  parser.makePages();
  EXPECT_TRUE(parser.pendingFootnotes.empty());
  ASSERT_EQ(parser.currentPage->footnotes.size(), 1u);
  EXPECT_STREQ(parser.currentPage->footnotes[0].href, "#note");
}

TEST_F(ChapterHtmlSlimParserTest, FragmentFlushKeepsActiveLinkOnEveryEmittedPage) {
  renderer.textAdvancePerChar = 4;
  parser.viewportHeight = 64;
  int linkedPages = 0;
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
    ASSERT_EQ(page->footnotes.size(), 1u);
    EXPECT_STREQ(page->footnotes[0].href, "#note");
    ++linkedPages;
  };
  const XML_Char* attrs[] = {"href", "#note", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "a", attrs);
  std::string text;
  for (int i = 0; i < 1000; ++i) text += "linked ";
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  EXPECT_GT(linkedPages, 0);
  ChapterHtmlSlimParser::endElement(&parser, "a");
  parser.makePages();
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->footnotes.size(), 1u);
  EXPECT_STREQ(parser.currentPage->footnotes[0].href, "#note");
}

TEST_F(ChapterHtmlSlimParserTest, ContentsPaginationPreservesEveryLinkWithBoundedPageStorage) {
  renderer.textAdvancePerChar = 4;
  parser.viewportHeight = 2000;
  parser.setPaginateNavigationLinks(true);
  std::vector<std::string> links;
  const auto collect = [&](const Page& page) {
    EXPECT_LE(page.footnotes.size(), Page::MAX_FOOTNOTES_PER_PAGE);
    for (const auto& note : page.footnotes) links.emplace_back(note.href);
  };
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) { collect(*page); };
  for (int i = 0; i < 84; ++i) {
    const std::string href = "chapter" + std::to_string(i) + ".xhtml";
    const XML_Char* attrs[] = {"href", href.c_str(), nullptr};
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    ChapterHtmlSlimParser::startElement(&parser, "a", attrs);
    ChapterHtmlSlimParser::characterData(&parser, "chapter", 7);
    ChapterHtmlSlimParser::endElement(&parser, "a");
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  collect(*parser.currentPage);
  ASSERT_EQ(links.size(), 84u);
  for (int i = 0; i < 84; ++i) EXPECT_EQ(links[i], "chapter" + std::to_string(i) + ".xhtml");
}

TEST_F(ChapterHtmlSlimParserTest, PageBreakBeforeDoesNotRepeatPreviousBottomSpacing) {
  BlockStyle previous;
  previous.marginBottom = 11;
  previous.paddingBottom = 7;
  parser.currentTextBlock->setBlockStyle(previous);
  parser.extraParagraphSpacing = true;
  parser.currentTextBlock->addWord("previous", EpdFontFamily::REGULAR);
  int pages = 0;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) { ++pages; };
  const XML_Char* attrs[] = {"style", "page-break-before: always", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "next", 4);
  parser.flushPartWordBuffer();
  parser.makePages();
  EXPECT_EQ(pages, 1);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 0);
}

TEST_F(ChapterHtmlSlimParserTest, CallbackChunkingPreservesVisibleAndReferencePageOffsets) {
  renderer.textAdvancePerChar = 4;
  const std::string fragment = "word \xE4\xB8\xAD\xF0\x9F\x98\x80 text ";
  std::string text;
  for (int i = 0; i < 600; ++i) text += fragment;
  auto layout = [&](size_t chunkSize) {
    parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, 0, BlockStyle{}, true);
    parser.trackReferenceCharacters = true;
    parser.currentPage.reset();
    parser.currentPageNextY = 0;
    parser.completedPageCount = 0;
    parser.wordsExtractedInBlock = 0;
    parser.visibleTextOffset = 0;
    parser.referenceTextOffset = 0;
    parser.referenceTextStarted = false;
    parser.referenceWhitespacePending = false;
    parser.currentTextRunBytes = 0;
    parser.partWordBufferIndex = 0;
    parser.nextWordContinues = false;
    std::vector<std::array<uint32_t, 3>> pages;
    parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t visible, uint32_t reference) {
      pages.push_back({visible, reference, uint32_t(page->elements.size())});
    };
    for (size_t offset = 0; offset < text.size(); offset += chunkSize) {
      ChapterHtmlSlimParser::characterData(&parser, text.data() + offset, std::min(chunkSize, text.size() - offset));
    }
    parser.flushPartWordBuffer();
    parser.makePages();
    if (parser.currentPage && !parser.currentPage->elements.empty()) parser.completeCurrentPage();
    EXPECT_FALSE(parser.lowMemoryAbort);
    return pages;
  };
  const auto oneCallback = layout(text.size());
  const auto splitCallbacks = layout(fragment.size());
  EXPECT_GT(oneCallback.size(), 1u);
  EXPECT_EQ(oneCallback, splitCallbacks);
}

TEST_F(ChapterHtmlSlimParserTest, ContextSelectorsMatchIdsClassesAndDirectChildren) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("section.chapter > p.note.wide",
                                                  CssParser::parseInlineStyle("font-style: italic")));
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("#intro", CssParser::parseInlineStyle("font-weight: bold")));
  std::vector<CssAncestorEntry> ancestors{{0, "section", "chapter", ""}};
  auto style = cssParser.resolveStyle("p", "wide note", ancestors, "intro");
  EXPECT_EQ(style.fontStyle, CssFontStyle::Italic);
  EXPECT_EQ(style.fontWeight, CssFontWeight::Bold);
  ancestors.push_back({1, "div", "", ""});
  EXPECT_FALSE(cssParser.resolveStyle("p", "wide note", ancestors).hasFontStyle());
}

TEST_F(ChapterHtmlSlimParserTest, FirstLetterRulesDoNotStyleWholeParagraph) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("p.opening::first-letter",
                                                  CssParser::parseInlineStyle("initial-letter: 3; font-weight: bold")));
  EXPECT_FALSE(cssParser.resolveStyle("p", "opening").hasFontWeight());
  const auto first = cssParser.resolveStyle("p", "opening", {}, {}, true);
  EXPECT_EQ(first.initialLetter, 3);
  const XML_Char* attrs[] = {"class", "opening", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "Hello world", 11);
  parser.flushPartWordBuffer();
  EXPECT_STREQ(parser.dropCap.text, "H");
  ASSERT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "ello");
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  auto cap = std::find_if(parser.currentPage->elements.begin(), parser.currentPage->elements.end(),
                          [](const auto& item) { return item->getTag() == TAG_PageDropCap; });
  ASSERT_NE(cap, parser.currentPage->elements.end());
  EXPECT_STREQ(static_cast<PageDropCap*>(cap->get())->getText(), "H");
  EXPECT_EQ(parser.visibleTextOffset, 11u);
}

TEST_F(ChapterHtmlSlimParserTest, MixedCaseFirstLetterClassProducesDropCap) {
  const char* cls = "x01-FM-Intro-CO";
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("p.x01-FM-Intro-CO::first-letter",
                                                  CssParser::parseInlineStyle("font-size: 2.6em; float: left")));
  const XML_Char* attrs[] = {"class", cls, nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "The fact", 8);
  parser.flushPartWordBuffer();
  EXPECT_EQ(parser.dropCap.lines, 3);
  EXPECT_STREQ(parser.dropCap.text, "T");
  ASSERT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words.front(), "he");
}

TEST_F(ChapterHtmlSlimParserTest, BlockSpanHeadingNumbersKeepTheirOwnCenteredLine) {
  renderer.scalableBaseSize = 16;
  renderer.textAdvancePerChar = 8;
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::Left);
  const XML_Char* number[] = {"style", "display:block; font-size:2.1em; text-align:center", nullptr};
  const XML_Char* title[] = {"style", "display:block; text-align:center", nullptr};
  parser.tocAnchors.push_back("chapter");
  const XML_Char* link[] = {"id", "chapter", "href", "contents.xhtml#part", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "h2", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "span", number);
  ChapterHtmlSlimParser::startElement(&parser, "a", link);
  ASSERT_TRUE(parser.pendingAnchorId.empty());
  ChapterHtmlSlimParser::characterData(&parser, "II", 2);
  ChapterHtmlSlimParser::endElement(&parser, "a");
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::startElement(&parser, "span", title);
  ChapterHtmlSlimParser::characterData(&parser, "Title", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::endElement(&parser, "h2");
  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  for (const auto& el : parser.currentPage->elements) {
    ASSERT_EQ(el->getTag(), TAG_PageLine);
    const auto& block = static_cast<PageLine&>(*el).getBlock();
    EXPECT_EQ(block->getBlockStyle().alignment, CssTextAlign::Center);
    EXPECT_EQ(block->wordCount(), 1u);
  }
  EXPECT_GT(parser.currentPage->elements[1]->yPos, parser.currentPage->elements[0]->yPos);
}

TEST_F(ChapterHtmlSlimParserTest, InlineRedactionKeepsWordWidthsAndRestoresVisibility) {
  const XML_Char* black[] = {"style", "background:black", nullptr};
  const XML_Char* hidden[] = {"style", "visibility:hidden", nullptr};
  const XML_Char* visible[] = {"style", "visibility:visible", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "span", black);
  ChapterHtmlSlimParser::startElement(&parser, "span", hidden);
  ChapterHtmlSlimParser::characterData(&parser, "one two ", 8);
  ChapterHtmlSlimParser::startElement(&parser, "em", visible);
  ChapterHtmlSlimParser::characterData(&parser, "three", 5);
  ChapterHtmlSlimParser::endElement(&parser, "em");
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, " four", 5);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  const auto& block = static_cast<PageLine&>(*parser.currentPage->elements.front()).getBlock();
  ASSERT_EQ(block->wordCount(), 4u);
  for (uint16_t i = 0; i < 4; ++i) {
    EXPECT_EQ(block->wordHidden(i), i < 2);
    EXPECT_EQ(bool(block->wordFlags(i) & TextBlock::WORD_FLAG_BACKGROUND_BLACK), i < 3);
    EXPECT_EQ(block->wordBackgroundSpace(i), i == 1 || i == 2);
    EXPECT_EQ(block->wordFontSize(i), 0);
  }
}

TEST_F(ChapterHtmlSlimParserTest, OversizedDropCapSpanFallsBackWithoutLosingLetters) {
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  const XML_Char* attrs[] = {"style", "float: left; font-size: 3em", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "Hello", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  parser.flushPartWordBuffer();
  EXPECT_EQ(parser.dropCap.length, 0);
  ASSERT_EQ(parser.currentTextBlock->words.size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "Hello");
}

TEST_F(ChapterHtmlSlimParserTest, OversizedOpeningSpanCapturesNestedInitialWithoutFloat) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle(".calibre28", CssParser::parseInlineStyle("font-size: 1.5em")));
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle(".bold1", CssParser::parseInlineStyle("font-weight: bold")));
  const XML_Char* large[] = {"class", "calibre28", nullptr};
  const XML_Char* bold[] = {"class", "bold1", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "span", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "span", large);
  ChapterHtmlSlimParser::startElement(&parser, "span", bold);
  ChapterHtmlSlimParser::startElement(&parser, "span", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "span", bold);
  ChapterHtmlSlimParser::characterData(&parser, "I", 1);
  for (int i = 0; i < 5; ++i) ChapterHtmlSlimParser::endElement(&parser, "span");
  const std::string rest = "t took me the rest";
  ChapterHtmlSlimParser::characterData(&parser, rest.data(), rest.size());
  parser.flushPartWordBuffer();
  EXPECT_STREQ(parser.dropCap.text, "I");
  EXPECT_TRUE(parser.dropCap.bold);
  EXPECT_EQ(parser.dropCap.spanDepth, -1);
  EXPECT_EQ(parser.dropCap.lines, 2);
  ASSERT_FALSE(parser.currentTextBlock->words.empty());
  EXPECT_EQ(parser.currentTextBlock->words[0], "t");
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  const auto& elements = parser.currentPage->elements;
  const auto cap = std::find_if(elements.begin(), elements.end(),
                                [](const auto& item) { return item->getTag() == TAG_PageDropCap; });
  ASSERT_NE(cap, elements.end());
  EXPECT_STREQ(static_cast<PageDropCap*>(cap->get())->getText(), "I");
  EXPECT_EQ(parser.visibleTextOffset, 1u + rest.size());
}

TEST_F(ChapterHtmlSlimParserTest, NestedSizedSpanDoesNotReplaceDropCapScope) {
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  const XML_Char* large[] = {"style", "font-size: 3em", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", large);
  const int outerDepth = parser.dropCap.spanDepth;
  ChapterHtmlSlimParser::startElement(&parser, "span", large);
  EXPECT_EQ(parser.dropCap.spanDepth, outerDepth);
  ChapterHtmlSlimParser::characterData(&parser, "H", 1);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  EXPECT_EQ(parser.dropCap.spanDepth, outerDepth);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "ello world", 10);
  parser.flushPartWordBuffer();
  EXPECT_STREQ(parser.dropCap.text, "H");
  EXPECT_EQ(parser.dropCap.spanDepth, -1);
}

TEST_F(ChapterHtmlSlimParserTest, OversizedSpanDoesNotReplaceFirstLetterRule) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("p::first-letter",
                                                  CssParser::parseInlineStyle("initial-letter: 3; font-weight: bold")));
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  const XML_Char* large[] = {"style", "font-size: 1.5em", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", large);
  ChapterHtmlSlimParser::characterData(&parser, "Hello world", 11);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  parser.flushPartWordBuffer();
  EXPECT_STREQ(parser.dropCap.text, "H");
  EXPECT_EQ(parser.dropCap.lines, 3);
  EXPECT_TRUE(parser.dropCap.bold);
  ASSERT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "ello");
  EXPECT_EQ(parser.currentTextBlock->words[1], "world");
}

TEST_F(ChapterHtmlSlimParserTest, OversizedUnfloatedPhraseFallsBackWithoutLosingText) {
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  const XML_Char* large[] = {"style", "font-size: 1.5em", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", large);
  ChapterHtmlSlimParser::characterData(&parser, "Hello", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, " world", 6);
  parser.flushPartWordBuffer();
  EXPECT_EQ(parser.dropCap.length, 0);
  ASSERT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "Hello");
  EXPECT_EQ(parser.currentTextBlock->words[1], "world");
}

TEST_F(ChapterHtmlSlimParserTest, PreservedWhitespaceKeepsSpacesAndLineBreaks) {
  const XML_Char* attrs[] = {"style", "white-space: pre-wrap", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "A  B", 4);
  parser.flushPartWordBuffer();
  ASSERT_EQ(parser.currentTextBlock->words.size(), 4u);
  EXPECT_EQ(parser.currentTextBlock->words[1], " ");
  EXPECT_EQ(parser.currentTextBlock->words[2], " ");
  EXPECT_TRUE(parser.currentTextBlock->wordNoSpaceBefore.back());
  ChapterHtmlSlimParser::characterData(&parser, "\nC", 2);
  parser.flushPartWordBuffer();
  ASSERT_EQ(parser.currentTextBlock->words.size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "C");
  EXPECT_EQ(parser.visibleTextOffset, 6u);
}

TEST_F(ChapterHtmlSlimParserTest, PrePreservesPoemIndentationAndDoesNotLeakIntoProse) {
  parser.embeddedStyle = false;
  parser.cssParser = nullptr;
  ChapterHtmlSlimParser::startElement(&parser, "pre", nullptr);
  EXPECT_TRUE(parser.effectivePreserveWhitespace);
  ChapterHtmlSlimParser::characterData(&parser, "  First\n   ", 11);
  ChapterHtmlSlimParser::startElement(&parser, "em", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Second", 6);
  ChapterHtmlSlimParser::endElement(&parser, "em");
  ASSERT_EQ(parser.currentTextBlock->words.size(), 4u);
  EXPECT_EQ(parser.currentTextBlock->words[0], " ");
  EXPECT_EQ(parser.currentTextBlock->words[2], " ");
  EXPECT_EQ(parser.currentTextBlock->words[3], "Second");
  EXPECT_EQ(parser.currentTextBlock->wordStyles.back(), EpdFontFamily::ITALIC);
  ChapterHtmlSlimParser::endElement(&parser, "pre");
  EXPECT_FALSE(parser.effectivePreserveWhitespace);
  // Bare text may follow a pre block with no paragraph tag in between.
  ChapterHtmlSlimParser::characterData(&parser, "After   poem", 12);
  parser.flushPartWordBuffer();
  EXPECT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words.front(), "After");
}

TEST_F(ChapterHtmlSlimParserTest, PreKeepsHardLineRhythmWithProseSpacingEnabled) {
  parser.extraParagraphSpacing = true;
  ChapterHtmlSlimParser::startElement(&parser, "pre", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "A\nB\n\nC", 6);
  ChapterHtmlSlimParser::endElement(&parser, "pre");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "D", 1);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "E", 1);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  std::vector<int> lines;
  for (const auto& element : parser.currentPage->elements) {
    if (element->getTag() == TAG_PageLine) lines.push_back(element->yPos);
  }
  ASSERT_EQ(lines.size(), 5u);
  const int lineHeight = renderer.getLineHeight(0);
  EXPECT_EQ(lines[1] - lines[0], lineHeight);
  EXPECT_EQ(lines[2] - lines[1], lineHeight * 2);
  EXPECT_EQ(lines[3] - lines[2], lineHeight + lineHeight / 2);
  EXPECT_EQ(lines[4] - lines[3], lineHeight + lineHeight / 2);
}

TEST_F(ChapterHtmlSlimParserTest, NumericIndentAppliesToBlockSpansAndDivs) {
  renderer.spaceAdvance = 6;
  parser.paragraphIndentation = 5;
  const XML_Char* attributes[] = {"style", "display:block; text-indent: 2em; text-align: left", nullptr};
  for (const auto tag : {"div", "span"}) {
    ChapterHtmlSlimParser::startElement(&parser, tag, attributes);
    ChapterHtmlSlimParser::characterData(&parser, "Text", 4);
    EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, 480), 18);
    ChapterHtmlSlimParser::endElement(&parser, tag);
  }
}

TEST_F(ChapterHtmlSlimParserTest, LineBreakDoesNotRestoreOverriddenPublisherIndent) {
  renderer.spaceAdvance = 6;
  const XML_Char* attributes[] = {"style", "text-indent: 2em; text-align: left", nullptr};
  for (const uint8_t choice : {2, 5}) {
    parser.paragraphIndentation = choice;
    ChapterHtmlSlimParser::startElement(&parser, "p", attributes);
    ChapterHtmlSlimParser::characterData(&parser, "First", 5);
    EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, 480), (choice - 2) * 6);
    ChapterHtmlSlimParser::startElement(&parser, "br", nullptr);
    ChapterHtmlSlimParser::endElement(&parser, "br");
    EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, 480), 0);
    ChapterHtmlSlimParser::startElement(&parser, "br", nullptr);
    ChapterHtmlSlimParser::endElement(&parser, "br");
    ChapterHtmlSlimParser::characterData(&parser, "Second", 6);
    EXPECT_EQ(parser.currentTextBlock->resolveFirstLineIndent(true, 480), 0);
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
}

TEST_F(ChapterHtmlSlimParserTest, HtmlBreaksKeepVerseRhythmAndParagraphGaps) {
  parser.extraParagraphSpacing = true;
  const char* markup = R"(<html><body><blockquote epub:type="z3998:poem">
    <p><span>First</span><br/><span>Second</span><br/><br/><span>Fourth</span></p>
    <p>Next stanza</p>
  </blockquote><p>Following prose</p></body></html>)";
  XML_Parser xml = XML_ParserCreate(nullptr);
  ASSERT_NE(xml, nullptr);
  XML_SetUserData(xml, &parser);
  XML_SetElementHandler(xml, ChapterHtmlSlimParser::startElement, ChapterHtmlSlimParser::endElement);
  XML_SetCharacterDataHandler(xml, ChapterHtmlSlimParser::characterData);
  const auto status = XML_Parse(xml, markup, std::strlen(markup), XML_TRUE);
  XML_ParserFree(xml);
  ASSERT_EQ(status, XML_STATUS_OK);
  parser.flushPartWordBuffer();
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  std::vector<int> lines;
  for (const auto& element : parser.currentPage->elements) {
    if (element->getTag() == TAG_PageLine) lines.push_back(element->yPos);
  }
  ASSERT_EQ(lines.size(), 5u);
  const int lineHeight = renderer.getLineHeight(0);
  EXPECT_EQ(lines[1] - lines[0], lineHeight);
  EXPECT_EQ(lines[2] - lines[1], lineHeight * 2);
  EXPECT_EQ(lines[3] - lines[2], lineHeight + lineHeight / 2);
  EXPECT_EQ(lines[4] - lines[3], lineHeight + lineHeight / 2);
}

TEST_F(ChapterHtmlSlimParserTest, PreClosingGapDoesNotDependOnTrailingNewline) {
  parser.extraParagraphSpacing = true;
  for (const std::string_view verse : {"A", "B\n"}) {
    ChapterHtmlSlimParser::startElement(&parser, "pre", nullptr);
    ChapterHtmlSlimParser::characterData(&parser, verse.data(), verse.size());
    ChapterHtmlSlimParser::endElement(&parser, "pre");
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    ChapterHtmlSlimParser::characterData(&parser, "Prose", 5);
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
  parser.makePages();
  ASSERT_TRUE(parser.currentPage);
  std::vector<int> lines;
  for (const auto& element : parser.currentPage->elements) {
    if (element->getTag() == TAG_PageLine) lines.push_back(element->yPos);
  }
  ASSERT_EQ(lines.size(), 4u);
  const int lineHeight = renderer.getLineHeight(0);
  EXPECT_EQ(lines[1] - lines[0], lineHeight + lineHeight / 2);
  EXPECT_EQ(lines[3] - lines[2], lines[1] - lines[0]);
}

TEST_F(ChapterHtmlSlimParserTest, PreKeepsPublisherAlignmentInheritedFromContainer) {
  parser.paragraphAlignment = static_cast<uint8_t>(CssTextAlign::None);
  const XML_Char* parentAttrs[] = {"style", "text-align: center", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", parentAttrs);
  ChapterHtmlSlimParser::startElement(&parser, "pre", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().alignment, CssTextAlign::Center);
}

TEST_F(ChapterHtmlSlimParserTest, AuthorWhiteSpaceNormalOverridesPreDefault) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("pre", CssParser::parseInlineStyle("white-space: normal")));
  ChapterHtmlSlimParser::startElement(&parser, "pre", nullptr);
  EXPECT_FALSE(parser.effectivePreserveWhitespace);
  ChapterHtmlSlimParser::characterData(&parser, "A  B\nC", 6);
  parser.flushPartWordBuffer();
  ASSERT_EQ(parser.currentTextBlock->words.size(), 3u);
  EXPECT_EQ(parser.currentTextBlock->words.back(), "C");
  ChapterHtmlSlimParser::endElement(&parser, "pre");
}

TEST_F(ChapterHtmlSlimParserTest, WhitespaceOverrideRestoresParentStyle) {
  const XML_Char* pre[] = {"style", "white-space: pre-wrap", nullptr};
  const XML_Char* normal[] = {"style", "white-space: normal", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", pre);
  EXPECT_TRUE(parser.effectivePreserveWhitespace);
  ChapterHtmlSlimParser::startElement(&parser, "span", normal);
  EXPECT_FALSE(parser.effectivePreserveWhitespace);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  EXPECT_TRUE(parser.effectivePreserveWhitespace);
}

TEST_F(ChapterHtmlSlimParserTest, BorderLonghandsPreserveOtherSidesAndWidth) {
  auto style = CssParser::parseInlineStyle("border: 2px dashed; border-left-style: none; border-top-width: 4px");
  EXPECT_TRUE(style.hasVisibleBorder());
  EXPECT_EQ(style.borders[0].width, 4);
  EXPECT_EQ(style.borders[1].style, CssBorderStyle::Dashed);
  EXPECT_FALSE(style.borders[3].visible());
  style.applyOver(CssParser::parseInlineStyle("border-left-style: solid"));
  EXPECT_EQ(style.borders[3].width, 2);
  EXPECT_EQ(style.borders[3].style, CssBorderStyle::Solid);
}

TEST_F(ChapterHtmlSlimParserTest, BorderedParagraphAddsABoxAfterItsText) {
  const XML_Char* attrs[] = {"style", "border: 2px solid; background-color: silver", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", attrs);
  EXPECT_EQ(parser.boxScopeCount, 1u);
  ChapterHtmlSlimParser::characterData(&parser, "Framed text", 11);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  EXPECT_EQ(parser.boxScopeCount, 0u);
  ASSERT_TRUE(parser.currentPage);
  EXPECT_EQ(std::count_if(parser.currentPage->elements.begin(), parser.currentPage->elements.end(),
                          [](const auto& item) { return item->getTag() == TAG_PageBorderBox; }),
            1);
}

TEST_F(ChapterHtmlSlimParserTest, ChapterHeadingSpacingDoesNotLeakPastFirstParagraph) {
  expectHeadingSpacing(true, true, false);
}

TEST_F(ChapterHtmlSlimParserTest, PlainChapterHeadingSpacingDoesNotLeakPastFirstParagraph) {
  expectHeadingSpacing(false, true, false);
}

TEST_F(ChapterHtmlSlimParserTest, ChapterHeadingPreservesUserParagraphSpacing) {
  expectHeadingSpacing(true, true, true);
}

TEST_F(ChapterHtmlSlimParserTest, FixedFontChapterHeadingKeepsClosingSpacing) {
  expectHeadingSpacing(true, false, false);
}

TEST_F(ChapterHtmlSlimParserTest, BareFieldsetFramesChildParagraphsAndRestoresFollowingText) {
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  ASSERT_EQ(parser.boxScopeCount, 1u);
  const auto fieldsetStyle = parser.currentTextBlock->getBlockStyle();
  EXPECT_GT(fieldsetStyle.leftInset(), 2);
  for (const auto& side : parser.boxScopes[0].sides) {
    EXPECT_TRUE(side.visible());
    EXPECT_EQ(side.width, 1);
  }
  for (const char* text : {"This is a test", "Second paragraph"}) {
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), fieldsetStyle.leftInset());
    ChapterHtmlSlimParser::characterData(&parser, text, std::strlen(text));
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
  ChapterHtmlSlimParser::endElement(&parser, "fieldset");
  EXPECT_EQ(parser.boxScopeCount, 0u);
  EXPECT_EQ(parser.blockStyleCount_, 1u);
  ASSERT_TRUE(parser.currentPage);
  EXPECT_EQ(std::count_if(parser.currentPage->elements.begin(), parser.currentPage->elements.end(),
                          [](const auto& item) { return item->getTag() == TAG_PageBorderBox; }),
            1);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 0);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().paddingTop, 0);
}

TEST_F(ChapterHtmlSlimParserTest, FieldsetCssOverridesDefaultsWithoutResettingOtherEdges) {
  cssParser.rulesBySelector_["fieldset"] = CssParser::parseInlineStyle("border-width: 2px; padding-left: 20px");
  const XML_Char* attrs[] = {"style", "border-top-style: dashed; border-left: none; margin-right: 10px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", attrs);
  ASSERT_EQ(parser.boxScopeCount, 1u);
  const auto& box = parser.boxScopes[0];
  EXPECT_EQ(box.sides[0].style, CssBorderStyle::Dashed);
  EXPECT_EQ(box.sides[0].width, 2);
  EXPECT_EQ(box.sides[1].style, CssBorderStyle::Solid);
  EXPECT_EQ(box.sides[1].width, 2);
  EXPECT_FALSE(box.sides[3].visible());
  EXPECT_EQ(box.left, 2);
  EXPECT_EQ(box.right, parser.viewportWidth - 10);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().paddingLeft, 20);
}

TEST_F(ChapterHtmlSlimParserTest, FieldsetBorderCanBeSuppressedByPublisherCss) {
  cssParser.rulesBySelector_["fieldset"] = CssParser::parseInlineStyle("border: none; padding: 0; margin: 0");
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  EXPECT_EQ(parser.boxScopeCount, 0u);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 0);
  ChapterHtmlSlimParser::endElement(&parser, "fieldset");
  const XML_Char* attrs[] = {"style", "border: 0", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", attrs);
  EXPECT_EQ(parser.boxScopeCount, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, FieldsetDefaultsWorkWithoutCssParser) {
  parser.cssParser = nullptr;
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  EXPECT_EQ(parser.boxScopeCount, 1u);
}

TEST_F(ChapterHtmlSlimParserTest, FieldsetRespectsDisabledEmbeddedStylesAndLightMode) {
  parser.embeddedStyle = false;
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  EXPECT_EQ(parser.boxScopeCount, 0u);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 0);
  ChapterHtmlSlimParser::endElement(&parser, "fieldset");
  parser.embeddedStyle = true;
  parser.renderMode = EpubRenderMode::Light;
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  EXPECT_EQ(parser.boxScopeCount, 0u);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 0);
}

TEST_F(ChapterHtmlSlimParserTest, NestedFieldsetsKeepIndependentBoxes) {
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  ASSERT_EQ(parser.boxScopeCount, 2u);
  EXPECT_GT(parser.boxScopes[1].left, parser.boxScopes[0].left);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Nested", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::endElement(&parser, "fieldset");
  EXPECT_EQ(parser.boxScopeCount, 1u);
  ChapterHtmlSlimParser::endElement(&parser, "fieldset");
  EXPECT_EQ(parser.boxScopeCount, 0u);
  ASSERT_TRUE(parser.currentPage);
  EXPECT_EQ(std::count_if(parser.currentPage->elements.begin(), parser.currentPage->elements.end(),
                          [](const auto& item) { return item->getTag() == TAG_PageBorderBox; }),
            2);
}

TEST_F(ChapterHtmlSlimParserTest, LongFieldsetEmitsOneBoxPerPageAndClosesBeforeFollowingText) {
  renderer.textAdvancePerChar = 4;
  parser.viewportHeight = 64;
  int framedPages = 0;
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
    EXPECT_EQ(std::count_if(page->elements.begin(), page->elements.end(),
                            [](const auto& item) { return item->getTag() == TAG_PageBorderBox; }),
              1);
    ++framedPages;
  };
  ChapterHtmlSlimParser::startElement(&parser, "fieldset", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  std::string text;
  for (int i = 0; i < 500; ++i) text += "word ";
  ChapterHtmlSlimParser::characterData(&parser, text.data(), text.size());
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::endElement(&parser, "fieldset");
  ASSERT_GT(framedPages, 1);
  EXPECT_FALSE(parser.lowMemoryAbort);
  EXPECT_EQ(parser.boxScopeCount, 0u);
  ASSERT_TRUE(parser.currentPage);
  parser.completeCurrentPage();
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 0);
}

TEST_F(ChapterHtmlSlimParserTest, InlineFontSizesMeasureAndRestoreWithinOneLine) {
  renderer.scalableBaseSize = 12;
  renderer.textAdvancePerChar = 6;
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Body ", 5);
  const XML_Char* attrs[] = {"style", "font-size: 2em", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "Large", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, " tail", 5);
  parser.flushPartWordBuffer();
  ASSERT_EQ(parser.currentTextBlock->wordFontSizes.size(), 3u);
  EXPECT_EQ(parser.currentTextBlock->wordFontSizes[0], 0);
  EXPECT_EQ(parser.currentTextBlock->wordFontSizes[1], 24);
  EXPECT_EQ(parser.currentTextBlock->wordFontSizes[2], 0);
  parser.makePages();
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  const auto& line = static_cast<PageLine&>(*parser.currentPage->elements[0]);
  EXPECT_EQ(line.getBlock()->wordFontSize(1), 24);
  EXPECT_EQ(line.getBlock()->getBlockStyle().lineHeight, 48);
}

TEST_F(ChapterHtmlSlimParserTest, NestedInlineSizesUseParentAndRestore) {
  renderer.scalableBaseSize = 12;
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  const XML_Char* big[] = {"style", "font-size: 2em", nullptr};
  const XML_Char* small[] = {"style", "font-size: 50%", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", big);
  EXPECT_EQ(parser.effectiveInlineFontSize, 24);
  ChapterHtmlSlimParser::startElement(&parser, "span", small);
  EXPECT_EQ(parser.effectiveInlineFontSize, 12);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  EXPECT_EQ(parser.effectiveInlineFontSize, 24);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  EXPECT_EQ(parser.effectiveInlineFontSize, 0);
}

TEST_F(ChapterHtmlSlimParserTest, CssHiddenIdsDoNotBecomeAnchorsOrPageMarkers) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("#hidden-chapter", CssParser::parseInlineStyle("display: none")));
  parser.tocAnchors.push_back("hidden-chapter");
  const XML_Char* attrs[] = {"id", "hidden-chapter", "role", "doc-pagebreak", "title", "42", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "h1", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "Hidden", 6);
  ChapterHtmlSlimParser::endElement(&parser, "h1");
  EXPECT_TRUE(parser.pendingAnchorId.empty());
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  EXPECT_TRUE(parser.anchorData.empty());
  EXPECT_EQ(parser.completedPageCount, 0);
  ChapterHtmlSlimParser::endElement(&parser, "p");
}

TEST_F(ChapterHtmlSlimParserTest, InlinePageBreakKeepsHyphenatedWordTogetherWithoutRemovingRealSpace) {
  renderer.textAdvancePerChar = 4;
  renderer.spaceAdvance = 4;
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "twenty-", 7);
  const XML_Char* marker[] = {"id", "page_3", "epub:type", "pagebreak", "role", "doc-pagebreak", "title", "3", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", marker);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "eight", 5);
  const XML_Char* nextMarker[] = {"id", "page_4", "role", "doc-pagebreak", "title", "4", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", nextMarker);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, " years", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();

  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  const auto& line = *static_cast<PageLine&>(*parser.currentPage->elements[0]).getBlock();
  ASSERT_EQ(line.wordCount(), 3u);
  EXPECT_EQ(line.wordXpos(1) - line.wordXpos(0), 28);
  EXPECT_EQ(line.wordXpos(2) - line.wordXpos(1), 24);
  ASSERT_EQ(parser.currentPage->publisherPageMarkers.size(), 2u);
  EXPECT_STREQ(parser.currentPage->publisherPageMarkers[0].label, "3");
  EXPECT_STREQ(parser.currentPage->publisherPageMarkers[1].label, "4");
  EXPECT_EQ(parser.getAnchors(), (std::deque<std::pair<std::string, uint16_t>>{{"page_3", 0}, {"page_4", 0}}));
}

TEST_F(ChapterHtmlSlimParserTest, ClosingGuillemetWrapsWithStyledDash) {
  renderer.textAdvancePerChar = 8;
  renderer.spaceAdvance = 4;
  parser.viewportWidth = 90;
  parser.focusReadingEnabled = true;
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "hola ", 5);
  ChapterHtmlSlimParser::startElement(&parser, "em", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "foo—", sizeof("foo—") - 1);
  ChapterHtmlSlimParser::endElement(&parser, "em");
  ChapterHtmlSlimParser::characterData(&parser, "›", sizeof("›") - 1);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();

  ASSERT_TRUE(parser.currentPage);
  std::vector<std::string> lines;
  for (const auto& element : parser.currentPage->elements) {
    ASSERT_EQ(element->getTag(), TAG_PageLine);
    const auto& block = *static_cast<PageLine&>(*element).getBlock();
    auto& line = lines.emplace_back();
    for (uint16_t i = 0; i < block.wordCount(); ++i) line += block.wordText(i);
  }
  EXPECT_EQ(lines, (std::vector<std::string>{"hola", "foo—›"}));
}

TEST_F(ChapterHtmlSlimParserTest, InlinePageBreakAtWrappedHyphenFollowsTheSuffix) {
  renderer.textAdvancePerChar = 4;
  renderer.spaceAdvance = 4;
  parser.viewportWidth = 28;
  parser.viewportHeight = renderer.getLineHeight(0);
  parser.completePageFn = [](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
    EXPECT_TRUE(page->publisherPageMarkers.empty());
  };
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "twenty-", 7);
  const XML_Char* marker[] = {"id", "page_3", "role", "doc-pagebreak", "title", "3", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", marker);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "eight", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();

  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  const auto& line = *static_cast<PageLine&>(*parser.currentPage->elements[0]).getBlock();
  ASSERT_EQ(line.wordCount(), 1u);
  ASSERT_EQ(parser.currentPage->publisherPageMarkers.size(), 1u);
  EXPECT_STREQ(parser.currentPage->publisherPageMarkers[0].label, "3");
  EXPECT_EQ(parser.getAnchors(), (std::deque<std::pair<std::string, uint16_t>>{{"page_3", 1}}));
}

TEST_F(ChapterHtmlSlimParserTest, InlinePageBreakAnchorsResolveWithPublisherLabelsHidden) {
  parser.renderMode = EpubRenderMode::Light;
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 26;
  parser.viewportHeight = renderer.getLineHeight(0);
  parser.completePageFn = [](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) {};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before ", 7);
  const XML_Char* boundary[] = {"id", "page42", "epub:type", "pagebreak", "title", "42", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", boundary);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "Af", 2);
  const XML_Char* withinWord[] = {"id", "page43", "role", "doc-pagebreak", "title", "43", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", withinWord);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "ter", 3);
  parser.flushPartWordBuffer();
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"Before", "After"}));
  parser.makePages();

  EXPECT_EQ(parser.getAnchors(), (std::deque<std::pair<std::string, uint16_t>>{{"page42", 1}, {"page43", 1}}));
  ASSERT_TRUE(parser.currentPage);
  EXPECT_TRUE(parser.currentPage->publisherPageMarkers.empty());
}

TEST_F(ChapterHtmlSlimParserTest, StandalonePageBreakAnchorFollowsTheNextParagraph) {
  parser.renderMode = EpubRenderMode::Light;
  parser.viewportHeight = renderer.getLineHeight(0);
  parser.completePageFn = [](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t, uint32_t) {};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");

  const XML_Char* marker[] = {"id", "page42", "epub:type", "pagebreak", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", marker);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  parser.makePages();

  EXPECT_EQ(parser.getAnchors(), (std::deque<std::pair<std::string, uint16_t>>{{"page42", 1}}));
}

TEST_F(ChapterHtmlSlimParserTest, BorderedParagraphKeepsClosingPaddingAndMargin) {
  const XML_Char* attrs[] = {"style", "border:2px solid;padding-bottom:20px;margin-bottom:20px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ASSERT_TRUE(parser.currentPage);
  int textBottom = 0;
  for (const auto& element : parser.currentPage->elements) {
    if (element->getTag() == TAG_PageLine) textBottom = element->yPos + renderer.getLineHeight(0);
  }
  EXPECT_GE(parser.currentPageNextY, textBottom + 42);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "B", 1);
  parser.flushPartWordBuffer();
  parser.makePages();
  const auto& last = parser.currentPage->elements.back();
  ASSERT_EQ(last->getTag(), TAG_PageLine);
  EXPECT_GE(last->yPos, textBottom + 42);
}

TEST_F(ChapterHtmlSlimParserTest, EmptyBottomBorderKeepsItsMarginBelowTheRule) {
  const XML_Char* attrs[] = {"style", "border-bottom:2px solid;margin-bottom:20px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", attrs);
  ChapterHtmlSlimParser::endElement(&parser, "div");
  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  const auto& rule = parser.currentPage->elements.front();
  ASSERT_EQ(rule->getTag(), TAG_PageBorderBox);
  EXPECT_EQ(rule->yPos, 0);
  EXPECT_EQ(parser.currentPageNextY, 26);  // Six pixels for the box, then its margin.
}

TEST_F(ChapterHtmlSlimParserTest, EmptyBottomBorderAfterTextKeepsItsMarginBelowTheRule) {
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  const XML_Char* attrs[] = {"style", "border-bottom:2px solid;margin-bottom:20px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "div", attrs);
  ChapterHtmlSlimParser::endElement(&parser, "div");
  ASSERT_TRUE(parser.currentPage);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  const auto& rule = parser.currentPage->elements.back();
  ASSERT_EQ(rule->getTag(), TAG_PageBorderBox);
  EXPECT_EQ(rule->yPos, renderer.getLineHeight(0));
  EXPECT_EQ(parser.currentPageNextY, renderer.getLineHeight(0) + 26);
}

TEST_F(ChapterHtmlSlimParserTest, ChildSelectorKeepsAlternativeAncestorMatches) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("section > div p", CssParser::parseInlineStyle("font-weight:bold")));
  const std::vector<CssAncestorEntry> ancestors{{0, "section", "", ""}, {1, "div", "", ""}, {2, "div", "", ""}};
  EXPECT_EQ(cssParser.resolveStyle("p", "", ancestors).fontWeight, CssFontWeight::Bold);
}

TEST_F(ChapterHtmlSlimParserTest, StandaloneInitialLetterPreservesWordBoundary) {
  ASSERT_TRUE(cssParser.processRuleBlockWithStyle("p::first-letter", CssParser::parseInlineStyle("initial-letter:3")));
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "I", 1);
  ChapterHtmlSlimParser::characterData(&parser, " am here", 8);
  parser.flushPartWordBuffer();
  EXPECT_EQ(parser.dropCap.length, 0);
  ASSERT_EQ(parser.currentTextBlock->words.size(), 3u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "I");
  EXPECT_EQ(parser.currentTextBlock->words[1], "am");
  EXPECT_EQ(parser.currentTextBlock->words[2], "here");
}

TEST(PublisherFontCss, FamiliesAreCaseInsensitiveAndGenericNamesKeepReaderFont) {
  const auto body = CssParser::parseInlineStyle("font-family: 'Book Body', serif");
  EXPECT_TRUE(body.defined.fontFamily);
  EXPECT_EQ(body.fontFamily, CssParser::hashFontFamily("book body"));
  EXPECT_EQ(CssParser::parseInlineStyle("font-family: serif").fontFamily, 0u);
  EXPECT_FALSE(CssParser::parseInlineStyle("font-family: inherit").defined.fontFamily);
  auto inherited = body;
  inherited.applyOver(CssParser::parseInlineStyle("font-family: sans-serif"));
  EXPECT_EQ(inherited.fontFamily, 0u);
}

TEST(PublisherFontCss, FindsSupportedSourceAndBoundsManifest) {
  CssParser css{"/tmp"};
  css.parseFontFace(
      "font-family: 'Book Body'; src: url('body.woff2'), url('../Fonts/body.otf'); font-weight: 700; font-style: "
      "italic",
      "OEBPS/Styles/");
  ASSERT_EQ(css.fontFaces_.size(), 1u);
  EXPECT_EQ(css.fontFaces_[0].href, "OEBPS/Styles/../Fonts/body.otf");
  EXPECT_TRUE(css.fontFaces_[0].bold);
  EXPECT_TRUE(css.fontFaces_[0].italic);
  css.parseFontFace("font-family: NoSource; src: url('body.woff2')", "");
  EXPECT_EQ(css.fontFaces_.size(), 1u);
  for (unsigned i = 0; i < 100; ++i) css.parseFontFace("font-family: Body; src: url(body.ttf)", "");
  EXPECT_EQ(css.fontFaces_.size(), 32u);
  css.clear();
  EXPECT_TRUE(css.fontFaces_.empty());
}

TEST_F(ChapterHtmlSlimParserTest, PublisherModesPreserveReaderBodyAndAllowAccents) {
  const uint32_t body = CssParser::hashFontFamily("Body");
  const uint32_t accent = CssParser::hashFontFamily("Accent");
  parser.bodyFontFamily = body;
  parser.inlineStyleCount_ = 1;
  inlineStyles[0].hasFontFamily = true;
  inlineStyles[0].fontFamily = body;
  parser.setPublisherFonts(PublisherFonts::Off);
  parser.updateEffectiveInlineStyle();
  EXPECT_EQ(parser.effectiveFontFamily, 0u);
  parser.setPublisherFonts(PublisherFonts::All);
  parser.updateEffectiveInlineStyle();
  EXPECT_EQ(parser.effectiveFontFamily, body);
  parser.setPublisherFonts(PublisherFonts::Accents);
  parser.updateEffectiveInlineStyle();
  EXPECT_EQ(parser.effectiveFontFamily, 0u);
  inlineStyles[0].fontFamily = accent;
  parser.updateEffectiveInlineStyle();
  EXPECT_EQ(parser.effectiveFontFamily, accent);
  parser.embeddedStyle = false;
  parser.updateEffectiveInlineStyle();
  EXPECT_EQ(parser.effectiveFontFamily, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, InlinePublisherFamilyEndsWithItsSpan) {
  parser.setPublisherFonts(PublisherFonts::All);
  const XML_Char* attrs[] = {"style", "font-family: Accent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Reader ", 7);
  ChapterHtmlSlimParser::startElement(&parser, "span", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "Accent ", 7);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "Reader ", 7);
  parser.flushPartWordBuffer();
  ASSERT_EQ(parser.currentTextBlock->wordFontFamilies.size(), 3u);
  EXPECT_EQ(parser.currentTextBlock->wordFontFamilies[0], 0u);
  EXPECT_EQ(parser.currentTextBlock->wordFontFamilies[1], CssParser::hashFontFamily("Accent"));
  EXPECT_EQ(parser.currentTextBlock->wordFontFamilies[2], 0u);
}

TEST(PublisherFontCache, ModeAndAvailableFacesChangeLayoutIdentity) {
  ReaderRenderSpec spec;
  const auto off = readerRenderSpecSignature(spec);
  spec.publisherFonts = PublisherFonts::Accents;
  const auto accents = readerRenderSpecSignature(spec);
  EXPECT_NE(off, accents);
  spec.publisherFonts = PublisherFonts::All;
  EXPECT_NE(accents, readerRenderSpecSignature(spec));
  const auto full = readerRenderSpecSignature(spec);
  spec.publisherFontSignature = 123;
  EXPECT_NE(full, readerRenderSpecSignature(spec));
}

TEST_F(ChapterHtmlSlimParserTest, AccentsProbeFindsParagraphBodyFontBeforeHeadings) {
  cssParser.rulesBySelector_["p"] = CssParser::parseInlineStyle("font-family: Body");
  cssParser.rulesBySelector_["h1"] = CssParser::parseInlineStyle("font-family: Accent");
  parser.parseFile_.setContents(
      "<html><body><h1>A long decorative chapter heading</h1><p>Normal body text.</p></body></html>");
  parser.activeParser = XML_ParserCreate(nullptr);
  ASSERT_NE(parser.activeParser, nullptr);
  ASSERT_TRUE(parser.detectBodyFont());
  EXPECT_EQ(parser.bodyFontFamily, CssParser::hashFontFamily("Body"));
  EXPECT_EQ(parser.parseFile_.position(), 0u);
}

TEST_F(ChapterHtmlSlimParserTest, AccentsProbeDoesNotTreatInlineAccentsAsBody) {
  cssParser.rulesBySelector_["p"] = CssParser::parseInlineStyle("font-family: Body");
  parser.parseFile_.setContents(
      "<html><body><p><span style='font-family: Accent'>A very long accent.</span> Body.</p></body></html>");
  parser.activeParser = XML_ParserCreate(nullptr);
  ASSERT_TRUE(parser.detectBodyFont());
  EXPECT_EQ(parser.bodyFontFamily, CssParser::hashFontFamily("Body"));
}

TEST_F(ChapterHtmlSlimParserTest, BodyFontProbeSkipsInvisibleTitlesAndRubyFallback) {
  const std::string hidden(512, 'x');
  parser.parseFile_.setContents(
      "<html><body><p style='font-family: Decoration'>A<svg><title>" + hidden + "</title></svg><ruby>B<rp>" + hidden +
      "</rp></ruby></p><p style='font-family: Body'>Ordinary prose is the body font.</p></body></html>");
  parser.activeParser = XML_ParserCreate(nullptr);
  ASSERT_TRUE(parser.detectBodyFont());
  EXPECT_EQ(parser.bodyFontFamily, CssParser::hashFontFamily("Body"));
  EXPECT_EQ(parser.parseFile_.position(), 0u);
}

TEST(PublisherFontCss, StreamsFontFaceAndNormalRulesTogether) {
  CssParser css{"/tmp"};
  HalFile file;
  file.setContents("@font-face { font-family: Body; src: url('../Fonts/body.ttf'); } p { font-family: Body; }");
  ASSERT_TRUE(css.loadFromStream(file, "OEBPS/Styles/"));
  ASSERT_EQ(css.fontFaces_.size(), 1u);
  EXPECT_EQ(css.fontFaces_[0].family, CssParser::hashFontFamily("body"));
}

TEST(PublisherFonts, ImportantFamilyUsesTheSameIdentity) {
  const auto style = CssParser::parseInlineStyle("font-family: 'Publisher Body' !important");
  EXPECT_TRUE(style.defined.fontFamily);
  EXPECT_EQ(style.fontFamily, CssParser::hashFontFamily("Publisher Body"));
  EXPECT_FALSE(CssParser::parseInlineStyle("font-family: inherit !important").defined.fontFamily);
}

TEST_F(ChapterHtmlSlimParserTest, DisabledFamilySpanPreservesFocusWordBoundary) {
  parser.setPublisherFonts(PublisherFonts::Off);
  parser.focusReadingEnabled = true;
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "ord", 3);
  const XML_Char* attrs[] = {"style", "font-family: Accent", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", attrs);
  ChapterHtmlSlimParser::characterData(&parser, "inary", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  parser.flushPartWordBuffer();
  ASSERT_EQ(parser.currentTextBlock->words.size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "ordinary");
  EXPECT_TRUE(parser.currentTextBlock->wordFontFamilies.empty());
}

TEST(ParsedTextFocusTest, ReservesForSegmentsAndTracksTheirSourceOffsets) {
  ParsedText text(false, true, false, 0, BlockStyle(), true);
  std::string word(1024, 'a');
  word += '!';
  word += std::string(1024, 'b');

  text.addWord(word, EpdFontFamily::REGULAR, false, false, false, 0, 10, 50);

  ASSERT_EQ(text.words.size(), 3u);
  EXPECT_EQ(text.words[0].size(), 1024u);
  EXPECT_EQ(text.words[1], "!");
  EXPECT_EQ(text.words[2].size(), 1024u);
  EXPECT_LE(text.wordStyles.capacity(), 16u);
  EXPECT_EQ(text.visibleOffsetAt(0), 10u);
  EXPECT_EQ(text.visibleOffsetAt(1), 1034u);
  EXPECT_EQ(text.visibleOffsetAt(2), 1035u);
  ASSERT_EQ(text.wordReferenceOffsets.size(), 3u);
  EXPECT_EQ(text.wordReferenceOffsets[0], 50u);
  EXPECT_EQ(text.wordReferenceOffsets[1], 1074u);
  EXPECT_EQ(text.wordReferenceOffsets[2], 1075u);
}

TEST_F(ChapterHtmlSlimParserTest, ChunkedAnchorsRetainOrderPagesAndReferencesAcrossGrowth) {
  for (int i = 0; i < 1100; ++i) {
    parser.pendingAnchorId = "anchor-" + std::to_string(i);
    parser.completedPageCount = i;
    parser.flushPendingAnchor();
  }
  const auto& anchors = parser.getAnchors();
  ASSERT_EQ(anchors.size(), 1100u);
  const auto* first = &anchors.front();
  for (int i = 1100; i < 2200; ++i) {
    parser.pendingAnchorId = "anchor-" + std::to_string(i);
    parser.completedPageCount = i;
    parser.flushPendingAnchor();
  }
  EXPECT_EQ(first, &anchors.front());
  for (size_t i = 0; i < anchors.size(); ++i) {
    EXPECT_EQ(anchors[i].first, "anchor-" + std::to_string(i));
    EXPECT_EQ(anchors[i].second, i);
  }
}

TEST(ImageDimsProbe, GifSignaturesAndLittleEndianDimensions) {
  for (const char version : {'7', '9'}) {
    ImageDimsProbe probe;
    const uint8_t bytes[] = {'G', 'I', 'F', '8', static_cast<uint8_t>(version), 'a', 0x00, 0x02, 0x20, 0x03};
    probe.write(bytes, sizeof(bytes));
    ImageDimensions dims{};
    ASSERT_TRUE(probe.getDimensions(dims));
    EXPECT_EQ(dims.width, 512);
    EXPECT_EQ(dims.height, 800);
  }
  ImageDimsProbe invalid;
  const uint8_t bytes[] = {'G', 'I', 'F', '8', '8', 'a', 1, 0, 1, 0};
  invalid.write(bytes, sizeof(bytes));
  ImageDimensions dims{};
  EXPECT_FALSE(invalid.getDimensions(dims));
}

TEST_F(ChapterHtmlSlimParserTest, DeferredPrewarmDoesNotDelayBeginAndRestoresParserPosition) {
  renderer.sdFont = true;
  Storage.files[filepath] = "<html><body><p>" + std::string(2048, 'a') + " é字 </p></body></html>";
  parser.setDeferAdvancePrewarm(true);
  ASSERT_TRUE(parser.beginParse());
  EXPECT_EQ(renderer.prewarmCalls, 0u);
  ASSERT_TRUE(parser.parseFile_.seek(19));
  const auto resume = parser.parseFile_.position();
  int slices = 0;
  while (parser.prewarmSectionAdvanceStep()) {
    EXPECT_EQ(parser.parseFile_.position(), resume);
    ASSERT_LT(++slices, 100);
  }
  EXPECT_GT(renderer.prewarmCalls, 0u);
  EXPECT_TRUE(std::is_sorted(renderer.prewarmed.begin(), renderer.prewarmed.end()));
  EXPECT_EQ(std::count(renderer.prewarmed.begin(), renderer.prewarmed.end(), 'a'), 1);
  EXPECT_EQ(std::count(renderer.prewarmed.begin(), renderer.prewarmed.end(), 0xE9), 1);
  EXPECT_EQ(std::count(renderer.prewarmed.begin(), renderer.prewarmed.end(), 0x5B57), 1);
  parser.abortParse();
  EXPECT_FALSE(parser.prewarmSectionAdvanceStep());
}

TEST_F(ChapterHtmlSlimParserTest, FailedInputReadAbortsInsteadOfAcceptingTruncatedMarkup) {
  Storage.files[filepath] = "<html><body><p>Valid XHTML content.</p></body></html>";
  ASSERT_TRUE(parser.beginParse());
  parser.parseFile_.failNextRead();

  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::Error);
  EXPECT_TRUE(parser.inputReadError);
  EXPECT_FALSE(parser.malformedMarkupTruncated);
  EXPECT_FALSE(parser.lowMemoryAbort);
  parser.abortParse();
}

TEST_F(ChapterHtmlSlimParserTest, EagerPrefixAndDeferredPrewarmKeepTheLowestCodepoints) {
  const auto appendUtf8 = [](std::string& output, const uint32_t codepoint) {
    if (codepoint <= 0xFFFF) {
      output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
      output.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
      output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
  };
  std::string html;
  for (uint32_t i = 17000; i > 0; --i) appendUtf8(html, 0x10000 + i - 1);
  html += 'a';  // This common glyph follows more than 4,096 unique glyphs and 64 KiB of input.
  Storage.files[filepath] = html;
  renderer.sdFont = true;

  for (const bool deferred : {false, true}) {
    renderer.prewarmCalls = 0;
    renderer.prewarmed.clear();
    parser.setDeferAdvancePrewarm(deferred);
    ASSERT_TRUE(parser.beginParse());
    if (deferred) {
      int slices = 0;
      while (parser.prewarmSectionAdvanceStep()) ASSERT_LT(++slices, 1000);
    }

    ASSERT_EQ(renderer.prewarmed.size(), ChapterHtmlSlimParser::SECTION_ADVANCE_PREWARM_FEED_LIMIT);
    EXPECT_TRUE(std::is_sorted(renderer.prewarmed.begin(), renderer.prewarmed.end()));
    if (deferred) {
      EXPECT_EQ(renderer.prewarmed.front(), 'a');
      for (size_t i = 1; i < renderer.prewarmed.size(); ++i) {
        EXPECT_EQ(renderer.prewarmed[i], 0x10000 + i - 1);
      }
    } else {
      const uint32_t prefixLowest =
          0x10000 + 17000 - ChapterHtmlSlimParser::SECTION_ADVANCE_PREWARM_EAGER_SCAN_BYTES / 4;
      for (size_t i = 0; i < renderer.prewarmed.size(); ++i) {
        EXPECT_EQ(renderer.prewarmed[i], prefixLowest + i);
      }
    }
    parser.abortParse();
  }
}

TEST_F(ChapterHtmlSlimParserTest, PrewarmIgnoresSplitAttributeUtf8AndKeepsSplitTextUtf8) {
  const auto appendUtf8 = [](std::string& output, const uint32_t codepoint) {
    output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
    output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  };
  std::string html = "<span data-note=\"";
  html.append(511 - html.size(), 'q');
  appendUtf8(html, 0x00E9);  // The first byte lands at the end of the 512-byte read.
  html += "\"><p>";
  const size_t padding = (511 + 512 - (html.size() % 512)) % 512;
  html.append(padding, 'x');
  appendUtf8(html, 0x5B57);  // This text codepoint also spans two prewarm reads.
  html += "</p></span>";
  Storage.files[filepath] = html;
  renderer.sdFont = true;

  for (const bool deferred : {false, true}) {
    renderer.prewarmed.clear();
    parser.setDeferAdvancePrewarm(deferred);
    ASSERT_TRUE(parser.beginParse());
    if (deferred) {
      int slices = 0;
      while (parser.prewarmSectionAdvanceStep()) ASSERT_LT(++slices, 100);
    }
    EXPECT_EQ(std::count(renderer.prewarmed.begin(), renderer.prewarmed.end(), 0x00E9), 0);
    EXPECT_EQ(std::count(renderer.prewarmed.begin(), renderer.prewarmed.end(), 'q'), 0);
    EXPECT_EQ(std::count(renderer.prewarmed.begin(), renderer.prewarmed.end(), 0x5B57), 1);
    parser.abortParse();
  }
}

TEST_F(ChapterHtmlSlimParserTest, FullPrewarmReopensInputWhenItsRewindSeekFails) {
  Storage.files[filepath] = "<html><body><!--valid--></body></html>";
  renderer.sdFont = true;
  Storage.failNextSeekOnReadOpen = true;

  ASSERT_TRUE(parser.beginParse());
  ASSERT_TRUE(parser.parseFile_);
  EXPECT_FALSE(parser.inputReadError);
  EXPECT_EQ(parser.parseFile_.position(), 0U);
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::Done);
  EXPECT_EQ(parser.parseBytesConsumed(), Storage.files[filepath].size());
  parser.abortParse();
}

TEST_F(ChapterHtmlSlimParserTest, AutoFitLineSpacingPreservesPageBreaksAndFillsTextAndRuledRows) {
  using Pages = std::vector<std::unique_ptr<Page>>;
  const std::string opening = "<html><body><p>one</p><p>two</p><p>three</p><p>four</p>";

  const auto parse = [&](const bool autoFit, const bool ruled, const float lineCompression, const uint16_t height) {
    Pages pages;
    ChapterHtmlSlimParser reader(
        epub, filepath, renderer, 0, lineCompression, false, false, 0, 480, height, false, false, false, 0,
        [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) { pages.push_back(std::move(page)); },
        false, "", "");
    reader.setRuled(ruled);
    reader.setAutoFitLineSpacing(autoFit);
    EXPECT_TRUE(reader.parseAndBuildPages());
    return pages;
  };

  struct Scenario {
    bool ruled;
    float compression;
    int rowHeight;
    int viewportHeight;
    int gap;
    int inkBottom = 0;
  };
  for (const Scenario scenario : {Scenario{false, 1.3f, 21, 89, 5},
                                  {true, 1.3f, 21, 89, 5},
                                  {true, 1.0f, 17, 73, 5},
                                  {false, 0.7f, 11, 48, 3},
                                  {false, 1.0f, 16, 68, 3, 17}}) {
    const uint16_t height = scenario.viewportHeight;
    renderer.inkBottom = scenario.inkBottom;
    Storage.files[filepath] = opening + "<p>five</p></body></html>";
    const auto baseline = parse(false, scenario.ruled, scenario.compression, height);
    const auto fitted = parse(true, scenario.ruled, scenario.compression, height);
    ASSERT_EQ(baseline.size(), 2u);
    ASSERT_EQ(fitted.size(), baseline.size());
    ASSERT_EQ(baseline.front()->elements.size(), 4u);
    const int gap = scenario.gap;
    const int baseAdvance = 3 * scenario.rowHeight;
    const int baseTenths = static_cast<int>(scenario.compression * 1000.0f + 0.5f);
    EXPECT_EQ(fitted.front()->fittedLineSpacingTenths,
              (baseTenths * (baseAdvance + gap) + baseAdvance / 2) / baseAdvance);
    EXPECT_EQ(fitted.back()->fittedLineSpacingTenths, 0);
    EXPECT_EQ(baseline.front()->fittedLineSpacingTenths, 0);
    const std::array<int, 5> offsets{0, gap / 3, 2 * gap / 3, gap, gap};
    for (size_t page = 0; page < baseline.size(); ++page) {
      const auto& before = baseline[page]->elements;
      const auto& after = fitted[page]->elements;
      ASSERT_EQ(after.size(), before.size());
      for (size_t i = 0; i < before.size(); ++i) {
        ASSERT_EQ(before[i]->getTag(), TAG_PageLine);
        ASSERT_EQ(after[i]->getTag(), TAG_PageLine);
        const auto& baselineLine = static_cast<const PageLine&>(*before[i]);
        const auto& fittedLine = static_cast<const PageLine&>(*after[i]);
        EXPECT_STREQ(fittedLine.getBlock()->visibleWordText(0), baselineLine.getBlock()->visibleWordText(0));
        const int centering = scenario.ruled ? (offsets[i + 1] - offsets[i]) / 2 : 0;
        EXPECT_EQ(fittedLine.yPos, baselineLine.yPos + (page == 0 ? offsets[i] + centering : 0));
        if (scenario.ruled && page == 0) {
          const auto& style = fittedLine.getBlock()->getBlockStyle();
          const int ruleBottom = fittedLine.yPos - style.ruledTextOffset + style.lineHeight;
          EXPECT_EQ(ruleBottom, static_cast<int>(i + 1) * scenario.rowHeight + offsets[i + 1]);
        }
      }
    }
    // A final page with four lines fits the same way as one followed by a fifth line.
    Storage.files[filepath] = opening + "</body></html>";
    const auto fullLastPage = parse(true, scenario.ruled, scenario.compression, height);
    ASSERT_EQ(fullLastPage.size(), 1u);
    ASSERT_EQ(fullLastPage.front()->elements.size(), 4u);
    EXPECT_EQ(fullLastPage.front()->elements.back()->yPos, fitted.front()->elements.back()->yPos);
  }
}

TEST_F(ChapterHtmlSlimParserTest, AutoFitLineSpacingMovesPublisherMarkersWithTheirContent) {
  Storage.files[filepath] =
      R"(<html xmlns:epub="http://www.idpf.org/2007/ops"><body><p>one</p><p>two</p>)"
      R"(<p><span epub:type="pagebreak" id="page_185" title="185"/>three</p><p>four</p><p>five</p></body></html>)";
  using Pages = std::vector<std::unique_ptr<Page>>;
  for (const bool ruled : {false, true}) {
    const auto parse = [&](const bool fit, auto& anchors) {
      Pages pages;
      ChapterHtmlSlimParser reader(
          epub, filepath, renderer, 0, 1.3f, false, false, 0, 480, 89, false, false, false, 0,
          [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) { pages.push_back(std::move(page)); },
          false, "", "");
      reader.setRuled(ruled);
      reader.setAutoFitLineSpacing(fit);
      EXPECT_TRUE(reader.parseAndBuildPages());
      anchors = reader.getAnchors();
      return pages;
    };
    std::deque<std::pair<std::string, uint16_t>> originalAnchors;
    std::deque<std::pair<std::string, uint16_t>> fittedAnchors;
    const auto original = parse(false, originalAnchors);
    const auto fitted = parse(true, fittedAnchors);
    ASSERT_EQ(original.size(), 2u);
    ASSERT_EQ(fitted.size(), original.size());
    ASSERT_EQ(fitted.front()->elements.size(), 4u);
    ASSERT_EQ(original.front()->publisherPageMarkers.size(), 1u);
    ASSERT_EQ(fitted.front()->publisherPageMarkers.size(), 1u);
    EXPECT_STREQ(fitted.front()->publisherPageMarkers.front().label, "185");
    EXPECT_EQ(fittedAnchors, originalAnchors);
    EXPECT_NE(fitted.front()->fittedLineSpacingTenths, 0);
    const int textShift = fitted.front()->elements[2]->yPos - original.front()->elements[2]->yPos;
    EXPECT_GT(textShift, 0);
    EXPECT_EQ(fitted.front()->publisherPageMarkers.front().yPos,
              original.front()->publisherPageMarkers.front().yPos + textShift);
  }
}

TEST_F(ChapterHtmlSlimParserTest, AutoFitLineSpacingMovesHorizontalRulesWithoutResizingThem) {
  parser.viewportHeight = 69;
  parser.lineCompression = 1.0f;
  parser.currentPage = std::make_unique<Page>();
  for (const int y : {0, 16, 34, 50}) {
    auto block = std::make_shared<TextBlock>(
        std::vector<std::string>{"text"}, std::vector<int16_t>{0},
        std::vector<EpdFontFamily::Style>{EpdFontFamily::REGULAR}, std::vector<uint8_t>{0}, std::vector<uint16_t>{0},
        std::vector<uint16_t>{0}, std::vector<uint8_t>{0}, std::vector<bool>{false});
    if (y == 34) {
      parser.currentPage->elements.push_back(std::make_unique<PageHorizontalRule>(40, 2, 0, 32));
    }
    parser.currentPage->elements.push_back(std::make_unique<PageLine>(block, 0, y));
  }
  parser.fitCurrentPageLineSpacing();
  EXPECT_NE(parser.currentPage->fittedLineSpacingTenths, 0);
  const auto& rule = static_cast<const PageHorizontalRule&>(*parser.currentPage->elements[2]);
  EXPECT_EQ(rule.getThickness(), 2);
  EXPECT_EQ(rule.yPos, 34);
  EXPECT_EQ(parser.currentPage->elements[3]->yPos, rule.yPos + rule.getThickness());
}

TEST_F(ChapterHtmlSlimParserTest, AutoFitLineSpacingPreservesBlockAndInlineImagePlacement) {
  using Pages = std::vector<std::unique_ptr<Page>>;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 24;
  epub.optimizerImageHeight = 24;
  const std::string illustration = "<figure><img src=\"art.jpg\" style=\"display:block\"/></figure>";
  const std::string opening = "<html><body><p>one</p>" + illustration +
                              "<p>two <img src=\"inline.jpg\" style=\"display:inline\"/> more</p><p>three</p>" +
                              illustration;

  const auto parse = [&](bool autoFit, bool ruled, uint16_t height) {
    Pages pages;
    ChapterHtmlSlimParser reader(
        epub, filepath, renderer, 0, 1.0f, false, false, 0, 480, height, false, false, false, 0,
        [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) { pages.push_back(std::move(page)); },
        true, "", "", 0, {}, nullptr, &cssParser);
    reader.setRuled(ruled);
    reader.setAutoFitLineSpacing(autoFit);
    EXPECT_TRUE(reader.parseAndBuildPages());
    return pages;
  };
  const std::array<PageElementTag, 6> tags{TAG_PageLine,  TAG_PageImage, TAG_PageLine,
                                           TAG_PageImage, TAG_PageLine,  TAG_PageImage};
  for (const bool ruled : {false, true}) {
    Storage.files[filepath] = opening + "</body></html>";
    const auto measured = parse(false, ruled, 800);
    ASSERT_EQ(measured.size(), 1u);
    ASSERT_EQ(measured[0]->elements.size(), tags.size());
    ASSERT_EQ(measured[0]->elements.back()->getTag(), TAG_PageImage);
    const auto& lastImage = static_cast<const PageImage&>(*measured[0]->elements.back());
    const uint16_t height = lastImage.yPos + lastImage.getImageBlock().getHeight() + 5;

    for (const auto& next : {std::string("<p>four</p>"), illustration}) {
      Storage.files[filepath] = opening + next + "</body></html>";
      const auto baseline = parse(false, ruled, height);
      const auto fitted = parse(true, ruled, height);
      ASSERT_EQ(baseline.size(), 2u);
      ASSERT_EQ(fitted.size(), baseline.size());
      ASSERT_EQ(baseline[0]->elements.size(), tags.size());
      ASSERT_EQ(fitted[0]->elements.size(), tags.size());
      EXPECT_GT(fitted[0]->fittedLineSpacingTenths, 1000);
      EXPECT_EQ(fitted[1]->elements.size(), baseline[1]->elements.size());
      for (size_t i = 0; i < tags.size(); ++i) {
        const auto& before = *baseline[0]->elements[i];
        const auto& after = *fitted[0]->elements[i];
        ASSERT_EQ(before.getTag(), tags[i]);
        ASSERT_EQ(after.getTag(), tags[i]);
        const int center = ruled ? 1 : 0;
        const std::array<int, 6> offset{center, 2, 2 + center, 2 + center, 5, 5};
        EXPECT_EQ(after.yPos, before.yPos + offset[i]);
        EXPECT_EQ(after.xPos, before.xPos);
        if (tags[i] == TAG_PageImage) {
          const auto& beforeImage = static_cast<const PageImage&>(before);
          const auto& afterImage = static_cast<const PageImage&>(after);
          EXPECT_EQ(afterImage.getImageBlock().getWidth(), beforeImage.getImageBlock().getWidth());
          EXPECT_EQ(afterImage.getImageBlock().getHeight(), beforeImage.getImageBlock().getHeight());
          EXPECT_EQ(afterImage.isInlineImage(), i == 3);
        } else {
          const auto& beforeLine = static_cast<const PageLine&>(before);
          const auto& afterLine = static_cast<const PageLine&>(after);
          EXPECT_STREQ(afterLine.getBlock()->visibleWordText(0), beforeLine.getBlock()->visibleWordText(0));
        }
      }
    }
  }
}

TEST_F(ChapterHtmlSlimParserTest, OneParseStepBoundsWorkBeforeTheFirstPage) {
  Storage.files[filepath] = "<html><body><!--" + std::string(128 * 1024, 'x') + "--><p>after</p></body></html>";
  ASSERT_TRUE(parser.beginParse());

  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::More);
  EXPECT_EQ(parser.parseBytesConsumed(), 1024U);
  parser.abortParse();
}

TEST_F(ChapterHtmlSlimParserTest, MalformedInputCrcCoversEarlierChunkAndFailingChunk) {
  std::string html = "<html><body>";
  html.append(1024 - html.size(), 'x');
  html += "</wrong></body></html>";
  Storage.files[filepath] = html;
  parser.setTrackMalformedInputCrc(true);
  ASSERT_TRUE(parser.beginParse());

  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::More);
  EXPECT_EQ(parser.malformedInputCrcLength_, 0U);  // Only expose the digest after actual salvage.
  EXPECT_EQ(parser.parseStep(), ChapterHtmlSlimParser::ParseStatus::Done);
  ASSERT_TRUE(parser.wasMalformedMarkupTruncated());
  EXPECT_EQ(parser.malformedInputCrcLength(), html.size());
  EXPECT_EQ(parser.malformedInputCrc(),
            OptimizerFormat::crc(0, reinterpret_cast<const uint8_t*>(html.data()), html.size()));
  parser.abortParse();
}

TEST_F(ChapterHtmlSlimParserTest, SourceOffsetsIncludeHiddenBodyTextAndRestartAtBody) {
  parser.visibleTextOffset = 123;
  const XML_Char* empty[] = {nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", empty);
  const XML_Char* hidden[] = {"style", "display: none", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", hidden);
  ChapterHtmlSlimParser::characterData(&parser, "ghost", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "word ", 5);
  ASSERT_NE(parser.currentTextBlock, nullptr);
  ASSERT_FALSE(parser.currentTextBlock->isEmpty());
  EXPECT_EQ(parser.currentTextBlock->wordSourceOffsets[0], 5U);
  EXPECT_EQ(parser.sourceTextOffset, 10U);
  EXPECT_EQ(parser.currentTextBlock->visibleOffsetAt(0), 123U);
  EXPECT_EQ(parser.visibleTextOffset, 128U);
}

TEST_F(ChapterHtmlSlimParserTest, SavedOffsetSkipsLayoutOfEarlierParagraphs) {
  parser.setRelayoutPreviewParagraph(1, 15999);
  parser.previewMaxPages = 2;
  parser.viewportHeight = 32;
  parser.viewportWidth = 90;
  renderer.textAdvancePerChar = 4;
  std::string fixture = "<html><body>";
  for (int i = 0; i < 1000; ++i) fixture += "<p>Café &amp; tea</p><p>Second</p>";
  for (int i = 0; i < 30; ++i) fixture += "<p>Target words here</p>";
  Storage.files[filepath] = fixture + "</body></html>";
  std::vector<uint32_t> starts;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t offset, uint32_t) {
    starts.push_back(offset);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  ASSERT_EQ(starts.size(), 2U);
  EXPECT_EQ(starts.front(), 16000U);
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewKeepsAbsoluteOffsetsAndBoundsPages) {
  parser.setRelayoutPreviewParagraph(3);
  parser.previewMaxPages = 2;
  parser.viewportHeight = 32;
  parser.viewportWidth = 90;
  renderer.textAdvancePerChar = 4;
  std::string fixture = "<html><head><title>Ignored</title></head><body><p>Café &amp; tea</p><p>Second</p>";
  for (int i = 0; i < 30; ++i) fixture += "<p>Target words here</p>";
  fixture += "</body></html>";
  Storage.files[filepath] = fixture;
  std::vector<std::pair<uint16_t, uint32_t>> starts;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t paragraph, uint16_t, uint32_t offset, uint32_t) {
    starts.emplace_back(paragraph, offset);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  ASSERT_EQ(starts.size(), 2U);
  EXPECT_EQ(parser.reflowBreak(), 3);
  EXPECT_GE(starts.front().first, 3U);
  EXPECT_EQ(starts.front().second, 16U);
  EXPECT_GT(starts.back().second, starts.front().second);
}

TEST_F(ChapterHtmlSlimParserTest, ReflowBreakPreservesTextOnBothSides) {
  parser.setReflowBreak(3);
  Storage.files[filepath] = "<html><body><p>First</p><p>Next</p><p>Target</p><p>After</p></body></html>";
  std::vector<uint32_t> starts;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t offset, uint32_t) {
    starts.push_back(offset);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  EXPECT_EQ(starts, (std::vector<uint32_t>{0, 9}));
  EXPECT_EQ(parser.reflowPage(), 1);
}

TEST_F(ChapterHtmlSlimParserTest, ReflowWindowMatchesEveryWordAcrossBothEdges) {
  std::vector<std::string> expected;
  std::string fixture = "<html><body>";
  for (int i = 0; i < 120; ++i) {
    if (i == 39) fixture += "<blockquote>";
    if (i == 48) fixture += "</blockquote>";
    fixture += "<p>";
    for (int j = 0; j <= i % 9; ++j) {
      expected.push_back(std::to_string(1000 + expected.size()));
      fixture += (j == 0 ? "<strong>" + expected.back() + "</strong>" : " " + expected.back());
    }
    fixture += "</p>";
  }
  Storage.files[filepath] = fixture + "</body></html>";
  renderer.textAdvancePerChar = 4;
  using Pages = std::vector<std::vector<std::string>>;
  Pages preview, exact;
  auto capture = [](Pages& pages) {
    return [&pages](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
      auto& words = pages.emplace_back();
      for (const auto& element : page->elements) {
        if (element->getTag() != TAG_PageLine) continue;
        const auto& line = *static_cast<const PageLine&>(*element).getBlock();
        for (uint16_t i = 0; i < line.wordCount(); ++i) words.emplace_back(line.wordText(i));
      }
    };
  };
  parser.viewportWidth = 140;
  parser.viewportHeight = 96;
  parser.previewMaxPages = 6;
  parser.setRelayoutPreviewParagraph(43);
  parser.completePageFn = capture(preview);
  ASSERT_TRUE(parser.parseAndBuildPages());
  ASSERT_EQ(preview.size(), 6u);
  ChapterHtmlSlimParser full{epub, filepath, renderer, 0,     1.0f,    false,     false,          0,
                             140,  96,       false,    false, false,   0,         capture(exact), true,
                             "",   "",       0,        {},    nullptr, &cssParser};
  full.setReflowBreak(parser.reflowBreak());
  ASSERT_TRUE(full.parseAndBuildPages());
  ASSERT_GT(full.reflowPage(), 0);
  ASSERT_LT(full.reflowPage() + preview.size(), exact.size());
  for (size_t i = 0; i < preview.size(); ++i) EXPECT_EQ(preview[i], exact[full.reflowPage() + i]);
  std::vector<std::string> actual;
  for (const auto& page : exact) actual.insert(actual.end(), page.begin(), page.end());
  EXPECT_EQ(actual, expected);
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewSkipsPriorMarkersButRetainsWindowMarkers) {
  parser.setRelayoutPreviewParagraph(3);
  parser.previewMaxPages = 2;
  parser.viewportHeight = 40;
  parser.viewportWidth = 90;
  renderer.textAdvancePerChar = 4;
  std::string fixture =
      "<html><body><h2><span role=\"doc-pagebreak\" title=\"1\"><b>not visible</b></span>First</h2>"
      "<p>Second</p><hr/><div class=\"ornament\">—</div><p>Third</p><p><span role=\"doc-pagebreak\" "
      "title=\"2\"/>Target words</p>";
  for (int i = 0; i < 30; ++i) fixture += "<p>More words</p>";
  fixture += "</body></html>";
  Storage.files[filepath] = fixture;
  std::vector<uint32_t> offsets;
  std::vector<std::string> markers;
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t offset, uint32_t) {
    offsets.push_back(offset);
    for (const auto& marker : page->publisherPageMarkers) markers.emplace_back(marker.label);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  ASSERT_EQ(offsets.size(), 2U);
  EXPECT_EQ(offsets.front(), 17U);
  EXPECT_EQ(markers, (std::vector<std::string>{"2"}));
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewRejectsRuleWithContentInSkippedPrefix) {
  parser.setRelayoutPreviewParagraph(2);
  parser.previewMaxPages = 2;
  Storage.files[filepath] = "<html><body><p>First</p><hr>unexpected text</hr><p>Target</p></body></html>";
  EXPECT_FALSE(parser.parseAndBuildPages());
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewCountsMixedMarkupLikeFullLayout) {
  parser.trackReferenceCharacters = true;
  parser.setRelayoutPreviewParagraph(1, 17);
  parser.previewMaxPages = 2;
  Storage.files[filepath] =
      "<html><body><section hidden=''><p>excluded</p></section><p style='display:none'>Hidden</p>"
      "<aside><p>Café<ruby>字<rt>ignored</rt></ruby><a href='#n'>1</a></p></aside>"
      "<ol><li><p>abc</p></li><li>de</li></ol><img src='ornament.png'/>"
      "<blockquote><p>before</p><p>Target</p></blockquote><p>After</p></body></html>";
  std::vector<uint32_t> starts;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t offset, uint32_t) {
    starts.push_back(offset);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  ASSERT_EQ(starts.size(), 1U);
  EXPECT_EQ(starts.front(), 17U);
  EXPECT_EQ(parser.getVisibleTextLength(), 28U);
  // Reference positions also include hidden text and ruby annotations.
  EXPECT_EQ(parser.getReferenceTextLength(), 49U);
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewKeepsOpenQuoteStyleUntilItsEnd) {
  parser.setRelayoutPreviewParagraph(2);
  parser.previewMaxPages = 2;
  cssParser.rulesBySelector_["blockquote"] = CssParser::parseInlineStyle("margin-left: 19px");
  ChapterHtmlSlimParser::startElement(&parser, "blockquote", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::endElement(&parser, "p");
  EXPECT_TRUE(parser.currentTextBlock->isEmpty());
  EXPECT_EQ(parseParagraph("plain").leftInset(), 19);
  EXPECT_TRUE(parser.previewAnchorFound);
  ChapterHtmlSlimParser::endElement(&parser, "blockquote");
  EXPECT_EQ(parseParagraph("plain").leftInset(), 0);
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewProbesLabeledImageWithoutLayingItOut) {
  epub.probeBytes = jpegHeader;
  parser.setRelayoutPreviewParagraph(2);
  parser.previewMaxPages = 2;
  Storage.files[filepath] = "<html><body><p>First<img src='art.jpg' alt='Caption'/></p><p>Target</p></body></html>";
  std::vector<uint32_t> starts;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t offset, uint32_t) {
    starts.push_back(offset);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  EXPECT_EQ(starts, (std::vector<uint32_t>{5}));
  EXPECT_EQ(epub.streamReadCount, 1u);
  EXPECT_EQ(epub.extractCount, 0u);
  EXPECT_EQ(renderer.loans, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewCountsImagePlaceholderLikeFullLayout) {
  parser.imageRendering = 1;
  parser.setRelayoutPreviewParagraph(2);
  parser.previewMaxPages = 2;
  Storage.files[filepath] = "<html><body><p><img src='art.jpg' alt='Café'/></p><p>Target</p></body></html>";
  std::vector<uint32_t> starts;
  parser.completePageFn = [&](std::unique_ptr<Page>, uint16_t, uint16_t, uint32_t offset, uint32_t) {
    starts.push_back(offset);
  };
  ASSERT_TRUE(parser.parseAndBuildPages());
  EXPECT_EQ(starts, (std::vector<uint32_t>{13}));
  EXPECT_EQ(epub.streamReadCount, 0u);
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewFallsBackForUncertainImageText) {
  parser.setRelayoutPreviewParagraph(2);
  parser.previewMaxPages = 2;
  Storage.files[filepath] = "<html><body><p><img src='missing.jpg' alt='Caption'/></p><p>Target</p></body></html>";
  EXPECT_FALSE(parser.parseAndBuildPages());
}

TEST_F(ChapterHtmlSlimParserTest, RelayoutPreviewFallsBackForPrefixTable) {
  parser.setRelayoutPreviewParagraph(2);
  parser.previewMaxPages = 2;
  Storage.files[filepath] = "<html><body><table><tr><td>A</td></tr></table><p>Target</p></body></html>";
  EXPECT_FALSE(parser.parseAndBuildPages());
}

TEST_F(ChapterHtmlSlimParserTest, PreviewScanRetainsDocumentSourceCoordinatesAndEntities) {
  parser.previewAnchor = "note";
  parser.previewMaxPages = 1;
  const XML_Char* empty[] = {nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "html", empty);
  ChapterHtmlSlimParser::startElement(&parser, "head", empty);
  ChapterHtmlSlimParser::characterData(&parser, "ignored", 7);
  ChapterHtmlSlimParser::endElement(&parser, "head");
  ChapterHtmlSlimParser::startElement(&parser, "body", empty);
  ChapterHtmlSlimParser::characterData(&parser, "prefix ", 7);
  ChapterHtmlSlimParser::defaultHandlerExpand(&parser, "&amp;", 5);
  const XML_Char* note[] = {"id", "note", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "p", note);
  ASSERT_TRUE(parser.previewAnchorFound);
  ChapterHtmlSlimParser::characterData(&parser, "note ", 5);
  ASSERT_NE(parser.currentTextBlock, nullptr);
  ASSERT_FALSE(parser.currentTextBlock->isEmpty());
  EXPECT_EQ(parser.currentTextBlock->wordSourceOffsets[0], 8U);
  EXPECT_EQ(parser.sourceTextOffset, 13U);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenInlineTextDoesNotChangeWordOrdinalsOrSourceEndpoints) {
  const XML_Char* empty[] = {nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", empty);
  ChapterHtmlSlimParser::characterData(&parser, "be", 2);
  const XML_Char* hidden[] = {"style", "display: none", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", hidden);
  ChapterHtmlSlimParser::characterData(&parser, "xxxxx", 5);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "fore ", 5);
  ASSERT_NE(parser.currentTextBlock, nullptr);
  ASSERT_EQ(parser.currentTextBlock->words.size(), 1U);
  EXPECT_EQ(parser.currentTextBlock->words[0], "before");
  EXPECT_EQ(parser.currentTextBlock->wordSourceOffsets[0], 0U);
  EXPECT_EQ(parser.currentTextBlock->sourceLengthAt(0, 6), 11U);
  EXPECT_EQ(parser.visibleTextOffset, 7U);
}

TEST_F(ChapterHtmlSlimParserTest, RemovedByteOrderMarkRetainsItsSourceCharacter) {
  const XML_Char* empty[] = {nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "body", empty);
  ChapterHtmlSlimParser::characterData(&parser, "be", 2);
  ChapterHtmlSlimParser::characterData(&parser, "\xef\xbb\xbf", 3);
  ChapterHtmlSlimParser::characterData(&parser, "fore ", 5);
  ASSERT_EQ(parser.currentTextBlock->words.size(), 1U);
  EXPECT_EQ(parser.currentTextBlock->words[0], "before");
  EXPECT_EQ(parser.currentTextBlock->sourceLengthAt(0, 6), 7U);
}

TEST_F(ChapterHtmlSlimParserTest, LowercaseSigmaContinuesOnlyInsideTheSameCompactCell) {
  parser.currentCompactTable = std::make_unique<CompactTableLayout>(renderer, 0, 480, 800, 16, 6, BlockStyle{});
  auto& table = *parser.currentCompactTable;
  ASSERT_TRUE(table.valid());
  // The parser fixture stubs appendWord. Seed its already-flushed first fragment.
  table.cellActive_ = true;
  table.cellCount_ = 1;
  table.tokenCount_ = 1;
  std::strcpy(table.buffer_.get(), "ος");
  parser.effectiveTextTransform = CssTextTransform::Lowercase;
  parser.pendingFinalSigma = true;
  parser.nextWordContinues = true;
  std::strcpy(parser.partWordBuffer(), "Α");
  parser.partWordBufferIndex = 2;
  parser.flushPartWordBuffer();
  EXPECT_STREQ(table.lastWordForCase(), "οσ");
  table.cells_[0].firstToken = table.tokenCount_;
  EXPECT_EQ(table.lastWordForCase(), nullptr);
}

TEST_F(ChapterHtmlSlimParserTest, TextTransformInheritsAndPreservesInlineWordBoundaries) {
  constexpr auto fixture = R"EPUB(<html><body>
  <div class="cap"><p>“chapter&#160;one&#8239;two <span style="text-transform: none">foo</span>bar</p>
  <p style="white-space: pre">next sentence</p></div>
  <p style="text-transform: uppercase">Dungeon café ελλάδα ґ європа</p>
  <p style="text-transform: lowercase">CAFÉ ΈΝΑ Ґ ЄВРОПА</p>
  <p style="text-transform: lowercase">İSTANBUL ΟΣ, ΣΟΣ Σ ΟΣΑ</p>
  <p style="text-transform: lowercase">ΟΣ<b>Α</b> Ο<i>Σ</i> ος<b>Α</b></p>
  <p style="text-transform: lowercase">ΟΣ&#xAD;Α Ο&#xAD;Σ ΟΣ&#xAD;<b>Α</b></p>
  </body></html>)EPUB";
  cssParser.rulesBySelector_[".cap"] = CssParser::parseInlineStyle("text-transform: capitalize");
  renderer.textAdvancePerChar = 4;
  std::vector<std::vector<std::string>> lines;
  parser.completePageFn = [&](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
    for (const auto& element : page->elements) {
      if (element->getTag() != TAG_PageLine) continue;
      const auto& block = *static_cast<const PageLine&>(*element).getBlock();
      std::vector<std::string> words;
      for (size_t i = 0; i < block.wordCount(); ++i) words.emplace_back(block.wordText(i));
      lines.push_back(std::move(words));
    }
  };
  Storage.files[filepath] = fixture;
  ASSERT_TRUE(parser.parseAndBuildPages());
  EXPECT_EQ(lines, (std::vector<std::vector<std::string>>{
                       {"“Chapter", " ", "One", " ", "Two", "foo", "bar"},
                       {"Next", " ", "Sentence"},
                       {"DUNGEON", "CAFÉ", "ΕΛΛΆΔΑ", "Ґ", "ЄВРОПА"},
                       {"café", "ένα", "ґ", "європа"},
                       {"istanbul", "ος,", "σος", "σ", "οσα"},
                       {"οσ", "α", "ο", "ς", "ος", "α"},
                       {"οσα", "ος", "οσ", "α"},
                   }));
}
