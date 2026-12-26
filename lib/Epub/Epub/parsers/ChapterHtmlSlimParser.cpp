#include "ChapterHtmlSlimParser.h"

#include <Arduino.h>
#include <ComplexShaper.h>
#include <Epub/RuledLineLayout.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <IndicScripts.h>
#include <Logging.h>
#include <Memory.h>
#include <MemoryBudget.h>
#include <Utf8.h>
#include <XmlParserUtils.h>
#include <expat.h>
#include <strings.h>

#include <algorithm>
#include <bitset>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <new>
#include <string_view>

#include "../../../ScalableFont/ScalableFontSizing.h"
#include "../VisibleTextUtils.h"
#include "../hyphenation/HyphenationCommon.h"
#include "Epub.h"
#include "Epub/Page.h"
#include "Epub/converters/ImageDecoderFactory.h"
#include "Epub/converters/ImageDimsProbe.h"
#include "Epub/converters/ImageToFramebufferDecoder.h"
#include "Epub/htmlEntities.h"
#include "Epub/image/OptimizerFormat.h"
#include "Epub/tables/TableColumnLayout.h"
#include "Epub/tables/TableLayoutPolicy.h"
#include "NavigationAnchorAttributes.h"
#include "PreviewBlockLocator.h"

// Minimum file size (in bytes) to show indexing popup - smaller chapters don't benefit from it
constexpr size_t MIN_SIZE_FOR_POPUP = 10 * 1024;  // 10KB
constexpr size_t PARSE_BUFFER_SIZE = 1024;
// Initial slab for the parse arena. Covers both style stacks (~2 KB) with headroom for growth.
constexpr size_t PARSE_ARENA_SLAB_SIZE = 4 * 1024;
constexpr size_t DEFAULT_BUFFERED_WORDS_BEFORE_LAYOUT = 350;
constexpr size_t CSS_BUFFERED_WORDS_BEFORE_LAYOUT = 320;
constexpr uint16_t DEFAULT_TEXT_RUN_BYTES_BEFORE_LAYOUT = 2048;
constexpr size_t SINGLE_READING_AID_BUFFERED_WORDS_BEFORE_LAYOUT = 240;
constexpr uint16_t SINGLE_READING_AID_TEXT_RUN_BYTES_BEFORE_LAYOUT = 1536;
constexpr size_t COMBINED_READING_AID_BUFFERED_WORDS_BEFORE_LAYOUT = 175;
constexpr uint16_t COMBINED_READING_AID_TEXT_RUN_BYTES_BEFORE_LAYOUT = 1024;
constexpr size_t SECTION_ADVANCE_PREWARM_READ_BUFFER_SIZE = 512;
// Deferred prewarm slices: scan HTML, or load advances in small batches, for up to
// this long per background build tick, so a tick never blocks input for long.
constexpr uint32_t SECTION_ADVANCE_PREWARM_STEP_MS = 8;
constexpr uint32_t SECTION_ADVANCE_PREWARM_FEED_BATCH = 8;
// SdCardFont::ADVANCE_CACHE_LIMIT: keep 254 selected codepoints plus room for space and
// hyphen in the per-style table. Feeding beyond this in batches would churn a full table.
// Eager indexing limits this optional warm-up to a 16 KiB prefix to protect first-page time
// on C3. Deferred background warm-up is already sliced and scans the full section; layout
// still loads cold glyph metrics through its normal per-paragraph path.
// The whole-section advance prewarm is a batch-I/O optimization, not a requirement:
// layout falls back to per-paragraph advance loads (ParsedText loads glyph metrics per
// block, masked to the styles that block uses). Running it costs the resident per-style
// advance tables (~30KB total observed), on top of the 44KB layout floor. 80KB keeps the
// prewarm for ordinary chapter opens (observed surviving from 81KB free) and skips it for
// low-heap extension starts (observed aborting the build when run from 70KB free).
constexpr uint32_t MIN_FREE_HEAP_FOR_SECTION_PREWARM = 80 * 1024;
constexpr uint32_t MIN_MAX_ALLOC_FOR_SECTION_PREWARM = 24 * 1024;
constexpr uint8_t INITIAL_PAGE_ELEMENT_RESERVE = 8;
constexpr uint8_t INITIAL_TABLE_FRAGMENT_ROW_RESERVE = 8;
constexpr uint32_t PAGE_ELEMENT_RESERVE_MIN_MAX_ALLOC = 1024;
constexpr uint16_t WARNING_PAGE_SIDE_MARGIN = 24;
constexpr uint8_t WARNING_TITLE_MAX_LINES = 2;
constexpr uint8_t WARNING_BODY_MAX_LINES = 6;
// Cap chapter anchors so converter-generated IDs do not grow memory without bound.
constexpr size_t MAX_ANCHORS_PER_CHAPTER = 1024;
constexpr size_t MAX_PENDING_FOOTNOTES_BEFORE_LAYOUT = Page::MAX_FOOTNOTES_PER_PAGE * 3;

static constexpr const char* const HEADER_TAGS[] = {"h1", "h2", "h3", "h4", "h5", "h6"};
static constexpr const char* const BLOCK_TAGS[] = {"p",  "li",     "div",      "br",     "blockquote", "ul",
                                                   "ol", "figure", "fieldset", "hgroup", "pre"};
static constexpr const char* const BOLD_TAGS[] = {"b", "strong"};
static constexpr const char* const ITALIC_TAGS[] = {"i", "em"};
static constexpr const char* const UNDERLINE_TAGS[] = {"u", "ins"};
static constexpr const char* const STRIKETHROUGH_TAGS[] = {"s", "strike", "del"};
static constexpr const char* const IMAGE_TAGS[] = {"img", "image"};
static constexpr const char* const SKIP_TAGS[] = {"head", "style", "script", "title", "rp", "rt"};

constexpr bool isReferenceWhitespaceCodepoint(const uint32_t codepoint) {
  return codepoint == 0x0009 || codepoint == 0x000A || codepoint == 0x000B || codepoint == 0x000C ||
         codepoint == 0x000D || codepoint == 0x0020 || codepoint == 0x00A0 || codepoint == 0x1680 ||
         (codepoint >= 0x2000 && codepoint <= 0x200A) || codepoint == 0x2028 || codepoint == 0x2029 ||
         codepoint == 0x202F || codepoint == 0x205F || codepoint == 0x3000 || codepoint == 0xFEFF;
}

uint32_t ChapterHtmlSlimParser::consumeReferenceCodepoint(const uint32_t codepoint) {
  if (isReferenceWhitespaceCodepoint(codepoint)) {
    if (referenceTextStarted) referenceWhitespacePending = true;
    return referenceTextOffset;
  }
  if (referenceWhitespacePending) {
    referenceTextOffset++;
    referenceWhitespacePending = false;
  }
  const uint32_t offset = referenceTextOffset;
  referenceTextOffset++;
  referenceTextStarted = true;
  return offset;
}

void ChapterHtmlSlimParser::consumeReferenceCharacters(const XML_Char* text, const int length) {
  const auto* cursor = reinterpret_cast<const unsigned char*>(text);
  const auto* const end = cursor + length;
  while (cursor < end) consumeReferenceCodepoint(utf8NextCodepoint(&cursor));
}

void ChapterHtmlSlimParser::clearReferenceExclusionIfClosed() {
  if (sourceExcludedUntilDepth == depth) sourceExcludedUntilDepth = INT_MAX;
  if (trackReferenceCharacters && referenceExcludedUntilDepth == depth) {
    referenceExcludedUntilDepth = INT_MAX;
  }
}

bool isWhitespace(const char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t'; }

static char asciiLower(const char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool isSvgImagePath(const std::string_view path) {
  const size_t end = path.find_first_of("?#");
  const std::string_view cleanPath = end == std::string_view::npos ? path : path.substr(0, end);
  const size_t dot = cleanPath.rfind('.');
  if (dot == std::string_view::npos) return false;

  const std::string_view ext = cleanPath.substr(dot);
  if (ext.size() == 4) {
    return asciiLower(ext[0]) == '.' && asciiLower(ext[1]) == 's' && asciiLower(ext[2]) == 'v' &&
           asciiLower(ext[3]) == 'g';
  }
  if (ext.size() == 5) {
    return asciiLower(ext[0]) == '.' && asciiLower(ext[1]) == 's' && asciiLower(ext[2]) == 'v' &&
           asciiLower(ext[3]) == 'g' && asciiLower(ext[4]) == 'z';
  }
  return false;
}

void resetPrewarmUtf8(uint32_t& accumulator, uint8_t& remaining) {
  accumulator = 0;
  remaining = 0;
}

static bool tokenEqualsIgnoreCase(const char* value, const char* token, const size_t tokenLen) {
  for (size_t i = 0; i < tokenLen; ++i) {
    if (asciiLower(value[i]) != asciiLower(token[i])) return false;
  }
  return true;
}

std::string trimAndNormalize(const std::string& str) {
  if (str.empty()) return "";
  size_t start = 0;
  while (start < str.size() && isWhitespace(str[start])) {
    start++;
  }
  if (start == str.size()) return "";
  size_t end = str.size() - 1;
  while (end > start && isWhitespace(str[end])) {
    end--;
  }
  std::string result;
  result.reserve(end - start + 1);
  bool inSpace = false;
  for (size_t i = start; i <= end; i++) {
    if (isWhitespace(str[i])) {
      if (!inSpace) {
        result.push_back(' ');
        inSpace = true;
      }
    } else {
      result.push_back(str[i]);
      inSpace = false;
    }
  }
  return result;
}

bool matches(const char* tag_name, const char* const* possible_tags, size_t count) {
  for (size_t i = 0; i < count; i++) {
    if (strcmp(tag_name, possible_tags[i]) == 0) {
      return true;
    }
  }
  return false;
}

const char* getAttribute(const XML_Char** atts, const char* attrName) {
  if (!atts) return nullptr;
  for (int i = 0; atts[i]; i += 2) {
    if (strcmp(atts[i], attrName) == 0) return atts[i + 1];
  }
  return nullptr;
}

bool parseListValue(const char* value, int32_t& parsed) {
  if (!value || value[0] == '\0') return false;
  errno = 0;
  char* end = nullptr;
  const long candidate = std::strtol(value, &end, 10);
  while (end && isWhitespace(*end)) ++end;
  if (errno == ERANGE || end == value || (end && *end != '\0') || candidate < INT32_MIN || candidate > INT32_MAX) {
    return false;
  }
  parsed = static_cast<int32_t>(candidate);
  return true;
}

bool isNonNavigableInlineElement(const char* name) { return strcmp(name, "span") == 0; }

bool isInternalEpubLink(const char* href) {
  if (!href || href[0] == '\0') return false;
  if (strncmp(href, "http://", 7) == 0 || strncmp(href, "https://", 8) == 0) return false;
  if (strncmp(href, "mailto:", 7) == 0) return false;
  if (strncmp(href, "ftp://", 6) == 0) return false;
  if (strncmp(href, "tel:", 4) == 0) return false;
  if (strncmp(href, "javascript:", 11) == 0) return false;
  return true;
}

bool attributeContainsToken(const char* value, const char* token) {
  if (!value || !token || token[0] == '\0') return false;

  const size_t tokenLen = strlen(token);
  const char* pos = value;
  while (*pos != '\0') {
    while (isWhitespace(*pos)) {
      pos++;
    }
    const char* end = pos;
    while (*end != '\0' && !isWhitespace(*end)) {
      end++;
    }
    if (static_cast<size_t>(end - pos) == tokenLen && tokenEqualsIgnoreCase(pos, token, tokenLen)) {
      return true;
    }
    pos = end;
  }

  return false;
}

bool isHeaderOrBlock(const char* name) {
  return matches(name, HEADER_TAGS, std::size(HEADER_TAGS)) || matches(name, BLOCK_TAGS, std::size(BLOCK_TAGS)) ||
         strcmp(name, "caption") == 0;
}

namespace {

// Resolves font-size as a multiple of CSS medium, which maps to the reader's size.
float publisherFontScale(const CssStyle& css, const char* tag, const float parent, const float root,
                         bool& normalizedBody) {
  normalizedBody = false;
  float scale = parent;
  if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && tag[2] == '\0') {
    static constexpr float headingScale[] = {2.0f, 1.5f, 1.17f, 1.0f, 0.83f, 0.67f};
    scale *= headingScale[tag[1] - '1'];
  }
  if (!css.hasFontSize()) return std::isfinite(scale) ? scale : parent;
  const auto& size = css.fontSize;
  float medium = 1.0f;
  switch (size.unit) {
    case CssUnit::Em:
      scale = parent * size.value();
      break;
    case CssUnit::Rem:
      scale = root * size.value();
      break;
    case CssUnit::Percent:
      medium = 100.0f;
      scale = parent * size.value() / medium;
      break;
    // Reader zoom: CSS medium (16px/12pt) maps to the user's body size.
    case CssUnit::Points:
      medium = 12.0f;
      scale = size.value() / medium;
      break;
    case CssUnit::Pixels:
      medium = 16.0f;
      scale = size.value() / medium;
      break;
  }
  if (!std::isfinite(scale)) return parent;
  // Keep a publisher's smaller body declaration from reducing the reader's
  // selected size. Resolve the cascade and units first; leave html/rem roots,
  // descendants, and explicit body sizes >= 100%/1em/medium alone.
  if (strcmp(tag, "body") == 0 && scale < 1.0f && size.value() < medium) {
    normalizedBody = true;
    return 1.0f;
  }
  return scale;
}

// A prefix scan identifies paragraph-defined body fonts before any pages are laid out.
constexpr size_t BODY_FONT_SCAN_BYTES = 64 * 1024;

// Tallies prose by the size layout would give it with one kind of CSS lookup.
class BodySizeTally {
  static constexpr size_t MAX_DEPTH = 16;
  static constexpr size_t MAX_SIZES = 12;  // Rarer sizes still count toward the total
  struct Frame {
    bool ignored = false;
    bool hidden = false;
    bool rtl = false;
    CssTextAlign alignment = CssTextAlign::Justify;
    float block = 1.0f;  // Inherited by nested blocks
    float text = 1.0f;   // Used by text directly inside
  };
  struct Usage {
    uint16_t scale = 0;
    uint32_t bytes = 0;
  };
  std::array<Frame, MAX_DEPTH> frames{};
  std::array<Usage, MAX_SIZES> usage{};
  uint32_t total = 0;
  float root = 1.0f;

 public:
  void open(const size_t index, const char* tag, const CssStyle& css, const char* dir) {
    auto& frame = frames[index];
    frame = index == 0 ? Frame{} : frames[index - 1];
    if (dir && strcasecmp(dir, "rtl") == 0)
      frame.rtl = true;
    else if (dir && strcasecmp(dir, "ltr") == 0)
      frame.rtl = false;
    else if (css.hasDirection())
      frame.rtl = css.direction == CssTextDirection::Rtl;
    if (css.hasTextAlign()) frame.alignment = css.textAlign;
    if (css.defined.visibility) frame.hidden = css.visibilityHidden;
    const auto trailing = frame.rtl ? CssTextAlign::Left : CssTextAlign::Right;
    if (css.display == CssDisplay::None ||
        (strcmp(tag, "p") == 0 && (frame.alignment == CssTextAlign::Center || frame.alignment == trailing)))
      frame.ignored = true;
    // Like layout, drop a size set on an inline or transparent element, such as
    // section, when a block opens inside it.
    const bool isRoot = strcmp(tag, "html") == 0;
    const bool block = isRoot || strcmp(tag, "body") == 0 || isHeaderOrBlock(tag) ||
                       (strcmp(tag, "span") == 0 && css.hasDisplay() && css.display == CssDisplay::Block);
    bool normalizedBody;
    const float parent = block ? frame.block : frame.text;
    frame.text = std::clamp(publisherFontScale(css, tag, parent, root, normalizedBody), 0.1f, 8.0f);
    if (block) frame.block = frame.text;
    if (isRoot) root = frame.text;
  }

  void add(const size_t index, const uint32_t bytes) {
    if (frames[index].ignored || frames[index].hidden) return;
    total += bytes;
    const auto scale = static_cast<uint16_t>(frames[index].text * 256.0f + 0.5f);
    for (auto& size : usage) {
      if (size.bytes == 0 || size.scale == scale) {
        size.scale = scale;
        size.bytes += bytes;
        return;
      }
    }
  }

  // Ambiguous prose keeps its original proportions.
  uint16_t scale() const {
    uint16_t scale = 256;
    for (const auto& size : usage) {
      if (size.bytes > total / 2) {
        scale = size.scale;
        break;
      }
    }
    return root < 1.0f ? scale | EpubBodyTextSize::SMALL_ROOT : scale;
  }
  uint32_t bytes() const { return total; }
};

using BodySizeTallies = std::array<BodySizeTally, EpubBodyTextSize::LOOKUPS>;

class BodyFontProbe {
  static constexpr size_t MAX_DEPTH = 16;
  static constexpr size_t MAX_FAMILIES = 33;  // 32 embedded faces plus the reader font
  struct Frame {
    uint32_t family = 0;
    uint32_t paragraphFamily = 0;
    CssTextAlign alignment = CssTextAlign::Justify;
    bool inBody = false;
    bool inParagraph = false;
    bool ignored = false;
  };
  struct Usage {
    uint32_t family = 0;
    uint32_t bytes = 0;
  };
  const CssParser& css;
  const bool useTextFamily;
  BodySizeTallies* sizes;
  CssStyle resolvedStyle;
  std::vector<CssAncestorEntry> ancestors;
  std::array<Frame, MAX_DEPTH> frames{};
  std::array<Usage, MAX_FAMILIES> usage{};
  size_t depth = 0;
  uint32_t rootFamily = 0;

  static void XMLCALL start(void* context, const XML_Char* name, const XML_Char** attrs) {
    auto& self = *static_cast<BodyFontProbe*>(context);
    const size_t index = self.depth++;
    if (index >= MAX_DEPTH) return;
    std::string_view classes, id, inlineStyle;
    const char* dir = nullptr;
    bool hidden = false;
    if (attrs) {
      for (size_t i = 0; attrs[i]; i += 2) {
        if (strcmp(attrs[i], "class") == 0) classes = attrs[i + 1];
        if (strcmp(attrs[i], "id") == 0) id = attrs[i + 1];
        if (strcmp(attrs[i], "style") == 0) inlineStyle = attrs[i + 1];
        if (strcmp(attrs[i], "hidden") == 0) hidden = true;
        if (strcmp(attrs[i], "dir") == 0) dir = attrs[i + 1];
      }
    }
    auto& style = self.resolvedStyle;
    self.ancestors.resize(index);
    style = self.css.resolveStyle(name, classes, self.ancestors, id);
    self.ancestors.push_back({static_cast<int>(index), std::string(name), std::string(classes.substr(0, 255)),
                              std::string(id.substr(0, 255))});
    if (!inlineStyle.empty()) style.applyOver(CssParser::parseInlineStyle(inlineStyle));
    if (self.sizes) {
      (*self.sizes)[0].open(index, name, style, dir);
      auto simple = self.css.resolveStyle(name, classes);
      if (!inlineStyle.empty()) simple.applyOver(CssParser::parseInlineStyle(inlineStyle));
      (*self.sizes)[1].open(index, name, simple, dir);
    }
    auto& frame = self.frames[index];
    frame = index == 0 ? Frame{} : self.frames[index - 1];
    if (style.defined.fontFamily) frame.family = style.fontFamily;
    if (style.hasTextAlign()) frame.alignment = style.textAlign;
    if (strcmp(name, "html") == 0 || strcmp(name, "body") == 0) {
      if (style.defined.fontFamily) self.rootFamily = style.fontFamily;
    }
    if (strcmp(name, "body") == 0) frame.inBody = true;
    frame.ignored = frame.ignored || hidden || (!self.sizes && style.display == CssDisplay::None) ||
                    matches(name, SKIP_TAGS, std::size(SKIP_TAGS)) || strcmp(name, "template") == 0 ||
                    matches(name, HEADER_TAGS, std::size(HEADER_TAGS)) || strcmp(name, "blockquote") == 0 ||
                    strcmp(name, "table") == 0 || strcmp(name, "nav") == 0 || strcmp(name, "aside") == 0 ||
                    strcmp(name, "figure") == 0 || strcmp(name, "pre") == 0;
    if (strcmp(name, "p") == 0) {
      frame.inParagraph = true;
      frame.paragraphFamily = frame.family;
      frame.ignored =
          frame.ignored ||
          (!self.sizes && (frame.alignment == CssTextAlign::Center || frame.alignment == CssTextAlign::Right));
    }
  }

  static void XMLCALL end(void* context, const XML_Char*) {
    auto& self = *static_cast<BodyFontProbe*>(context);
    if (self.depth > 0) --self.depth;
  }

  static void XMLCALL text(void* context, const XML_Char* text, const int length) {
    auto& self = *static_cast<BodyFontProbe*>(context);
    if (self.depth == 0 || self.depth > MAX_DEPTH) return;
    const auto& frame = self.frames[self.depth - 1];
    if (!frame.inBody || (!frame.inParagraph && !self.useTextFamily) || frame.ignored) return;
    uint32_t bytes = 0;
    for (int i = 0; i < length; ++i) {
      if (!isWhitespace(text[i])) ++bytes;
    }
    if (bytes == 0) return;
    if (self.sizes) {
      for (auto& tally : *self.sizes) tally.add(self.depth - 1, bytes);
      return;
    }
    const uint32_t family = self.useTextFamily ? frame.family : frame.paragraphFamily;
    for (auto& candidate : self.usage) {
      if (candidate.bytes == 0 || candidate.family == family) {
        candidate.family = family;
        candidate.bytes += bytes;
        return;
      }
    }
  }

  static void XMLCALL entity(void* context, const XML_Char* text, const int length) {
    if (length >= 3 && text[0] == '&' && text[length - 1] == ';') BodyFontProbe::text(context, "x", 1);
  }

 public:
  explicit BodyFontProbe(const CssParser& css, const bool useTextFamily = false, BodySizeTallies* sizes = nullptr)
      : css(css), useTextFamily(useTextFamily), sizes(sizes) {
    ancestors.reserve(MAX_DEPTH);
  }

  void attach(XML_Parser parser) {
    XML_SetUserData(parser, this);
    XML_SetElementHandler(parser, start, end);
    XML_SetCharacterDataHandler(parser, text);
    XML_SetDefaultHandlerExpand(parser, entity);
  }

  uint32_t family(const bool preferParagraph = false) const {
    if (!preferParagraph && rootFamily != 0) return rootFamily;
    const auto best =
        std::max_element(usage.begin(), usage.end(), [](const Usage& a, const Usage& b) { return a.bytes < b.bytes; });
    return best->bytes ? best->family : (preferParagraph ? 0 : rootFamily);
  }
};

}  // namespace

bool isTableStructuralTag(const char* name) {
  return strcmp(name, "table") == 0 || strcmp(name, "tr") == 0 || strcmp(name, "td") == 0 || strcmp(name, "th") == 0;
}

void stripPublisherSpacing(BlockStyle& blockStyle) {
  blockStyle.marginLeft = 0;
  blockStyle.marginRight = 0;
  blockStyle.marginTop = 0;
  blockStyle.marginBottom = 0;
  blockStyle.paddingLeft = 0;
  blockStyle.paddingRight = 0;
  blockStyle.paddingTop = 0;
  blockStyle.paddingBottom = 0;
  blockStyle.textIndentDefined = false;
  blockStyle.textIndent = 0;
}

void ChapterHtmlSlimParser::skipCurrentElement() {
  skipUntilDepth = depth;
  skipEndElementStateUntilDepth = depth;
  depth += 1;
}

void ChapterHtmlSlimParser::skipDescendantsOfCurrentElement() {
  skipUntilDepth = depth - 1;
  skipEndElementStateUntilDepth = depth;
}

void ChapterHtmlSlimParser::applyDirectionToEntry(StyleStackEntry& entry, const CssStyle& css) {
  if (css.hasDirection()) {
    entry.hasDirection = true;
    entry.direction = css.direction;
  }
}

void ChapterHtmlSlimParser::applyInlineFontSize(StyleStackEntry& entry, const CssStyle& css, const char* tag) {
  if (!embeddedStyle || isLightMode() || tableDepth || isHeaderOrBlock(tag) || !css.hasFontSize()) return;
  const float base = renderer.getFontPointSize(fontId) * bodyTextZoom;
  if (base <= 0) return;
  float parent = effectiveInlineFontSize ? effectiveInlineFontSize : renderer.getFontPointSize(currentTextFontId());
  // Do not build on a size already rounded to an available font: with few sizes
  // installed, text styled on a span would land one size too large.
  if (exactFontSizes) {
    const float block = currentTextBlock ? currentTextBlock->getBlockStyle().fontScale / 256.0f : 1.0f;
    parent = effectiveInlineFontPoints > 0 ? effectiveInlineFontPoints : base * block;
  }
  float size = css.fontSize.value();
  switch (css.fontSize.unit) {
    case CssUnit::Em:
      size *= parent;
      break;
    case CssUnit::Percent:
      size *= parent / 100;
      break;
    case CssUnit::Rem:
      size *= base * rootFontScale / 256.0f;
      break;
    case CssUnit::Points:
      size *= base / 12.0f;
      break;
    case CssUnit::Pixels:
      size *= base / 16.0f;
      break;
  }
  if (!std::isfinite(size)) return;
  const auto points = static_cast<uint8_t>(
      std::clamp(size + 0.5f, float(ScalableContentMinPointSize), float(ScalableContentMaxPointSize)));
  entry.fontSize = renderer.getFontPointSize(renderer.getFontIdForSize(fontId, points));
  entry.fontPoints = size;
}

void ChapterHtmlSlimParser::applyInheritedTextStyle(StyleStackEntry& entry, const CssStyle& css) {
  entry.textTransform = css.textTransform;
  entry.hasVisibility = css.defined.visibility;
  entry.visibilityHidden = css.visibilityHidden;
  entry.hasBackgroundBlack = css.hasBackgroundBlack();
  entry.backgroundBlack = css.backgroundBlack;
  if (css.defined.fontFamily) {
    entry.hasFontFamily = true;
    entry.fontFamily = css.fontFamily;
  }
  if (css.hasWhiteSpace()) {
    entry.hasWhiteSpace = true;
    entry.preserveWhitespace = css.preserveWhitespace;
  }
  if (css.hasFontVariantCaps()) {
    entry.hasSmallCaps = true;
    entry.smallCaps = css.fontVariantCaps == CssFontVariantCaps::SmallCaps;
  }
}

void ChapterHtmlSlimParser::applyVerticalAlignToEntry(StyleStackEntry& entry, const CssStyle& css) {
  if (!css.hasVerticalAlign()) return;
  if (css.verticalAlign == CssVerticalAlign::Super) {
    entry.hasSup = true;
    entry.sup = true;
  } else if (css.verticalAlign == CssVerticalAlign::Sub) {
    entry.hasSub = true;
    entry.sub = true;
  }
}

// Reuse the depth-scoped inline stack for inherited block font styles. Only
// explicit properties need entries; unstyled children keep the parent values.
void ChapterHtmlSlimParser::pushBlockFontStyle(const CssStyle& cssStyle) {
  if (!cssStyle.hasFontWeight() && !cssStyle.hasFontStyle() && !cssStyle.hasWhiteSpace() &&
      !cssStyle.defined.fontFamily && !cssStyle.defined.visibility && !cssStyle.hasBackgroundBlack() &&
      !cssStyle.hasTextTransform())
    return;
  if (partWordBufferIndex > 0) {
    flushPartWordBuffer();
  }
  StyleStackEntry entry;
  entry.depth = depth;
  applyInheritedTextStyle(entry, cssStyle);
  entry.hasBold = cssStyle.hasFontWeight();
  entry.bold = cssStyle.fontWeight == CssFontWeight::Bold;
  entry.hasItalic = cssStyle.hasFontStyle();
  entry.italic = cssStyle.fontStyle == CssFontStyle::Italic;
  if (inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
    inlineStyleBuf_[inlineStyleCount_++] = entry;
  } else {
    LOG_ERR("EHP", "inline style stack overflow (block font)");
  }
}

// Update effective bold/italic/underline based on block style and inline style stack
uint32_t ChapterHtmlSlimParser::publisherFamily(const uint32_t family) const {
  if (!embeddedStyle || isLightMode() || publisherFonts == PublisherFonts::Off ||
      (publisherFonts == PublisherFonts::Accents && family == bodyFontFamily))
    return 0;
  return family;
}

void ChapterHtmlSlimParser::updateEffectiveInlineStyle() {
  // Start with block-level styles
  effectiveBold = currentCssStyle.hasFontWeight() && currentCssStyle.fontWeight == CssFontWeight::Bold;
  effectiveItalic = currentCssStyle.hasFontStyle() && currentCssStyle.fontStyle == CssFontStyle::Italic;
  effectiveUnderline = currentCssStyle.hasTextDecoration() &&
                       (currentCssStyle.textDecoration & CssTextDecoration::Underline) != CssTextDecoration::None;
  effectiveStrikethrough = currentCssStyle.hasTextDecoration() &&
                           (currentCssStyle.textDecoration & CssTextDecoration::LineThrough) != CssTextDecoration::None;
  effectiveHidden = false;
  effectiveBackgroundBlack = false;
  bool paragraphDirectionDefined = false;
  bool paragraphIsRtl = false;
  if (blockStyleCount_ > 0) {
    const auto& blockStyle = blockStyleBuf_[blockStyleCount_ - 1];
    paragraphDirectionDefined = blockStyle.directionDefined;
    paragraphIsRtl = blockStyle.isRtl;
  }
  effectiveDirectionDefined = paragraphDirectionDefined;
  effectiveDirection = paragraphIsRtl ? CssTextDirection::Rtl : CssTextDirection::Ltr;
  effectiveSup = currentCssStyle.hasVerticalAlign() && currentCssStyle.verticalAlign == CssVerticalAlign::Super;
  effectiveSub = currentCssStyle.hasVerticalAlign() && currentCssStyle.verticalAlign == CssVerticalAlign::Sub;
  effectiveSmallCaps =
      currentCssStyle.hasFontVariantCaps() && currentCssStyle.fontVariantCaps == CssFontVariantCaps::SmallCaps;

  effectiveTextTransform = currentCssStyle.hasTextTransform() ? currentCssStyle.textTransform : CssTextTransform::None;
  uint32_t family = currentCssStyle.defined.fontFamily ? currentCssStyle.fontFamily : 0;
  effectiveInlineFontSize = 0;
  effectiveInlineFontPoints = 0;
  effectivePreserveWhitespace = currentCssStyle.hasWhiteSpace() && currentCssStyle.preserveWhitespace;

  // Apply inline style stack in order
  for (size_t i = 0; i < inlineStyleCount_; ++i) {
    const auto& entry = inlineStyleBuf_[i];
    if (entry.hasFontFamily) family = entry.fontFamily;
    if (entry.hasBold) {
      effectiveBold = entry.bold;
    }
    if (entry.hasItalic) {
      effectiveItalic = entry.italic;
    }
    if (entry.hasUnderline) {
      effectiveUnderline = entry.underline;
    }
    if (entry.hasStrikethrough) {
      effectiveStrikethrough = entry.strikethrough;
    }
    if (entry.hasVisibility) effectiveHidden = entry.visibilityHidden;
    if (!effectiveHidden && honorsPublisherDecorations() && entry.hasBackgroundBlack) {
      effectiveBackgroundBlack = entry.backgroundBlack;
    }
    if (entry.hasDirection) {
      effectiveDirectionDefined = true;
      effectiveDirection = entry.direction;
      if (entry.setsParagraphDirection) {
        paragraphDirectionDefined = true;
        paragraphIsRtl = entry.direction == CssTextDirection::Rtl;
      }
    }
    if (entry.hasSup) {
      effectiveSup = entry.sup;
      if (entry.sup) effectiveSub = false;
    }
    if (entry.hasSub) {
      effectiveSub = entry.sub;
      if (entry.sub) effectiveSup = false;
    }
    if (entry.fontSize && (blockStyleCount_ == 0 || entry.depth > blockStyleDepths_[blockStyleCount_ - 1])) {
      effectiveInlineFontSize = entry.fontSize;
      effectiveInlineFontPoints = entry.fontPoints;
    }
    if (entry.hasWhiteSpace) effectivePreserveWhitespace = entry.preserveWhitespace;
    if (entry.textTransform != CssTextTransform::Unset) effectiveTextTransform = entry.textTransform;
    if (entry.hasSmallCaps) {
      effectiveSmallCaps = entry.smallCaps;
    }
  }

  effectiveFontFamily = publisherFamily(family);

  if (currentTextBlock && currentTextBlock->isEmpty()) {
    auto& style = currentTextBlock->getBlockStyle();
    style.directionDefined = paragraphDirectionDefined;
    style.isRtl = paragraphIsRtl;
  }
}

bool ChapterHtmlSlimParser::shouldAbortForLowMemory(const char* stage) {
  if (lowMemoryAbort) {
    return true;
  }

  auto heap = MemoryBudget::snapshot();
  if (MemoryBudget::hasHeapForEpubTextLayoutStart(heap)) {
    return false;
  }

  if (!attemptedTextLayoutFontCacheRelease) {
    ComplexShaper::releaseCache();
    heap = MemoryBudget::snapshot();
    if (MemoryBudget::hasHeapForEpubTextLayoutStart(heap)) return false;
    attemptedTextLayoutFontCacheRelease = true;
    if (renderer.releaseSdCardFontForLowMemory(fontId)) {
      const auto afterRelease = MemoryBudget::snapshot();
      LOG_DBG("EHP", "Released SD font caches before %s: free=%u->%u maxAlloc=%u->%u", stage, heap.freeHeap,
              afterRelease.freeHeap, heap.maxAllocHeap, afterRelease.maxAllocHeap);
      heap = afterRelease;
      if (MemoryBudget::hasHeapForEpubTextLayoutStart(heap)) {
        return false;
      }
    }
  }

  // A C3 can hydrate the exact CSS rules in internal RAM when a section starts
  // with enough headroom. If layout later crosses the text guard, replace only
  // that optional table with validated disk offsets before giving up. A failed
  // demotion leaves the hydrated styles intact and follows the normal abort.
  if (cssParser && cssParser->demoteHydratedRulesForLowMemory()) {
    const auto afterRelease = MemoryBudget::snapshot();
    LOG_INF("EHP", "Released hydrated CSS rules before %s: free=%u->%u maxAlloc=%u->%u", stage, heap.freeHeap,
            afterRelease.freeHeap, heap.maxAllocHeap, afterRelease.maxAllocHeap);
    heap = afterRelease;
    if (MemoryBudget::hasHeapForEpubTextLayoutStart(heap)) {
      return false;
    }
  }

  LOG_ERR("EHP", "Low heap during %s (%u free, %u max alloc); aborting section build", stage, heap.freeHeap,
          heap.maxAllocHeap);
  lowMemoryAbort = true;
  return true;
}

bool ChapterHtmlSlimParser::startNewPage(const char* reason) {
  currentPage.reset(new (std::nothrow) Page());
  if (!currentPage) {
    const auto heap = MemoryBudget::snapshot();
    LOG_ERR("EHP", "Failed to create page during %s (%u free, %u max alloc)", reason, heap.freeHeap, heap.maxAllocHeap);
    lowMemoryAbort = true;
    return false;
  }

  compactTablePageLineCount = 0;
  const auto heap = MemoryBudget::snapshot();
  if (heap.freeHeap >= MemoryBudget::EPUB_TEXT_LAYOUT_MIN_FREE &&
      heap.maxAllocHeap >= PAGE_ELEMENT_RESERVE_MIN_MAX_ALLOC) {
    currentPage->elements.reserve(INITIAL_PAGE_ELEMENT_RESERVE);
  }
  currentPageNextY = 0;
  currentPageParagraphIndex = 0;
  currentPageListItemIndex = 0;
  currentPageVisibleOffsetSet = false;
  return true;
}

void ChapterHtmlSlimParser::markCurrentPageFromCurrentTextBlock() {
  currentPageParagraphIndex = currentTextBlockParagraphIndex;
  currentPageListItemIndex = currentTextBlockListItemIndex;
}

void ChapterHtmlSlimParser::markCurrentPageFromCurrentElement() {
  currentPageParagraphIndex = xpathParagraphIndex;
  currentPageListItemIndex = xpathListItemIndex;
}

BlockStyle ChapterHtmlSlimParser::pushBlockStyle(const BlockStyle& own, const CssStyle& css, const float emSize) {
  const size_t parent = blockStyleCount_ - 1;
  const auto accumulated = blockStyleBuf_[parent].getCombinedBlockStyle(own, BlockStyle::CombineAxis::Horizontal);
  if (blockStyleCount_ >= MAX_BLOCK_STYLE_DEPTH) {
    LOG_ERR("EHP", "block style stack overflow");
    return accumulated;
  }
  const int parentWidth = imageContainerWidths_[parent] ? imageContainerWidths_[parent] : viewportWidth;
  int width = std::max(1, parentWidth - std::max<int>(0, own.totalHorizontalInset()));
  if (embeddedStyle && !isLightMode() && css.hasImageWidth()) {
    const float em = css.imageWidth.unit == CssUnit::Rem ? renderer.getFontAscenderSize(fontId) : emSize;
    const float requested = css.imageWidth.toImagePixels(em, parentWidth, viewportWidth, viewportHeight);
    width = static_cast<int>(std::clamp(requested, 1.0f, static_cast<float>(width)) + 0.5f);
  }
  blockStyleDepths_[blockStyleCount_] = depth;
  imageContainerWidths_[blockStyleCount_] = width;
  blockStyleBuf_[blockStyleCount_++] = accumulated;
  return accumulated;
}

void ChapterHtmlSlimParser::noteContent(const int top, const int bottom) {
  for (size_t i = 0; i < boxScopeCount; ++i) {
    auto& box = boxScopes[i];
    if (box.top < 0) box.top = static_cast<int16_t>(top);
    box.bottom = static_cast<int16_t>(std::max<int>(box.bottom, bottom));
  }
}

void ChapterHtmlSlimParser::openBoxScope(BlockStyle& ownStyle, const CssStyle& cssStyle) {
  if (!embeddedStyle || !honorsPublisherDecorations()) return;
  const bool shaded = cssStyle.defined.shaded && cssStyle.shaded;
  if (tableDepth > 0 || boxScopeCount >= MAX_BOX_SCOPES || (!cssStyle.hasVisibleBorder() && !shaded)) return;

  if (partWordBufferIndex) flushPartWordBuffer();
  if (currentTextBlock && !currentTextBlock->isEmpty()) {
    makePages();
    currentTextBlock.reset();
  }
  if (lowMemoryAbort) return;
  BoxScope box;
  box.depth = depth;
  box.shaded = shaded;
  const CssBorderSide* sides[4] = {&cssStyle.borders[0], &cssStyle.borders[1], &cssStyle.borders[2],
                                   &cssStyle.borders[3]};
  for (size_t i = 0; i < 4; ++i) {
    if (sides[i]->visible()) box.sides[i] = *sides[i];
  }
  const BlockStyle& parent = blockStyleBuf_[blockStyleCount_ - 1];
  box.left = static_cast<int16_t>(parent.leftInset() + ownStyle.marginLeft);
  box.right = static_cast<int16_t>(viewportWidth - parent.rightInset() - ownStyle.marginRight);
  if (box.right - box.left < 8) return;

  // The border sits between margin and padding, so it joins the padding. Text also
  // keeps a small gap from the frame even when the book sets no padding.
  constexpr int16_t MIN_FRAME_GAP = 4;
  const auto pad = [&](int16_t& padding, const CssBorderSide& side) {
    if (!side.visible() && !box.shaded) return;
    padding = static_cast<int16_t>(std::max(padding, MIN_FRAME_GAP) + side.width);
  };
  pad(ownStyle.paddingTop, box.sides[0]);
  pad(ownStyle.paddingRight, box.sides[1]);
  pad(ownStyle.paddingBottom, box.sides[2]);
  pad(ownStyle.paddingLeft, box.sides[3]);
  box.padTop = ownStyle.paddingTop;
  box.padBottom = ownStyle.paddingBottom;
  boxScopes[boxScopeCount++] = box;
}

void ChapterHtmlSlimParser::closeBoxScope() {
  BoxScope box = boxScopes[--boxScopeCount];
  if (scanningRelayoutPrefix()) return;
  if (box.top < 0 && !box.continued) {
    // An element without content (a rule drawn with borders) gets its own height.
    // Its spacing still sits on the empty text block; consume it here instead.
    const int height = box.padTop + box.padBottom;
    if (height <= 0) return;
    int above = 0;
    int below = 0;
    if (currentTextBlock && currentTextBlock->isEmpty()) {
      BlockStyle& pending = currentTextBlock->getBlockStyle();
      above = pending.marginTop;
      below = pending.marginBottom;
      pending.marginTop = pending.paddingTop = pending.marginBottom = pending.paddingBottom = 0;
    }
    if (!currentPage) {
      if (!startNewPage("empty border box")) return;
    }
    if (!currentPage->elements.empty() && currentPageNextY + above + height > viewportHeight) {
      completeCurrentPage();
      ++completedPageCount;
      if (!startNewPage("border box break")) return;
      above = 0;
    }
    const int top = currentPageNextY + above;
    box.top = static_cast<int16_t>(top + box.padTop);
    box.bottom = box.top;
    currentPageNextY = static_cast<int16_t>(top + height + below);
    noteContent(top, top + height);
  }
  if (box.top >= 0) noteContent(box.top - box.padTop, box.bottom + box.padBottom);
  emitBoxSegment(box, true);
}

void ChapterHtmlSlimParser::emitBoxSegment(const BoxScope& box, const bool closing) {
  if (box.top < 0 || !currentPage) return;
  const int top = std::max(0, box.top - box.padTop);
  const int bottom = std::min<int>(viewportHeight, box.bottom + (closing ? box.padBottom : 0));
  if (bottom <= top) return;
  // A page break slices the box: the continuing edges are left open.
  const CssBorderSide sides[4] = {box.continued ? CssBorderSide{} : box.sides[0], box.sides[1],
                                  closing ? box.sides[2] : CssBorderSide{}, box.sides[3]};
  auto element =
      makeUniqueNoThrow<PageBorderBox>(static_cast<uint16_t>(box.right - box.left), static_cast<uint16_t>(bottom - top),
                                       sides, box.shaded, box.left, static_cast<int16_t>(top));
  if (!element) {
    LOG_ERR("EHP", "OOM: PageBorderBox");
    lowMemoryAbort = true;
    return;
  }
  currentPage->elements.push_back(std::move(element));
}

uint8_t ChapterHtmlSlimParser::dropCapLines(const CssStyle& style) const {
  static_assert(MAX_DROP_CAP_BYTES == PageDropCap::MAX_TEXT_BYTES, "captured drop-cap text must fit a PageDropCap");
  if (style.defined.initialLetter && style.initialLetter > 0) {
    return style.initialLetter >= 2 ? style.initialLetter : 0;
  }
  // Fixed and rem sizes ignore the surrounding text, so compare them with it.
  const float text = exactFontSizes && currentTextBlock ? currentTextBlock->getBlockStyle().fontScale / 256.0f : 1.0f;
  float em = style.fontSize.value();
  switch (style.fontSize.unit) {
    case CssUnit::Pixels:
      em /= 16 * text;
      break;
    case CssUnit::Points:
      em /= 12 * text;
      break;
    case CssUnit::Rem:
      if (exactFontSizes) em *= rootFontScale / 256.0f / text;
      break;
    case CssUnit::Percent:
      em /= 100;
      break;
    default:
      break;
  }
  const bool large = style.hasFontSize() && em >= 1.5f;
  if (!large && !(style.defined.floatLeft && style.floatLeft)) return 0;
  // A floated letter without a size spans three lines; a sized one about its size in ems.
  return large ? static_cast<uint8_t>(std::clamp(static_cast<int>(em + 0.5f), 2, 4)) : 3;
}

namespace {
// Opening quotes and other punctuation that lead into a drop cap letter.
bool isDropCapPunctuation(const uint32_t cp) {
  if (cp < 0x80) return std::ispunct(static_cast<int>(cp)) != 0;
  return cp == 0xA1 || cp == 0xAB || cp == 0xBB || cp == 0xBF || (cp >= 0x2010 && cp <= 0x205E) ||
         (cp >= 0x3008 && cp <= 0x3011);
}

// Covers Latin, Greek and Cyrillic. Uppercase keeps letters with no
// single-codepoint uppercase form (such as ß) unchanged.
uint32_t toUpperPublisher(const uint32_t cp) {
  if (cp >= 'a' && cp <= 'z') return cp - 0x20;
  if (cp < 0xE0) return cp;
  if (cp <= 0xFE) return cp == 0xF7 ? cp : cp - 0x20;  // Latin-1 (skips the division sign)
  if (cp == 0xFF) return 0x178;
  if (cp <= 0x17F) {
    // Latin Extended-A pairs: lowercase on odd codepoints, except the two odd-aligned runs.
    const bool oddAligned = (cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E);
    if (cp == 0x131 || cp == 0x138 || cp == 0x149 || cp == 0x17F) return cp;
    return (cp % 2 == (oddAligned ? 0u : 1u)) ? cp - 1 : cp;
  }
  if (cp == 0x3AC) return 0x386;  // Greek accented
  if (cp >= 0x3AD && cp <= 0x3AF) return cp - 0x25;
  if (cp >= 0x3B1 && cp <= 0x3C9) return cp == 0x3C2 ? 0x3A3 : cp - 0x20;  // Greek (final sigma -> Sigma)
  if (cp >= 0x3CA && cp <= 0x3CB) return cp - 0x20;
  if (cp == 0x3CC) return 0x38C;
  if (cp >= 0x3CD && cp <= 0x3CE) return cp - 0x3F;
  if (cp >= 0x430 && cp <= 0x44F) return cp - 0x20;  // Cyrillic
  if (cp >= 0x450 && cp <= 0x45F) return cp - 0x50;
  if (cp == 0x491) return 0x490;
  return cp;
}

uint32_t toLowerGreek(const uint32_t cp) {
  if (cp == 0x386) return 0x3AC;
  if (cp >= 0x388 && cp <= 0x38A) return cp + 0x25;
  if (cp == 0x38C) return 0x3CC;
  if (cp >= 0x38E && cp <= 0x38F) return cp + 0x3F;
  if ((cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) || (cp >= 0x3AA && cp <= 0x3AB)) return cp + 0x20;
  return cp;
}

bool endsCapitalizePending(const uint32_t cp) {
  return cp != ' ' && !isDropCapPunctuation(cp) && !utf8IsCombiningMark(cp);
}

void advanceCapitalizePending(const char* word, bool& capitalizePending) {
  const auto* in = reinterpret_cast<const unsigned char*>(word);
  uint32_t cp;
  while (capitalizePending && (cp = utf8NextCodepoint(&in))) {
    if (endsCapitalizePending(cp)) capitalizePending = false;
  }
}

bool isCasedLetter(uint32_t cp) {
  return isAlphabetic(cp) || (cp >= 0x391 && cp <= 0x3CE) || cp == 0x386 || (cp >= 0x388 && cp <= 0x38A) ||
         cp == 0x38C || cp == 0x38E || cp == 0x38F;
}

// Discretionary breaks and combining marks do not end a cased word.
bool skipCaseContext(uint32_t cp) {
  return cp == 0xAD || cp == 0x27 || cp == 0x2019 || cp == 0x200C || cp == 0x200D || utf8IsCombiningMark(cp) ||
         utf8IsVariationSelector(cp);
}

bool followsWithLetter(const unsigned char* next) {
  uint32_t cp;
  do {
    cp = utf8NextCodepoint(&next);
  } while (skipCaseContext(cp));
  return isCasedLetter(cp);
}

// A style change can split a word before or after a capital sigma. Revisit
// only the last buffered fragment, while both forms still occupy two bytes.
bool resolveSigmaBoundary(char* previous, const char* next, bool pendingFinalSigma) {
  if (!previous) return false;
  char* last = previous + strlen(previous);
  while (last > previous) {
    do {
      --last;
    } while (last > previous && (static_cast<unsigned char>(*last) & 0xC0) == 0x80);
    const auto* cursor = reinterpret_cast<const unsigned char*>(last);
    const auto cp = utf8NextCodepoint(&cursor);
    if (skipCaseContext(cp)) continue;
    if (pendingFinalSigma && cp == 0x3C2 && followsWithLetter(reinterpret_cast<const unsigned char*>(next)))
      memcpy(last, "σ", 2);
    return isCasedLetter(cp);
  }
  return false;
}

// text-transform on a NUL-terminated word, in place; returns its new length.
// Every case pair mapped here is the same UTF-8 length or shorter, so the word
// never grows. capitalizePending is set at whitespace and block starts and
// carries across the pieces of one word: the first non-punctuation character
// ends it, so leading punctuation is skipped without deferring capitalization
// past unmapped letters.
int applyTextTransform(char* word, const CssTextTransform transform, bool& capitalizePending,
                       bool precedingLetter = false, bool* trailingSigma = nullptr) {
  const auto* in = reinterpret_cast<const unsigned char*>(word);
  char* out = word;
  uint32_t cp;
  while ((cp = utf8NextCodepoint(&in))) {
    uint32_t mapped = cp;
    if (transform == CssTextTransform::Uppercase || (transform == CssTextTransform::Capitalize && capitalizePending)) {
      mapped = toUpperPublisher(cp);
    } else if (transform == CssTextTransform::Lowercase) {
      // Dotted capital İ is not paired with dotless ı. Keep this display
      // mapping independent of the hyphenation dictionary's normalization.
      if (cp == 0x130)
        mapped = 'i';
      else if (cp == 0x3A3 && precedingLetter && !followsWithLetter(in))
        mapped = 0x3C2;  // Greek final sigma
      else
        mapped = toLowerGreek(toLowerCyrillic(toLowerLatin(cp)));
      if (!skipCaseContext(cp)) {
        precedingLetter = isCasedLetter(cp);
        if (trailingSigma) *trailingSigma = cp == 0x3A3 && mapped == 0x3C2;
      }
    }
    if (endsCapitalizePending(cp)) capitalizePending = false;
    // Writing never overtakes reading: mapped is no longer than cp.
    out = utf8AppendCodepoint(out, mapped);
  }
  *out = '\0';
  return static_cast<int>(out - word);
}
}  // namespace

// Returns false (and restores the captured text to the word buffer) once the
// capture is too long to be an initial letter.
bool ChapterHtmlSlimParser::captureDropCapCodepoint(const char* bytes, const int length) {
  constexpr uint8_t MAX_DROP_CAP_CODEPOINTS = 3;
  if ((length >= 3 && indic::startsIndic(reinterpret_cast<const unsigned char*>(bytes))) ||
      dropCap.length + length > static_cast<int>(MAX_DROP_CAP_BYTES) || dropCap.codepoints >= MAX_DROP_CAP_CODEPOINTS) {
    cancelDropCapToWord();
    return false;
  }
  char transformed[5];
  memcpy(transformed, bytes, static_cast<size_t>(length));
  transformed[length] = '\0';
  int transformedLength = length;
  if (effectiveTextTransform != CssTextTransform::None) {
    transformedLength = applyTextTransform(transformed, effectiveTextTransform, capitalizePending);
  } else if (capitalizePending) {
    advanceCapitalizePending(transformed, capitalizePending);
  }
  memcpy(dropCap.text + dropCap.length, transformed, static_cast<size_t>(transformedLength));
  dropCap.length = static_cast<uint8_t>(dropCap.length + transformedLength);
  dropCap.text[dropCap.length] = '\0';
  dropCap.codepoints++;
  if (dropCap.spanDepth < 0) {
    // ::first-letter takes leading punctuation plus the first letter.
    const auto* cursor = reinterpret_cast<const unsigned char*>(transformed);
    if (!isDropCapPunctuation(utf8NextCodepoint(&cursor))) dropCap.firstLetterPending = false;
  }
  return true;
}

void ChapterHtmlSlimParser::cancelDropCapToWord() {
  if (partWordBufferIndex) flushPartWordBuffer();
  partWordVisibleOffset = dropCap.visibleOffset;
  partWordSourceOffset = dropCap.sourceOffset;
  partWordReferenceOffset = dropCap.referenceOffset;
  memcpy(partWordBuffer() + partWordBufferIndex, dropCap.text, dropCap.length);
  partWordBufferIndex += dropCap.length;
  dropCap = DropCapState{};
}

bool ChapterHtmlSlimParser::layoutText(const bool includeLastLine) {
  auto& style = currentTextBlock->getBlockStyle();
  const uint16_t width = static_cast<uint16_t>(std::max(1, int(viewportWidth) - style.totalHorizontalInset()));
  const auto emitLine = [this](std::shared_ptr<TextBlock> line, uint32_t visible, uint32_t reference) {
    addLineToPage(std::move(line), visible, reference);
  };
  const int layoutFont = currentTextFontId();
  if (dropCap.length && (currentTextBlock->isEmpty() || style.isRtl)) {
    cancelDropCapToWord();
    flushPartWordBuffer();
  }
  if (dropCap.length && dropCap.spanDepth < 0) {
    const auto cap = dropCap;
    dropCap = {};
    const int lineHeight = effectiveLineHeight();
    const int ascender = renderer.getFontAscenderSize(layoutFont);
    const int preferredCapPoints = renderer.getFontPointSize(layoutFont) * 3;
    int capPointLimit = cap.fontFamily ? ScalableContentMaxPointSize : 72;
    int minimumScale = 256;
#if CROSSINK_SCALABLE_FONTS
    if (!cap.fontFamily && preferredCapPoints > ScalableContentMaxPointSize && !renderer.isSdCardFont(fontId)) {
      // An unavailable size would fall back to body-sized pixels. Use the largest
      // available outline size and let it shrink when the lines are short.
      capPointLimit = ScalableContentMaxPointSize;
      minimumScale = 1;
    }
#endif
    const int capFont = renderer.resolveBookFont(fontId, cap.fontFamily, std::min(capPointLimit, preferredCapPoints));
    int32_t advance = 0;
    int bodyTop = ascender * 7 / 10, capTop = bodyTop;
    renderer.getCodepointMetrics(layoutFont, 'H', EpdFontFamily::REGULAR, advance, bodyTop);
    const auto capStyle = cap.bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    renderer.ensureSdCardFontReady(capFont, cap.text, cap.bold ? 2 : 1);
    renderer.getCodepointMetrics(capFont, 'H', capStyle, advance, capTop);
    const int scale = std::clamp(((cap.lines - 1) * lineHeight + std::max(1, bodyTop)) * 256 / std::max(1, capTop),
                                 minimumScale, 4096);
    int capWidth = renderer.getSpaceWidth(layoutFont, EpdFontFamily::REGULAR);
    const auto* cursor = reinterpret_cast<const unsigned char*>(cap.text);
    while (const uint32_t cp = utf8NextCodepoint(&cursor)) {
      int top = 0;
      if (renderer.getCodepointMetrics(capFont, cp, capStyle, advance, top))
        capWidth += (advance * scale / 256 + 8) / 16;
    }
    capWidth = std::clamp(capWidth, 1, std::max(1, int(width) / 2));
    if (!currentPage && !startNewPage("drop cap")) return false;
    if (!currentPage->elements.empty() &&
        currentPageNextY + cap.lines * lineHeight + style.topInset() > viewportHeight) {
      completeCurrentPage();
      ++completedPageCount;
      if (!startNewPage("drop cap break")) return false;
    }
    const int top = currentPageNextY + std::max(0, int(style.topInset()));
    auto element = makeUniqueNoThrow<PageDropCap>(renderer.getFontPointSize(capFont), static_cast<uint16_t>(scale),
                                                  capStyle, cap.text, style.leftInset(),
                                                  top + (cap.lines - 1) * lineHeight + ascender, cap.fontFamily);
    if (!element) {
      LOG_ERR("EHP", "OOM: drop cap");
      lowMemoryAbort = true;
      return false;
    }
    setCurrentPageVisibleOffset(cap.visibleOffset, cap.referenceOffset);
    currentPage->elements.push_back(std::move(element));
    noteContent(top, top + cap.lines * lineHeight);
    style.textIndent = 0;
    style.textIndentDefined = true;
    currentTextBlock->setContinuation(true);
    currentTextBlock->setInitialLetter(cap.text);
    style.marginLeft += capWidth;
    const bool ok = currentTextBlock->layoutAndExtractLines(renderer, layoutFont, width - capWidth, emitLine,
                                                            includeLastLine, cap.lines);
    style.marginLeft -= capWidth;
    if (!ok) return false;
    currentPageNextY = static_cast<int16_t>(std::max(int(currentPageNextY), top + cap.lines * lineHeight));
  }
  return currentTextBlock->layoutAndExtractLines(renderer, layoutFont, width, emitLine, includeLastLine);
}

void ChapterHtmlSlimParser::fitCurrentPageLineSpacing() {
  const auto& elements = currentPage->elements;
  if (elements.size() < 2) return;

  const int baseHeight = std::max(1, static_cast<int>(renderer.getLineHeight(fontId) * lineCompression + 0.5f));
  int bottom = 0;
  int gapLimit = baseHeight;
  int baseAdvance = 0;
  int lineCount = 0;
  for (auto it = elements.rbegin(); it != elements.rend(); ++it) {
    const auto& element = **it;
    const auto tag = element.getTag();
    if (tag == TAG_PageImage) {
      const auto& image = static_cast<const PageImage&>(element);
      bottom = std::max(bottom, image.yPos + image.getImageBlock().getHeight());
      continue;
    }
    if (tag == TAG_PageHorizontalRule) {
      bottom = std::max(bottom, element.yPos + static_cast<const PageHorizontalRule&>(element).getThickness());
      continue;
    }
    // Table cells, border boxes, and drop caps have their own linked geometry.
    if (tag != TAG_PageLine) return;
    const bool lastLine = lineCount++ == 0;
    const auto& block = *static_cast<const PageLine&>(element).getBlock();
    const auto& style = block.getBlockStyle();
    const int rowHeight = style.lineHeight ? style.lineHeight : baseHeight;
    if (!lastLine) baseAdvance += rowHeight;
    const int rowBottom = element.yPos - style.ruledTextOffset + rowHeight;
    bottom = std::max(bottom, rowBottom);
    if (ruled) {
      // Ruled layout already measures the ink and reserves clearance in each row.
      if (lastLine) gapLimit = rowHeight;
    } else {
      const int nominalHeight =
          block.maxLineHeight(renderer, fontId) + block.getRubyShift(block.maxAscender(renderer, fontId));
      // Measure the last line even when its nominal advance fits: glyphs can
      // extend past that advance. Earlier lines only need a check near the bottom.
      if (lastLine || element.yPos + nominalHeight >= bottom) {
        bottom = std::max(bottom, element.yPos + block.measureInk(renderer, fontId).bottom);
      }
    }
  }
  const int gap = viewportHeight - bottom;
  // Leave space on short pages or before unusually tall content on the next page.
  if (lineCount < 2 || gap <= 0 || gap >= gapLimit) return;

  const int baseTenths = static_cast<int>(lineCompression * 1000.0f + 0.5f);
  currentPage->fittedLineSpacingTenths = static_cast<uint16_t>(std::min<int64_t>(
      UINT16_MAX, (static_cast<int64_t>(baseTenths) * (baseAdvance + gap) + baseAdvance / 2) / baseAdvance));
  const int intervals = lineCount - 1;
  int offset = 0;
  int lineIndex = 0;
  int previousRowBottom = -1;
  int previousLineOffset = 0;
  auto marker = currentPage->publisherPageMarkers.begin();
  const auto markersEnd = currentPage->publisherPageMarkers.end();
  // Markers are attached in layout order. Use the original row bounds: a marker
  // exactly at the end of a row belongs with the following content, not that row.
  const auto moveMarkersBefore = [&](const int oldBottom, const int delta) {
    while (marker != markersEnd && marker->yPos < oldBottom) {
      marker->yPos =
          static_cast<int16_t>(std::clamp<int>(marker->yPos + delta, 0, std::min<int>(viewportHeight, INT16_MAX)));
      ++marker;
    }
  };
  for (auto& element : elements) {
    if (element->getTag() == TAG_PageImage) {
      auto& image = static_cast<PageImage&>(*element);
      // Inline images follow their text line, including any ruled-text centering.
      // A standalone illustration moves with the text that follows it.
      const bool sharesRow =
          image.isInlineImage() && image.yPos + image.getImageBlock().getHeight() == previousRowBottom;
      const int delta = sharesRow ? previousLineOffset : offset;
      moveMarkersBefore(image.yPos + image.getImageBlock().getHeight(), delta);
      image.yPos += delta;
      continue;
    }
    if (element->getTag() == TAG_PageHorizontalRule) {
      auto& rule = static_cast<PageHorizontalRule&>(*element);
      moveMarkersBefore(rule.yPos + rule.getThickness(), offset);
      rule.yPos += offset;
      continue;
    }
    auto& line = static_cast<PageLine&>(*element);
    auto style = line.getBlock()->getBlockStyle();
    const int rowHeight = style.lineHeight ? style.lineHeight : baseHeight;
    previousRowBottom = line.yPos - style.ruledTextOffset + rowHeight;

    const int nextOffset = std::min(++lineIndex, intervals) * gap / intervals;
    const int extraHeight = nextOffset - offset;
    const int centering = ruled ? extraHeight / 2 : 0;
    previousLineOffset = offset + centering;
    moveMarkersBefore(previousRowBottom, previousLineOffset);
    line.yPos += previousLineOffset;
    if (extraHeight > 0) {
      // Use the expanded row height for rule drawing, selection and previews.
      style.lineHeight = rowHeight + extraHeight;
      style.ruledTextOffset += centering;
      line.getBlock()->setBlockStyle(style);
    }
    offset = nextOffset;
  }
  // A marker at end-of-content tracks the fitted bottom rather than a text row.
  moveMarkersBefore(INT_MAX, gap);
}

void ChapterHtmlSlimParser::completeCurrentPage(const bool allowAutoFit) {
  for (size_t i = 0; i < boxScopeCount; ++i) {
    auto& box = boxScopes[i];
    emitBoxSegment(box, false);
    if (box.top >= 0) box.continued = true;
    box.top = box.bottom = -1;
  }
  if (allowAutoFit && autoFitLineSpacing) fitCurrentPageLineSpacing();
  completePageFn(std::move(currentPage), currentPageParagraphIndex, currentPageListItemIndex, currentPageVisibleOffset,
                 currentPageReferenceOffset);
  compactTablePageLineCount = 0;
}

void ChapterHtmlSlimParser::setCurrentPageVisibleOffset(const uint32_t offset, const uint32_t referenceOffset) {
  if (currentPageVisibleOffsetSet) return;
  const bool beginsSection = completedPageCount == 0 && !relayoutPreviewParagraph;
  currentPageVisibleOffset = beginsSection ? 0 : offset;
  currentPageReferenceOffset =
      beginsSection ? 0 : (referenceOffset == UINT32_MAX ? referenceTextOffset : referenceOffset);
  currentPageVisibleOffsetSet = true;
}

void ChapterHtmlSlimParser::flushPendingAnchor() {
  if (pendingAnchorId.empty()) return;

  // If the pending anchor is a TOC chapter boundary, force a page break after the previous
  // block is flushed so the chapter starts on a fresh page.
  if (std::find(tocAnchors.begin(), tocAnchors.end(), pendingAnchorId) != tocAnchors.end()) {
    if (currentPage && !currentPage->elements.empty()) {
      completeCurrentPage();
      completedPageCount++;
      stopPreviewIfPageLimitReached();
      if (previewStopRequested) {
        return;
      }
      if (!startNewPage("TOC anchor page break")) {
        return;
      }
    }
  }

  // Record deferred anchor after previous block is flushed (and any TOC page break)
  anchorData.push_back({std::move(pendingAnchorId), static_cast<uint16_t>(completedPageCount)});
  pendingAnchorId.clear();
  pendingAnchorFromInlineA = false;
}

// Resolves previewAnchor to the element ordinal the preview should start rendering at. Runs before
// the render pass so the preview can begin at the block enclosing the anchor instead of
// mid-paragraph. Leaves previewStartOrdinal at 0 on any failure, which falls back to matching the
// anchor id, i.e. the behaviour before block resolution existed.
void ChapterHtmlSlimParser::locatePreviewBlockStart() {
  PreviewBlockLocator locator(previewAnchor.c_str(), isHeaderOrBlock);
  if (!locator.ok()) {
    LOG_ERR("EHP", "Couldn't create parser to locate preview block");
    return;
  }

  // Heap rather than stack: PARSE_BUFFER_SIZE is a quarter of the parsing task's stack. The buffer
  // is released before the render pass opens the file, so the two never overlap.
  auto buf = makeUniqueNoThrow<char[]>(PARSE_BUFFER_SIZE);
  if (!buf) {
    LOG_ERR("EHP", "Couldn't allocate buffer to locate preview block");
    return;
  }

  FsFile file;
  if (!Storage.openFileForRead("EHP", filepath, file)) {
    return;
  }

  while (!locator.done()) {
    const int len = file.read(buf.get(), PARSE_BUFFER_SIZE);
    const int bytesAvailable = file.available();
    const bool atKnownEnd = file.position() >= file.size();
    if (len < 0 || len > static_cast<int>(PARSE_BUFFER_SIZE) || bytesAvailable < 0 ||
        (len == 0 && (bytesAvailable > 0 || !atKnownEnd)) || (bytesAvailable == 0 && !atKnownEnd)) {
      LOG_ERR("EHP", "File read error while locating preview block");
      inputReadError = true;
      break;
    }
    const bool isFinal = atKnownEnd;
    if (!locator.feed(buf.get(), static_cast<int>(len), isFinal) || isFinal) {
      break;
    }
  }
  file.close();

  if (inputReadError) return;

  previewStartOrdinal = locator.startOrdinal();
  if (previewStartOrdinal == 0) {
    LOG_DBG("EHP", "No enclosing block located for preview anchor '%s'; starting at the anchor", previewAnchor.c_str());
    return;
  }
  LOG_DBG("EHP", "Preview anchor '%s' resolves to block at element #%u", previewAnchor.c_str(), previewStartOrdinal);
}

bool ChapterHtmlSlimParser::handlePreviewScanStart(const XML_Char* name, const XML_Char** atts) {
  previewElementOrdinal += 1;
  if (previewStartOrdinal != 0 && previewElementOrdinal == previewStartOrdinal) {
    startPreviewAtAnchor();
    return false;
  }

  // Fallback for when no block was located, and a safety net in case the two passes disagree on
  // element ordinals: starting at the anchor is the pre-existing behaviour.
  if (!navigationAnchorAttributes(name, atts).matches(previewAnchor.c_str())) {
    depth += 1;
    return true;
  }

  startPreviewAtAnchor();
  return false;
}

void ChapterHtmlSlimParser::startPreviewAtAnchor() {
  previewAnchorFound = true;
  completedPageCount = 0;
  currentPageNextY = 0;
  pendingAnchorId.clear();
  pendingAnchorFromInlineA = false;
  anchorData.clear();
  if (!relayoutPreviewParagraph) anchorData.push_back({previewAnchor, 0});

  if (!currentTextBlock) {
    auto paragraphAlignmentBlockStyle = BlockStyle();
    paragraphAlignmentBlockStyle.textAlignDefined = true;
    paragraphAlignmentBlockStyle.alignment = (paragraphAlignment == static_cast<uint8_t>(CssTextAlign::None))
                                                 ? CssTextAlign::Justify
                                                 : static_cast<CssTextAlign>(paragraphAlignment);
    startNewTextBlock(paragraphAlignmentBlockStyle);
  }
}

void ChapterHtmlSlimParser::stopPreviewIfPageLimitReached() {
  if (!isPreviewBuild() || !previewAnchorFound || previewStopRequested || completedPageCount < previewMaxPages) {
    return;
  }

  previewStopRequested = true;
  if (activeParser) {
    XML_StopParser(activeParser, XML_TRUE);
  }
}

void ChapterHtmlSlimParser::addPendingPublisherPageMarker(const char* label, const char* anchor) {
  const bool hasLabel = label && label[0] != '\0';
  const bool hasAnchor = anchor && anchor[0] != '\0' && strlen(anchor) < FOOTNOTE_HREF_LEN &&
                         anchorData.size() + pendingPublisherPageMarkers.size() < MAX_ANCHORS_PER_CHAPTER;
  if ((!hasLabel && !hasAnchor) || tableDepth > 0) {
    return;
  }

  if (hasLabel && partWordBufferIndex > 0) {
    flushPartWordBuffer();
    // Keep the marker at this token boundary without introducing a space.
    // Source whitespace will clear the continuation before the next word.
    nextWordContinues = true;
  }

  PendingPublisherPageMarker marker;
  marker.wordIndex = wordsLaidOut + (currentTextBlock ? currentTextBlock->size() : 0);
  if (hasLabel) strncpy(marker.label, label, sizeof(marker.label) - 1);
  if (hasAnchor) marker.anchor = anchor;
  pendingPublisherPageMarkers.push_back(std::move(marker));
}

void ChapterHtmlSlimParser::attachPendingPublisherPageMarkers(const int yPos, const bool includeLineEnd) {
  if (!currentPage || pendingPublisherPageMarkers.empty()) {
    return;
  }

  auto markerIt = pendingPublisherPageMarkers.begin();
  while (markerIt != pendingPublisherPageMarkers.end() &&
         (markerIt->wordIndex < wordsLaidOut || (includeLineEnd && markerIt->wordIndex == wordsLaidOut))) {
    currentPage->addPublisherPageMarker(markerIt->label, yPos);
    if (!markerIt->anchor.empty() && anchorData.size() < MAX_ANCHORS_PER_CHAPTER) {
      anchorData.emplace_back(std::move(markerIt->anchor), static_cast<uint16_t>(completedPageCount));
    }
    ++markerIt;
  }
  pendingPublisherPageMarkers.erase(pendingPublisherPageMarkers.begin(), markerIt);
}

void ChapterHtmlSlimParser::queueInlinePadding(const CssStyle& cssStyle) {
  if (!embeddedStyle || !honorsPublisherDecorations() || !cssStyle.hasPaddingLeft()) {
    return;
  }

  const int paddingPixels = cssStyle.paddingLeft.toPixelsInt16(renderer.getFontAscenderSize(fontId), viewportWidth);
  if (paddingPixels <= 0) {
    return;
  }

  if (partWordBufferIndex > 0) {
    flushPartWordBuffer();
  }
  pendingInlinePadding =
      static_cast<int16_t>(std::min<int>(INT16_MAX, static_cast<int>(pendingInlinePadding) + paddingPixels));
  // CSS inline padding stays glued to the following text, just like the empty
  // <span class="spacey"/> elements used by the affected EPUB.
  nextWordContinues = true;
}

void ChapterHtmlSlimParser::recordPartWordSourceGap(const uint32_t length) {
  if (partWordBufferIndex == 0 || length == 0) return;
  uint16_t characters = 0;
  for (int i = 0; i < partWordBufferIndex; ++i)
    if ((static_cast<uint8_t>(partWordBuffer()[i]) & 0xC0) != 0x80) ++characters;
  if (!partWordSourceGaps.empty() && partWordSourceGaps.back().beforeCharacter == characters)
    partWordSourceGaps.back().length += length;
  else {
    // At most one entry per boundary in the pending word.
    if (partWordSourceGaps.size() == partWordSourceGaps.capacity())
      partWordSourceGaps.reserve(std::max<size_t>(4, partWordSourceGaps.size() * 2));
    partWordSourceGaps.push_back({characters, length});
  }
}

// Expat delivers complete UTF-8 codepoints. Decide before appending the lead byte
// so a continuation starts with its own visible, reference, and source offsets.
bool ChapterHtmlSlimParser::makeRoomForWordCodepoint(const unsigned char* next) {
  const auto* after = next;
  const auto incoming = utf8NextCodepoint(&after);
  const int needed = partWordBufferIndex + static_cast<int>(after - next);
  if (needed <= MAX_WORD_SIZE) return true;
  const auto* begin = reinterpret_cast<const unsigned char*>(partWordBuffer());
  const auto* prev = begin + partWordBufferIndex - 1;
  while (prev > begin && (*prev & 0xC0) == 0x80) --prev;
  const auto last = utf8NextCodepoint(&prev);
  // A left vowel can have a special word-initial form even at a valid
  // syllable boundary. Let layout choose breaks once the whole run is known.
  const auto* script = indic::scriptOf(last);
  const auto* nextScript = indic::scriptOf(incoming);
  const bool sameRun = (script && (script == nextScript || indic::isShared(incoming))) ||
                       (indic::isShared(last) && (nextScript || indic::isShared(incoming)));
  if (!sameRun && indic::syllableBreakAllowed(last, incoming)) {
    flushPartWordBuffer();
    nextWordContinues = true;
    return !lowMemoryAbort;
  }
  if (needed <= wordBufferCapacity) return true;
  // Reuse storage for long words in this chapter. Word lengths in the section
  // format include a terminator and fit in 16 bits.
  const int capacity = std::min<int>(UINT16_MAX - 1, wordBufferCapacity * 2);
  auto grown = needed <= capacity ? makeUniqueNoThrow<char[]>(capacity + 1) : nullptr;
  if (!grown) {
    LOG_ERR("EHP", "Cannot extend pending word to %d bytes", needed);
    lowMemoryAbort = true;
    return false;
  }
  memcpy(grown.get(), begin, partWordBufferIndex);
  extendedWordBuffer = std::move(grown);
  wordBufferCapacity = capacity;
  return true;
}

// flush the contents of partWordBuffer to currentTextBlock
void ChapterHtmlSlimParser::flushPartWordBuffer() {
  if (lowMemoryAbort) {
    partWordBufferIndex = 0;
    partWordSourceGaps.clear();
    partWordInlinePadding = 0;
    nextWordContinues = false;
    return;
  }

  if (partWordBufferIndex > 0) {
    partWordBuffer()[partWordBufferIndex] = '\0';
    const bool lowercase = effectiveTextTransform == CssTextTransform::Lowercase;
    bool precedingLetter = false;
    if (nextWordContinues && (pendingFinalSigma || lowercase)) {
      char* previous = currentCompactTable ? currentCompactTable->lastWordForCase()
                       : currentTextBlock  ? currentTextBlock->lastWordForCase()
                                           : nullptr;
      precedingLetter = resolveSigmaBoundary(previous, partWordBuffer(), pendingFinalSigma);
    }
    pendingFinalSigma = false;
    if (effectiveTextTransform != CssTextTransform::None) {
      partWordBufferIndex = applyTextTransform(partWordBuffer(), effectiveTextTransform, capitalizePending,
                                               precedingLetter, &pendingFinalSigma);
    } else if (capitalizePending) {
      advanceCapitalizePending(partWordBuffer(), capitalizePending);
    }
  }

  // Determine font style from depth-based tracking and CSS effective style
  const bool isBold = boldUntilDepth < depth || effectiveBold;
  const bool isItalic = italicUntilDepth < depth || effectiveItalic;
  const bool isUnderline = underlineUntilDepth < depth || effectiveUnderline;
  const bool isStrikethrough = strikethroughUntilDepth < depth || effectiveStrikethrough;

  // Combine style flags using bitwise OR
  EpdFontFamily::Style fontStyle = EpdFontFamily::REGULAR;
  if (isBold) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::BOLD);
  }
  if (isItalic) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::ITALIC);
  }
  if (isUnderline) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::UNDERLINE);
  }
  if (isStrikethrough) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::STRIKETHROUGH);
  }
  if (effectiveSup) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::SUP);
  } else if (effectiveSub) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::SUB);
  }
  if (effectiveSmallCaps) {
    fontStyle = static_cast<EpdFontFamily::Style>(fontStyle | EpdFontFamily::SMALL_CAPS);
  }

  const bool backgroundSpace = pendingBackgroundSpace && effectiveBackgroundBlack;
  pendingBackgroundSpace = false;
  if (currentCompactTable && currentCompactTable->valid() && currentCompactTable->hasActiveCell()) {
    if (currentCompactTable->appendWord(
            std::string_view(partWordBuffer(), static_cast<size_t>(partWordBufferIndex)), fontStyle, nextWordContinues,
            honorsPublisherDecorations() && effectiveBackgroundBlack, insideFootnoteLink ? currentFootnote.linkId : 0,
            (syntheticCharacterData || !partWordSourceGaps.empty()) ? UINT32_MAX : partWordSourceOffset,
            effectiveHidden, backgroundSpace)) {
      currentTextRunBytes = static_cast<uint16_t>(
          std::min<size_t>(currentTextRunBytes + static_cast<size_t>(partWordBufferIndex), UINT16_MAX));
      partWordBufferIndex = 0;
      partWordSourceGaps.clear();
      partWordInlinePadding = 0;
      nextWordContinues = false;
      return;
    }
    // Emit the captured prefix before retrying this same word as ordinary
    // flowing text. The fixed-size grid buffer must never drop book content.
    const BlockStyle style = currentCompactTable->activeCellStyle();
    const int16_t inlinePadding = partWordInlinePadding;
    if (!startCompactTableParagraphFallback(style)) return;
    partWordInlinePadding = inlinePadding;
  }

  if (!currentTextBlock) {
    // Text outside a compact table cell has no cell buffer. Ignore malformed
    // table content rather than dereferencing a null paragraph block.
    LOG_ERR("EHP", "Discarding text without a paragraph or compact table cell");
    partWordBufferIndex = 0;
    partWordSourceGaps.clear();
    partWordInlinePadding = 0;
    nextWordContinues = false;
    return;
  }

  // flush the buffer
  partWordBuffer()[partWordBufferIndex] = '\0';
  currentTextBlock->addWord(partWordBuffer(), fontStyle, false, nextWordContinues,
                            honorsPublisherDecorations() && effectiveBackgroundBlack,
                            insideFootnoteLink ? currentFootnote.linkId : 0, partWordVisibleOffset,
                            partWordReferenceOffset, partWordInlinePadding, effectivePreserveWhitespace,
                            TextBlock::packWordSize(effectiveInlineFontSize, effectiveHidden, backgroundSpace),
                            effectiveFontFamily, !syntheticCharacterData, partWordSourceOffset, partWordSourceGaps);
  currentTextRunBytes = static_cast<uint16_t>(
      std::min<size_t>(currentTextRunBytes + static_cast<size_t>(partWordBufferIndex), UINT16_MAX));
  partWordBufferIndex = 0;
  partWordSourceGaps.clear();
  partWordInlinePadding = 0;
  nextWordContinues = false;

  // YACP 4bfcfb4 (Totofaki): one XML callback can contain many fragments.
  // Check each append before CJK token storage grows past the layout budget.
  // Buffered table cells must stay intact until the table lays them out.
  if (!currentTableBuffer && !currentCompactTable) flushLongTextRunIfNeeded();
}

size_t ChapterHtmlSlimParser::bufferedWordsBeforeLayoutLimit() const {
  if (focusReadingEnabled && guideReadingEnabled) {
    return COMBINED_READING_AID_BUFFERED_WORDS_BEFORE_LAYOUT;
  }
  if (focusReadingEnabled || guideReadingEnabled) {
    return SINGLE_READING_AID_BUFFERED_WORDS_BEFORE_LAYOUT;
  }
  return embeddedStyle ? CSS_BUFFERED_WORDS_BEFORE_LAYOUT : DEFAULT_BUFFERED_WORDS_BEFORE_LAYOUT;
}

uint16_t ChapterHtmlSlimParser::textRunBytesBeforeLayoutLimit() const {
  if (focusReadingEnabled && guideReadingEnabled) {
    return COMBINED_READING_AID_TEXT_RUN_BYTES_BEFORE_LAYOUT;
  }
  if (focusReadingEnabled || guideReadingEnabled) {
    return SINGLE_READING_AID_TEXT_RUN_BYTES_BEFORE_LAYOUT;
  }
  return DEFAULT_TEXT_RUN_BYTES_BEFORE_LAYOUT;
}

void ChapterHtmlSlimParser::flushLongTextRunIfNeeded(const bool force, const bool flushLastLine) {
  if (!currentTextBlock) {
    currentTextRunBytes = 0;
    return;
  }
  // A ruby group needs all of its base words together to distribute the
  // annotation and calculate its line-break constraints correctly.
  if (inRuby) return;

  const size_t wordLimit = bufferedWordsBeforeLayoutLimit();
  const uint16_t byteLimit = textRunBytesBeforeLayoutLimit();
  const size_t wordCount = currentTextBlock->size();
  if (!force && wordCount <= wordLimit && currentTextRunBytes <= byteLimit) {
    return;
  }

  if (!layoutText(flushLastLine)) {
    LOG_ERR("EHP", "Failed to lay out long text run");
    lowMemoryAbort = true;
    return;
  }
  if (flushLastLine) currentTextBlock->setContinuation(true);
  currentTextRunBytes = 0;
}

int ChapterHtmlSlimParser::currentTextFontId() const {
  if (!currentTextBlock || tableDepth > 0) return fontId;
  return renderer.getFontIdForSize(fontId, currentTextBlock->getBlockStyle().fontSize);
}

bool ChapterHtmlSlimParser::applyBlockFontSize(const CssStyle& cssStyle, const char* tag, BlockStyle& style) {
  const float base = renderer.getFontPointSize(fontId) * bodyTextZoom;
  if (base <= 0 || isLightMode() || tableDepth > 0) return false;
  const float parent = blockStyleBuf_[blockStyleCount_ - 1].fontScale / 256.0f;
  bool normalizedBody = false;
  float scale =
      publisherFontScale(embeddedStyle ? cssStyle : CssStyle{}, tag, parent, rootFontScale / 256.0f, normalizedBody);
  const float inherited = std::clamp(scale, 0.1f, 8.0f);
  scale = std::clamp(scale, float(ScalableContentMinPointSize) / base, float(ScalableContentMaxPointSize) / base);
  // Limits are for drawn text. A small html size used only as a rem unit must not grow.
  style.fontScale = static_cast<uint16_t>((exactFontSizes ? inherited : scale) * 256.0f + 0.5f);
  style.fontSize = static_cast<uint8_t>(base * scale + 0.5f);
  // If a recovery font lacks the requested size, layout and drawing must agree.
  style.fontSize = renderer.getFontPointSize(renderer.getFontIdForSize(fontId, style.fontSize));
  if (strcmp(tag, "html") == 0) rootFontScale = style.fontScale;
  return normalizedBody;
}

// start a new text block if needed
void ChapterHtmlSlimParser::startNewTextBlock(const BlockStyle& blockStyle) {
  capitalizePending = true;
  if (shouldAbortForLowMemory("text block start")) {
    return;
  }

  emptyTextBlockAfterImage = false;
  afterPreservedBreak = false;
  pendingBackgroundSpace = false;
  nextWordContinues = false;  // New block = new paragraph, no continuation
  pendingInlinePadding = 0;
  partWordInlinePadding = 0;
  if (currentTextBlock) {
    // already have a text block running and it is empty - just reuse it
    if (currentTextBlock->isEmpty() && wordsExtractedInBlock == 0) {
      currentTextBlock->setContinuation(false);
      BlockStyle incoming = blockStyle;
      const bool currentIsEmptyBr = currentTextBlock->getBlockStyle().fromBrElement;
      if (currentIsEmptyBr) {
        // The empty block was created by a <br> section separator. Inject a full line of
        // blank space before the following paragraph so the scene/section break is visible.
        // This only fires when the <br> block stayed empty (i.e. no inline text was added).
        const int16_t lineHeight = static_cast<int16_t>(effectiveLineHeight());
        incoming.marginTop = static_cast<int16_t>(incoming.marginTop + lineHeight);
      }

      // The stack accumulates horizontal properties from ancestors. Vertical margins are
      // per-element; merge them only while the placeholder block is still empty.
      const auto style = currentTextBlock->getBlockStyle();
      auto combinedStyle = style.getCombinedBlockStyle(incoming, BlockStyle::CombineAxis::Vertical);
      combinedStyle.fromBrElement = incoming.fromBrElement;
      currentTextBlock->setBlockStyle(combinedStyle);
      currentTextBlockParagraphIndex = xpathParagraphIndex;
      currentTextBlockListItemIndex = xpathListItemIndex;

      flushPendingAnchor();
      return;
    }

    // A <br> flush is only a line fragment, not the end of a paragraph.
    // Keep the existing fragment handling for images followed by text, too.
    const bool endsParagraph = !blockStyle.fromBrElement;
    makePages(endsParagraph, endsParagraph);
  }
  currentTextRunBytes = 0;
  // If the pending anchor is a TOC chapter boundary, force a page break after the previous
  // block is flushed so the chapter starts on a fresh page.
  flushPendingAnchor();
  currentTextBlock.reset(new (std::nothrow)
                             ParsedText(hyphenationEnabled, focusReadingEnabled, guideReadingEnabled, wordSpacing,
                                        blockStyle, trackReferenceCharacters, characterSpacing));
  if (!currentTextBlock) {
    const auto heap = MemoryBudget::snapshot();
    LOG_ERR("EHP", "Failed to create text block (%u free, %u max alloc)", heap.freeHeap, heap.maxAllocHeap);
    lowMemoryAbort = true;
    return;
  }
  currentTextBlockParagraphIndex = xpathParagraphIndex;
  currentTextBlockListItemIndex = xpathListItemIndex;
  wordsExtractedInBlock = 0;
}

void ChapterHtmlSlimParser::pushCssAncestor(const int depth, const char* tag, const std::string_view classAttr,
                                            const std::string_view idAttr) {
  if (usesSimpleCssLookup() || ancestorStack_.size() >= MAX_BLOCK_STYLE_DEPTH) {
    return;
  }
  ancestorStack_.push_back({depth, std::string(tag), std::string(classAttr), std::string(idAttr)});
}

void ChapterHtmlSlimParser::finalizeCurrentTableCell() {
  if (lowMemoryAbort) {
    return;
  }

  if (tableDepth != 1 || !currentTextBlock) {
    if (tableDepth == 1 && currentCompactTable && currentCompactTable->hasActiveCell()) {
      if (!currentCompactTable->endCell(pendingFootnotes)) {
        LOG_ERR("EHP", "Failed to finalize compact table cell");
        lowMemoryAbort = true;
      }
      pendingFootnotes.clear();
      currentTableCellIsHeader = false;
      currentTableCellColSpan = 1;
      currentTextRunBytes = 0;
      wordsExtractedInBlock = 0;
      nextWordContinues = false;
      return;
    }
    return;
  }

  if (!currentTableBuffer) {
    makePages();
    currentTextBlock.reset();
    pendingFootnotes.clear();
    currentTableCellIsHeader = false;
    currentTableCellColSpan = 1;
    wordsExtractedInBlock = 0;
    nextWordContinues = false;
    return;
  }

  if (currentTableBuffer->rows.empty()) {
    currentTableBuffer->rows.push_back({});
  }

  BufferedTableCell cell;
  cell.isHeader = currentTableCellIsHeader;
  cell.colSpan = currentTableCellColSpan;
  cell.visibleTextOffset = currentTableCellVisibleOffset;
  cell.text = std::move(currentTextBlock);
  cell.footnotes = std::move(pendingFootnotes);
  pendingFootnotes.clear();

  if (cell.text && cell.text->size() > MAX_SIMPLE_TABLE_CELL_WORDS) {
    currentTableBuffer->unsupported = true;
  }

  auto& row = currentTableBuffer->rows.back();
  row.hasHeaderCell = row.hasHeaderCell || cell.isHeader;
  row.hasDataCell = row.hasDataCell || !cell.isHeader;
  row.effectiveColumnCount = static_cast<uint16_t>(row.effectiveColumnCount + cell.colSpan);
  row.cells.push_back(std::move(cell));

  currentTableBuffer->totalCells++;
  currentTableBuffer->maxCols = std::max<uint16_t>(currentTableBuffer->maxCols, row.effectiveColumnCount);
  if (currentTableBuffer->maxCols > MAX_SIMPLE_TABLE_COLUMNS) {
    currentTableBuffer->unsupported = true;
  }

  currentTableCellIsHeader = false;
  currentTableCellColSpan = 1;
  wordsExtractedInBlock = 0;
  nextWordContinues = false;
}

void ChapterHtmlSlimParser::emitHorizontalRule(const BlockStyle& blockStyle, const bool visible) {
  if (partWordBufferIndex > 0) {
    flushPartWordBuffer();
  }

  if (currentTextBlock) {
    const BlockStyle parentBlockStyle = currentTextBlock->getBlockStyle();
    startNewTextBlock(parentBlockStyle);
  }

  if (!currentPage) {
    if (!startNewPage("horizontal rule")) {
      return;
    }
  }

  const int16_t lineHeight = static_cast<int16_t>(renderer.getLineHeight(fontId) * lineCompression + 0.5f);
  // Invisible thematic breaks retain publisher spacing without a default ornament gap.
  const int16_t defaultVerticalSpacing = visible ? static_cast<int16_t>(lineHeight / 2) : 0;
  const int16_t topSpacing =
      static_cast<int16_t>((blockStyle.marginTop > 0 ? blockStyle.marginTop : defaultVerticalSpacing) +
                           (blockStyle.paddingTop > 0 ? blockStyle.paddingTop : 0));
  const int16_t bottomSpacing =
      static_cast<int16_t>((blockStyle.marginBottom > 0 ? blockStyle.marginBottom : defaultVerticalSpacing) +
                           (blockStyle.paddingBottom > 0 ? blockStyle.paddingBottom : 0));
  const uint8_t ruleThickness = visible ? 2 : 0;
  const int16_t availableWidth =
      std::max<int16_t>(1, static_cast<int16_t>(viewportWidth - blockStyle.totalHorizontalInset()));
  const int16_t width = std::max<int16_t>(1, static_cast<int16_t>(availableWidth / 4));
  const int16_t xPos = static_cast<int16_t>(blockStyle.leftInset() + ((availableWidth - width) / 2));
  const auto ruleTop = [&]() {
    return std::max<int>(currentPageNextY + topSpacing, visible ? previousLineGlyphBottom() : 0);
  };

  if (!headingOpenerActive && !currentPage->elements.empty() &&
      ruleTop() + ruleThickness + bottomSpacing > viewportHeight) {
    completeCurrentPage();
    completedPageCount++;
    stopPreviewIfPageLimitReached();
    if (previewStopRequested) {
      return;
    }
    if (!startNewPage("horizontal-rule page break")) {
      return;
    }
  }

  currentPageNextY = ruleTop();
  attachPendingPublisherPageMarkers(currentPageNextY);

  if (visible) {
    auto pageRule = makeUniqueNoThrow<PageHorizontalRule>(width, ruleThickness, xPos, currentPageNextY);
    if (!pageRule) {
      LOG_ERR("EHP", "Failed to create PageHorizontalRule");
      lowMemoryAbort = true;
      return;
    }
    noteContent(currentPageNextY, currentPageNextY + ruleThickness);
    currentPage->elements.push_back(std::move(pageRule));
    setCurrentPageVisibleOffset(visibleTextOffset);
    markCurrentPageFromCurrentElement();
  }
  currentPageNextY = static_cast<int16_t>(currentPageNextY + ruleThickness + bottomSpacing);
  headingOpenerActive = false;

  if (!pendingAnchorId.empty()) {
    anchorData.push_back({std::move(pendingAnchorId), static_cast<uint16_t>(completedPageCount)});
    pendingAnchorId.clear();
    pendingAnchorFromInlineA = false;
  }
}

void ChapterHtmlSlimParser::emitBufferedTableAsParagraphs(BufferedTable& table) {
  if (!currentPage) {
    if (!startNewPage("table paragraph fallback")) {
      return;
    }
  }

  if (table.blockStyle.marginTop > 0) {
    currentPageNextY += table.blockStyle.marginTop;
  }
  if (table.blockStyle.paddingTop > 0) {
    currentPageNextY += table.blockStyle.paddingTop;
  }

  for (auto& row : table.rows) {
    for (auto& cell : row.cells) {
      if (!cell.text) {
        continue;
      }

      pendingFootnotes = std::move(cell.footnotes);
      currentTextBlock = std::move(cell.text);
      wordsExtractedInBlock = 0;
      makePages();
      currentTextBlock.reset();
      pendingFootnotes.clear();
      if (lowMemoryAbort) {
        break;
      }
    }
    std::vector<BufferedTableCell>().swap(row.cells);
    if (lowMemoryAbort) {
      break;
    }
  }
  std::vector<BufferedTableRow>().swap(table.rows);
  if (lowMemoryAbort) {
    return;
  }

  if (table.blockStyle.marginBottom > 0) {
    currentPageNextY += table.blockStyle.marginBottom;
  }
  if (table.blockStyle.paddingBottom > 0) {
    currentPageNextY += table.blockStyle.paddingBottom;
  }

  const int lineHeight = renderer.getLineHeight(fontId) * lineCompression;
  if (extraParagraphSpacing) {
    currentPageNextY += lineHeight / 2;
  }
}

bool ChapterHtmlSlimParser::flushStreamingTableFragment(BufferedTable& table) {
  if (table.streamingFragmentRows.empty()) {
    return true;
  }

  if (!currentPage && !startNewPage("streaming table fragment")) {
    return false;
  }

  const int horizontalInset = table.blockStyle.totalHorizontalInset();
  const uint16_t tableWidth =
      (horizontalInset < viewportWidth) ? static_cast<uint16_t>(viewportWidth - horizontalInset) : viewportWidth;
  const uint16_t lineHeight = renderer.getLineHeight(fontId) * lineCompression;
  const uint16_t fragmentHeight = table.streamingFragmentHeight;
  const uint8_t cellPadding = TableColumnLayout::plannedCellPadding(table.columnPlan, TABLE_CELL_PADDING);
  auto fragment = makeUniqueNoThrow<PageTableFragment>(tableWidth, table.streamingFragmentColumnCount, cellPadding,
                                                       lineHeight, std::move(table.streamingFragmentRows),
                                                       table.blockStyle.leftInset(), currentPageNextY);
  if (!fragment) {
    LOG_ERR("EHP", "Failed to create streaming PageTableFragment");
    lowMemoryAbort = true;
    return false;
  }

  noteContent(currentPageNextY, currentPageNextY + fragmentHeight);
  currentPage->elements.push_back(std::move(fragment));
  setCurrentPageVisibleOffset(table.streamingFragmentVisibleOffset);
  markCurrentPageFromCurrentElement();
  for (const auto& footnote : table.streamingFragmentFootnotes) {
    currentPage->addFootnote(footnote.number, footnote.href, footnote.linkId);
  }
  table.streamingFragmentFootnotes.clear();
  table.streamingFragmentRows.clear();
  table.streamingFragmentHeight = 1;
  table.streamingFragmentColumnCount = 0;
  currentPageNextY = static_cast<int16_t>(currentPageNextY + fragmentHeight);
  return true;
}

void ChapterHtmlSlimParser::emitStreamingTableRowsAsParagraphs(BufferedTable& table) {
  for (auto& row : table.rows) {
    for (auto& cell : row.cells) {
      if (!cell.text) continue;
      pendingFootnotes = std::move(cell.footnotes);
      currentTextBlock = std::move(cell.text);
      wordsExtractedInBlock = 0;
      makePages();
      currentTextBlock.reset();
      pendingFootnotes.clear();
      if (lowMemoryAbort) return;
    }
  }
  table.rows.clear();
  table.totalCells = 0;
  table.maxCols = 0;
}

void ChapterHtmlSlimParser::fallbackStreamingTableToParagraphs(const char* reason) {
  if (!currentTableBuffer) return;
  auto& table = *currentTableBuffer;
  LOG_DBG("EHP", "Streaming table fallback: %s", reason);
  if (!flushStreamingTableFragment(table)) return;
  if (!table.streamingTopSpacingApplied) {
    if (!currentPage && !startNewPage("streaming table paragraph fallback")) return;
    currentPageNextY =
        static_cast<int16_t>(currentPageNextY + table.blockStyle.marginTop + table.blockStyle.paddingTop);
    table.streamingTopSpacingApplied = true;
  }
  table.streamingFlattened = true;
  emitStreamingTableRowsAsParagraphs(table);
}

bool ChapterHtmlSlimParser::streamCurrentTableRow() {
  if (!currentTableBuffer || !currentTableBuffer->streaming || currentTableBuffer->rows.empty()) {
    return true;
  }

  auto& table = *currentTableBuffer;
  if (table.streamingFlattened) {
    emitStreamingTableRowsAsParagraphs(table);
    return !lowMemoryAbort;
  }

  auto& row = table.rows.back();
  if (table.unsupported || row.cells.empty()) {
    fallbackStreamingTableToParagraphs(table.unsupported ? "unsupported structure" : "empty row");
    return !lowMemoryAbort;
  }

  if (table.streamingColumnCount == 0) {
    table.streamingColumnCount = static_cast<uint8_t>(row.effectiveColumnCount);
  }
  const bool isFullWidthSingleCellRow = row.cells.size() == 1 && row.cells[0].colSpan == table.streamingColumnCount;
  const uint8_t columnCount = isFullWidthSingleCellRow ? 1 : table.streamingColumnCount;
  if (table.streamingColumnCount == 0 || table.streamingColumnCount > MAX_SIMPLE_TABLE_COLUMNS ||
      (row.effectiveColumnCount != table.streamingColumnCount && !isFullWidthSingleCellRow)) {
    fallbackStreamingTableToParagraphs("inconsistent column structure");
    return !lowMemoryAbort;
  }

  const int horizontalInset = table.blockStyle.totalHorizontalInset();
  const uint16_t tableWidth =
      (horizontalInset < viewportWidth) ? static_cast<uint16_t>(viewportWidth - horizontalInset) : viewportWidth;
  const uint8_t cellPadding = TableColumnLayout::plannedCellPadding(table.columnPlan, TABLE_CELL_PADDING);
  for (uint8_t column = 0; column < columnCount; ++column) {
    if (TableColumnLayout::innerWidth(tableWidth, columnCount, column, 1, cellPadding, table.columnPlan) < 20) {
      fallbackStreamingTableToParagraphs("column width too small");
      return !lowMemoryAbort;
    }
  }

  TableFragmentRow fragmentRow;
  fragmentRow.cells.resize(row.cells.size());
  fragmentRow.headerSeparator = row.hasHeaderCell && !row.hasDataCell;
  const uint16_t lineHeight = renderer.getLineHeight(fontId) * lineCompression;
  uint32_t rowHeight = static_cast<uint32_t>(lineHeight) + cellPadding * 2;
  std::vector<FootnoteEntry> rowFootnotes;
  uint8_t logicalColumn = 0;
  for (size_t cellIndex = 0; cellIndex < row.cells.size(); ++cellIndex) {
    const auto& sourceCell = row.cells[cellIndex];
    auto& destCell = fragmentRow.cells[cellIndex];
    const uint8_t cellSpan = isFullWidthSingleCellRow ? 1 : sourceCell.colSpan;
    const uint16_t cellWidth =
        TableColumnLayout::innerWidth(tableWidth, columnCount, logicalColumn, cellSpan, cellPadding, table.columnPlan);
    destCell.isHeader = sourceCell.isHeader;
    destCell.colSpan = cellSpan;
    if (table.columnPlan.count == columnCount && logicalColumn + cellSpan <= columnCount) {
      destCell.rightEdge = table.columnPlan.ends[logicalColumn + cellSpan - 1];
    }
    if (sourceCell.text &&
        !sourceCell.text->layoutAndExtractLinesPreservingSource(
            renderer, fontId, cellWidth,
            [&destCell](const std::shared_ptr<TextBlock>& textBlock) { destCell.lines.push_back(textBlock); }, true)) {
      fallbackStreamingTableToParagraphs("cell layout failed");
      return !lowMemoryAbort;
    }
    for (const auto& [wordIndex, footnote] : sourceCell.footnotes) {
      (void)wordIndex;
      rowFootnotes.push_back(footnote);
    }
    if (destCell.lines.size() > TableFragmentCell::MAX_SERIALIZED_LINES) {
      fallbackStreamingTableToParagraphs("cell has too many lines");
      return !lowMemoryAbort;
    }
    const uint32_t cellHeight = std::max<size_t>(1, destCell.lines.size()) * lineHeight + cellPadding * 2;
    if (cellHeight > viewportHeight) {
      fallbackStreamingTableToParagraphs("row exceeds viewport");
      return !lowMemoryAbort;
    }
    rowHeight = std::max(rowHeight, cellHeight);
    logicalColumn = static_cast<uint8_t>(logicalColumn + cellSpan);
  }
  fragmentRow.height = static_cast<uint16_t>(rowHeight);

  if (!currentPage && !startNewPage("streaming table row")) return false;
  if (!table.streamingTopSpacingApplied) {
    currentPageNextY =
        static_cast<int16_t>(currentPageNextY + table.blockStyle.marginTop + table.blockStyle.paddingTop);
    table.streamingTopSpacingApplied = true;
  }

  const bool startsNewFragment =
      !table.streamingFragmentRows.empty() &&
      (table.streamingFragmentColumnCount != columnCount ||
       table.streamingFragmentRows.size() >= PageTableFragment::MAX_SERIALIZED_ROWS ||
       currentPageNextY + table.streamingFragmentHeight + fragmentRow.height > viewportHeight);
  if (startsNewFragment && !flushStreamingTableFragment(table)) return false;

  if (table.streamingFragmentRows.empty() && currentPageNextY + 1 + fragmentRow.height > viewportHeight &&
      !currentPage->elements.empty()) {
    completeCurrentPage();
    completedPageCount++;
    stopPreviewIfPageLimitReached();
    if (previewStopRequested) return true;
    if (!startNewPage("streaming table page break")) return false;
  }

  if (table.streamingFragmentRows.empty()) {
    table.streamingFragmentColumnCount = columnCount;
    table.streamingFragmentVisibleOffset = row.cells.front().visibleTextOffset;
  }
  table.streamingFragmentHeight = static_cast<uint16_t>(table.streamingFragmentHeight + fragmentRow.height);
  table.streamingFragmentRows.push_back(std::move(fragmentRow));
  table.streamingFragmentFootnotes.insert(table.streamingFragmentFootnotes.end(), rowFootnotes.begin(),
                                          rowFootnotes.end());
  std::vector<BufferedTableRow>().swap(table.rows);
  table.totalCells = 0;
  table.maxCols = 0;
  return true;
}

void ChapterHtmlSlimParser::finishStreamingTable(BufferedTable& table) {
  if (!table.streamingFlattened && !streamCurrentTableRow()) return;
  if (!flushStreamingTableFragment(table)) return;
  currentPageNextY =
      static_cast<int16_t>(currentPageNextY + table.blockStyle.marginBottom + table.blockStyle.paddingBottom);
  if (extraParagraphSpacing) {
    currentPageNextY += renderer.getLineHeight(fontId) * lineCompression / 2;
  }
}

bool ChapterHtmlSlimParser::flushCompactTableFragment() {
  if (compactFragmentRows.empty()) return true;
  if (!currentPage && !startNewPage("compact table fragment")) return false;

  const auto& style = currentCompactTable->tableStyle();
  const int horizontalInset = style.totalHorizontalInset();
  const uint16_t width =
      horizontalInset < viewportWidth ? static_cast<uint16_t>(viewportWidth - horizontalInset) : viewportWidth;
  const uint16_t lineHeight = renderer.getLineHeight(fontId) * lineCompression;
  const uint8_t cellPadding = currentCompactTable->cellPadding();
  auto fragment =
      makeUniqueNoThrow<PageTableFragment>(width, compactFragmentColumnCount, cellPadding, lineHeight,
                                           std::move(compactFragmentRows), style.leftInset(), currentPageNextY);
  if (!fragment) {
    LOG_ERR("EHP", "Failed to create compact PageTableFragment");
    lowMemoryAbort = true;
    return false;
  }

  const uint16_t fragmentHeight = compactFragmentHeight;
  noteContent(currentPageNextY, currentPageNextY + fragmentHeight);
  currentPage->elements.push_back(std::move(fragment));
  setCurrentPageVisibleOffset(compactFragmentVisibleOffset);
  markCurrentPageFromCurrentElement();
  for (const auto& footnote : compactFragmentFootnotes) {
    currentPage->addFootnote(footnote.number, footnote.href, footnote.linkId);
  }
  compactFragmentFootnotes.clear();
  compactFragmentRows.clear();
  compactFragmentHeight = 1;
  compactFragmentColumnCount = 0;
  currentPageNextY = static_cast<int16_t>(currentPageNextY + fragmentHeight);
  return true;
}

bool ChapterHtmlSlimParser::emitCompactTableRow(TableFragmentRow& row, const uint32_t rowVisibleOffset,
                                                const uint8_t fragmentColumnCount, const bool flatten) {
  if (!currentCompactTable) return false;
  const auto& style = currentCompactTable->tableStyle();
  if (!currentPage && !startNewPage(flatten ? "compact table paragraph fallback" : "compact table row")) return false;
  if (!compactTableTopSpacingApplied) {
    currentPageNextY = static_cast<int16_t>(currentPageNextY + style.marginTop + style.paddingTop);
    compactTableTopSpacingApplied = true;
  }

  if (flatten) {
    if (!flushCompactTableFragment()) return false;
    return streamCapturedTableParagraphs() || previewStopRequested;
  }

  if (row.cells.empty() || row.cells.size() > TableFragmentRow::MAX_SERIALIZED_CELLS) {
    return false;
  }
  uint16_t rowTextLineCount = 0;
  if (compactTablePageLineLimitEnabled) {
    for (const auto& cell : row.cells) {
      rowTextLineCount = static_cast<uint16_t>(rowTextLineCount + cell.lines.size());
    }
  }
  const bool exceedsPageLineLimit =
      compactTablePageLineLimitEnabled && rowTextLineCount > 0 &&
      static_cast<uint32_t>(compactTablePageLineCount) + rowTextLineCount > MAX_COMPACT_TABLE_TEXT_LINES_PER_PAGE;

  const uint8_t columnCount = fragmentColumnCount;
  const bool startsNewFragment =
      !compactFragmentRows.empty() &&
      (compactFragmentColumnCount != columnCount ||
       compactFragmentRows.size() >= PageTableFragment::MAX_SERIALIZED_ROWS || exceedsPageLineLimit ||
       currentPageNextY + compactFragmentHeight + row.height > viewportHeight);
  if (startsNewFragment && !flushCompactTableFragment()) return false;

  // Finish the previous fragment/page before an over-limit row. A row that is
  // itself larger than the cap has no preceding lines on an empty page, so it
  // remains atomic there and is allowed through on its own.
  if (compactFragmentRows.empty() && (exceedsPageLineLimit || currentPageNextY + 1 + row.height > viewportHeight) &&
      !currentPage->elements.empty()) {
    completeCurrentPage();
    completedPageCount++;
    stopPreviewIfPageLimitReached();
    if (previewStopRequested) return true;
    if (!startNewPage(exceedsPageLineLimit ? "compact table line limit" : "compact table page break")) return false;
  }

  if (compactFragmentRows.empty()) {
    compactFragmentColumnCount = columnCount;
    compactFragmentVisibleOffset = rowVisibleOffset;
  }
  compactFragmentHeight = static_cast<uint16_t>(compactFragmentHeight + row.height);
  const size_t availableFootnoteSlots = Page::MAX_FOOTNOTES_PER_PAGE > compactFragmentFootnotes.size()
                                            ? Page::MAX_FOOTNOTES_PER_PAGE - compactFragmentFootnotes.size()
                                            : 0;
  const size_t footnotesToCopy = std::min<size_t>(availableFootnoteSlots, currentCompactTable->capturedFootnoteCount());
  for (size_t i = 0; i < footnotesToCopy; ++i) {
    compactFragmentFootnotes.push_back(currentCompactTable->capturedFootnote(static_cast<uint8_t>(i)));
  }
  compactFragmentRows.push_back(std::move(row));
  if (compactTablePageLineLimitEnabled) {
    compactTablePageLineCount = static_cast<uint16_t>(compactTablePageLineCount + rowTextLineCount);
  }
  return true;
}

bool ChapterHtmlSlimParser::emitCompactTableParagraphLine(const std::shared_ptr<TextBlock>& line,
                                                          const uint32_t visibleOffset) {
  if (!line) return true;
  float advance = renderer.getLineHeight(fontId) * lineCompression;
  if (ruled) advance = textRowHeight(*line, fontId);
  if (!currentPage->elements.empty() && currentPageNextY + advance > viewportHeight) {
    completeCurrentPage();
    ++completedPageCount;
    stopPreviewIfPageLimitReached();
    if (previewStopRequested || !startNewPage("compact table paragraph page break")) return false;
  }
  auto pageLine = makeUniqueNoThrow<PageLine>(line, currentCompactTable->tableStyle().leftInset(),
                                              currentPageNextY + line->getBlockStyle().ruledTextOffset);
  if (!pageLine) {
    LOG_ERR("EHP", "Failed to create compact table paragraph line");
    lowMemoryAbort = true;
    return false;
  }
  {
    const auto& capture = *currentCompactTable;
    for (uint16_t word = 0; word < line->wordCount(); ++word) {
      const uint8_t id = line->wordLinkId(word);
      if (id == 0) continue;
      if (insideFootnoteLink && currentFootnote.linkId == id) {
        currentPage->addFootnote(currentFootnote.number, currentFootnote.href, id);
        continue;
      }
      for (uint8_t i = 0; i < capture.capturedFootnoteCount(); ++i) {
        const auto& footnote = capture.capturedFootnote(i);
        if (footnote.linkId != id) continue;
        currentPage->addFootnote(footnote.number, footnote.href, id);
        break;
      }
    }
  }
  currentPage->elements.push_back(std::move(pageLine));
  setCurrentPageVisibleOffset(visibleOffset);
  markCurrentPageFromCurrentElement();
  currentPageNextY = static_cast<int16_t>(currentPageNextY + advance);
  return true;
}

bool ChapterHtmlSlimParser::streamCapturedTableParagraphs() {
  const auto emitCaptured = [](void* context, std::shared_ptr<TextBlock> line, const uint32_t offset) {
    return static_cast<ChapterHtmlSlimParser*>(context)->emitCompactTableParagraphLine(line, offset);
  };
  return currentCompactTable->visitCapturedParagraphs(emitCaptured, this);
}

bool ChapterHtmlSlimParser::startCompactTableParagraphFallback(const BlockStyle& cellStyle) {
  LOG_DBG("EHP", "Compact table capture limit; continuing as paragraphs");
  auto& table = *currentCompactTable;
  if (table.hasActiveCell() && !table.endCell(pendingFootnotes)) {
    lowMemoryAbort = true;
    return false;
  }
  pendingFootnotes.clear();
  if (!flushCompactTableFragment()) return false;
  if (!currentPage && !startNewPage("compact table capture fallback")) return false;
  if (!compactTableTopSpacingApplied) {
    const auto& style = table.tableStyle();
    currentPageNextY += style.marginTop + style.paddingTop;
    compactTableTopSpacingApplied = true;
  }
  if (table.hasActiveRow() && !streamCapturedTableParagraphs()) {
    if (!previewStopRequested) lowMemoryAbort = true;
    return false;
  }
  compactTableFallbackBottomSpacing = table.tableStyle().marginBottom + table.tableStyle().paddingBottom;
  if (extraParagraphSpacing) compactTableFallbackBottomSpacing += renderer.getLineHeight(fontId) * lineCompression / 2;
  compactTableParagraphFallback = true;
  // Don't hold the grid object and its text arena alongside the paragraph
  // model for the remainder of a pathological table.
  currentCompactTable.reset();
  if (previewStopRequested) return false;
  startNewTextBlock(cellStyle);
  return !lowMemoryAbort;
}

void ChapterHtmlSlimParser::finishCompactTable() {
  if (!currentCompactTable) return;
  if (!flushCompactTableFragment()) return;
  const auto& style = currentCompactTable->tableStyle();
  currentPageNextY = static_cast<int16_t>(currentPageNextY + style.marginBottom + style.paddingBottom);
  if (extraParagraphSpacing) currentPageNextY += renderer.getLineHeight(fontId) * lineCompression / 2;
}

void ChapterHtmlSlimParser::emitBufferedTableAsFragments(BufferedTable& table) {
  struct PreparedRow {
    TableFragmentRow fragmentRow;
    std::vector<FootnoteEntry> footnotes;
    uint32_t visibleTextOffset = 0;
  };

  struct PreparedSegment {
    uint8_t columnCount = 0;
    std::vector<PreparedRow> rows;
  };

  if (!currentPage) {
    if (!startNewPage("table fragments")) {
      return;
    }
  }

  const int horizontalInset = table.blockStyle.totalHorizontalInset();
  const uint16_t tableWidth =
      (horizontalInset < viewportWidth) ? static_cast<uint16_t>(viewportWidth - horizontalInset) : viewportWidth;
  const uint16_t lineHeight = renderer.getLineHeight(fontId) * lineCompression;
  const uint8_t cellPadding = TableColumnLayout::plannedCellPadding(table.columnPlan, TABLE_CELL_PADDING);
  std::vector<PreparedSegment> preparedSegments;
  preparedSegments.reserve(table.rows.size());

  auto releasePreparedSegments = [&preparedSegments]() {
    for (auto& segment : preparedSegments) {
      for (auto& row : segment.rows) {
        std::vector<TableFragmentCell>().swap(row.fragmentRow.cells);
        std::vector<FootnoteEntry>().swap(row.footnotes);
      }
      std::vector<PreparedRow>().swap(segment.rows);
    }
    std::vector<PreparedSegment>().swap(preparedSegments);
  };

  auto prepareRow = [&](const BufferedTableRow& row, const uint8_t columnCount, const bool isFullWidthSingleCellRow,
                        const bool rowHasMergedCells, PreparedSegment& segment) -> bool {
    if (columnCount == 0) {
      LOG_DBG("EHP", "Table layout fallback: width %u too small for %u columns", tableWidth, columnCount);
      return false;
    }
    for (uint8_t column = 0; column < columnCount; ++column) {
      if (TableColumnLayout::innerWidth(tableWidth, columnCount, column, 1, cellPadding, table.columnPlan) < 20) {
        LOG_DBG("EHP", "Table layout fallback: width %u too small for %u columns", tableWidth, columnCount);
        return false;
      }
    }

    PreparedRow prepared;
    prepared.visibleTextOffset = row.cells.empty() ? visibleTextOffset : row.cells.front().visibleTextOffset;
    prepared.fragmentRow.cells.resize(rowHasMergedCells ? row.cells.size() : columnCount);
    prepared.fragmentRow.headerSeparator = row.hasHeaderCell && !row.hasDataCell;

    uint32_t rowHeight = static_cast<uint32_t>(lineHeight) + cellPadding * 2;
    if (rowHeight > viewportHeight) {
      LOG_DBG("EHP", "Table layout fallback: row height %lu exceeds viewport %u", static_cast<unsigned long>(rowHeight),
              viewportHeight);
      return false;
    }
    uint8_t logicalColumn = 0;
    for (size_t colIndex = 0; colIndex < row.cells.size(); colIndex++) {
      const auto& sourceCell = row.cells[colIndex];
      auto& destCell = prepared.fragmentRow.cells[colIndex];
      destCell.isHeader = sourceCell.isHeader;
      const uint8_t cellSpan = isFullWidthSingleCellRow ? 1 : sourceCell.colSpan;
      const uint16_t cellWidth = TableColumnLayout::innerWidth(tableWidth, columnCount, logicalColumn, cellSpan,
                                                               cellPadding, table.columnPlan);
      destCell.colSpan = cellSpan;
      if (table.columnPlan.count == columnCount && logicalColumn + cellSpan <= columnCount) {
        destCell.rightEdge = table.columnPlan.ends[logicalColumn + cellSpan - 1];
      }

      if (sourceCell.text) {
        if (!sourceCell.text->layoutAndExtractLinesPreservingSource(
                renderer, fontId, cellWidth,
                [&destCell](const std::shared_ptr<TextBlock>& textBlock) { destCell.lines.push_back(textBlock); },
                true)) {
          LOG_DBG("EHP", "Table layout fallback: cell text layout failed");
          return false;
        }
      }

      for (const auto& [wordIndex, footnote] : sourceCell.footnotes) {
        (void)wordIndex;
        prepared.footnotes.push_back(footnote);
      }

      if (destCell.lines.size() > TableFragmentCell::MAX_SERIALIZED_LINES) {
        LOG_DBG("EHP", "Table layout fallback: cell line count %u exceeds fragment max %u",
                static_cast<uint32_t>(destCell.lines.size()), TableFragmentCell::MAX_SERIALIZED_LINES);
        return false;
      }

      const uint32_t cellLineCount = std::max<size_t>(1, destCell.lines.size());
      const uint32_t cellHeight = cellLineCount * lineHeight + cellPadding * 2;
      if (cellHeight > viewportHeight) {
        LOG_DBG("EHP", "Table layout fallback: row height %lu exceeds viewport %u",
                static_cast<unsigned long>(cellHeight), viewportHeight);
        return false;
      }

      rowHeight = std::max<uint32_t>(rowHeight, cellHeight);
      logicalColumn = static_cast<uint8_t>(logicalColumn + cellSpan);
    }
    if (!rowHasMergedCells && table.columnPlan.count == columnCount) {
      for (; logicalColumn < columnCount; ++logicalColumn) {
        prepared.fragmentRow.cells[logicalColumn].rightEdge = table.columnPlan.ends[logicalColumn];
      }
    }
    prepared.fragmentRow.height = static_cast<uint16_t>(rowHeight);
    segment.rows.push_back(std::move(prepared));
    return true;
  };

  for (const auto& row : table.rows) {
    const bool rowHasMergedCells = std::any_of(row.cells.begin(), row.cells.end(),
                                               [](const BufferedTableCell& cell) { return cell.colSpan != 1; });
    const bool isFullWidthSingleCellRow =
        row.cells.size() == 1 && table.maxCols > 0 && row.cells[0].colSpan == table.maxCols;
    if (rowHasMergedCells && !isFullWidthSingleCellRow && row.effectiveColumnCount != table.maxCols) {
      LOG_DBG("EHP", "Table layout fallback: inconsistent logical column coverage");
      releasePreparedSegments();
      emitBufferedTableAsParagraphs(table);
      return;
    }

    const uint8_t segmentColumnCount = isFullWidthSingleCellRow ? 1 : static_cast<uint8_t>(table.maxCols);
    if (preparedSegments.empty() || preparedSegments.back().columnCount != segmentColumnCount) {
      preparedSegments.push_back({});
      preparedSegments.back().columnCount = segmentColumnCount;
      preparedSegments.back().rows.reserve(table.rows.size());
    }

    if (!prepareRow(row, segmentColumnCount, isFullWidthSingleCellRow, rowHasMergedCells, preparedSegments.back())) {
      releasePreparedSegments();
      emitBufferedTableAsParagraphs(table);
      return;
    }
  }

  if (table.blockStyle.marginTop > 0) {
    currentPageNextY += table.blockStyle.marginTop;
  }
  if (table.blockStyle.paddingTop > 0) {
    currentPageNextY += table.blockStyle.paddingTop;
  }
  for (auto& segment : preparedSegments) {
    size_t nextRowIndex = 0;
    while (nextRowIndex < segment.rows.size()) {
      if (!currentPage) {
        if (!startNewPage("table fragment continuation")) {
          return;
        }
      }

      std::vector<TableFragmentRow> fragmentRows;
      std::vector<FootnoteEntry> fragmentFootnotes;
      fragmentRows.reserve(std::min<size_t>(segment.rows.size() - nextRowIndex, INITIAL_TABLE_FRAGMENT_ROW_RESERVE));
      uint16_t fragmentHeight = 1;  // Bottom border.
      const uint32_t fragmentVisibleOffset = segment.rows[nextRowIndex].visibleTextOffset;

      while (nextRowIndex < segment.rows.size()) {
        const uint16_t nextHeight =
            static_cast<uint16_t>(fragmentHeight + segment.rows[nextRowIndex].fragmentRow.height);
        if (!fragmentRows.empty() && currentPageNextY + nextHeight > viewportHeight) {
          break;
        }
        if (fragmentRows.empty() && currentPageNextY + nextHeight > viewportHeight && !currentPage->elements.empty()) {
          completeCurrentPage();
          completedPageCount++;
          stopPreviewIfPageLimitReached();
          if (previewStopRequested) {
            return;
          }
          if (!startNewPage("table fragment page break")) {
            return;
          }
          continue;
        }

        fragmentHeight = nextHeight;
        fragmentRows.push_back(std::move(segment.rows[nextRowIndex].fragmentRow));
        fragmentFootnotes.insert(fragmentFootnotes.end(), segment.rows[nextRowIndex].footnotes.begin(),
                                 segment.rows[nextRowIndex].footnotes.end());
        nextRowIndex++;
      }

      if (fragmentRows.empty()) {
        fragmentHeight = static_cast<uint16_t>(1 + segment.rows[nextRowIndex].fragmentRow.height);
        fragmentRows.push_back(std::move(segment.rows[nextRowIndex].fragmentRow));
        fragmentFootnotes.insert(fragmentFootnotes.end(), segment.rows[nextRowIndex].footnotes.begin(),
                                 segment.rows[nextRowIndex].footnotes.end());
        nextRowIndex++;
      }

      auto fragment =
          makeUniqueNoThrow<PageTableFragment>(tableWidth, segment.columnCount, cellPadding, lineHeight,
                                               std::move(fragmentRows), table.blockStyle.leftInset(), currentPageNextY);
      if (!fragment) {
        LOG_ERR("EHP", "Failed to create PageTableFragment");
        lowMemoryAbort = true;
        return;
      }
      noteContent(currentPageNextY, currentPageNextY + fragmentHeight);
      currentPage->elements.push_back(std::move(fragment));
      setCurrentPageVisibleOffset(fragmentVisibleOffset);
      markCurrentPageFromCurrentElement();
      for (const auto& footnote : fragmentFootnotes) {
        currentPage->addFootnote(footnote.number, footnote.href, footnote.linkId);
      }
      currentPageNextY += fragmentHeight;

      if (nextRowIndex < segment.rows.size()) {
        completeCurrentPage();
        completedPageCount++;
        stopPreviewIfPageLimitReached();
        if (previewStopRequested) {
          return;
        }
        if (!startNewPage("table fragment split")) {
          return;
        }
      }
    }
  }

  if (table.blockStyle.marginBottom > 0) {
    currentPageNextY += table.blockStyle.marginBottom;
  }
  if (table.blockStyle.paddingBottom > 0) {
    currentPageNextY += table.blockStyle.paddingBottom;
  }

  if (extraParagraphSpacing) {
    currentPageNextY += lineHeight / 2;
  }
}

void ChapterHtmlSlimParser::emitCurrentTableBuffer() {
  if (!currentTableBuffer) {
    return;
  }

  auto table = std::move(currentTableBuffer);
  currentTableCellIsHeader = false;

  if (table->rows.empty() || table->maxCols == 0) {
    return;
  }

  if (table->unsupported) {
    LOG_DBG("EHP", "Table layout fallback: unsupported structure (%u rows, %u cols, %u cells)",
            static_cast<uint32_t>(table->rows.size()), table->maxCols, table->totalCells);
    emitBufferedTableAsParagraphs(*table);
    return;
  }

  emitBufferedTableAsFragments(*table);
}

void ChapterHtmlSlimParser::fallbackCurrentTableBufferToParagraphs(const char* reason) {
  if (!currentTableBuffer) {
    return;
  }

  const auto heap = MemoryBudget::snapshot();
  LOG_DBG("EHP", "Table layout fallback: %s (%u rows, %u cols, %u cells, free=%u, maxAlloc=%u)", reason,
          static_cast<uint32_t>(currentTableBuffer->rows.size()), currentTableBuffer->maxCols,
          currentTableBuffer->totalCells, heap.freeHeap, heap.maxAllocHeap);

  auto activeTextBlock = std::move(currentTextBlock);
  auto activeFootnotes = std::move(pendingFootnotes);
  const int activeWordsExtracted = wordsExtractedInBlock;
  const bool activeNextWordContinues = nextWordContinues;
  const bool activeTableCellIsHeader = currentTableCellIsHeader;
  const uint8_t activeTableCellColSpan = currentTableCellColSpan;

  emitBufferedTableAsParagraphs(*currentTableBuffer);
  currentTableBuffer.reset();

  currentTextBlock = std::move(activeTextBlock);
  pendingFootnotes = std::move(activeFootnotes);
  wordsExtractedInBlock = activeWordsExtracted;
  nextWordContinues = activeNextWordContinues;
  currentTableCellIsHeader = activeTableCellIsHeader;
  currentTableCellColSpan = activeTableCellColSpan;
}

void ChapterHtmlSlimParser::flushMalformedPartialContent() {
  if (partWordBufferIndex > 0) {
    flushPartWordBuffer();
  }

  if (tableDepth > 0) {
    if (tableDepth == 1 && currentTextBlock) {
      finalizeCurrentTableCell();
    }
    if (tableDepth == 1 && currentCompactTable) {
      if (currentCompactTable->hasActiveCell()) {
        currentCompactTable->endCell(pendingFootnotes);
        pendingFootnotes.clear();
      }
      if (currentCompactTable->hasActiveRow()) {
        currentCompactTable->setFlattened();
        TableFragmentRow row;
        uint32_t rowVisibleOffset = visibleTextOffset;
        const auto result = currentCompactTable->finishRow(row, rowVisibleOffset);
        if (result == CompactTableLayout::RowResult::Abort) {
          lowMemoryAbort = true;
        } else if (result == CompactTableLayout::RowResult::Flatten) {
          compactTableFlattened = true;
          if (!emitCompactTableRow(row, rowVisibleOffset, currentCompactTable->fragmentColumnCount(), true)) {
            lowMemoryAbort = true;
          }
        }
      }
      finishCompactTable();
      currentCompactTable.reset();
    } else if (currentTableBuffer) {
      fallbackCurrentTableBufferToParagraphs("malformed markup");
    }
    tableDepth = 0;
    tableRowIndex = 0;
    tableColIndex = 0;
    currentTableCellIsHeader = false;
    currentTableCellColSpan = 1;
  }
}

bool ChapterHtmlSlimParser::appendMalformedMarkupWarningPage() {
  if (currentPage && !currentPage->elements.empty()) {
    completeCurrentPage();
    completedPageCount++;
  }
  currentPage.reset();

  if (!startNewPage("malformed markup warning")) {
    return false;
  }

  const uint16_t textWidth =
      viewportWidth > WARNING_PAGE_SIDE_MARGIN * 2 ? viewportWidth - WARNING_PAGE_SIDE_MARGIN * 2 : viewportWidth;
  const auto titleLines = renderer.wrappedText(fontId, tr(STR_EPUB_CHAPTER_INCOMPLETE_TITLE), textWidth,
                                               WARNING_TITLE_MAX_LINES, EpdFontFamily::BOLD);
  const auto bodyLines =
      renderer.wrappedText(fontId, tr(STR_EPUB_CHAPTER_INCOMPLETE_BODY), textWidth, WARNING_BODY_MAX_LINES);
  const int lineHeight = effectiveLineHeight();
  const int titleBodyGap = lineHeight;
  int y = 0;
  auto addLine = [this, lineHeight, &y](const std::string& line, const EpdFontFamily::Style style) -> bool {
    std::vector<std::string> words;
    std::vector<int16_t> xPos;
    std::vector<EpdFontFamily::Style> styles;
    words.reserve(1);
    xPos.reserve(1);
    styles.reserve(1);
    words.push_back(line);
    xPos.push_back(0);
    styles.push_back(style);

    auto block = std::make_shared<TextBlock>(std::move(words), std::move(xPos), std::move(styles),
                                             std::vector<uint8_t>{}, std::vector<uint16_t>{}, std::vector<uint16_t>{},
                                             std::vector<uint8_t>{}, std::vector<bool>{false});
    if (ruled) {
      auto warningStyle = block->getBlockStyle();
      const auto row = block->ruledLayout(renderer, fontId, lineHeight);
      warningStyle.lineHeight = row.height;
      warningStyle.ruledTextOffset = row.offset;
      block->setBlockStyle(warningStyle);
    }
    const int textTop = y + block->getBlockStyle().ruledTextOffset;
    y += ruled ? block->getBlockStyle().lineHeight : lineHeight;
    auto pageLine = makeUniqueNoThrow<PageLine>(
        std::move(block),
        static_cast<int16_t>(
            std::max(0, (static_cast<int>(viewportWidth) - renderer.getTextWidth(fontId, line.c_str(), style)) / 2)),
        static_cast<int16_t>(textTop));
    if (!pageLine) {
      LOG_ERR("EHP", "Failed to create malformed-markup warning line");
      lowMemoryAbort = true;
      return false;
    }
    currentPage->elements.push_back(std::move(pageLine));
    setCurrentPageVisibleOffset(visibleTextOffset);
    return true;
  };

  for (const auto& line : titleLines) {
    if (!addLine(line, EpdFontFamily::BOLD)) return false;
  }
  if (!titleLines.empty() && !bodyLines.empty()) {
    y += titleBodyGap;
  }
  for (const auto& line : bodyLines) {
    if (!addLine(line, EpdFontFamily::REGULAR)) return false;
  }

  if (!currentPage || currentPage->elements.empty()) {
    LOG_ERR("EHP", "Failed to create malformed markup warning page");
    return false;
  }

  const int top = std::max(0, (static_cast<int>(viewportHeight) - y) / 2);
  for (const auto& element : currentPage->elements) element->yPos += top;

  completeCurrentPage();
  completedPageCount++;
  currentPage.reset();
  return true;
}

void XMLCALL ChapterHtmlSlimParser::startElement(void* userData, const XML_Char* name, const XML_Char** atts) {
  auto* self = static_cast<ChapterHtmlSlimParser*>(userData);
  // Source coordinates count decoded body text even when CSS hides it. This
  // keeps later words at the same position across reading modes and layouts.
  if (strcmp(name, "body") == 0) self->sourceTextOffset = 0;
  if (self->sourceExcludedUntilDepth == INT_MAX &&
      (strcmp(name, "head") == 0 || strcmp(name, "style") == 0 || strcmp(name, "script") == 0 ||
       strcmp(name, "title") == 0 || strcmp(name, "rp") == 0)) {
    self->sourceExcludedUntilDepth = self->depth;
  }

  const char* roleAttr = getAttribute(atts, "role");
  const char* epubTypeAttr = getAttribute(atts, "epub:type");
  const bool isPublisherPageBreak =
      attributeContainsToken(roleAttr, "doc-pagebreak") || attributeContainsToken(epubTypeAttr, "pagebreak");
  if (self->relayoutSkippedRule) {
    // XHTML rules are empty. Do not ignore text or structural descendants in
    // malformed input, because the canonical parser may count them.
    self->relayoutPreviewInvalid = true;
    XML_StopParser(self->activeParser, XML_FALSE);
    return;
  }
  if (self->isScanningForPreviewAnchor()) {
    if (self->handlePreviewScanStart(name, atts)) {
      return;
    }
  }
  if (self->previewStopRequested) {
    return;
  }
  if (self->shouldAbortForLowMemory("element start")) {
    return;
  }

  if (self->trackReferenceCharacters && self->referenceExcludedUntilDepth == INT_MAX &&
      (strcmp(name, "head") == 0 || strcmp(name, "script") == 0 || strcmp(name, "style") == 0 ||
       strcmp(name, "svg") == 0 || strcmp(name, "metadata") == 0)) {
    self->referenceExcludedUntilDepth = self->depth;
  }

  // Middle of skip
  if (self->skipUntilDepth < self->depth) {
    self->depth += 1;
    return;
  }

  if (strcmp(name, "p") == 0) {
    self->xpathParagraphIndex++;
  }
  if (strcmp(name, "li") == 0) {
    self->xpathListItemIndex++;
  }

  // Skip before ID/TOC processing: invisible targets must not create anchors
  // or page breaks on the following visible block. Empty hidden values count.
  if (getAttribute(atts, "hidden") != nullptr) {
    self->skipCurrentElement();
    return;
  }

  // Borrow parser-owned attribute bytes during this callback; copy only when
  // storing an ancestor/id beyond the current element start.
  const auto navigationAnchors = navigationAnchorAttributes(name, atts);
  const char* rawId = navigationAnchors.id;
  const char* rawAnchor = navigationAnchors.primary();
  const std::string_view idAttr = rawId ? rawId : "";
  std::string_view classAttr;
  std::string_view styleAttr;
  const char* dirAttr = nullptr;
  if (atts != nullptr) {
    for (int i = 0; atts[i]; i += 2) {
      const char* attrValue = atts[i + 1] ? atts[i + 1] : "";
      if (strcmp(atts[i], "class") == 0) {
        classAttr = attrValue;
      } else if (strcmp(atts[i], "style") == 0) {
        styleAttr = attrValue;
      } else if (strcmp(atts[i], "dir") == 0) {
        dirAttr = attrValue;
      }
    }
  }

  auto centeredBlockStyle = BlockStyle();
  centeredBlockStyle.textAlignDefined = true;
  centeredBlockStyle.alignment = CssTextAlign::Center;

  // Compute CSS style for this element early so display:none can short-circuit
  // before tag-specific branches emit any content or metadata.
  CssStyle cssStyle;
  const bool preformattedTag = strcmp(name, "pre") == 0;
  if (preformattedTag) {
    // Native HTML structure, even with publisher styles disabled. Author CSS
    // can still override this default when the reader loads the stylesheet.
    cssStyle.defined.whiteSpace = 1;
    cssStyle.preserveWhitespace = true;
  }
  if (strcmp(name, "fieldset") == 0) {
    // Reader defaults sit below publisher CSS. Use a crisp e-ink outline instead
    // of a browser's groove border, reusing the existing bounded box renderer.
    for (auto& side : cssStyle.borders) side = {1, CssBorderStyle::Solid};
    cssStyle.defined.border = 1;
    cssStyle.borderStyleDefined = cssStyle.borderWidthDefined = 0x0F;
    cssStyle.marginLeft = cssStyle.marginRight = CssLength(2);
    cssStyle.defined.marginLeft = cssStyle.defined.marginRight = 1;
    cssStyle.paddingTop = CssLength(0.35f, CssUnit::Em);
    cssStyle.paddingBottom = CssLength(0.625f, CssUnit::Em);
    cssStyle.paddingLeft = cssStyle.paddingRight = CssLength(0.75f, CssUnit::Em);
    cssStyle.defined.paddingTop = cssStyle.defined.paddingBottom = 1;
    cssStyle.defined.paddingLeft = cssStyle.defined.paddingRight = 1;
  }
  if (self->cssParser) {
    cssStyle.applyOver(self->usesSimpleCssLookup()
                           ? self->cssParser->resolveStyle(name, classAttr)
                           : self->cssParser->resolveStyle(name, classAttr, self->ancestorStack_, idAttr));
    if (!styleAttr.empty()) {
      CssStyle inlineStyle = CssParser::parseInlineStyle(styleAttr);
      cssStyle.applyOver(inlineStyle);
    }
    if (self->shouldAbortForLowMemory("CSS style resolution")) {
      return;
    }
  }

  if (dirAttr && dirAttr[0] != '\0') {
    if (strcasecmp(dirAttr, "rtl") == 0) {
      cssStyle.direction = CssTextDirection::Rtl;
      cssStyle.defined.direction = 1;
    } else if (strcasecmp(dirAttr, "ltr") == 0) {
      cssStyle.direction = CssTextDirection::Ltr;
      cssStyle.defined.direction = 1;
    }
  }

  if (!cssStyle.hasDirection() && self->effectiveDirectionDefined) {
    cssStyle.direction = self->effectiveDirection;
    cssStyle.defined.direction = 1;
  }

  // font-variant-caps is inherited in CSS; propagate the parent's small-caps
  // state to this element's style unless it sets its own (including "normal",
  // which explicitly opts back out).
  if (!cssStyle.hasFontVariantCaps() && self->effectiveSmallCaps) {
    cssStyle.fontVariantCaps = CssFontVariantCaps::SmallCaps;
    cssStyle.defined.fontVariantCaps = 1;
  }

  // Skip elements with display:none before all fast paths (tables, links, etc.).
  if (cssStyle.hasDisplay() && cssStyle.display == CssDisplay::None) {
    self->skipCurrentElement();
    return;
  }

  // Run the normal element callbacks throughout the prefix so hidden subtrees,
  // CSS ancestors and paragraph indices agree with a full layout. Only start
  // at a visible paragraph boundary, never halfway through a list or ruby run.
  if (self->scanningRelayoutPrefix()) {
    if (isPublisherPageBreak || strcmp(name, "hr") == 0) {
      self->relayoutSkippedRule = !isPublisherPageBreak;
      self->skipCurrentElement();
      return;
    }
    const bool image = matches(name, IMAGE_TAGS, std::size(IMAGE_TAGS));
    const char* alt = image ? getAttribute(atts, "alt") : nullptr;
    // Table capture changes text order. For images that may contribute an
    // alt label, let the ordinary visibility and header checks decide below.
    if (strcmp(name, "table") == 0) {
      LOG_DBG("EHP", "Relayout preview needs exact offsets for <%.24s>", name);
      self->relayoutPreviewInvalid = true;
      XML_StopParser(self->activeParser, XML_FALSE);
      return;
    }
    if (image && (!alt || !*alt || self->imageRendering == 2)) {
      self->skipCurrentElement();
      return;
    }
    if (strcmp(name, "p") == 0 && self->xpathParagraphIndex >= self->relayoutPreviewParagraph &&
        self->visibleTextOffset >= self->previewStartOffset && !self->listContextCount_ && !self->inRuby &&
        !self->collectingRubyText) {
      // Discard accumulated empty-block spacing, retaining the open ancestors.
      self->currentTextBlock.reset();
      self->reflowBreakParagraph = self->xpathParagraphIndex;
      self->startPreviewAtAnchor();
    }
  }

  const bool isTocAnchor =
      rawAnchor && std::find(self->tocAnchors.begin(), self->tocAnchors.end(), rawAnchor) != self->tocAnchors.end();
  if (rawAnchor && !self->scanningRelayoutPrefix() &&
      !(self->isPreviewBuild() && self->previewAnchorFound && strcmp(rawAnchor, self->previewAnchor.c_str()) == 0)) {
    // Defer both anchor recording and TOC page breaks until startNewTextBlock,
    // after the previous block is flushed to pages via makePages().
    if (isTocAnchor || (!isNonNavigableInlineElement(name) && self->anchorData.size() < MAX_ANCHORS_PER_CHAPTER)) {
      // Flush displaced block anchors before overwriting. Keep dense inline <a id>
      // runs coalesced so converter-generated anchors do not churn heap in link-heavy chapters.
      const bool previousAnchorShouldBeRecorded = !self->pendingAnchorFromInlineA;
      if (previousAnchorShouldBeRecorded && !self->pendingAnchorId.empty()) {
        self->flushPendingAnchor();
      }
      self->pendingAnchorId = rawAnchor;
      self->pendingAnchorFromInlineA = !isTocAnchor && strcmp(name, "a") == 0;

      // A chapter's TOC target is sometimes an empty inline <a id> tucked *inside* an
      // already-open heading, ahead of the chapter-number/ornament/title runs
      // (e.g. <h1><a id="rsecN"/>Chapter N<img/>Title</h1>). Resolving it lazily at the
      // next block flush defers the chapter's page break until after the "Chapter N" run
      // is already on the page: the break then lands mid-heading, orphaning the number and
      // pushing the ornament + title onto the next page. While the heading opener is still
      // active and has produced no content yet, resolve it now so any needed break lands at
      // the heading's start and the whole opener stays together.
      if (isTocAnchor && self->headingOpenerActive && self->partWordBufferIndex == 0 && self->currentTextBlock &&
          self->currentTextBlock->isEmpty()) {
        self->flushPendingAnchor();
      }
    }
  }

  if (isPublisherPageBreak) {
    const char* markerLabel = nullptr;
    if (self->honorsPublisherDecorations()) {
      markerLabel = getAttribute(atts, "title");
      if (!markerLabel || markerLabel[0] == '\0') {
        markerLabel = getAttribute(atts, "aria-label");
      }
    }
    // Inline page breaks can be linked from a page list. Use the page that
    // lays out the marker even in modes that hide the publisher's label.
    const char* markerAnchor =
        isNonNavigableInlineElement(name) && !isTocAnchor && !self->isPreviewBuild() ? rawId : nullptr;
    self->addPendingPublisherPageMarker(markerLabel, markerAnchor);
    self->skipCurrentElement();
    return;
  }

  // Special handling for tables/cells: stream simple table rows into page fragments,
  // with a clean flat-paragraph fallback for anything more complex.
  if (self->flattensTables()) {
    if (strcmp(name, "table") == 0) {
      if (self->tableDepth > 0) {
        self->tableDepth += 1;
        return;
      }

      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }
      self->tableDepth += 1;
      self->tableRowIndex = 0;
      self->tableColIndex = 0;
      self->depth += 1;
      return;
    }

    if (self->tableDepth == 1 && strcmp(name, "tr") == 0) {
      self->tableRowIndex += 1;
      self->tableColIndex = 0;
      self->depth += 1;
      return;
    }

    if (self->tableDepth == 1 && (strcmp(name, "td") == 0 || strcmp(name, "th") == 0)) {
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }
      self->tableColIndex += 1;

      auto tableCellBlockStyle = BlockStyle();
      tableCellBlockStyle.textAlignDefined = true;
      const auto align = (self->paragraphAlignment == static_cast<uint8_t>(CssTextAlign::None))
                             ? CssTextAlign::Justify
                             : static_cast<CssTextAlign>(self->paragraphAlignment);
      tableCellBlockStyle.alignment = align;
      self->startNewTextBlock(tableCellBlockStyle);

      char headerText[32];
      snprintf(headerText, sizeof(headerText), "Tab Row %d, Cell %d:", self->tableRowIndex, self->tableColIndex);
      StyleStackEntry headerStyle;
      headerStyle.depth = self->depth;
      headerStyle.hasBold = true;
      headerStyle.bold = false;
      headerStyle.hasItalic = true;
      headerStyle.italic = true;
      headerStyle.hasUnderline = true;
      headerStyle.underline = false;
      bool pushedHeaderStyle = false;
      if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
        self->inlineStyleBuf_[self->inlineStyleCount_++] = headerStyle;
        pushedHeaderStyle = true;
      } else {
        LOG_ERR("EHP", "inline style stack overflow (table cell label)");
      }
      self->updateEffectiveInlineStyle();
      self->syntheticCharacterData = true;
      self->characterData(userData, headerText, static_cast<int>(strlen(headerText)));
      self->syntheticCharacterData = false;
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }
      self->nextWordContinues = false;
      if (pushedHeaderStyle) {
        self->inlineStyleCount_--;
        self->updateEffectiveInlineStyle();
      }

      self->depth += 1;
      return;
    }

    if (self->tableDepth == 1 && strcmp(name, "hr") == 0) {
      self->depth += 1;
      return;
    }
  }

  if (strcmp(name, "table") == 0) {
    // skip nested tables
    if (self->tableDepth > 0) {
      if (self->currentTableBuffer) {
        self->currentTableBuffer->unsupported = true;
      }
      if (self->currentCompactTable) {
        self->compactTableUnsupported = true;
        self->currentCompactTable->markUnsupported();
      }
      self->tableDepth += 1;
      return;
    }

    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
    }
    const float emSize = self->renderer.getLineHeight(self->fontId) * self->lineCompression;
    auto tableBlockStyle = BlockStyle::fromCssStyle(cssStyle, emSize, CssTextAlign::Left, self->viewportWidth);

    const auto heap = MemoryBudget::snapshot();
    self->compactTablePageLineLimitEnabled = TableLayoutPolicy::shouldLimitCompactTablePageLines(
        TableLayoutPolicy::compactFirstTarget, self->renderer.isSdCardFont(self->fontId));
    const bool useCompact =
        TableLayoutPolicy::useCompact(TableLayoutPolicy::compactFirstTarget, heap.freeHeap, heap.maxAllocHeap);
    if (useCompact) {
      // Finish the preceding paragraph before allocating compact-table state.
      // On C3 this releases its layout buffers before the table's row buffers
      // need the same constrained heap.
      if (self->currentTextBlock && !self->currentTextBlock->isEmpty()) {
        self->makePages();
        if (self->lowMemoryAbort) {
          return;
        }
      }
      self->currentTextBlock.reset();
    }

    TableColumnLayout::Plan columnPlan;
    if (self->activeParser && self->parseFile_) {
      const XML_Index opening = XML_GetCurrentByteIndex(self->activeParser);
      const size_t resume = self->parseFile_.position();
      if (opening >= 0 && self->parseFile_.seek(static_cast<size_t>(opening))) {
        const int inset = tableBlockStyle.totalHorizontalInset();
        const uint16_t width = inset < self->viewportWidth ? self->viewportWidth - inset : self->viewportWidth;
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
        const uint32_t lookaheadStartMs = millis();
#endif
        const auto measure = TableColumnLayout::measureSimpleTable(
            [&](char* buffer, const unsigned count) {
              if (!self->ensureStagedBytes(count)) {
                self->inputReadError = true;
                return -1;
              }
              const int readCount = self->parseFile_.read(buffer, count);
              if (readCount < 0 || readCount > static_cast<int>(count)) {
                self->inputReadError = true;
                return -1;
              }
              const int available = self->parseFile_.available();
              if (available < 0 || (readCount == 0 && available > 0)) {
                self->inputReadError = true;
                return -1;
              }
              return readCount;
            },
            [&](const char* word, const bool bold) {
              return self->renderer.getTextAdvanceX(self->fontId, word,
                                                    bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR, 0,
                                                    self->characterSpacing, word);
            },
            width, std::max(0, self->renderer.getSpaceWidth(self->fontId, EpdFontFamily::REGULAR)));
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
        LOG_DBG("EHP", "Table column probe: status=%u bytes=%u words=%u elapsed=%lu ms",
                static_cast<unsigned>(measure.status), measure.bytesScanned, measure.wordsScanned,
                static_cast<unsigned long>(millis() - lookaheadStartMs));
#endif
        if (measure.status == TableColumnLayout::Measures::ProbeStatus::ReadFailure) {
          self->inputReadError = true;
        } else if (TableColumnLayout::shouldUseMeasuredPlan(measure)) {
          const uint8_t cellPadding = TableColumnLayout::hasDenseNumericColumns(measure) ? 2 : TABLE_CELL_PADDING;
          columnPlan = TableColumnLayout::proportionalPlan(measure, width, cellPadding);
        }
        if (self->inputReadError) {
          LOG_ERR("EHP", "Table lookahead read failed after %u bytes", measure.bytesScanned);
        } else if (measure.status == TableColumnLayout::Measures::ProbeStatus::Accepted) {
          LOG_DBG("EHP", "Table column probe accepted: bytes=%u words=%u numeric=%u plan=%u padding=%u",
                  measure.bytesScanned, measure.wordsScanned, measure.numericWordCount, columnPlan.count,
                  columnPlan.cellPadding);
          if (columnPlan.count) {
            LOG_DBG("EHP", "Table intrinsic columns: count=%u first=%u width=%u", columnPlan.count, columnPlan.ends[0],
                    width);
          }
        } else {
          LOG_DBG("EHP", "Table column probe rejected: status=%u bytes=%u words=%u",
                  static_cast<unsigned>(measure.status), measure.bytesScanned, measure.wordsScanned);
        }
      } else if (opening >= 0) {
        self->inputReadError = true;
        LOG_ERR("EHP", "Table lookahead could not seek to source offset %lld", static_cast<long long>(opening));
      }
      // Expat owns its input buffer. Restore only the stream cursor so the
      // next iteration resumes after it, even when lookahead was rejected.
      if (!self->parseFile_.seek(resume)) {
        self->parseFile_.close();
        self->parseFileOffset_ = resume;
      }
    }
    if (self->inputReadError) {
      if (self->activeParser) XML_StopParser(self->activeParser, XML_FALSE);
      return;
    }

    if (useCompact) {
      const uint16_t lineHeight =
          static_cast<uint16_t>(self->renderer.getLineHeight(self->fontId) * self->lineCompression);
      const uint8_t cellPadding = TableColumnLayout::plannedCellPadding(columnPlan, TABLE_CELL_PADDING);
      self->currentCompactTable = makeUniqueNoThrow<CompactTableLayout>(
          self->renderer, self->fontId, self->viewportWidth, self->viewportHeight, lineHeight, cellPadding,
          tableBlockStyle, self->characterSpacing, columnPlan);
      if (!self->currentCompactTable || !self->currentCompactTable->valid()) {
        LOG_ERR("EHP", "Failed to allocate compact table layout (free=%u, maxAlloc=%u)", heap.freeHeap,
                heap.maxAllocHeap);
        self->lowMemoryAbort = true;
        return;
      }
      self->compactTableFlattened = false;
      self->compactTableUnsupported = false;
      self->compactTableParagraphFallback = false;
      self->compactTableTopSpacingApplied = false;
      self->compactFragmentRows.clear();
      self->compactFragmentRows.reserve(PageTableFragment::MAX_SERIALIZED_ROWS);
      self->compactFragmentFootnotes.clear();
      self->compactFragmentHeight = 1;
      self->compactFragmentColumnCount = 0;
      LOG_DBG("EHP", "Compact table layout selected (free=%u, maxAlloc=%u, object=%u)", heap.freeHeap,
              heap.maxAllocHeap, static_cast<unsigned>(sizeof(CompactTableLayout)));
    } else {
      self->currentTableBuffer = makeUniqueNoThrow<BufferedTable>();
      if (!self->currentTableBuffer) {
        LOG_ERR("EHP", "Failed to buffer rich table (free=%u, maxAlloc=%u)", heap.freeHeap, heap.maxAllocHeap);
        self->lowMemoryAbort = true;
        return;
      }
      self->currentTableBuffer->blockStyle = tableBlockStyle;
      self->currentTableBuffer->columnPlan = columnPlan;
      self->currentTableBuffer->streaming = true;
      LOG_DBG("EHP", "Rich table layout selected (free=%u, maxAlloc=%u)", heap.freeHeap, heap.maxAllocHeap);
    }
    self->tableDepth += 1;
    self->tableRowIndex = 0;
    self->tableColIndex = 0;
    self->pushCssAncestor(self->depth, name, classAttr, idAttr);
    self->depth += 1;
    return;
  }

  if (self->tableDepth == 1 && strcmp(name, "tr") == 0) {
    self->tableRowIndex += 1;
    self->tableColIndex = 0;
    if (self->currentCompactTable) {
      if (!self->currentCompactTable->beginRow()) {
        LOG_ERR("EHP", "Failed to begin compact table row");
        self->lowMemoryAbort = true;
        return;
      }
    } else if (self->currentTableBuffer) {
      self->currentTableBuffer->rows.push_back({});
    }
    self->pushCssAncestor(self->depth, name, classAttr, idAttr);
    self->depth += 1;
    return;
  }

  if (self->tableDepth == 1 && (strcmp(name, "td") == 0 || strcmp(name, "th") == 0)) {
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
    }
    self->tableColIndex += 1;

    if (self->currentTableBuffer && self->currentTableBuffer->rows.empty()) {
      self->currentTableBuffer->rows.push_back({});
    }
    const char* colspan = getAttribute(atts, "colspan");
    const char* rowspan = getAttribute(atts, "rowspan");
    uint8_t parsedColSpan = 1;
    if (colspan && colspan[0] != '\0') {
      char* endPtr = nullptr;
      const long parsedValue = std::strtol(colspan, &endPtr, 10);
      if (endPtr == colspan || *endPtr != '\0' || parsedValue <= 0 || parsedValue > UINT8_MAX) {
        if (self->currentTableBuffer) {
          self->currentTableBuffer->unsupported = true;
        }
        if (self->currentCompactTable) {
          self->compactTableUnsupported = true;
          self->currentCompactTable->markUnsupported();
        }
      } else {
        parsedColSpan = static_cast<uint8_t>(parsedValue);
      }
    }
    if (self->currentTableBuffer && rowspan && strcmp(rowspan, "1") != 0) {
      self->currentTableBuffer->unsupported = true;
    }
    if (self->currentCompactTable && rowspan && strcmp(rowspan, "1") != 0) {
      self->compactTableUnsupported = true;
      self->currentCompactTable->markUnsupported();
    }
    self->currentTableCellColSpan = parsedColSpan;
    self->currentTableCellVisibleOffset = self->visibleTextOffset;

    auto tableCellBlockStyle = BlockStyle();
    tableCellBlockStyle.textAlignDefined = true;
    // Default table cells to left alignment so narrow columns don't inherit paragraph
    // justification or other reader-wide alignment settings that damage readability.
    tableCellBlockStyle.alignment = cssStyle.hasTextAlign() ? cssStyle.textAlign : CssTextAlign::Left;
    // Cell paragraphs are transparent wrappers. Mark the indent explicitly so the
    // generic three-space paragraph fallback does not indent every table cell.
    tableCellBlockStyle.textIndentDefined = true;
    tableCellBlockStyle.textIndent = 0;
    if (cssStyle.hasDirection()) {
      tableCellBlockStyle.isRtl = cssStyle.direction == CssTextDirection::Rtl;
      tableCellBlockStyle.directionDefined = true;
    }
    self->currentTableCellIsHeader = strcmp(name, "th") == 0;
    {
      StyleStackEntry cellStyle;
      cellStyle.depth = self->depth;
      if (self->currentTableCellIsHeader) {
        cellStyle.hasBold = true;
        cellStyle.bold = true;
      }
      ChapterHtmlSlimParser::applyDirectionToEntry(cellStyle, cssStyle);
      cellStyle.setsParagraphDirection = true;
      ChapterHtmlSlimParser::applyInheritedTextStyle(cellStyle, cssStyle);
      if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
        self->inlineStyleBuf_[self->inlineStyleCount_++] = cellStyle;
      } else {
        LOG_ERR("EHP", "inline style stack overflow (table cell)");
      }
      self->updateEffectiveInlineStyle();
    }
    if (self->currentCompactTable) {
      if (!self->currentCompactTable->beginCell(self->currentTableCellIsHeader, parsedColSpan,
                                                self->currentTableCellVisibleOffset, tableCellBlockStyle)) {
        // The next cell was not captured. Drain the prefix and preserve the
        // rest through the normal paragraph layout path.
        if (!self->startCompactTableParagraphFallback(tableCellBlockStyle)) return;
      } else {
        self->currentTextBlock.reset();
        self->currentTextRunBytes = 0;
        self->pendingFootnotes.clear();
      }
    } else {
      self->startNewTextBlock(tableCellBlockStyle);
    }

    self->pushCssAncestor(self->depth, name, classAttr, idAttr);
    self->depth += 1;
    return;
  }

  if (self->tableDepth == 1 && strcmp(name, "caption") != 0 &&
      (matches(name, HEADER_TAGS, std::size(HEADER_TAGS)) || matches(name, BLOCK_TAGS, std::size(BLOCK_TAGS)))) {
    // Treat block/header tags inside a table cell as transparent wrappers around the
    // cell's text content instead of forcing the whole table back to paragraph mode.
    // This covers common EPUB patterns like <td><p>...</p></td> and
    // <td><h4><em>...</em></h4></td> while still keeping one buffered cell.
    if (strcmp(name, "br") == 0 && self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = false;
    }
    if (strcmp(name, "br") != 0) {
      self->pushBlockFontStyle(cssStyle);
      self->updateEffectiveInlineStyle();
    }
    self->pushCssAncestor(self->depth, name, classAttr, idAttr);
    self->depth += 1;
    return;
  }

  if (self->tableDepth == 1 && matches(name, IMAGE_TAGS, std::size(IMAGE_TAGS))) {
    if (self->currentTableBuffer) {
      self->currentTableBuffer->unsupported = true;
    }
    if (self->currentCompactTable) {
      self->compactTableUnsupported = true;
      self->currentCompactTable->markUnsupported();
    }
    const char* altAttr = getAttribute(atts, "alt");
    if (altAttr && altAttr[0] != '\0') {
      self->characterData(userData, altAttr, strlen(altAttr));
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }
      self->nextWordContinues = false;
    }
    self->skipCurrentElement();
    return;
  }

  if (self->tableDepth == 1 && strcmp(name, "hr") == 0) {
    if (self->currentTableBuffer) {
      self->currentTableBuffer->unsupported = true;
    }
    if (self->currentCompactTable) {
      self->compactTableUnsupported = true;
      self->currentCompactTable->markUnsupported();
    }
    self->pushCssAncestor(self->depth, name, classAttr, idAttr);
    self->depth += 1;
    return;
  }

  if (matches(name, IMAGE_TAGS, std::size(IMAGE_TAGS))) {
    std::string src;
    std::string alt;
    if (atts != nullptr) {
      bool amznM8Removed = false;
      for (int i = 0; atts[i]; i += 2) {
        if (strcmp(atts[i], "src") == 0) {
          src = atts[i + 1];
        } else if (src.empty() && (strcmp(atts[i], "href") == 0 || strcmp(atts[i], "xlink:href") == 0)) {
          src = atts[i + 1];
        } else if (strcmp(atts[i], "alt") == 0) {
          alt = atts[i + 1];
        } else if (strncmp(atts[i], "data-AmznRemoved-M8", 19) == 0) {
          amznM8Removed = true;
        }
      }
      // Skip low-res Kindle fallback images (not intended for modern readers)
      if (amznM8Removed) {
        LOG_DBG("EHP", "Skipping Kindle M8 low-res fallback image");
        self->skipCurrentElement();
        return;
      }

      const size_t fragmentPos = src.find('#');
      if (fragmentPos != std::string::npos) {
        src.resize(fragmentPos);
      }

      // imageRendering: 0=display, 1=placeholder (alt text only), 2=suppress entirely
      if (self->imageRendering == 2) {
        self->skipCurrentElement();
        return;
      }

      // Skip hidden images and retain explicit block placement in all render modes.
      bool displayBlockImage = false;
      bool displayInlineImage = false;
      if (self->cssParser) {
        CssStyle imgDisplayStyle = self->usesSimpleCssLookup()
                                       ? self->cssParser->resolveStyle("img", classAttr)
                                       : self->cssParser->resolveStyle("img", classAttr, self->ancestorStack_);
        if (!styleAttr.empty()) {
          imgDisplayStyle.applyOver(CssParser::parseInlineStyle(styleAttr));
        }
        if (imgDisplayStyle.hasDisplay() && imgDisplayStyle.display == CssDisplay::None) {
          self->skipCurrentElement();
          return;
        }
        displayBlockImage = imgDisplayStyle.hasDisplay() && imgDisplayStyle.display != CssDisplay::Inline;
        displayInlineImage = imgDisplayStyle.hasDisplay() && imgDisplayStyle.display == CssDisplay::Inline;
      }

      if (!src.empty() && self->imageRendering != 1) {
        const std::string resolvedPath = FsHelpers::normalisePath(FsHelpers::decodeUriEscapes(self->contentBase + src));
        if (isSvgImagePath(resolvedPath)) {
          LOG_DBG("EHP", "Skipping unsupported SVG image: %s", resolvedPath.c_str());
          self->skipCurrentElement();
          return;
        }

        uint16_t optimizerWidth = 0;
        uint16_t optimizerHeight = 0;
        const bool dimensionsFromOptimizer =
            self->epub->getOptimizerImageDimensions(resolvedPath, optimizerWidth, optimizerHeight);

        {
          const auto releaseHeapBefore = MemoryBudget::snapshot();
          if (!dimensionsFromOptimizer &&
              MemoryBudget::shouldReleaseSdFontCachesForEpubInlineImage(releaseHeapBefore) &&
              self->renderer.releaseSdCardFontForLowMemory(self->fontId, /*preserveAdvanceTable=*/true)) {
            const auto releaseHeapAfter = MemoryBudget::snapshot();
            LOG_DBG("EHP", "Released SD font caches before image extraction: free=%u->%u maxAlloc=%u->%u src=%s",
                    releaseHeapBefore.freeHeap, releaseHeapAfter.freeHeap, releaseHeapBefore.maxAllocHeap,
                    releaseHeapAfter.maxAllocHeap, src.c_str());
          }

          if (self->lowMemoryImageFallback) {
            self->skipCurrentElement();
            return;
          } else {
            if (ImageDecoderFactory::isFormatSupported(resolvedPath)) {
              // Optimizer PXC files render without a decoder. Ordinary images
              // retain the existing guard before any fallback extraction.
              if (dimensionsFromOptimizer) {
                if (!MemoryBudget::hasHeapForOptimizerPxcImage("EHP", src.c_str())) {
                  self->lowMemoryImageFallback = true;
                  self->skipCurrentElement();
                  return;
                }
              } else if (!MemoryBudget::hasHeapForEpubInlineImage("EHP", src.c_str())) {
                self->lowMemoryImageFallback = true;
                self->skipCurrentElement();
                return;
              }

              // Create a unique filename for the cached image
              std::string ext;
              size_t extPos = resolvedPath.rfind('.');
              if (extPos != std::string::npos) {
                ext = resolvedPath.substr(extPos);
              }
              std::string cachedImagePath = self->imageBasePath + std::to_string(self->imageCounter++) + ext;

              // Read just enough compressed data to find dimensions. The full
              // image remains inside the EPUB until its page is first rendered.
              ImageDimensions dims = {0, 0};
              if (dimensionsFromOptimizer) {
                dims = {static_cast<int16_t>(optimizerWidth), static_cast<int16_t>(optimizerHeight)};
              }
              ImageDimsProbe headerProbe;
              bool gotDimensions =
                  dimensionsFromOptimizer || (self->epub->readItemContentsToStream(resolvedPath, headerProbe, 1024,
                                                                                   Epub::StreamEarlyStop::Probe) &&
                                              headerProbe.getDimensions(dims));
              if (self->scanningRelayoutPrefix()) {
                // Known dimensions mean the normal renderer consumes no text.
                // Never borrow the displayed frame or extract an image just to
                // decide whether an unusual or unreadable header needs a label.
                if (!gotDimensions) {
                  LOG_DBG("EHP", "Relayout needs exact image fallback after inconclusive header");
                  self->relayoutPreviewInvalid = true;
                  XML_StopParser(self->activeParser, XML_FALSE);
                  return;
                }
                self->skipCurrentElement();
                return;
              }
              if (!gotDimensions) {
                // A deflated header needs a 32 KiB inflate window even when
                // image admission passed. Retry using the existing framebuffer.
                GfxRenderer::FrameBufferLoan probeLoan(self->renderer);
                ImageDimsProbe retryProbe;
                gotDimensions = self->epub->readItemContentsToStream(resolvedPath, retryProbe, 1024,
                                                                     Epub::StreamEarlyStop::Probe) &&
                                retryProbe.getDimensions(dims);
              }
              std::string sourcePath;
              bool extracted = false;
              if (!gotDimensions) {
                GfxRenderer::FrameBufferLoan extractLoan(self->renderer);
                extracted = self->epub->extractItemToFile(resolvedPath, cachedImagePath);
              }
              if (gotDimensions) {
                sourcePath = resolvedPath;
              } else if (extracted) {
                // Unusual headers fall back to the existing full-file decoder.
                // Retry only if needed to tolerate slow SD-card sync.
                ImageToFramebufferDecoder* decoder = ImageDecoderFactory::getDecoder(cachedImagePath);
                for (int attempt = 0; attempt < 3 && !gotDimensions; attempt++) {
                  if (attempt > 0) {
                    delay(50);
                  }
                  gotDimensions = decoder && decoder->getDimensions(cachedImagePath, dims);
                }
              }

              if (gotDimensions) {
                int displayWidth = 0;
                int displayHeight = 0;
                const float emSize = static_cast<float>(self->renderer.getFontAscenderSize(self->fontId));
                CssStyle imgStyle;
                if (!self->isLightMode()) {
                  imgStyle = self->cssParser
                                 ? (self->usesSimpleCssLookup()
                                        ? self->cssParser->resolveStyle("img", classAttr)
                                        : self->cssParser->resolveStyle("img", classAttr, self->ancestorStack_))
                                 : CssStyle{};
                  // Merge inline style (e.g. style="height: 2em") so it overrides stylesheet rules
                  if (!styleAttr.empty()) {
                    imgStyle.applyOver(CssParser::parseInlineStyle(styleAttr));
                  }
                }
                const bool validImageDimensions = dims.width > 0 && dims.height > 0;
                const bool hasCssHeight = validImageDimensions && imgStyle.hasImageHeight();
                const bool hasCssWidth = validImageDimensions && imgStyle.hasImageWidth();
                const auto blockWidth =
                    self->blockStyleCount_ ? self->imageContainerWidths_[self->blockStyleCount_ - 1] : 0;
                int containerWidth = blockWidth ? blockWidth : self->viewportWidth;
                if (self->currentTextBlock) {
                  const int inset = self->currentTextBlock->getBlockStyle().totalHorizontalInset();
                  if (inset > 0 && inset < self->viewportWidth) {
                    containerWidth = std::min(containerWidth, self->viewportWidth - inset);
                  }
                }

                if (hasCssHeight || hasCssWidth) {
                  const auto resolveImageDimension = [&](const CssLength& length, const int percentBase) {
                    const float pixels =
                        length.toImagePixels(emSize, percentBase, self->viewportWidth, self->viewportHeight);
                    // Very large publisher lengths must still fit before the image is fit to the page.
                    constexpr float maxDimension = static_cast<float>(std::numeric_limits<int>::max() / 2);
                    return static_cast<int>(std::clamp(pixels + 0.5f, 1.0f, maxDimension));
                  };
                  if (hasCssHeight) displayHeight = resolveImageDimension(imgStyle.imageHeight, self->viewportHeight);
                  if (hasCssWidth) displayWidth = resolveImageDimension(imgStyle.imageWidth, containerWidth);
                }

                if (hasCssHeight && hasCssWidth) {
                  // Treat both CSS dimensions as a box, not as a stretch target.
                  // Cover rules can otherwise add a height to width-only chapter art.
                  displayWidth = std::min(displayWidth, containerWidth);
                  displayHeight = std::min<int>(displayHeight, self->viewportHeight);
                  if (static_cast<int64_t>(displayWidth) * dims.height <=
                      static_cast<int64_t>(displayHeight) * dims.width) {
                    displayHeight = std::max(
                        1, static_cast<int>((static_cast<int64_t>(displayWidth) * dims.height + dims.width / 2) /
                                            dims.width));
                  } else {
                    displayWidth = std::max(
                        1, static_cast<int>((static_cast<int64_t>(displayHeight) * dims.width + dims.height / 2) /
                                            dims.height));
                  }
                } else if (hasCssHeight) {
                  // Use CSS height (resolve % against viewport height) and derive width from aspect ratio
                  displayHeight = std::min<int>(displayHeight, self->viewportHeight);
                  displayWidth =
                      static_cast<int>(displayHeight * (static_cast<float>(dims.width) / dims.height) + 0.5f);
                  if (displayWidth > containerWidth) {
                    displayWidth = containerWidth;
                    // Rescale height to preserve aspect ratio when width is clamped
                    displayHeight =
                        static_cast<int>(displayWidth * (static_cast<float>(dims.height) / dims.width) + 0.5f);
                    if (displayHeight < 1) displayHeight = 1;
                  }
                  if (displayWidth < 1) displayWidth = 1;
                } else if (hasCssWidth) {
                  // Use CSS width (resolve % against container width) and derive height from aspect ratio
                  displayWidth = std::min(displayWidth, containerWidth);
                  displayHeight =
                      static_cast<int>(displayWidth * (static_cast<float>(dims.height) / dims.width) + 0.5f);
                  if (displayHeight > self->viewportHeight) {
                    displayHeight = self->viewportHeight;
                    // Rescale width to preserve aspect ratio when height is clamped
                    displayWidth =
                        static_cast<int>(displayHeight * (static_cast<float>(dims.width) / dims.height) + 0.5f);
                    if (displayWidth < 1) displayWidth = 1;
                  }
                  if (displayHeight < 1) displayHeight = 1;
                } else {
                  // Scale to fit container while preserving aspect ratio
                  int maxWidth = containerWidth;
                  int maxHeight = self->viewportHeight;
                  float scaleX = (dims.width > maxWidth) ? (float)maxWidth / dims.width : 1.0f;
                  float scaleY = (dims.height > maxHeight) ? (float)maxHeight / dims.height : 1.0f;
                  float scale = (scaleX < scaleY) ? scaleX : scaleY;
                  if (scale > 1.0f) scale = 1.0f;

                  displayWidth = (int)(dims.width * scale);
                  displayHeight = (int)(dims.height * scale);
                }

                if ((!dimensionsFromOptimizer &&
                     !MemoryBudget::hasHeapForEpubInlineImage("EHP", cachedImagePath.c_str())) ||
                    (dimensionsFromOptimizer &&
                     !MemoryBudget::hasHeapForOptimizerPxcImage("EHP", cachedImagePath.c_str()))) {
                  self->lowMemoryImageFallback = true;
                  if (sourcePath.empty()) Storage.remove(cachedImagePath.c_str());
                  self->skipCurrentElement();
                  return;
                }

                // Small images participate in the text line's width and height.
                // Full-width art and explicit block images retain the existing
                // centered, page-breaking placement below.
                const uint8_t imageLinkId = self->insideFootnoteLink ? self->currentFootnote.linkId : 0;
                if (imageLinkId && !self->currentFootnote.number[0]) {
                  const char* label = alt.empty() ? self->currentFootnote.href : alt.c_str();
                  snprintf(self->currentFootnote.number, sizeof(self->currentFootnote.number), "%s", label);
                  self->currentFootnoteLinkTextLen = strlen(self->currentFootnote.number);
                }
                const bool inlineImage =
                    self->currentTextBlock && self->tableDepth == 0 && !self->inRuby && displayWidth > 0 &&
                    displayHeight > 0 && displayWidth < containerWidth && displayHeight <= self->viewportHeight / 2 &&
                    !imgStyle.floatLeft && self->dropCap.length == 0 && self->dropCap.spanDepth < 0 &&
                    (displayInlineImage || (imgStyle.hasDisplay() && imgStyle.display == CssDisplay::Inline) ||
                     displayHeight <= self->effectiveLineHeight() * 2) &&
                    !displayBlockImage && !(imgStyle.hasDisplay() && imgStyle.display != CssDisplay::Inline);
                if (inlineImage) {
                  const bool attachToPrevious = self->partWordBufferIndex > 0 || self->nextWordContinues;
                  if (self->partWordBufferIndex > 0) self->flushPartWordBuffer();
                  auto imageBlock = makeUniqueNoThrow<ImageBlock>(std::move(cachedImagePath), std::move(sourcePath),
                                                                  displayWidth, displayHeight);
                  if (!imageBlock) {
                    LOG_ERR("EHP", "Failed to create inline ImageBlock");
                    self->lowMemoryAbort = true;
                    return;
                  }
                  const uint16_t imageId = self->nextInlineImageId++;
                  self->pendingInlineImages.push_back({imageId, imageLinkId, std::move(imageBlock)});
                  self->currentTextBlock->addInlineImage(imageId, static_cast<uint16_t>(displayWidth),
                                                         static_cast<uint16_t>(displayHeight), attachToPrevious,
                                                         self->visibleTextOffset, self->referenceTextOffset);
                  self->nextWordContinues = true;
                  // An icon-only run has no characterData callback to trigger
                  // the usual bounded paragraph flush. Seal the current line
                  // after this many tiny images so C3 memory stays bounded.
                  const bool flushImageLine = self->pendingInlineImages.size() >= MAX_PENDING_INLINE_IMAGES;
                  self->flushLongTextRunIfNeeded(flushImageLine);
                  if (self->pendingInlineImages.size() >= MAX_PENDING_INLINE_IMAGES) {
                    self->flushLongTextRunIfNeeded(true, true);
                  }
                  if (self->lowMemoryAbort) return;
                  self->pushCssAncestor(self->depth, name, classAttr, idAttr);
                  self->depth += 1;
                  return;
                }

                // Flush any pending text block so it appears before the image
                if (self->partWordBufferIndex > 0) {
                  self->flushPartWordBuffer();
                }
                bool openerNumberPrecededImage = false;
                if (self->currentTextBlock && !self->currentTextBlock->isEmpty()) {
                  const BlockStyle parentBlockStyle = self->currentTextBlock->getBlockStyle();
                  self->startNewTextBlock(parentBlockStyle);
                  // The block synthesized above copies the heading style. Inside a chapter opener that
                  // style still carries the heading's drop margin (the large gap that pushes "Chapter N"
                  // down the page), which was already spent positioning the number. Remember that so it
                  // is not re-applied a second time as the ornament's top gap.
                  openerNumberPrecededImage = self->headingOpenerActive;
                }

                int16_t imageMarginTop = 0;
                int16_t imageMarginBottom = 0;
                if (self->currentTextBlock && self->currentTextBlock->isEmpty()) {
                  const auto& bs = self->currentTextBlock->getBlockStyle();
                  imageMarginTop = openerNumberPrecededImage ? 0 : bs.topInset();
                  if (self->blockStyleCount_ > 1) {
                    imageMarginBottom = self->blockStyleBuf_[self->blockStyleCount_ - 1].bottomInset();
                  }
                }

                // Keep a chapter number with its first ornament, but let later heading images continue on the
                // next page instead of overflowing the viewport (including the reserved status-bar area).
                const bool keepFirstOpenerImageWithHeading =
                    self->headingOpenerActive && (!self->currentPage || !self->currentPage->hasImages()) &&
                    std::max<int>(self->currentPageNextY, self->previousLineGlyphBottom()) + displayHeight <=
                        self->viewportHeight;
                if (!keepFirstOpenerImageWithHeading && self->currentPage && !self->currentPage->elements.empty() &&
                    (std::max<int>(self->currentPageNextY + imageMarginTop, self->previousLineGlyphBottom()) +
                         displayHeight + imageMarginBottom >
                     self->viewportHeight)) {
                  self->completeCurrentPage(/*allowAutoFit=*/true);
                  self->completedPageCount++;
                  self->stopPreviewIfPageLimitReached();
                  if (self->previewStopRequested) {
                    return;
                  }
                  if (!self->startNewPage("image page break")) {
                    return;
                  }
                } else if (!self->currentPage) {
                  if (!self->startNewPage("image page")) {
                    return;
                  }
                }

                // A viewport-height image leaves no room for a container top
                // margin, including after the page break above starts a fresh page.
                // Keep the placement inside the renderable viewport.
                imageMarginTop =
                    std::max<int>(imageMarginTop, self->previousLineGlyphBottom() - self->currentPageNextY);
                if (self->currentPageNextY + imageMarginTop + displayHeight > self->viewportHeight) {
                  const int remainingTopMargin = self->viewportHeight - displayHeight - self->currentPageNextY;
                  imageMarginTop = static_cast<int16_t>(std::max(0, remainingTopMargin));
                }
                self->currentPageNextY += imageMarginTop;
                self->attachPendingPublisherPageMarkers(self->currentPageNextY);

                // Create ImageBlock and add to page
                auto imageBlock = makeUniqueNoThrow<ImageBlock>(std::move(cachedImagePath), std::move(sourcePath),
                                                                displayWidth, displayHeight);
                if (!imageBlock) {
                  LOG_ERR("EHP", "Failed to create ImageBlock");
                  self->lowMemoryAbort = true;
                  return;
                }
                int xPos = (self->viewportWidth - displayWidth) / 2;
                auto pageImage = makeUniqueNoThrow<PageImage>(std::move(imageBlock), xPos, self->currentPageNextY,
                                                              false, imageLinkId);
                if (!pageImage) {
                  LOG_ERR("EHP", "Failed to create PageImage");
                  self->lowMemoryAbort = true;
                  return;
                }
                self->currentPage->elements.push_back(std::move(pageImage));
                if (imageLinkId)
                  self->currentPage->addFootnote(self->currentFootnote.number, self->currentFootnote.href, imageLinkId);
                self->setCurrentPageVisibleOffset(self->visibleTextOffset);
                self->markCurrentPageFromCurrentElement();
                self->noteContent(self->currentPageNextY, self->currentPageNextY + displayHeight);
                self->currentPageNextY += displayHeight;  // The container spends its bottom inset when it closes.

                if (self->currentTextBlock && self->currentTextBlock->isEmpty()) {
                  BlockStyle afterImageStyle =
                      self->blockStyleBuf_[self->blockStyleCount_ - 1].withoutTop().withoutBottom();
                  if (self->headingOpenerActive) {
                    // The title run trailing the ornament copies the heading style too and would inherit
                    // the same drop margin, stacking a second heading-sized gap under the image. Replace
                    // it with a modest half-line gap so the title sits just below the ornament instead.
                    afterImageStyle.marginTop = static_cast<int16_t>(self->effectiveLineHeight() / 2);
                    afterImageStyle.paddingTop = 0;
                  }
                  self->currentTextBlock->setBlockStyle(afterImageStyle);
                  self->emptyTextBlockAfterImage = true;
                }

                self->pushCssAncestor(self->depth, name, classAttr, idAttr);
                self->depth += 1;
                return;
              } else {
                Storage.remove(cachedImagePath.c_str());
                const uint32_t postFailureFreeHeap = ESP.getFreeHeap();
                const uint32_t postFailureMaxAllocHeap = ESP.getMaxAllocHeap();
                if (!self->lowMemoryImageFallback &&
                    !MemoryBudget::hasHeapForEpubInlineImage("EHP", cachedImagePath.c_str())) {
                  self->lowMemoryImageFallback = true;
                  LOG_ERR("EHP", "Disabling remaining image extraction after failure (%u free, %u max alloc)",
                          postFailureFreeHeap, postFailureMaxAllocHeap);
                }
                LOG_ERR("EHP", "Failed to get image dimensions");
              }
            }  // isFormatSupported
          }
        }
      }

      // Fallback to alt text if image processing fails
      if (!alt.empty()) {
        alt = "[Image: " + alt + "]";
        if (self->scanningRelayoutPrefix()) {
          self->characterData(userData, alt.c_str(), alt.length());
          self->skipCurrentElement();
          return;
        }
        self->startNewTextBlock(self->blockStyleBuf_[self->blockStyleCount_ - 1]
                                    .getCombinedBlockStyle(centeredBlockStyle, BlockStyle::CombineAxis::Horizontal)
                                    .withoutBottom());
        self->italicUntilDepth = std::min(self->italicUntilDepth, self->depth);
        self->pushCssAncestor(self->depth, name, classAttr, idAttr);
        self->depth += 1;
        self->characterData(userData, alt.c_str(), alt.length());
        self->skipDescendantsOfCurrentElement();
        return;
      }

      // No alt text, skip
      self->skipCurrentElement();
      return;
    }
  }

  // Ruby tag handling
  if (strcmp(name, "ruby") == 0) {
    // <ruby> is an inline element: a base that follows text with no whitespace between them
    // continues the same visual word, exactly like <b>/<i> handling in endElement().
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = true;
    }
    self->inRuby = true;
    self->rubyStartWordIndex = self->currentTextBlock ? static_cast<int>(self->currentTextBlock->size()) : 0;
    if (self->currentTextBlock) {
      self->currentTextBlock->ensureRubyCapacity();
    }
    self->rubyTextBuffer.clear();
    self->depth += 1;
    return;
  }
  if (strcmp(name, "rt") == 0) {
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
    }
    self->collectingRubyText = true;
    self->depth += 1;
    return;
  }

  if (matches(name, SKIP_TAGS, std::size(SKIP_TAGS))) {
    // start skip
    self->skipCurrentElement();
    return;
  }

  // Detect internal <a href="..."> links (footnotes, cross-references)
  // Note: <aside epub:type="footnote"> elements are rendered as normal content
  // without special handling. Links pointing to them are collected as footnotes.
  if (strcmp(name, "a") == 0) {
    const char* href = getAttribute(atts, "href");

    bool isInternalLink = isInternalEpubLink(href);

    // Special case: javascript:void(0) links with data attributes
    // Example: <a href="javascript:void(0)"
    // data-xyz="{&quot;name&quot;:&quot;OPS/ch2.xhtml&quot;,&quot;frag&quot;:&quot;id46&quot;}">
    if (href && strncmp(href, "javascript:", 11) == 0) {
      isInternalLink = false;
      // TODO: Parse data-* attributes to extract actual href
    }

    if (isInternalLink) {
      // Flush buffer before style change
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
        self->nextWordContinues = true;
      }
      self->insideFootnoteLink = true;
      self->footnoteLinkDepth = self->depth;
      strncpy(self->currentFootnote.href, href, sizeof(self->currentFootnote.href) - 1);
      self->currentFootnote.href[sizeof(self->currentFootnote.href) - 1] = '\0';
      self->currentFootnote.number[0] = '\0';
      self->currentFootnote.linkId = self->nextFootnoteLinkId;
      self->nextFootnoteLinkId = static_cast<uint8_t>((self->nextFootnoteLinkId % 63) + 1);
      self->currentFootnoteLinkTextLen = 0;

      // Apply underline style to visually indicate the link
      self->underlineUntilDepth = std::min(self->underlineUntilDepth, self->depth);
      StyleStackEntry entry;
      entry.depth = self->depth;
      entry.hasUnderline = true;
      entry.underline = true;
      applyDirectionToEntry(entry, cssStyle);
      self->applyInlineFontSize(entry, cssStyle, name);
      applyInheritedTextStyle(entry, cssStyle);
      applyVerticalAlignToEntry(entry, cssStyle);
      if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
        self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
      } else {
        LOG_ERR("EHP", "inline style stack overflow (anchor)");
      }
      self->updateEffectiveInlineStyle();

      // Skip CSS resolution — we already handled styling for this <a> tag
      self->pushCssAncestor(self->depth, name, classAttr, idAttr);
      self->depth += 1;
      return;
    }
  }

  const bool blockSpan = strcmp(name, "span") == 0 && self->embeddedStyle && !self->isLightMode() &&
                         !self->tableDepth && cssStyle.hasDisplay() && cssStyle.display == CssDisplay::Block;
  const CssTextAlign requestedAlign = static_cast<CssTextAlign>(self->paragraphAlignment);
  const bool preferProseAlignment = self->embeddedStyle && requestedAlign != CssTextAlign::None;
  const bool semanticNonProse =
      preferProseAlignment &&
      (attributeContainsToken(epubTypeAttr, "verse") || attributeContainsToken(epubTypeAttr, "subtitle") ||
       attributeContainsToken(epubTypeAttr, "epigraph") || attributeContainsToken(epubTypeAttr, "footnote") ||
       attributeContainsToken(epubTypeAttr, "endnote") || attributeContainsToken(roleAttr, "heading") ||
       attributeContainsToken(roleAttr, "doc-subtitle") || attributeContainsToken(roleAttr, "doc-epigraph") ||
       attributeContainsToken(roleAttr, "doc-footnote") || attributeContainsToken(roleAttr, "doc-endnote"));
  // These tags are normally transparent. Create a block when a caption has
  // its own alignment, or an aside is explicitly marked as non-prose.
  const bool alignedFigcaption = preferProseAlignment && strcmp(name, "figcaption") == 0 && cssStyle.hasTextAlign();
  const bool semanticAside = semanticNonProse && strcmp(name, "aside") == 0;
  const bool blockElement = blockSpan || alignedFigcaption || semanticAside || isHeaderOrBlock(name);
  BlockStyle fontStyle;
  const bool normalizedBodyFont = self->applyBlockFontSize(cssStyle, name, fontStyle);
  const int blockFontId = self->renderer.getFontIdForSize(self->fontId, fontStyle.fontSize);
  const float emSize = static_cast<float>(self->renderer.getFontAscenderSize(blockFontId));

  auto userAlignmentBlockStyle = BlockStyle::fromCssStyle(cssStyle, emSize, requestedAlign, self->viewportWidth);
  userAlignmentBlockStyle.fontSize = fontStyle.fontSize;
  userAlignmentBlockStyle.fontScale = fontStyle.fontScale;
  if ((strcmp(name, "html") == 0 || strcmp(name, "body") == 0) && fontStyle.fontSize) {
    self->blockStyleBuf_[0].fontSize = fontStyle.fontSize;
    self->blockStyleBuf_[0].fontScale = fontStyle.fontScale;
    if (self->currentTextBlock && self->currentTextBlock->isEmpty()) {
      auto style = self->currentTextBlock->getBlockStyle();
      style.fontSize = fontStyle.fontSize;
      style.fontScale = fontStyle.fontScale;
      self->currentTextBlock->setBlockStyle(style);
    }
  }

  if (!self->embeddedStyle || requestedAlign != CssTextAlign::None) {
    userAlignmentBlockStyle.textAlignDefined = true;
    userAlignmentBlockStyle.alignment = requestedAlign == CssTextAlign::None ? CssTextAlign::Justify : requestedAlign;
  }

  const auto& parentStyle = self->blockStyleBuf_[self->blockStyleCount_ - 1];
  if (preferProseAlignment && blockElement) {
    const bool rtl = cssStyle.hasDirection()        ? cssStyle.direction == CssTextDirection::Rtl
                     : parentStyle.directionDefined ? parentStyle.isRtl
                                                    : self->effectiveDirection == CssTextDirection::Rtl;
    const CssTextAlign proseStart = rtl ? CssTextAlign::Right : CssTextAlign::Left;
    // An explicitly centered or trailing-edge block is often a subtitle,
    // caption or poem written as a plain p/div. Leave it alone, but do not let
    // a rule on transparent html/body disable the override for the whole book.
    const bool styledBlock =
        cssStyle.hasTextAlign() && cssStyle.textAlign != CssTextAlign::Justify && cssStyle.textAlign != proseStart;
    const bool nonProseBlock = strcmp(name, "figure") == 0 || strcmp(name, "caption") == 0 || alignedFigcaption ||
                               strcmp(name, "hgroup") == 0 || strcmp(name, "blockquote") == 0 || preformattedTag ||
                               strcmp(name, "ul") == 0 || strcmp(name, "ol") == 0 || strcmp(name, "li") == 0 ||
                               (cssStyle.hasWhiteSpace() && cssStyle.preserveWhitespace) || semanticNonProse;
    if (nonProseBlock || styledBlock || parentStyle.keepPublisherAlignment) {
      userAlignmentBlockStyle.keepPublisherAlignment = true;
      userAlignmentBlockStyle.alignment = cssStyle.hasTextAlign() ? cssStyle.textAlign
                                          : parentStyle.publisherAlignment != CssTextAlign::None
                                              ? parentStyle.publisherAlignment
                                          : preformattedTag && cssStyle.preserveWhitespace ? proseStart
                                                                                           : CssTextAlign::Justify;
    }
  }

  if (strcmp(name, "hgroup") == 0) {
    self->headingGroupDepth = self->depth;
  } else if (self->embeddedStyle && !preferProseAlignment && self->headingGroupDepth >= 0 &&
             self->depth == self->headingGroupDepth + 1 && strcmp(name, "p") == 0 && !cssStyle.hasTextAlign() &&
             parentStyle.publisherAlignment != CssTextAlign::None) {
    // Keep the existing inherited alignment of Book's Style subtitles.
    userAlignmentBlockStyle.alignment = parentStyle.publisherAlignment;
    userAlignmentBlockStyle.textAlignDefined = true;
  }

  if (blockSpan && self->headingDepth >= 0) {
    userAlignmentBlockStyle.alignment =
        cssStyle.hasTextAlign() ? cssStyle.textAlign : self->blockStyleBuf_[self->blockStyleCount_ - 1].alignment;
    userAlignmentBlockStyle.textAlignDefined = true;
  }

  // Figures lay out artwork and captions, independently of the reader's prose alignment.
  if (self->embeddedStyle && strcmp(name, "figure") == 0 && cssStyle.hasTextAlign()) {
    userAlignmentBlockStyle.alignment = cssStyle.textAlign;
  }

  const bool usePublisherSpacing = self->embeddedStyle && !self->isLightMode();
  if (!usePublisherSpacing) {
    stripPublisherSpacing(userAlignmentBlockStyle);
  }

  if (preformattedTag && cssStyle.preserveWhitespace) {
    // Source spaces, rather than a reader paragraph indent, position the text.
    if (!userAlignmentBlockStyle.textIndentDefined) {
      userAlignmentBlockStyle.textIndentDefined = true;
      userAlignmentBlockStyle.textIndent = 0;
    }
    const bool publisherAlignment =
        self->embeddedStyle && (cssStyle.hasTextAlign() || parentStyle.publisherAlignment != CssTextAlign::None);
    if (!publisherAlignment && requestedAlign == CssTextAlign::None) {
      userAlignmentBlockStyle.textAlignDefined = true;
      userAlignmentBlockStyle.alignment = CssTextAlign::Left;
    }
  }

  if (strcmp(name, "blockquote") == 0) {
    // Give unstyled quotes a visible inset, without letting nested defaults eat the text column.
    const int existingInset = parentStyle.totalHorizontalInset() + userAlignmentBlockStyle.totalHorizontalInset();
    const int quoteMargin = std::clamp((self->viewportWidth / 2 - existingInset) / 2, 0, static_cast<int>(emSize));
    if (!usePublisherSpacing || !cssStyle.hasMarginLeft()) {
      userAlignmentBlockStyle.marginLeft = quoteMargin;
    }
    if (!usePublisherSpacing || !cssStyle.hasMarginRight()) {
      userAlignmentBlockStyle.marginRight = quoteMargin;
    }
  }

  // <html> and <body> are transparent to the block layout stack, but CSS
  // text-indent is inherited by descendant paragraphs. Preserve that value on
  // the root style so ordinary child-block merging applies paragraph overrides.
  if ((strcmp(name, "html") == 0 || strcmp(name, "body") == 0) && self->blockStyleCount_ > 0 &&
      userAlignmentBlockStyle.textIndentDefined) {
    auto& rootBlockStyle = self->blockStyleBuf_[0];
    rootBlockStyle.textIndent = userAlignmentBlockStyle.textIndent;
    rootBlockStyle.textIndentDefined = true;
  }

  if ((strcmp(name, "html") == 0 || strcmp(name, "body") == 0) && self->blockStyleCount_ > 0 &&
      userAlignmentBlockStyle.publisherAlignment != CssTextAlign::None) {
    self->blockStyleBuf_[0].publisherAlignment = userAlignmentBlockStyle.publisherAlignment;
  }

  if (strcmp(name, "hr") == 0) {
    if (self->isLightMode()) {
      self->skipCurrentElement();
      return;
    }
    auto hrBlockStyle = BlockStyle::fromCssStyle(cssStyle, emSize, CssTextAlign::Left, self->viewportWidth);
    if (!self->embeddedStyle || self->isLightMode()) {
      stripPublisherSpacing(hrBlockStyle);
    }
    self->emitHorizontalRule(hrBlockStyle, !cssStyle.suppressesHorizontalRule());
    self->pushCssAncestor(self->depth, name, classAttr, idAttr);
    self->depth += 1;
    return;
  }

  // Reproduce the preview's actual first paragraph, even if the scan skipped
  // a list or a hidden block. Flush the prior text exactly as for a CSS break.
  const bool reflowBreak = !self->isPreviewBuild() && self->reflowBreakParagraph &&
                           self->xpathParagraphIndex == self->reflowBreakParagraph && !strcmp(name, "p");
  const bool cssPageBreakBefore = (userAlignmentBlockStyle.pageBreakBefore || reflowBreak) && blockElement;
  if (cssPageBreakBefore && ((self->currentTextBlock && !self->currentTextBlock->isEmpty()) ||
                             (self->currentPage && !self->currentPage->elements.empty()))) {
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
    }
    if (self->currentTextBlock && !self->currentTextBlock->isEmpty()) {
      self->makePages();
    }
    if (self->lowMemoryAbort) return;
    // The old paragraph is finalized; do not charge its trailing spacing
    // again when startNewTextBlock() creates the block on the next page.
    self->currentTextBlock.reset();
    self->wordsExtractedInBlock = 0;
    if (self->currentPage && !self->currentPage->elements.empty()) {
      self->completeCurrentPage();
      self->completedPageCount++;
      self->stopPreviewIfPageLimitReached();
      if (self->previewStopRequested) {
        return;
      }
      self->currentPageNextY = 0;
    }
  }

  if (reflowBreak) self->reflowFirstPage = self->completedPageCount;

  // <br> is a line break, not a font-style container.
  if (blockElement && strcmp(name, "br") != 0) {
    // Finish the preceding word before changing block layout or inherited font styles.
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
    }
    self->pushBlockFontStyle(cssStyle);
  }

  if (matches(name, HEADER_TAGS, std::size(HEADER_TAGS))) {
    self->headingDepth = self->depth;
    self->headingOpenerActive = true;
    self->currentCssStyle = cssStyle;
    auto headerBlockStyle = BlockStyle::fromCssStyle(cssStyle, emSize, CssTextAlign::Center, self->viewportWidth);
    headerBlockStyle.fontSize = fontStyle.fontSize;
    headerBlockStyle.fontScale = fontStyle.fontScale;
    headerBlockStyle.textAlignDefined = true;
    if (self->embeddedStyle && cssStyle.hasTextAlign()) {
      headerBlockStyle.alignment = cssStyle.textAlign;
    }
    if (!self->embeddedStyle || self->isLightMode()) {
      stripPublisherSpacing(headerBlockStyle);
    }
    self->openBoxScope(headerBlockStyle, cssStyle);
    const auto accumulated = self->pushBlockStyle(headerBlockStyle, cssStyle, emSize);
    self->startNewTextBlock(accumulated.withoutBottom());
    self->boldUntilDepth = std::min(self->boldUntilDepth, self->depth);
    self->updateEffectiveInlineStyle();
  } else if (blockElement) {
    if (!blockSpan && self->headingOpenerActive) {
      self->headingOpenerActive = false;
    }
    if (strcmp(name, "br") == 0) {
      if (self->partWordBufferIndex > 0) {
        // flush word preceding <br/> to currentTextBlock before calling startNewTextBlock
        self->flushPartWordBuffer();
      }
      // A <br> after text is a line break: start the next block without the
      // container's vertical margins, which browsers do not re-apply at a
      // line break. A <br> that leaves its block empty (a consecutive or
      // standalone <br>) retains those margins and becomes a scene break.
      // Use the active stack style rather than the current block so styles
      // from a closed element cannot leak into the next paragraph.
      BlockStyle brStyle = self->blockStyleBuf_[self->blockStyleCount_ - 1];
      if (self->currentTextBlock && (!self->currentTextBlock->isEmpty() || self->wordsExtractedInBlock > 0)) {
        brStyle = brStyle.withoutTop().withoutBottom();
      }
      // Even consecutive breaks within a paragraph do not start another first line.
      brStyle.textIndentDefined = true;
      brStyle.textIndent = 0;
      brStyle.fromBrElement = true;
      self->startNewTextBlock(brStyle);
    } else {
      self->currentCssStyle = cssStyle;
      self->openBoxScope(userAlignmentBlockStyle, cssStyle);
      auto accumulated = self->pushBlockStyle(userAlignmentBlockStyle, cssStyle, emSize);
      // Apply the choice after CSS inheritance, without changing the parent style or hanging indents.
      constexpr uint8_t autoIndent = 1;
      constexpr uint8_t zeroSpaces = 2;
      const uint8_t indent = self->paragraphIndentation;
      const bool paragraph = strcmp(name, "p") == 0;
      const bool proseBlock = paragraph || strcmp(name, "div") == 0 || (blockSpan && self->headingDepth < 0);
      if (indent == autoIndent && paragraph && (!accumulated.textIndentDefined || accumulated.textIndent == 0)) {
        accumulated.textIndentDefined = true;
        accumulated.textIndent = static_cast<int16_t>(emSize);
      } else if (indent >= zeroSpaces && indent <= zeroSpaces + 5 && proseBlock &&
                 (!accumulated.textIndentDefined || accumulated.textIndent >= 0)) {
        const int space = indent == zeroSpaces ? 0 : self->renderer.getSpaceWidth(blockFontId, EpdFontFamily::REGULAR);
        accumulated.textIndentDefined = true;
        accumulated.textIndent =
            static_cast<int16_t>((indent - zeroSpaces) * (space + WordSpacing::extra(space, self->wordSpacing)));
      }
      // Common EPUB shape: <li><p>text</p></li>. Keep the first paragraph in the marker block
      // so the auto bullet does not become its own orphaned paragraph.
      const bool reuseListMarkerBlock = paragraph && self->pendingListMarkerDepth >= 0 &&
                                        self->depth == self->pendingListMarkerDepth + 1 && self->currentTextBlock &&
                                        self->currentTextBlock->size() == 1;
      if (reuseListMarkerBlock) {
        const auto mergedStyle = self->currentTextBlock->getBlockStyle().getCombinedBlockStyle(
            accumulated.withoutBottom(), BlockStyle::CombineAxis::Vertical);
        self->currentTextBlock->setBlockStyle(mergedStyle);
      } else {
        self->startNewTextBlock(accumulated.withoutBottom());
      }
      self->updateEffectiveInlineStyle();

      if (strcmp(name, "li") == 0 && !self->scanningRelayoutPrefix()) {
        bool markerAdded = false;
        if (self->listContextCount_ > 0 && self->listContexts_[self->listContextCount_ - 1].styleNone) {
          // Marker-free list item.
        } else if (self->listContextCount_ > 0 && self->listContexts_[self->listContextCount_ - 1].ordered) {
          auto& list = self->listContexts_[self->listContextCount_ - 1];
          int32_t itemValue = 0;
          if (parseListValue(getAttribute(atts, "value"), itemValue)) {
            list.nextValue = itemValue;
          }
          char marker[16];
          snprintf(marker, sizeof(marker), "%ld.", static_cast<long>(list.nextValue));
          if (list.nextValue < INT32_MAX) ++list.nextValue;
          self->currentTextBlock->addWord(marker, EpdFontFamily::REGULAR, false, false,
                                          self->honorsPublisherDecorations() && self->effectiveBackgroundBlack, 0,
                                          self->visibleTextOffset, self->referenceTextOffset, 0, false, 0, 0, false);
          markerAdded = true;
        } else {
          self->currentTextBlock->addWord("\xe2\x80\xa2", EpdFontFamily::REGULAR, false, false,
                                          self->honorsPublisherDecorations() && self->effectiveBackgroundBlack, 0,
                                          self->visibleTextOffset, self->referenceTextOffset, 0, false, 0, 0, false);
          markerAdded = true;
        }
        if (markerAdded) self->pendingListMarkerDepth = self->depth;
      } else if (strcmp(name, "ul") == 0 || strcmp(name, "ol") == 0) {
        if (self->listContextCount_ < self->listContexts_.size()) {
          auto& list = self->listContexts_[self->listContextCount_++];
          list = {};
          list.ordered = strcmp(name, "ol") == 0;
          int32_t startValue = 0;
          if (list.ordered && parseListValue(getAttribute(atts, "start"), startValue)) {
            list.nextValue = startValue;
          }
          list.styleNone = cssStyle.hasListStyleType() && cssStyle.listStyleType == CssListStyleType::None;
          list.depth = self->depth;
        } else {
          LOG_ERR("EHP", "list context stack overflow");
        }
      }
    }
  } else if (matches(name, UNDERLINE_TAGS, std::size(UNDERLINE_TAGS))) {
    // Flush buffer before style change so preceding text gets current style
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = true;
    }
    self->underlineUntilDepth = std::min(self->underlineUntilDepth, self->depth);
    // Push inline style entry for underline tag
    StyleStackEntry entry;
    entry.depth = self->depth;  // Track depth for matching pop
    entry.hasUnderline = true;
    entry.underline = true;
    if (cssStyle.hasFontWeight()) {
      entry.hasBold = true;
      entry.bold = cssStyle.fontWeight == CssFontWeight::Bold;
    }
    if (cssStyle.hasFontStyle()) {
      entry.hasItalic = true;
      entry.italic = cssStyle.fontStyle == CssFontStyle::Italic;
    }
    applyDirectionToEntry(entry, cssStyle);
    self->applyInlineFontSize(entry, cssStyle, name);
    applyInheritedTextStyle(entry, cssStyle);
    if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
      self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
    } else {
      LOG_ERR("EHP", "inline style stack overflow (underline)");
    }
    self->updateEffectiveInlineStyle();
  } else if (matches(name, STRIKETHROUGH_TAGS, std::size(STRIKETHROUGH_TAGS))) {
    // Flush buffer before style change so preceding text gets current style
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = true;
    }
    self->strikethroughUntilDepth = std::min(self->strikethroughUntilDepth, self->depth);
    // Push inline style entry for strikethrough tag
    StyleStackEntry entry;
    entry.depth = self->depth;  // Track depth for matching pop
    entry.hasStrikethrough = true;
    entry.strikethrough = true;
    if (cssStyle.hasFontWeight()) {
      entry.hasBold = true;
      entry.bold = cssStyle.fontWeight == CssFontWeight::Bold;
    }
    if (cssStyle.hasFontStyle()) {
      entry.hasItalic = true;
      entry.italic = cssStyle.fontStyle == CssFontStyle::Italic;
    }
    applyDirectionToEntry(entry, cssStyle);
    self->applyInlineFontSize(entry, cssStyle, name);
    applyInheritedTextStyle(entry, cssStyle);
    if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
      self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
    } else {
      LOG_ERR("EHP", "inline style stack overflow (strikethrough)");
    }
    self->updateEffectiveInlineStyle();
  } else if (matches(name, BOLD_TAGS, std::size(BOLD_TAGS))) {
    // Flush buffer before style change so preceding text gets current style
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = true;
    }
    self->boldUntilDepth = std::min(self->boldUntilDepth, self->depth);
    // Push inline style entry for bold tag
    StyleStackEntry entry;
    entry.depth = self->depth;  // Track depth for matching pop
    entry.hasBold = true;
    entry.bold = true;
    if (cssStyle.hasFontStyle()) {
      entry.hasItalic = true;
      entry.italic = cssStyle.fontStyle == CssFontStyle::Italic;
    }
    if (cssStyle.hasTextDecoration()) {
      entry.hasUnderline = true;
      entry.underline = (cssStyle.textDecoration & CssTextDecoration::Underline) != CssTextDecoration::None;
      entry.hasStrikethrough = true;
      entry.strikethrough = (cssStyle.textDecoration & CssTextDecoration::LineThrough) != CssTextDecoration::None;
    }
    applyDirectionToEntry(entry, cssStyle);
    self->applyInlineFontSize(entry, cssStyle, name);
    applyInheritedTextStyle(entry, cssStyle);
    if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
      self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
    } else {
      LOG_ERR("EHP", "inline style stack overflow (bold)");
    }
    self->updateEffectiveInlineStyle();
  } else if (matches(name, ITALIC_TAGS, std::size(ITALIC_TAGS))) {
    // Flush buffer before style change so preceding text gets current style
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = true;
    }
    self->italicUntilDepth = std::min(self->italicUntilDepth, self->depth);
    // Push inline style entry for italic tag
    StyleStackEntry entry;
    entry.depth = self->depth;  // Track depth for matching pop
    entry.hasItalic = true;
    entry.italic = true;
    if (cssStyle.hasFontWeight()) {
      entry.hasBold = true;
      entry.bold = cssStyle.fontWeight == CssFontWeight::Bold;
    }
    if (cssStyle.hasTextDecoration()) {
      entry.hasUnderline = true;
      entry.underline = (cssStyle.textDecoration & CssTextDecoration::Underline) != CssTextDecoration::None;
      entry.hasStrikethrough = true;
      entry.strikethrough = (cssStyle.textDecoration & CssTextDecoration::LineThrough) != CssTextDecoration::None;
    }
    applyDirectionToEntry(entry, cssStyle);
    self->applyInlineFontSize(entry, cssStyle, name);
    applyInheritedTextStyle(entry, cssStyle);
    if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
      self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
    } else {
      LOG_ERR("EHP", "inline style stack overflow (italic)");
    }
    self->updateEffectiveInlineStyle();
  } else if (strcmp(name, "sup") == 0 || strcmp(name, "sub") == 0) {
    if (self->partWordBufferIndex > 0) {
      self->flushPartWordBuffer();
      self->nextWordContinues = true;
    }
    StyleStackEntry entry;
    entry.depth = self->depth;
    if (strcmp(name, "sup") == 0) {
      entry.hasSup = true;
      entry.sup = true;
    } else {
      entry.hasSub = true;
      entry.sub = true;
    }
    ChapterHtmlSlimParser::applyDirectionToEntry(entry, cssStyle);
    ChapterHtmlSlimParser::applyInheritedTextStyle(entry, cssStyle);
    if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
      self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
    } else {
      LOG_ERR("EHP", "inline style stack overflow (sup/sub)");
    }
    self->updateEffectiveInlineStyle();
  } else if (strcmp(name, "span") == 0 || !blockElement) {
    // Handle span and other inline elements for CSS styling
    if (cssStyle.hasFontWeight() || cssStyle.hasFontStyle() || cssStyle.hasTextDecoration() ||
        cssStyle.hasBackgroundBlack() || cssStyle.hasVerticalAlign() || cssStyle.hasDirection() ||
        cssStyle.hasFontVariantCaps() || cssStyle.hasTextTransform() || cssStyle.hasWhiteSpace() ||
        cssStyle.defined.visibility || cssStyle.hasFontSize() ||
        (cssStyle.defined.fontFamily && self->publisherFamily(cssStyle.fontFamily) != self->effectiveFontFamily)) {
      // Flush buffer before style change so preceding text gets current style
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
        self->nextWordContinues = true;
      }
      StyleStackEntry entry;
      entry.depth = self->depth;  // Track depth for matching pop
      if (cssStyle.hasFontWeight()) {
        entry.hasBold = true;
        entry.bold = cssStyle.fontWeight == CssFontWeight::Bold;
      }
      if (cssStyle.hasFontStyle()) {
        entry.hasItalic = true;
        entry.italic = cssStyle.fontStyle == CssFontStyle::Italic;
      }
      if (cssStyle.hasTextDecoration()) {
        entry.hasUnderline = true;
        entry.underline = (cssStyle.textDecoration & CssTextDecoration::Underline) != CssTextDecoration::None;
        entry.hasStrikethrough = true;
        entry.strikethrough = (cssStyle.textDecoration & CssTextDecoration::LineThrough) != CssTextDecoration::None;
      }
      applyDirectionToEntry(entry, cssStyle);
      entry.setsParagraphDirection = strcmp(name, "html") == 0 || strcmp(name, "body") == 0;
      self->applyInlineFontSize(entry, cssStyle, name);
      // Body is transparent to the block stack. Direct text and inline children
      // must use the resolved size too, not multiply the original shrink again.
      if (normalizedBodyFont) {
        entry.fontSize = fontStyle.fontSize;
        entry.fontPoints = self->renderer.getFontPointSize(self->fontId) * self->bodyTextZoom;
      }
      applyInheritedTextStyle(entry, cssStyle);
      applyVerticalAlignToEntry(entry, cssStyle);
      if (self->inlineStyleCount_ < MAX_INLINE_STYLE_DEPTH) {
        self->inlineStyleBuf_[self->inlineStyleCount_++] = entry;
      } else {
        LOG_ERR("EHP", "inline style stack overflow (span/inline)");
      }
      self->updateEffectiveInlineStyle();
    }
  }

  if (!blockElement && !isTableStructuralTag(name) && !self->currentCompactTable) {
    self->queueInlinePadding(cssStyle);
  }

  if (!self->scanningRelayoutPrefix() && !self->effectiveHidden && self->embeddedStyle &&
      self->honorsPublisherDecorations() && self->tableDepth == 0 && self->currentTextBlock &&
      self->currentTextBlock->isEmpty() && self->partWordBufferIndex == 0 && self->wordsExtractedInBlock == 0 &&
      self->dropCap.length == 0) {
    if (blockElement && strcmp(name, "br") != 0 && self->cssParser) {
      const auto first = self->cssParser->resolveStyle(name, classAttr, self->ancestorStack_, idAttr, true);
      const auto lines = self->dropCapLines(first);
      if (lines) {
        self->dropCap.lines = lines;
        self->dropCap.firstLetterPending = true;
        self->dropCap.bold = first.hasFontWeight() && first.fontWeight == CssFontWeight::Bold;
        const uint32_t family = first.defined.fontFamily ? first.fontFamily : self->effectiveFontFamily;
        self->dropCap.fontFamily =
            self->publisherFonts == PublisherFonts::Off ||
                    (self->publisherFonts == PublisherFonts::Accents && family == self->bodyFontFamily)
                ? 0
                : family;
      }
    } else if (strcmp(name, "span") == 0 && self->dropCap.spanDepth < 0 && !self->dropCap.firstLetterPending) {
      // Publishers also mark opening initials with font-size alone. Keep the
      // outer capture scope when the letter is wrapped in nested styled spans.
      const auto lines = self->dropCapLines(cssStyle);
      if (lines && (self->headingDepth < 0 || cssStyle.floatLeft || cssStyle.initialLetter >= 2)) {
        self->dropCap.lines = lines;
        self->dropCap.spanDepth = self->depth;
        self->dropCap.bold = self->effectiveBold;
        self->dropCap.fontFamily = self->effectiveFontFamily;
      }
    }
  }

  // Unprocessed tag, just increasing depth and continue forward
  self->pushCssAncestor(self->depth, name, classAttr, idAttr);
  self->depth += 1;
}

void XMLCALL ChapterHtmlSlimParser::characterData(void* userData, const XML_Char* s, const int len) {
  auto* self = static_cast<ChapterHtmlSlimParser*>(userData);
  const uint32_t callbackSourceOffset = self->sourceTextOffset;
  const bool countSourceOffsets = !self->syntheticCharacterData && self->sourceExcludedUntilDepth >= self->depth;
  if (countSourceOffsets) {
    const auto* ptr = reinterpret_cast<const unsigned char*>(s);
    const auto* const end = ptr + len;
    while (ptr < end) {
      utf8NextCodepoint(&ptr);
      ++self->sourceTextOffset;
    }
  }
  if (self->relayoutSkippedRule) {
    self->relayoutPreviewInvalid = true;
    XML_StopParser(self->activeParser, XML_FALSE);
    return;
  }
  if (self->isScanningForPreviewAnchor() || self->previewStopRequested) {
    return;
  }
  if (self->shouldAbortForLowMemory("character data")) {
    return;
  }

  const bool countReferenceCharacters = self->trackReferenceCharacters && !self->syntheticCharacterData &&
                                        self->referenceExcludedUntilDepth >= self->depth;
  const bool contentIsSkipped = self->tableDepth > 1 || self->skipUntilDepth < self->depth;
  if ((contentIsSkipped || self->collectingRubyText || self->scanningRelayoutPrefix()) && countReferenceCharacters) {
    self->consumeReferenceCharacters(s, len);
  }
  if ((contentIsSkipped || self->collectingRubyText) && countSourceOffsets)
    self->recordPartWordSourceGap(self->sourceTextOffset - callbackSourceOffset);
  if (contentIsSkipped) return;
  // Keep the established visible-text progress coordinate separate: hidden
  // text and ruby annotations must not move previously saved reading positions.
  const uint32_t callbackVisibleOffset = self->visibleTextOffset;
  const bool countVisibleOffsets = !self->syntheticCharacterData && !self->collectingRubyText;
  if (countVisibleOffsets) {
    self->visibleTextOffset += static_cast<uint32_t>(VisibleTextUtils::countCodepoints(s, len));
  }

  // Stop before word buffering, measurement and wrapping. The same code above
  // counts visible, source and reference positions in both passes.
  if (self->scanningRelayoutPrefix()) return;

  // Collect ruby text instead of normal word processing
  if (self->collectingRubyText) {
    self->rubyTextBuffer.append(s, len);
    return;
  }

  // Collect footnote link display text (for the number label)
  // Skip whitespace and brackets to normalize noterefs like "[1]" → "1"
  if (self->insideFootnoteLink) {
    int start = 0;
    int end = len - 1;

    // Example input and output texts:
    // "     [  12  ]   " => "12"
    // "   turn to 256  " => "turn to 256"

    // Ignore leading whitespaces and left square brackets
    while (start < len && (isWhitespace(s[start]) || (s[start] == '['))) {
      ++start;
    }

    // Ignore trailing whitespaces and right square brackets
    while (end >= start && (isWhitespace(s[end]) || (s[end] == ']'))) {
      --end;
    }

    // Extract footnote link text
    for (int i = start; (self->currentFootnoteLinkTextLen < sizeof(self->currentFootnote.number) - 1) && (i <= end);
         ++i) {
      self->currentFootnote.number[self->currentFootnoteLinkTextLen++] = s[i];
    }
    self->currentFootnote.number[self->currentFootnoteLinkTextLen] = '\0';
  }

  uint32_t codepointOffset = callbackVisibleOffset;
  uint32_t codepointSourceOffset = callbackSourceOffset;
  uint32_t codepointReferenceOffset = self->referenceTextOffset;
  for (int i = 0; i < len; i++) {
    if (self->lowMemoryAbort || self->previewStopRequested) return;
    const bool startsCodepoint = (static_cast<uint8_t>(s[i]) & 0xC0) != 0x80;
    if (startsCodepoint && countReferenceCharacters && !self->collectingRubyText) {
      const auto* codepointPtr = reinterpret_cast<const unsigned char*>(s + i);
      const uint32_t codepoint = utf8NextCodepoint(&codepointPtr);
      codepointReferenceOffset = self->consumeReferenceCodepoint(codepoint);
    }
    if (self->effectiveHidden && (self->dropCap.firstLetterPending || self->dropCap.spanDepth >= 0)) {
      self->cancelDropCapToWord();
    }
    if (startsCodepoint && (self->dropCap.firstLetterPending || self->dropCap.spanDepth >= 0) && !isWhitespace(s[i])) {
      const auto* begin = reinterpret_cast<const unsigned char*>(s + i);
      const auto* end = begin;
      utf8NextCodepoint(&end);
      const int bytes = static_cast<int>(end - begin);
      if (self->dropCap.length == 0) {
        self->dropCap.visibleOffset = codepointOffset;
        self->dropCap.sourceOffset = codepointSourceOffset;
        self->dropCap.referenceOffset = codepointReferenceOffset;
        if (self->dropCap.spanDepth >= 0) {
          self->dropCap.bold = self->effectiveBold;
          self->dropCap.fontFamily = self->effectiveFontFamily;
        }
      }
      if (self->captureDropCapCodepoint(s + i, bytes)) {
        i += bytes - 1;
        if (countVisibleOffsets) ++codepointOffset;
        if (countSourceOffsets) ++codepointSourceOffset;
        continue;
      }
    }
    // A one-letter word must remain its own selectable token, not become a
    // prefix on the next word. Fall back to ordinary text at that boundary.
    if (isWhitespace(s[i]) && self->dropCap.length && self->partWordBufferIndex == 0 && self->currentTextBlock &&
        self->currentTextBlock->isEmpty()) {
      self->cancelDropCapToWord();
    }
    if (self->effectivePreserveWhitespace && isWhitespace(s[i]) && self->tableDepth == 0) {
      if (self->partWordBufferIndex > 0) self->flushPartWordBuffer();
      self->capitalizePending = true;
      if (s[i] == '\n' || s[i] == '\r') {
        const bool hadText = self->currentTextBlock && !self->currentTextBlock->isEmpty();
        const bool followsText = hadText || self->afterPreservedBreak;
        auto style = self->currentTextBlock ? self->currentTextBlock->getBlockStyle().withoutTop().withoutBottom()
                                            : BlockStyle{};
        style.textIndent = 0;
        style.textIndentDefined = true;
        // A source newline is a line break, not a new paragraph.
        style.publisherAlignment = CssTextAlign::None;
        if (hadText) {
          self->makePages(/*completeBlock=*/false, /*addParagraphSpacing=*/false);
          self->currentTextBlock.reset();
        } else {
          self->currentPageNextY += self->effectiveLineHeight();
        }
        self->startNewTextBlock(style);
        self->afterPreservedBreak = followsText;
      } else if (self->currentTextBlock) {
        // A source space is a token with a legal wrap before it and no added gap.
        self->currentTextBlock->addWord(s[i] == '\t' ? "    " : " ", EpdFontFamily::REGULAR, false, false,
                                        self->effectiveBackgroundBlack, 0, codepointOffset, codepointReferenceOffset, 0,
                                        true,
                                        TextBlock::packWordSize(self->effectiveInlineFontSize, self->effectiveHidden),
                                        self->effectiveFontFamily, false, codepointSourceOffset);
      }
      self->nextWordContinues = false;
      if (startsCodepoint && countVisibleOffsets) codepointOffset++;
      if (startsCodepoint && countSourceOffsets) codepointSourceOffset++;
      continue;
    }
    if (isWhitespace(s[i])) {
      // Currently looking at whitespace, if there's anything in the word buffer, flush it
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }
      self->pendingBackgroundSpace = self->effectiveBackgroundBlack;
      self->capitalizePending = true;
      // Whitespace is a real word boundary — reset continuation state
      self->nextWordContinues = false;
      if (startsCodepoint && countVisibleOffsets) codepointOffset++;
      if (startsCodepoint && countSourceOffsets) codepointSourceOffset++;
      // Skip the whitespace char
      continue;
    }

    // Detect U+00A0 (non-breaking space, UTF-8: 0xC2 0xA0) or
    //        U+202F (narrow no-break space, UTF-8: 0xE2 0x80 0xAF).
    //
    // Both are rendered as a visible space but must never allow a line break around them.
    // We split the no-break space into its own word token and link the surrounding words
    // with continuation flags so the layout engine treats them as an indivisible group.
    //
    // Example: "200&#xA0;Quadratkilometer" or "200&#x202F;Quadratkilometer"
    //   Input bytes:  "200\xC2\xA0Quadratkilometer"  (or 0xE2 0x80 0xAF for U+202F)
    //   Tokens produced:
    //     [0] "200"               continues=false
    //     [1] " "                 continues=true   (attaches to "200", no gap)
    //     [2] "Quadratkilometer"  continues=true   (attaches to " ", no gap)
    //
    //   The continuation flags prevent the line-breaker from inserting a line break
    //   between "200" and "Quadratkilometer". However, "Quadratkilometer" is now a
    //   standalone word for hyphenation purposes, so Liang patterns can produce
    //   "200 Quadrat-" / "kilometer" instead of the unusable "200" / "Quadratkilometer".
    if (static_cast<uint8_t>(s[i]) == 0xC2 && i + 1 < len && static_cast<uint8_t>(s[i + 1]) == 0xA0) {
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }

      self->partWordBuffer()[0] = ' ';
      self->partWordBuffer()[1] = '\0';
      self->partWordBufferIndex = 1;
      self->partWordInlinePadding = self->pendingInlinePadding;
      self->pendingInlinePadding = 0;
      self->partWordVisibleOffset = codepointOffset;
      self->partWordSourceOffset = codepointSourceOffset;
      self->partWordReferenceOffset = codepointReferenceOffset;
      self->nextWordContinues = true;  // Attach space to previous word (no break).
      self->flushPartWordBuffer();

      self->nextWordContinues = true;  // Next real word attaches to this space (no break).

      self->capitalizePending = true;
      i++;  // Skip the second byte (0xA0)
      if (countVisibleOffsets) codepointOffset++;
      if (countSourceOffsets) codepointSourceOffset++;
      continue;
    }

    // U+202F (narrow no-break space) — identical logic to U+00A0 above.
    if (static_cast<uint8_t>(s[i]) == 0xE2 && i + 2 < len && static_cast<uint8_t>(s[i + 1]) == 0x80 &&
        static_cast<uint8_t>(s[i + 2]) == 0xAF) {
      if (self->partWordBufferIndex > 0) {
        self->flushPartWordBuffer();
      }

      self->partWordBuffer()[0] = ' ';
      self->partWordBuffer()[1] = '\0';
      self->partWordBufferIndex = 1;
      self->partWordInlinePadding = self->pendingInlinePadding;
      self->pendingInlinePadding = 0;
      self->partWordVisibleOffset = codepointOffset;
      self->partWordSourceOffset = codepointSourceOffset;
      self->partWordReferenceOffset = codepointReferenceOffset;
      self->nextWordContinues = true;
      self->flushPartWordBuffer();

      self->nextWordContinues = true;

      self->capitalizePending = true;
      i += 2;  // Skip the remaining two bytes (0x80 0xAF)
      if (countVisibleOffsets) codepointOffset++;
      if (countSourceOffsets) codepointSourceOffset++;
      continue;
    }

    // Skip Zero Width No-Break Space / BOM (U+FEFF) = 0xEF 0xBB 0xBF
    const XML_Char FEFF_BYTE_1 = static_cast<XML_Char>(0xEF);
    const XML_Char FEFF_BYTE_2 = static_cast<XML_Char>(0xBB);
    const XML_Char FEFF_BYTE_3 = static_cast<XML_Char>(0xBF);

    if (s[i] == FEFF_BYTE_1) {
      // Check if the next two bytes complete the 3-byte sequence
      if ((i + 2 < len) && (s[i + 1] == FEFF_BYTE_2) && (s[i + 2] == FEFF_BYTE_3)) {
        // Sequence 0xEF 0xBB 0xBF found!
        if (countSourceOffsets) {
          self->recordPartWordSourceGap(1);
          ++codepointSourceOffset;
        }
        i += 2;    // Skip the next two bytes
        continue;  // Move to the next iteration
      }
    }

    if (startsCodepoint && self->partWordBufferIndex > MAX_WORD_SIZE - 4 &&
        !self->makeRoomForWordCodepoint(reinterpret_cast<const unsigned char*>(s + i))) {
      return;
    }

    if (self->partWordBufferIndex == 0) {
      self->partWordVisibleOffset = codepointOffset;
      self->partWordSourceOffset = codepointSourceOffset;
      self->partWordReferenceOffset = codepointReferenceOffset;
      self->partWordInlinePadding = self->pendingInlinePadding;
      self->pendingInlinePadding = 0;
    }
    self->partWordBuffer()[self->partWordBufferIndex++] = s[i];
    if (startsCodepoint && countVisibleOffsets) codepointOffset++;
    if (startsCodepoint && countSourceOffsets) codepointSourceOffset++;
  }

  // If a paragraph keeps growing, perform the layout and consume all but the last line.
  // Keep the unfinished word across Expat callbacks: callback boundaries are not word boundaries.
  // The size guard above flushes only between complete codepoints and Indic syllables.
  self->flushLongTextRunIfNeeded();
}

void XMLCALL ChapterHtmlSlimParser::defaultHandlerExpand(void* userData, const XML_Char* s, const int len) {
  auto* self = static_cast<ChapterHtmlSlimParser*>(userData);
  if (self->previewStopRequested) {
    return;
  }
  // Check if this looks like an entity reference (&...;)
  if (len >= 3 && s[0] == '&' && s[len - 1] == ';') {
    const char* utf8Value = lookupHtmlEntity(s, static_cast<size_t>(len));
    if (utf8Value != nullptr) {
      // Known entity: expand to its UTF-8 value
      characterData(userData, utf8Value, strlen(utf8Value));
      return;
    }
    // Unknown entity: preserve original &...; sequence
    characterData(userData, s, len);
    return;
  }
  // Not an entity we recognize - skip it
}

void XMLCALL ChapterHtmlSlimParser::endElement(void* userData, const XML_Char* name) {
  auto* self = static_cast<ChapterHtmlSlimParser*>(userData);
  if (self->relayoutSkippedRule) self->relayoutSkippedRule = false;
  if (self->isScanningForPreviewAnchor()) {
    if (self->depth > 0) {
      self->depth -= 1;
    }
    self->clearReferenceExclusionIfClosed();
    return;
  }
  if (self->previewStopRequested) {
    return;
  }
  if (self->lowMemoryAbort) {
    return;
  }

  if (self->skipEndElementStateUntilDepth < self->depth) {
    self->depth -= 1;
    self->clearReferenceExclusionIfClosed();
    if (self->skipUntilDepth == self->depth) {
      self->skipUntilDepth = INT_MAX;
      self->skipEndElementStateUntilDepth = INT_MAX;
    }
    return;
  }

  // Ruby text: </rt> distributes ruby to base words, </ruby> resets ruby state
  if (strcmp(name, "rt") == 0) {
    self->collectingRubyText = false;
    if (self->inRuby && self->currentTextBlock) {
      const int currentWordCount = static_cast<int>(self->currentTextBlock->size());
      const int baseWordCount = currentWordCount - self->rubyStartWordIndex;
      std::string cleanRuby = trimAndNormalize(self->rubyTextBuffer);
      if (!cleanRuby.empty()) {
        if (baseWordCount > 0) {
          self->currentTextBlock->setRubyGroupAt(self->rubyStartWordIndex, baseWordCount, cleanRuby);
          self->rubyStartWordIndex = currentWordCount;
        } else if (self->rubyStartWordIndex > 0) {
          int leaderIdx = self->rubyStartWordIndex - 1;
          while (leaderIdx >= 0 &&
                 (self->currentTextBlock->getWordStyleAt(leaderIdx) & EpdFontFamily::RUBY_CONTINUE) != 0) {
            leaderIdx--;
          }
          if (leaderIdx >= 0) {
            std::string prevRuby = self->currentTextBlock->getRubyTextAt(leaderIdx);
            self->currentTextBlock->setRubyForWordAt(leaderIdx, prevRuby + cleanRuby);
          }
        }
      }
    }
    self->rubyTextBuffer.clear();
    // Inline close: the next base (e.g. 字 in <ruby>漢<rt>かん</rt>字<rt>じ</rt></ruby>) joins the
    // preceding one with no space. Whitespace in the source resets this in characterData().
    if (self->currentTextBlock && !self->currentTextBlock->isEmpty()) {
      self->nextWordContinues = true;
    }
    self->depth -= 1;
    self->clearReferenceExclusionIfClosed();
    return;
  }
  if (strcmp(name, "ruby") == 0 && self->inRuby) {
    self->inRuby = false;
    self->rubyStartWordIndex = -1;
    self->rubyTextBuffer.clear();
    // Inline close: text following </ruby> joins the annotated base with no space.
    if (self->currentTextBlock && !self->currentTextBlock->isEmpty()) {
      self->nextWordContinues = true;
    }
    self->depth -= 1;
    self->clearReferenceExclusionIfClosed();
    return;
  }
  // Check if any style state will change after we decrement depth
  // If so, we MUST flush the partWordBuffer with the CURRENT style first
  // Note: depth hasn't been decremented yet, so we check against (depth - 1)
  const bool willPopStyleStack =
      self->inlineStyleCount_ > 0 && self->inlineStyleBuf_[self->inlineStyleCount_ - 1].depth == self->depth - 1;
  const bool willClearBold = self->boldUntilDepth == self->depth - 1;
  const bool willClearItalic = self->italicUntilDepth == self->depth - 1;
  const bool willClearUnderline = self->underlineUntilDepth == self->depth - 1;
  const bool willClearStrikethrough = self->strikethroughUntilDepth == self->depth - 1;

  const bool styleWillChange =
      willPopStyleStack || willClearBold || willClearItalic || willClearUnderline || willClearStrikethrough;
  const bool extraBlockTag =
      (strcmp(name, "span") == 0 || strcmp(name, "figcaption") == 0 || strcmp(name, "aside") == 0) &&
      self->blockStyleCount_ > 1 && self->blockStyleDepths_[self->blockStyleCount_ - 1] == self->depth - 1;
  const bool headerOrBlockTag = extraBlockTag || isHeaderOrBlock(name);
  const bool tableStructuralTag = isTableStructuralTag(name);

  if (self->tableDepth > 1 && strcmp(name, "table") == 0) {
    // get rid of all text inside the nested table
    self->partWordBufferIndex = 0;
    self->tableDepth -= 1;
    LOG_DBG("EHP", "nested table detected, get rid of its content");
    return;
  }

  // Flush buffer with current style BEFORE any style changes
  if (self->partWordBufferIndex > 0) {
    // Flush if style will change OR if we're closing a block/structural element
    const bool isInlineTag = !headerOrBlockTag && !tableStructuralTag &&
                             !matches(name, IMAGE_TAGS, std::size(IMAGE_TAGS)) && self->depth != 1;
    const bool shouldFlush = styleWillChange || headerOrBlockTag || matches(name, BOLD_TAGS, std::size(BOLD_TAGS)) ||
                             matches(name, ITALIC_TAGS, std::size(ITALIC_TAGS)) ||
                             matches(name, UNDERLINE_TAGS, std::size(UNDERLINE_TAGS)) ||
                             matches(name, STRIKETHROUGH_TAGS, std::size(STRIKETHROUGH_TAGS)) || tableStructuralTag ||
                             matches(name, IMAGE_TAGS, std::size(IMAGE_TAGS)) || self->depth == 1;

    if (shouldFlush) {
      self->flushPartWordBuffer();
      // If closing an inline element, the next word fragment continues the same visual word
      if (isInlineTag) {
        self->nextWordContinues = true;
      }
    }
  }

  self->depth -= 1;
  self->clearReferenceExclusionIfClosed();
  if (self->dropCap.spanDepth == self->depth) self->dropCap.spanDepth = -1;

  // Pop ancestor entries that were pushed at or below the new depth
  while (!self->ancestorStack_.empty() && self->ancestorStack_.back().depth >= self->depth) {
    self->ancestorStack_.pop_back();
  }

  // Closing a footnote link — create entry from collected text and href
  if (self->insideFootnoteLink && self->depth == self->footnoteLinkDepth) {
    const bool hasBufferedContent =
        self->partWordBufferIndex || self->tableDepth || (self->currentTextBlock && !self->currentTextBlock->isEmpty());
    if (hasBufferedContent && self->currentFootnote.number[0] != '\0' && self->currentFootnote.href[0] != '\0') {
      FootnoteEntry entry;
      strncpy(entry.number, self->currentFootnote.number, sizeof(entry.number) - 1);
      entry.number[sizeof(entry.number) - 1] = '\0';
      strncpy(entry.href, self->currentFootnote.href, sizeof(entry.href) - 1);
      entry.href[sizeof(entry.href) - 1] = '\0';
      entry.linkId = self->currentFootnote.linkId;
      int wordIndex =
          self->wordsExtractedInBlock + (self->currentTextBlock ? static_cast<int>(self->currentTextBlock->size()) : 0);
      self->pendingFootnotes.push_back({wordIndex, entry});
      if (self->pendingFootnotes.size() >= MAX_PENDING_FOOTNOTES_BEFORE_LAYOUT && self->tableDepth == 0) {
        if (self->partWordBufferIndex > 0) {
          self->flushPartWordBuffer();
        }
        self->flushLongTextRunIfNeeded(true);
      }
    }
    self->insideFootnoteLink = false;
  }

  // Leaving skip
  if (self->skipUntilDepth == self->depth) {
    self->skipUntilDepth = INT_MAX;
    self->skipEndElementStateUntilDepth = INT_MAX;
  }

  if (self->tableDepth == 1 && (strcmp(name, "td") == 0 || strcmp(name, "th") == 0)) {
    self->finalizeCurrentTableCell();
    self->nextWordContinues = false;
  }

  if (self->tableDepth == 1 && (strcmp(name, "tr") == 0)) {
    if (self->currentCompactTable) {
      if (self->compactTableUnsupported || self->compactTableFlattened) {
        self->currentCompactTable->setFlattened();
      }
      TableFragmentRow row;
      uint32_t rowVisibleOffset = self->visibleTextOffset;
      const auto result = self->currentCompactTable->finishRow(row, rowVisibleOffset);
      if (result == CompactTableLayout::RowResult::Abort) {
        self->lowMemoryAbort = true;
        return;
      }
      const bool flattenTable = result == CompactTableLayout::RowResult::Flatten;
      const bool flatten = flattenTable || result == CompactTableLayout::RowResult::FlattenRow;
      if (flattenTable) self->compactTableFlattened = true;
      if (!self->emitCompactTableRow(row, rowVisibleOffset, self->currentCompactTable->fragmentColumnCount(),
                                     flatten)) {
        self->lowMemoryAbort = true;
        return;
      }
      self->nextWordContinues = false;
      return;
    }
    if (self->currentTableBuffer && self->currentTableBuffer->streaming && !self->streamCurrentTableRow()) {
      return;
    }
    self->nextWordContinues = false;
  }

  if (self->tableDepth == 1 && strcmp(name, "table") == 0) {
    if (self->currentCompactTable) {
      self->finishCompactTable();
      self->currentCompactTable.reset();
      self->compactTableFlattened = false;
      self->compactTableUnsupported = false;
      self->compactTableParagraphFallback = false;
    } else if (self->compactTableParagraphFallback) {
      self->currentPageNextY += self->compactTableFallbackBottomSpacing;
      self->compactTableParagraphFallback = false;
    } else if (self->currentTableBuffer && self->currentTableBuffer->streaming) {
      self->finishStreamingTable(*self->currentTableBuffer);
      self->currentTableBuffer.reset();
    } else {
      self->emitCurrentTableBuffer();
    }
    self->tableDepth -= 1;
    self->tableRowIndex = 0;
    self->tableColIndex = 0;
    auto paragraphAlignmentBlockStyle = BlockStyle();
    const auto& parentStyle = self->blockStyleBuf_[self->blockStyleCount_ - 1];
    paragraphAlignmentBlockStyle.fontScale = parentStyle.fontScale;
    paragraphAlignmentBlockStyle.fontSize = parentStyle.fontSize;
    paragraphAlignmentBlockStyle.textAlignDefined = true;
    paragraphAlignmentBlockStyle.alignment = (self->paragraphAlignment == static_cast<uint8_t>(CssTextAlign::None))
                                                 ? CssTextAlign::Justify
                                                 : static_cast<CssTextAlign>(self->paragraphAlignment);
    self->startNewTextBlock(paragraphAlignmentBlockStyle);
    self->nextWordContinues = false;
  }

  if (strcmp(name, "li") == 0 && self->pendingListMarkerDepth == self->depth) {
    self->pendingListMarkerDepth = -1;
  }
  if ((strcmp(name, "ul") == 0 || strcmp(name, "ol") == 0) && self->listContextCount_ > 0 &&
      self->listContexts_[self->listContextCount_ - 1].depth == self->depth) {
    self->listContextCount_--;
  }

  // Leaving bold tag
  if (self->boldUntilDepth == self->depth) {
    self->boldUntilDepth = INT_MAX;
  }

  // Leaving italic tag
  if (self->italicUntilDepth == self->depth) {
    self->italicUntilDepth = INT_MAX;
  }

  // Leaving underline tag
  if (self->underlineUntilDepth == self->depth) {
    self->underlineUntilDepth = INT_MAX;
  }

  // Leaving strikethrough tag
  if (self->strikethroughUntilDepth == self->depth) {
    self->strikethroughUntilDepth = INT_MAX;
  }

  // Pop from inline style stack if we pushed an entry at this depth
  // This also restores inherited font styles when a styled block closes.
  if (self->inlineStyleCount_ > 0 && self->inlineStyleBuf_[self->inlineStyleCount_ - 1].depth == self->depth) {
    self->inlineStyleCount_--;
    self->updateEffectiveInlineStyle();
  }

  // Spend the container's closing inset once, before either decorated or ordinary block cleanup.
  if (headerOrBlockTag && strcmp(name, "br") != 0 && self->blockStyleCount_ > 1 &&
      self->blockStyleDepths_[self->blockStyleCount_ - 1] == self->depth) {
    const auto& closingStyle = self->blockStyleBuf_[self->blockStyleCount_ - 1];
    if (!self->currentTextBlock || (self->emptyTextBlockAfterImage && self->currentTextBlock->isEmpty())) {
      self->currentPageNextY += closingStyle.bottomInset();
      if (self->currentTextBlock) {
        // A direct image already consumed the top inset. Keep the empty buffer usable for
        // following bare text, but restore the parent style before it can inherit figure spacing.
        self->currentTextBlock->setBlockStyle(
            self->blockStyleBuf_[self->blockStyleCount_ - 2].withoutTop().withoutBottom());
      }
    } else {
      self->currentTextBlock->setBlockStyle(self->currentTextBlock->getBlockStyle().addBottom(closingStyle));
      auto& pending = self->currentTextBlock->getBlockStyle();
      const bool emptyBox = self->boxScopeCount && self->boxScopes[self->boxScopeCount - 1].depth == self->depth &&
                            self->boxScopes[self->boxScopeCount - 1].top < 0 &&
                            !self->boxScopes[self->boxScopeCount - 1].continued;
      if (self->currentTextBlock->isEmpty() && self->wordsExtractedInBlock == 0 && pending.topInset() == 0 &&
          !emptyBox) {
        // A flushed child leaves an empty parent block. Spend its closing spacing
        // before that placeholder is reused for the next paragraph. Empty border
        // boxes keep their own spacing for closeBoxScope() to consume.
        self->currentPageNextY += pending.bottomInset();
        pending.marginBottom = pending.paddingBottom = 0;
      }
    }
  }

  if (headerOrBlockTag && self->boxScopeCount && self->boxScopes[self->boxScopeCount - 1].depth == self->depth) {
    if (self->currentTextBlock && (!self->currentTextBlock->isEmpty() || self->dropCap.length)) {
      self->makePages();
      self->currentTextBlock.reset();
    }
    self->closeBoxScope();
  }

  // Clear block style when leaving header or block elements
  if (headerOrBlockTag) {
    self->currentCssStyle.reset();
    self->updateEffectiveInlineStyle();

    // br is self-closing and not a container — it doesn't push/pop the stack.
    if (strcmp(name, "br") != 0 && self->blockStyleCount_ > 1 &&
        self->blockStyleDepths_[self->blockStyleCount_ - 1] == self->depth) {
      self->blockStyleCount_--;
      self->updateEffectiveInlineStyle();
      const bool preformattedTag = strcmp(name, "pre") == 0;
      if (self->tableDepth == 0 && (extraBlockTag || preformattedTag ||
                                    (!self->isLightMode() && self->renderer.getFontPointSize(self->fontId)))) {
        if (self->currentTextBlock && !self->currentTextBlock->isEmpty()) {
          self->makePages();
          self->currentTextBlock.reset();
        }
        const bool emptyAfterImage =
            self->currentTextBlock && self->currentTextBlock->isEmpty() && self->emptyTextBlockAfterImage;
        if (preformattedTag) {
          // When the source ends in a hard break, the final verse line already
          // flushed but its outer paragraph spacing has not yet been applied.
          if (self->currentTextBlock && self->currentTextBlock->isEmpty() && self->afterPreservedBreak &&
              self->extraParagraphSpacing) {
            self->currentPageNextY += self->effectiveLineHeight() / 2;
          }
          // Do not reuse the empty placeholder as the next prose block.
          self->currentTextBlock.reset();
        }
        self->startNewTextBlock(self->blockStyleBuf_[self->blockStyleCount_ - 1].withoutTop().withoutBottom());
        self->emptyTextBlockAfterImage = emptyAfterImage;
      }
    }
  }
  if (self->tableDepth == 1 && strcmp(name, "caption") == 0 &&
      (self->currentCompactTable || self->compactTableParagraphFallback) && self->currentTextBlock) {
    // Captions are ordinary text, not table cells. Emit them before the first
    // grid row so compact-table capture never sees caption text without a
    // destination block.
    self->makePages();
    self->currentTextBlock.reset();
    self->currentTextRunBytes = 0;
    self->nextWordContinues = false;
  }
  if (self->headingGroupDepth == self->depth) self->headingGroupDepth = -1;
  if (self->headingDepth == self->depth) {
    self->headingDepth = -1;
  }

  if (strcmp(name, "html") == 0) {
    self->htmlEnded_ = true;
  }
}

std::unique_ptr<ChapterHtmlSlimParser::AdvancePrewarm> ChapterHtmlSlimParser::startAdvancePrewarm() const {
  if (!renderer.isSdCardFont(fontId) || isPreviewBuild()) {
    return nullptr;
  }

  const auto heap = MemoryBudget::snapshot();
  const uint32_t needFree = MIN_FREE_HEAP_FOR_SECTION_PREWARM;
  const uint32_t needBlock = MIN_MAX_ALLOC_FOR_SECTION_PREWARM;
  if (!MemoryBudget::hasHeap(heap, needFree, needBlock)) {
    LOG_DBG("EHP", "Skipping section advance prewarm: low heap (free=%lu, maxAlloc=%lu, need %lu/%lu)", heap.freeHeap,
            heap.maxAllocHeap, needFree, needBlock);
    return nullptr;
  }

  // The collector lives in this state across deferred slices; the only separate scratch is
  // one reusable 512-byte SD read buffer, since neither belongs on the reader task's stack.
  auto state = makeUniqueNoThrow<AdvancePrewarm>();
  if (state) state->buffer = makeUniqueNoThrow<uint8_t[]>(SECTION_ADVANCE_PREWARM_READ_BUFFER_SIZE);
  if (!state || !state->buffer) {
    LOG_ERR("EHP", "Failed to allocate section advance prewarm state/buffer (%u bytes)",
            static_cast<unsigned>(sizeof(AdvancePrewarm) + SECTION_ADVANCE_PREWARM_READ_BUFFER_SIZE));
    return nullptr;
  }
  return state;
}

void ChapterHtmlSlimParser::addAdvancePrewarmCodepoint(AdvancePrewarm& state, const uint32_t codepoint) const {
  if (codepoint == 0 || codepoint == ' ' || (hyphenationEnabled && codepoint == '-')) return;
  if (codepoint < 128) {
    const uint32_t bit = 1U << (codepoint & 31U);
    uint32_t& word = state.asciiSeen[codepoint >> 5U];
    if (word & bit) return;
    word |= bit;
  }

  auto begin = state.codepoints.begin();
  auto end = begin + state.cpCount;
  const auto position = std::lower_bound(begin, end, codepoint);
  if (position != end && *position == codepoint) return;

  // Space and the optional hyphen are supplied separately on the first font call. Keeping
  // the lowest other 254 codepoints matches the table's 256-entry selection without the old
  // 16 KiB scratch array. Deferred scans continue through the complete section so late low
  // codepoints count; eager scans use a bounded prefix and rely on on-demand layout fallback.
  if (state.cpCount == state.codepoints.size()) {
    state.hitCap = true;
    if (position == end) return;
    std::move_backward(position, end - 1, end);  // Insert and discard the previous largest.
    *position = codepoint;
    return;
  }

  std::move_backward(position, end, end + 1);
  *position = codepoint;
  ++state.cpCount;
}

void ChapterHtmlSlimParser::feedAdvancePrewarmUtf8Byte(const uint8_t byte, AdvancePrewarm& state) const {
  uint32_t& accumulator = state.utf8Accumulator;
  uint8_t& remaining = state.utf8Remaining;
  if (remaining == 0) {
    if (byte < 0x80) {
      addAdvancePrewarmCodepoint(state, byte);
      return;
    }
    if ((byte & 0xE0) == 0xC0) {
      accumulator = byte & 0x1F;
      remaining = 1;
    } else if ((byte & 0xF0) == 0xE0) {
      accumulator = byte & 0x0F;
      remaining = 2;
    } else if ((byte & 0xF8) == 0xF0) {
      accumulator = byte & 0x07;
      remaining = 3;
    } else {
      addAdvancePrewarmCodepoint(state, REPLACEMENT_GLYPH);
    }
    return;
  }

  if ((byte & 0xC0) != 0x80) {
    resetPrewarmUtf8(accumulator, remaining);
    addAdvancePrewarmCodepoint(state, REPLACEMENT_GLYPH);
    return;
  }

  accumulator = (accumulator << 6U) | (byte & 0x3FU);
  --remaining;
  if (remaining == 0) {
    const uint32_t codepoint = accumulator;
    resetPrewarmUtf8(accumulator, remaining);
    addAdvancePrewarmCodepoint(state, codepoint);
  }
}

// Scans one buffer of HTML from `file`'s current position (state.offset).
void ChapterHtmlSlimParser::scanAdvancePrewarmChunk(AdvancePrewarm& state, FsFile& file, const size_t byteLimit) const {
  const size_t remaining = byteLimit == 0 ? SECTION_ADVANCE_PREWARM_READ_BUFFER_SIZE
                                          : (state.offset < byteLimit ? byteLimit - state.offset : 0);
  const size_t request = std::min(remaining, SECTION_ADVANCE_PREWARM_READ_BUFFER_SIZE);
  if (request == 0) {
    state.scanned = true;
    state.scanLimited = file.available() > 0;
    return;
  }
  const int read = file.read(state.buffer.get(), request);
  const size_t len = read > 0 ? static_cast<size_t>(read) : 0;
  if (len == 0 && file.available() > 0) {
    LOG_DBG("EHP", "Section advance prewarm stopped after short read");
  }

  for (size_t i = 0; i < len; ++i) {
    const uint8_t byte = state.buffer[i];
    const char c = static_cast<char>(byte);

    if (state.inTag) {
      if (c == '>') {
        state.inTag = false;
      }
      continue;
    }

    if (state.inEntity) {
      if (c == ';' || isWhitespace(c)) {
        state.inEntity = false;
      } else if (c == '<') {
        state.inEntity = false;
        state.inTag = true;
      }
      continue;
    }

    if (c == '<') {
      state.inTag = true;
      resetPrewarmUtf8(state.utf8Accumulator, state.utf8Remaining);
      continue;
    }
    if (c == '&') {
      state.inEntity = true;
      resetPrewarmUtf8(state.utf8Accumulator, state.utf8Remaining);
      addAdvancePrewarmCodepoint(state, ' ');
      continue;
    }
    if (isWhitespace(c)) {
      resetPrewarmUtf8(state.utf8Accumulator, state.utf8Remaining);
      addAdvancePrewarmCodepoint(state, ' ');
      continue;
    }

    feedAdvancePrewarmUtf8Byte(byte, state);
  }
  state.offset += len;

  const bool hasMoreBytes = file.available() > 0;
  state.scanLimited = byteLimit > 0 && state.offset >= byteLimit && hasMoreBytes;
  if (len > 0 && hasMoreBytes && !state.scanLimited) {
    return;
  }
  state.scanned = true;
  if (!hasMoreBytes && state.utf8Remaining != 0) {
    addAdvancePrewarmCodepoint(state, REPLACEMENT_GLYPH);
  }
  if (state.hitCap) {
    LOG_DBG("EHP", "Section advance prewarm retained lowest %u codepoints", static_cast<unsigned>(state.cpCount));
  }
  if (state.scanLimited) {
    LOG_DBG("EHP", "Eager advance prewarm limited to %u bytes; later glyphs load on demand",
            static_cast<unsigned>(state.offset));
  }
}

void ChapterHtmlSlimParser::feedAdvancePrewarm(AdvancePrewarm& state, const uint32_t maxCount) const {
  const uint32_t count = std::min(maxCount, state.cpCount - state.fedCount);
  if (count == 0) return;
  const bool first = state.fedCount == 0;
  renderer.ensureSdCardFontReady(fontId, state.codepoints.data() + state.fedCount, count, /*includeSpace=*/first,
                                 first && hyphenationEnabled, /*styleMask=*/0x0F);
  state.fedCount += count;
}

bool ChapterHtmlSlimParser::prewarmSectionAdvanceTable(FsFile& file) {
  const auto restoreParserInput = [&]() {
    if (file.seekSet(0)) {
      parseFileOffset_ = 0;
      return true;
    }
    LOG_ERR("EHP", "Failed to rewind section file after advance prewarm; reopening at byte 0");
    file.close();
    parseFileOffset_ = 0;
    if (ensureInputFileOpen()) return true;
    LOG_ERR("EHP", "Failed to reopen parser input after advance prewarm");
    inputReadError = true;
    return false;
  };

  const auto state = startAdvancePrewarm();
  if (!state) {
    return restoreParserInput();
  }

  const uint32_t startMs = millis();
  while (!state->scanned) {
    scanAdvancePrewarmChunk(*state, file, SECTION_ADVANCE_PREWARM_EAGER_SCAN_BYTES);
  }

  if (!restoreParserInput()) return false;

  if (state->cpCount == 0) {
    return true;
  }

  feedAdvancePrewarm(*state, state->cpCount);
  LOG_DBG("EHP", "Section advance prewarm: codepoints=%u time=%lu ms free=%u maxAlloc=%u",
          static_cast<unsigned>(state->cpCount), millis() - startMs, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  return true;
}

bool ChapterHtmlSlimParser::prewarmSectionAdvanceStep() {
  if (!advancePrewarmPending_ || !activeParser) {
    return false;
  }
  if (!advancePrewarm_) {
    advancePrewarm_ = startAdvancePrewarm();
    if (!advancePrewarm_) {
      advancePrewarmPending_ = false;
      return false;
    }
  }

  AdvancePrewarm& state = *advancePrewarm_;
  const uint32_t startMs = millis();
  if (!state.scanned) {
    if (!ensureInputFileOpen()) {
      LOG_ERR("EHP", "Deferred advance prewarm: parser input unavailable");
      inputReadError = true;
      advancePrewarm_.reset();
      advancePrewarmPending_ = false;
      return false;
    }
    // Scan from the prewarm's own offset, then put the parser back where it was.
    const size_t resume = parseFile_.position();
    if (parseFile_.seek(state.offset)) {
      do {
        scanAdvancePrewarmChunk(state, parseFile_);
      } while (!state.scanned && millis() - startMs < SECTION_ADVANCE_PREWARM_STEP_MS);
    } else {
      LOG_ERR("EHP", "Deferred advance prewarm: seek to %u failed", static_cast<unsigned>(state.offset));
      state.scanned = true;
      state.cpCount = 0;
    }
    if (!parseFile_.seek(resume)) {
      // Reopen at the parser's offset on the next parse step rather than parse from here.
      LOG_ERR("EHP", "Deferred advance prewarm: failed to restore parser input to %u", static_cast<unsigned>(resume));
      parseFile_.close();
      parseFileOffset_ = resume;
    }
  } else {
    do {
      feedAdvancePrewarm(state, SECTION_ADVANCE_PREWARM_FEED_BATCH);
    } while (state.fedCount < state.cpCount && millis() - startMs < SECTION_ADVANCE_PREWARM_STEP_MS);
  }
  state.busyMs += millis() - startMs;

  if (state.scanned && state.fedCount >= state.cpCount) {
    LOG_DBG("EHP", "Deferred section advance prewarm: codepoints=%u busy=%lu ms free=%u maxAlloc=%u",
            static_cast<unsigned>(state.cpCount), static_cast<unsigned long>(state.busyMs), ESP.getFreeHeap(),
            ESP.getMaxAllocHeap());
    advancePrewarm_.reset();
    advancePrewarmPending_ = false;
  }
  return true;
}

ChapterHtmlSlimParser::~ChapterHtmlSlimParser() { abortParse(); }

bool ChapterHtmlSlimParser::ensureInputFileOpen() {
  if (parseFile_) {
    return true;
  }
  if (!Storage.openFileForRead("EHP", filepath, parseFile_)) {
    return false;
  }
  if (parseFileOffset_ > 0 && !parseFile_.seek(parseFileOffset_)) {
    LOG_ERR("EHP", "Failed to seek parser input to %u", static_cast<unsigned>(parseFileOffset_));
    parseFile_.close();
    return false;
  }
  if (parseFileSize_ == 0) {
    parseFileSize_ = parseFile_.size();
  }
  return true;
}

bool ChapterHtmlSlimParser::ensureStagedBytes(const size_t count) {
  if (!extendStagedInput_) return true;
  const auto offset = parseFile_.position();
  if (offset > stagedTotal_) return false;
  const auto wanted = offset + std::min(count, stagedTotal_ - offset);
  if (parseFile_.size() >= wanted) return true;
  releaseInputFile();  // SdFat must reopen after the separate append updates the size.
  return extendStagedInput_(stagedInputContext_, wanted) && ensureInputFileOpen() && parseFile_.size() >= wanted;
}

void ChapterHtmlSlimParser::releaseInputFile() {
  if (!parseFile_) {
    return;
  }
  parseFileOffset_ = parseFile_.position();
  parseFile_.close();
}

bool ChapterHtmlSlimParser::scanBodyFont(XML_Parser parser, FsFile& file, const CssParser& css, uint32_t& family,
                                         const bool preferParagraph, bool* lowMemory, bool* readError) {
  // The bounded ancestor/usage tables exceed the task's small stack budget.
  auto probe = makeUniqueNoThrow<BodyFontProbe>(css, preferParagraph);
  if (!probe) {
    LOG_ERR("EHP", "OOM: body font probe");
    if (lowMemory) *lowMemory = true;
    return false;
  }
  probe->attach(parser);
  size_t consumed = 0;
  while (file.position() < file.size() && consumed < BODY_FONT_SCAN_BYTES) {
    void* const buffer = XML_GetBuffer(parser, PARSE_BUFFER_SIZE);
    if (!buffer) {
      LOG_ERR("EHP", "OOM: body font scan buffer");
      if (lowMemory) *lowMemory = true;
      return false;
    }
    const int length = file.read(buffer, PARSE_BUFFER_SIZE);
    const int bytesAvailable = file.available();
    if (length < 0 || length > static_cast<int>(PARSE_BUFFER_SIZE) || bytesAvailable < 0 || length == 0) {
      LOG_ERR("EHP", "Body font scan read failed");
      if (readError) *readError = true;
      return false;
    }
    consumed += static_cast<size_t>(length);
    const bool done = file.position() >= file.size();
    if (bytesAvailable == 0 && !done) {
      LOG_ERR("EHP", "Body font scan ended before the known file size");
      if (readError) *readError = true;
      return false;
    }
    if (XML_ParseBuffer(parser, length, done) == XML_STATUS_ERROR) {
      if (XML_GetErrorCode(parser) == XML_ERROR_NO_MEMORY) {
        LOG_ERR("EHP", "OOM: body font scan parser");
        if (lowMemory) *lowMemory = true;
        return false;
      }
      // The layout pass reports malformed XML and handles tolerated trailing data.
      break;
    }
    delay(1);
  }
  family = probe->family(preferParagraph);
  LOG_DBG("EHP", "Body font %08x from %u bytes (probe %u bytes)", static_cast<unsigned>(family),
          static_cast<unsigned>(consumed), static_cast<unsigned>(sizeof(BodyFontProbe)));
  return true;
}

bool ChapterHtmlSlimParser::detectBodyFont() {
  if (!ensureStagedBytes(BODY_FONT_SCAN_BYTES + PARSE_BUFFER_SIZE)) return false;
  if (!scanBodyFont(activeParser, parseFile_, *cssParser, bodyFontFamily, false, &lowMemoryAbort, &inputReadError))
    return false;
  if (!XML_ParserReset(activeParser, nullptr)) {
    LOG_ERR("EHP", "Failed to reset parser after body font scan");
    lowMemoryAbort = true;
    return false;
  }
  if (!parseFile_.seek(0)) {
    LOG_ERR("EHP", "Failed to rewind after body font scan");
    inputReadError = true;
    return false;
  }
  return true;
}

uint32_t ChapterHtmlSlimParser::publisherBodyFontFamily(const std::string& path, const CssParser& css) {
  FsFile file;
  if (!Storage.openFileForRead("EHP", path, file)) return 0;
  XML_Parser parser = XML_ParserCreate(nullptr);
  if (!parser) {
    LOG_ERR("EHP", "OOM: body font metadata parser");
    file.close();
    return 0;
  }
  uint32_t family = 0;
  const bool ok = scanBodyFont(parser, file, css, family, true);
  destroyXmlParser(parser);
  file.close();
  return ok ? family : 0;
}

bool ChapterHtmlSlimParser::measureBodyText(const std::string_view html, const CssParser& css,
                                            EpubBodyTextSize& textSize) {
  XML_Parser parser = XML_ParserCreate(nullptr);
  // Its tables are too large for the task's stack.
  auto sizes = parser ? makeUniqueNoThrow<BodySizeTallies>() : nullptr;
  const auto probe = sizes ? makeUniqueNoThrow<BodyFontProbe>(css, true, sizes.get()) : nullptr;
  bool ok = probe != nullptr;
  if (ok) {
    probe->attach(parser);
    // A sample usually ends mid-element, so only running out of memory is a failure.
    ok = XML_Parse(parser, html.data(), static_cast<int>(html.size()), XML_TRUE) == XML_STATUS_OK ||
         XML_GetErrorCode(parser) != XML_ERROR_NO_MEMORY;
    for (size_t i = 0; i < sizes->size(); ++i) {
      textSize.scales[i] = (*sizes)[i].scale();
      textSize.bytes[i] = (*sizes)[i].bytes();
    }
  }
  if (!ok) LOG_ERR("EHP", "OOM: body text size");
  if (parser) destroyXmlParser(parser);
  return ok && !css.hasCacheLookupFailure();
}

bool ChapterHtmlSlimParser::beginParse() {
  bodyFontFamily = 0;
  pendingInlineImages.clear();
  nextInlineImageId = 1;
  malformedMarkupTruncated = false;
  inputCrc_ = 0;
  inputCrcLength_ = 0;
  malformedInputCrcLength_ = 0;
  malformedInputCrc_ = 0;
  htmlEnded_ = false;
  lowMemoryAbort = false;
  inputReadError = false;
  parseFileOffset_ = 0;
  parseFileSize_ = 0;
  listContextCount_ = 0;
  // Runs before the render pass opens the file, so only one reader is ever open at a time.
  if (isPreviewBuild() && !relayoutPreviewParagraph) {
    locatePreviewBlockStart();
    if (inputReadError) return false;
  }
  // Initialize block style stack with a root entry representing "no ancestor block elements".
  // The user's paragraph alignment is set as the default so child elements without explicit
  // text-align inherit it correctly through getCombinedBlockStyle.
  BlockStyle rootBlockStyle;
  rootBlockStyle.alignment = (this->paragraphAlignment == static_cast<uint8_t>(CssTextAlign::None))
                                 ? CssTextAlign::Justify
                                 : static_cast<CssTextAlign>(this->paragraphAlignment);
  if (!parseArena_.init(PARSE_ARENA_SLAB_SIZE)) {
    LOG_ERR("EHP", "Failed to init parse arena");
    lowMemoryAbort = true;
    return false;
  }
  inlineStyleBuf_ = arenaNewArray<StyleStackEntry>(parseArena_, MAX_INLINE_STYLE_DEPTH);
  blockStyleBuf_ = arenaNewArray<BlockStyle>(parseArena_, MAX_BLOCK_STYLE_DEPTH);
  if (!inlineStyleBuf_ || !blockStyleBuf_) {
    LOG_ERR("EHP", "Parse arena OOM for style stacks");
    lowMemoryAbort = true;
    parseArena_.release();
    return false;
  }
  inlineStyleCount_ = 0;
  blockStyleCount_ = 0;
  blockStyleBuf_[blockStyleCount_++] = rootBlockStyle;

  auto paragraphAlignmentBlockStyle = BlockStyle();
  paragraphAlignmentBlockStyle.textAlignDefined = true;
  const auto align = rootBlockStyle.alignment;
  paragraphAlignmentBlockStyle.alignment = align;
  if (!isPreviewBuild()) {
    startNewTextBlock(paragraphAlignmentBlockStyle);
    if (lowMemoryAbort) {
      parseArena_.release();
      inlineStyleBuf_ = nullptr;
      blockStyleBuf_ = nullptr;
      return false;
    }
  }

  if (!usesSimpleCssLookup()) {
    ancestorStack_.reserve(32);
  }

  activeParser = XML_ParserCreate(nullptr);
  if (!activeParser) {
    LOG_ERR("EHP", "Couldn't allocate memory for parser");
    lowMemoryAbort = true;
    parseArena_.release();
    inlineStyleBuf_ = nullptr;
    blockStyleBuf_ = nullptr;
    return false;
  }

  // Handle HTML entities (like &nbsp;) that aren't in XML spec or DTD
  // Using DefaultHandlerExpand preserves normal entity expansion from DOCTYPE
  XML_SetDefaultHandlerExpand(activeParser, defaultHandlerExpand);

  if (!Storage.openFileForRead("EHP", filepath, parseFile_)) {
    destroyXmlParser(activeParser);
    activeParser = nullptr;
    parseArena_.release();
    inlineStyleBuf_ = nullptr;
    blockStyleBuf_ = nullptr;
    return false;
  }
  parseFileSize_ = parseFile_.size();

  if (stagedTotal_) parseFileSize_ = stagedTotal_;

  // Get file size to decide whether to show indexing popup.
  if (popupFn && parseFileSize_ >= MIN_SIZE_FOR_POPUP) {
    popupFn();
  }

  if (publisherFonts == PublisherFonts::Accents && embeddedStyle && !isLightMode() && cssParser && !detectBodyFont()) {
    abortParse();
    return false;
  }
  if (cssParser && cssParser->hasCacheLookupFailure()) {
    LOG_ERR("EHP", "CSS rule read failed while detecting publisher body font");
    abortParse();
    return false;
  }
  XML_SetDefaultHandlerExpand(activeParser, defaultHandlerExpand);
  XML_SetUserData(activeParser, this);
  XML_SetElementHandler(activeParser, startElement, endElement);
  XML_SetCharacterDataHandler(activeParser, characterData);

  // Compute the time taken to parse and build pages
  parseStartTime_ = millis();
  advancePrewarm_.reset();
  advancePrewarmPending_ = deferAdvancePrewarm_;
  if (!deferAdvancePrewarm_ && !prewarmSectionAdvanceTable(parseFile_)) {
    LOG_ERR("EHP", "Failed to restore parser input after section advance prewarm");
    abortParse();
    return false;
  }
  return true;
}

bool ChapterHtmlSlimParser::wasMalformedMarkupTruncated() const { return malformedMarkupTruncated; }

uint32_t ChapterHtmlSlimParser::malformedInputCrcLength() const { return malformedInputCrcLength_; }

uint32_t ChapterHtmlSlimParser::malformedInputCrc() const { return malformedInputCrc_; }

ChapterHtmlSlimParser::ParseStatus ChapterHtmlSlimParser::parseStep() {
  if (!activeParser) {
    LOG_ERR("EHP", "parseStep called without an active parser");
    return ParseStatus::Error;
  }
  if (cssParser && cssParser->hasCacheLookupFailure()) {
    LOG_ERR("EHP", "CSS rule read failed during chapter layout");
    return ParseStatus::Error;
  }
  if (!ensureInputFileOpen()) {
    LOG_ERR("EHP", "Failed to reopen parser input");
    return ParseStatus::Error;
  }

  void* const buf = XML_GetBuffer(activeParser, PARSE_BUFFER_SIZE);
  if (!buf) {
    LOG_ERR("EHP", "Couldn't allocate memory for buffer");
    lowMemoryAbort = true;
    return ParseStatus::Error;
  }

  if (!ensureStagedBytes(PARSE_BUFFER_SIZE)) {
    inputReadError = true;
    return ParseStatus::Error;
  }
  const int readCount = parseFile_.read(buf, PARSE_BUFFER_SIZE);
  parseFileOffset_ = parseFile_.position();
  if (readCount < 0 || readCount > static_cast<int>(PARSE_BUFFER_SIZE)) {
    LOG_ERR("EHP", "Invalid chapter HTML read result: %d", readCount);
    inputReadError = true;
    return ParseStatus::Error;
  }
  if (trackMalformedInputCrc_ && readCount > 0) {
    inputCrc_ = OptimizerFormat::crc(inputCrc_, static_cast<const uint8_t*>(buf), static_cast<size_t>(readCount));
    inputCrcLength_ = static_cast<uint32_t>(
        std::min<uint64_t>(UINT32_MAX, static_cast<uint64_t>(inputCrcLength_) + static_cast<uint32_t>(readCount)));
  }
  const int bytesAvailable = parseFile_.available();
  const bool knownEnd = parseFileSize_ > 0 && parseFileOffset_ >= parseFileSize_;
  if (bytesAvailable < 0 || (readCount == 0 && (bytesAvailable > 0 || (parseFileSize_ > 0 && !knownEnd))) ||
      (bytesAvailable == 0 && !extendStagedInput_ && parseFileSize_ > 0 && !knownEnd)) {
    LOG_ERR("EHP", "File read error");
    inputReadError = true;
    return ParseStatus::Error;
  }

  const bool done = parseFileSize_ > 0 ? knownEnd : bytesAvailable == 0;
  const XML_Status parseStatus = XML_ParseBuffer(activeParser, readCount, done);
  if (relayoutPreviewInvalid) return ParseStatus::Error;
  if (cssParser && cssParser->hasCacheLookupFailure()) {
    LOG_ERR("EHP", "CSS rule read failed during chapter layout");
    return ParseStatus::Error;
  }
  if (parseStatus == XML_STATUS_ERROR && XML_GetErrorCode(activeParser) == XML_ERROR_NO_MEMORY) {
    LOG_ERR("EHP", "XML parser ran out of memory");
    lowMemoryAbort = true;
    return ParseStatus::Error;
  }
  if (inputReadError) {
    LOG_ERR("EHP", "Aborting section parse due to chapter HTML read failure");
    return ParseStatus::Error;
  }
  if (lowMemoryAbort) {
    LOG_ERR("EHP", "Aborting section parse due to low heap");
    return ParseStatus::Error;
  }
  if (parseStatus == XML_STATUS_ERROR && !previewStopRequested) {
    if (htmlEnded_) {
      LOG_DBG("EHP", "Ignoring trailing data after </html>: %s", XML_ErrorString(XML_GetErrorCode(activeParser)));
      return ParseStatus::Done;
    }
    LOG_ERR("EHP", "Parse error at line %lu:\n%s", XML_GetCurrentLineNumber(activeParser),
            XML_ErrorString(XML_GetErrorCode(activeParser)));
    if (isPreviewBuild()) {
      return ParseStatus::Error;
    }
    malformedMarkupTruncated = true;
    if (trackMalformedInputCrc_) {
      malformedInputCrcLength_ = inputCrcLength_;
      malformedInputCrc_ = inputCrc_;
    }
    return ParseStatus::Done;
  }

  if (done || previewStopRequested || parseStatus == XML_STATUS_SUSPENDED) {
    return ParseStatus::Done;
  }
  return ParseStatus::More;
}

void ChapterHtmlSlimParser::abortParse() {
  advancePrewarm_.reset();
  advancePrewarmPending_ = false;
  pendingInlineImages.clear();
  if (activeParser) {
    destroyXmlParser(activeParser);
    activeParser = nullptr;
  }
  if (parseFile_) {
    parseFile_.close();
  }
  parseFileOffset_ = 0;
  parseFileSize_ = 0;
  parseArena_.release();
  inlineStyleBuf_ = nullptr;
  inlineStyleCount_ = 0;
  blockStyleBuf_ = nullptr;
  blockStyleCount_ = 0;
}

bool ChapterHtmlSlimParser::finishParse() {
  advancePrewarm_.reset();
  advancePrewarmPending_ = false;
  if (activeParser) {
    LOG_DBG("EHP", "Time to parse and build pages: %lu ms (free=%u, maxAlloc=%u)", millis() - parseStartTime_,
            ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    destroyXmlParser(activeParser);
    activeParser = nullptr;
  }
  parseFile_.close();
  parseFileOffset_ = 0;
  parseFileSize_ = 0;

  if (malformedMarkupTruncated) {
    LOG_DBG("EHP", "Malformed markup encountered; finalizing partial chapter content");
    flushMalformedPartialContent();
    if (lowMemoryAbort) {
      parseArena_.release();
      inlineStyleBuf_ = nullptr;
      blockStyleBuf_ = nullptr;
      return false;
    }
  }

  // Process last page if there is still text
  if (isPreviewBuild() && !previewAnchorFound) {
    LOG_ERR("EHP", "Preview anchor '%s' was not found", previewAnchor.c_str());
    abortParse();
    return false;
  }

  if (currentTextBlock && !previewStopRequested) {
    if (shouldAbortForLowMemory("final page layout")) {
      abortParse();
      return false;
    }
    makePages();
    if (lowMemoryAbort) {
      abortParse();
      return false;
    }
    if (!pendingAnchorId.empty()) {
      anchorData.push_back({std::move(pendingAnchorId), static_cast<uint16_t>(completedPageCount)});
      pendingAnchorId.clear();
      pendingAnchorFromInlineA = false;
    }
    currentTextBlock.reset();
  }
  if (!previewStopRequested && currentPage && !currentPage->elements.empty()) {
    attachPendingPublisherPageMarkers(currentPageNextY);
    completeCurrentPage(/*allowAutoFit=*/!malformedMarkupTruncated);
    completedPageCount++;
    stopPreviewIfPageLimitReached();
  }
  currentPage.reset();

  if (malformedMarkupTruncated && !appendMalformedMarkupWarningPage()) {
    LOG_ERR("EHP", "Failed to append malformed markup warning page");
    parseArena_.release();
    inlineStyleBuf_ = nullptr;
    blockStyleBuf_ = nullptr;
    return false;
  }

  if (cssParser && cssParser->hasCacheLookupFailure()) {
    LOG_ERR("EHP", "CSS rule read failed while finishing chapter layout");
    abortParse();
    return false;
  }

  parseArena_.release();
  inlineStyleBuf_ = nullptr;
  blockStyleBuf_ = nullptr;

  return true;
}

bool ChapterHtmlSlimParser::parseAndBuildPages() {
  if (!beginParse()) {
    return false;
  }
  for (;;) {
    const ParseStatus status = parseStep();
    if (status == ParseStatus::Error) {
      abortParse();
      return false;
    }
    if (status == ParseStatus::Done) {
      break;
    }
  }
  return finishParse();
}

int ChapterHtmlSlimParser::previousLineGlyphBottom() const {
  if (!currentPage) return 0;
  auto last = currentPage->elements.rbegin();
  while (last != currentPage->elements.rend() && (*last)->getTag() == TAG_PageImage &&
         static_cast<const PageImage&>(**last).isInlineImage())
    ++last;
  if (last == currentPage->elements.rend() || (*last)->getTag() != TAG_PageLine) return 0;
  const auto& previous = static_cast<const PageLine&>(**last);
  const auto& text = *previous.getBlock();
  return previous.yPos + text.maxLineHeight(renderer, fontId) + text.getRubyShift(text.maxAscender(renderer, fontId));
}

void ChapterHtmlSlimParser::addLineToPage(std::shared_ptr<TextBlock> line, const uint32_t visibleOffset,
                                          const uint32_t referenceOffset) {
  if (lowMemoryAbort || previewStopRequested) {
    return;
  }

  const auto& lineImages = currentTextBlock->currentLineImages();
  const int textHeight = textRowHeight(*line, currentTextFontId());
  if (!ruled && (line->getBlockStyle().fontSize || effectiveInlineFontSize || textHeight != effectiveLineHeight())) {
    auto style = line->getBlockStyle();
    style.lineHeight = static_cast<uint16_t>(textHeight);
    line->setBlockStyle(style);
  }
  int tallestImage = 0;
  for (const auto& image : lineImages) tallestImage = std::max<int>(tallestImage, image.height);
  const int lineHeight = std::max(textHeight, tallestImage);
  if (!currentPage) {
    if (!startNewPage("line layout")) {
      return;
    }
  }

  int contentHeight = lineHeight;
  if ((tallestImage || currentPage->elements.empty()) && !line->isEmpty()) {
    const int font = currentTextFontId();
    const int drawnHeight = line->maxLineHeight(renderer, font) +
                            line->getRubyShift(line->maxAscender(renderer, font)) +
                            line->getBlockStyle().ruledTextOffset;
    contentHeight += std::max(0, drawnHeight - textHeight);
  }

  // CrossPoint #3875 (Phạm Bình An): charge initial CSS spacing only
  // when the first actual line is emitted, including incremental flushes.
  if (wordsExtractedInBlock == 0) {
    const auto& style = currentTextBlock->getBlockStyle();
    if (style.marginTop > 0) currentPageNextY += style.marginTop;
    if (style.paddingTop > 0) currentPageNextY += style.paddingTop;
  }

  if (tallestImage) {
    currentPageNextY = std::max<int>(currentPageNextY, previousLineGlyphBottom() - (lineHeight - tallestImage));
  }

  // A navigation page must not silently discard later Contents entries when
  // compact text fits more rows than the existing bounded per-page link store.
  // Keep the ordinary note and reading layouts unchanged.
  bool navigationLinkPageBreak = false;
  if (paginateNavigationLinks && !currentPage->elements.empty()) {
    std::bitset<256> seen;
    size_t count = currentPage->footnotes.size();
    for (const auto& note : currentPage->footnotes) seen.set(note.linkId);
    const auto countLink = [&](const uint8_t id) {
      if (id && !seen.test(id)) {
        seen.set(id);
        ++count;
      }
    };
    for (uint16_t i = 0; i < line->wordCount(); ++i) countLink(line->wordLinkId(i));
    for (const auto& image : lineImages) {
      const auto it = std::find_if(pendingInlineImages.begin(), pendingInlineImages.end(),
                                   [&image](const PendingInlineImage& pending) { return pending.id == image.id; });
      if (it != pendingInlineImages.end()) countLink(it->linkId);
    }
    navigationLinkPageBreak = count > Page::MAX_FOOTNOTES_PER_PAGE;
  }

  if (currentPage->elements.empty()) {
    // A first-line top inset can use only the space left after fitting its contents.
    currentPageNextY = std::min<int>(currentPageNextY, std::max(0, viewportHeight - contentHeight));
  } else if (navigationLinkPageBreak || currentPageNextY + contentHeight > viewportHeight) {
    completeCurrentPage(/*allowAutoFit=*/!navigationLinkPageBreak);
    completedPageCount++;
    stopPreviewIfPageLimitReached();
    if (previewStopRequested) {
      return;
    }
    if (!startNewPage("line page break")) {
      return;
    }
  }

  setCurrentPageVisibleOffset(visibleOffset, referenceOffset);

  // Keep a link available on every page where its text is visible. Usually this
  // adds one compact entry; a long wrapped link can span lines or pages.
  const auto addLineLink = [&](const uint8_t linkId) {
    if (linkId == 0) return;
    // Fragment layout can emit a linked line before </a> queues its final
    // word index. The active link already has the href and display label.
    if (insideFootnoteLink && linkId == currentFootnote.linkId) {
      currentPage->addFootnote(currentFootnote.number, currentFootnote.href, linkId);
      return;
    }
    const auto entry = std::find_if(pendingFootnotes.begin(), pendingFootnotes.end(),
                                    [linkId](const auto& pending) { return pending.second.linkId == linkId; });
    if (entry != pendingFootnotes.end()) {
      currentPage->addFootnote(entry->second.number, entry->second.href, entry->second.linkId);
    }
  };
  for (uint16_t i = 0; i < line->wordCount(); ++i) addLineLink(line->wordLinkId(i));

  // Track cumulative words to retire links after laying out their final word.
  const auto wordsOnLine = line->wordCount() + lineImages.size();
  wordsExtractedInBlock += wordsOnLine;
  wordsLaidOut += wordsOnLine;
  // A marker after the last word on this line belongs with the following
  // content, which may be in a different paragraph or on a different page.
  attachPendingPublisherPageMarkers(currentPageNextY, /*includeLineEnd=*/false);

  // Apply horizontal left inset (margin + padding) as x position offset
  const int16_t xOffset = line->getBlockStyle().leftInset();
  if (!line->isEmpty()) {
    // A taller inline image raises the line's top edge; keep the text beside
    // its lower edge instead of leaving it stranded above the image.
    auto pageLine = makeUniqueNoThrow<PageLine>(
        line, xOffset, currentPageNextY + lineHeight - textHeight + line->getBlockStyle().ruledTextOffset);
    if (!pageLine) {
      LOG_ERR("EHP", "Failed to create PageLine");
      lowMemoryAbort = true;
      return;
    }
    currentPage->elements.push_back(std::move(pageLine));
  }
  for (const auto& image : lineImages) {
    const auto it = std::find_if(pendingInlineImages.begin(), pendingInlineImages.end(),
                                 [&image](const PendingInlineImage& pending) { return pending.id == image.id; });
    if (it == pendingInlineImages.end()) {
      LOG_ERR("EHP", "Missing inline image %u", image.id);
      lowMemoryAbort = true;
      return;
    }
    auto pageImage = makeUniqueNoThrow<PageImage>(std::move(it->block), xOffset + image.x,
                                                  currentPageNextY + lineHeight - image.height, true, it->linkId);
    if (!pageImage) {
      LOG_ERR("EHP", "Failed to create inline PageImage");
      lowMemoryAbort = true;
      return;
    }
    currentPage->elements.push_back(std::move(pageImage));
    addLineLink(it->linkId);
    pendingInlineImages.erase(it);
  }
  auto footnoteIt = pendingFootnotes.begin();
  while (footnoteIt != pendingFootnotes.end() && footnoteIt->first <= wordsExtractedInBlock) {
    currentPage->addFootnote(footnoteIt->second.number, footnoteIt->second.href, footnoteIt->second.linkId);
    ++footnoteIt;
  }
  pendingFootnotes.erase(pendingFootnotes.begin(), footnoteIt);

  markCurrentPageFromCurrentTextBlock();
  noteContent(currentPageNextY, currentPageNextY + lineHeight);
  currentPageNextY += lineHeight;
}

int ChapterHtmlSlimParser::textRowHeight(TextBlock& line, int rowFont) const {
  const int requested = std::max(1, static_cast<int>(line.maxLineHeight(renderer, rowFont) * lineCompression + 0.5f)) +
                        line.getRubyShift(line.maxAscender(renderer, rowFont));
  if (!ruled) return requested;
  const auto layout = line.ruledLayout(renderer, rowFont, requested);
  auto style = line.getBlockStyle();
  style.lineHeight = layout.height;
  style.ruledTextOffset = layout.offset;
  line.setBlockStyle(style);
  return layout.height;
}

int ChapterHtmlSlimParser::effectiveLineHeight() const {
  return std::max(1, static_cast<int>(renderer.getLineHeight(currentTextFontId()) * lineCompression + 0.5f));
}

void ChapterHtmlSlimParser::makePages(const bool completeBlock, const bool addParagraphSpacing) {
  if (shouldAbortForLowMemory("page layout")) {
    return;
  }

  if (!currentTextBlock) {
    LOG_ERR("EHP", "!! No text block to make pages for !!");
    return;
  }

  if (!currentPage) {
    if (!startNewPage("page layout")) {
      return;
    }
  }

  // An entire image-only block is artwork, not prose. Keep its source alignment
  // even when the reader overrides paragraph alignment. Wait until final layout
  // so text after an inline image still uses the reader's preference. Previously
  // flushed prose or <br> fragments must not turn an image-only tail into an ornament.
  if (completeBlock && embeddedStyle && !currentTextBlock->getBlockStyle().fromBrElement &&
      wordsExtractedInBlock == 0 && !pendingInlineImages.empty() &&
      currentTextBlock->size() == pendingInlineImages.size()) {
    auto style = currentTextBlock->getBlockStyle();
    if (style.publisherAlignment != CssTextAlign::None) {
      style.alignment = style.publisherAlignment;
      style.textAlignDefined = true;
      currentTextBlock->setBlockStyle(style);
    }
  }

  const BlockStyle& blockStyle = currentTextBlock->getBlockStyle();
  const int lineHeight = effectiveLineHeight();

  if (!layoutText(true)) {
    LOG_ERR("EHP", "Failed to lay out text block");
    lowMemoryAbort = true;
    return;
  }
  if (lowMemoryAbort) {
    return;
  }

  // Fallback: transfer any remaining pending footnotes to current page.
  // Normally addLineToPage handles this via word-index tracking, but this catches
  // edge cases where a footnote's word index equals the exact block size.
  if (!pendingFootnotes.empty() && currentPage) {
    for (const auto& [idx, fn] : pendingFootnotes) {
      currentPage->addFootnote(fn.number, fn.href, fn.linkId);
    }
    pendingFootnotes.clear();
  }
  // Apply bottom spacing after the paragraph (stored in pixels)
  if (blockStyle.marginBottom > 0) {
    currentPageNextY += blockStyle.marginBottom;
  }
  if (blockStyle.paddingBottom > 0) {
    currentPageNextY += blockStyle.paddingBottom;
  }

  // Extra paragraph spacing if enabled (default behavior)
  if (addParagraphSpacing && extraParagraphSpacing) {
    currentPageNextY += lineHeight / 2;
  }

  if (blockStyle.pageBreakAfter && currentPage && !currentPage->elements.empty()) {
    completeCurrentPage();
    completedPageCount++;
    stopPreviewIfPageLimitReached();
    if (previewStopRequested) {
      return;
    }
    currentPageNextY = 0;
  }
}
