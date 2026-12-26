#include "BookTextScanner.h"

#include <Arduino.h>
#include <Epub/htmlEntities.h>
#include <Memory.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {
constexpr const char* ELLIPSIS = "\xE2\x80\xA6";

inline uint8_t foldAscii(const uint8_t c) { return (c >= 'A' && c <= 'Z') ? static_cast<uint8_t>(c + 32) : c; }

// Letters and digits continue a word. Bytes of multi-byte UTF-8 characters
// count as boundaries so "Vin’s" (curly apostrophe) still matches "Vin".
inline bool isWordByte(const uint8_t c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

inline bool isTag(const char* name, const char* expected) { return std::strcmp(name, expected) == 0; }

bool isBlockTag(const char* name) {
  static constexpr const char* blocks[] = {"p",  "div", "br", "li", "h1", "h2", "h3",         "h4",      "h5",
                                           "h6", "tr",  "td", "th", "dd", "dt", "blockquote", "section", "hr"};
  return std::any_of(std::begin(blocks), std::end(blocks), [name](const char* block) { return isTag(name, block); });
}

// Drop a multi-byte UTF-8 character cut off at the end of the string.
void trimIncompleteUtf8Tail(char* text, size_t length) {
  text[length] = 0;
  if (!length) return;
  size_t pos = length - 1;
  while (pos && (text[pos] & 0xC0) == 0x80) --pos;
  const auto lead = static_cast<uint8_t>(text[pos]);
  const size_t expected = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
  if (length - pos < expected) text[pos] = 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// BookTextScanner
// ---------------------------------------------------------------------------

BookTextScanner::Hit* BookTextScanner::Results::append() {
  if (count == MAX_HITS) return nullptr;
  if (count % BLOCK == 0) {
    // At most 25 chunks of 800 bytes, only while search results are in use.
    auto& block = blocks[count / BLOCK];
    block = makeUniqueNoThrow<Hit[]>(BLOCK);
    if (!block) return nullptr;
  }
  return &(*this)[count++];
}

bool BookTextScanner::setQuery(const std::string& raw) {
  const auto start = raw.find_first_not_of(' ');
  const auto end = raw.find_last_not_of(' ');
  if (start == std::string::npos || end - start >= MAX_QUERY_BYTES) return false;
  leadingWildcard = raw[start] == '*';
  trailingWildcard = raw[end] == '*';
  literal = raw.find_first_of("*^") == std::string::npos;
  size_t n = 0;
  for (size_t i = start; i <= end; ++i) {
    if (raw[i] == '*' && (!n || pattern[n - 1] == '*')) continue;
    pattern[n++] = foldAscii(raw[i]);
  }
  if (n && pattern[n - 1] == '*') --n;
  if (!n) return false;
  pattern[n] = 0;
  patternLength = n;
  if (literal) {
    size_t k = 0;
    for (size_t i = 1; i < n; ++i) {
      while (k && pattern[k] != pattern[i]) k = failure[k - 1];
      if (pattern[k] == pattern[i]) ++k;
      failure[i] = k;
    }
  }
  return true;
}

void BookTextScanner::beginChapter(const uint16_t spineIndex) {
  spine = spineIndex;
  bytesSeen = 0;
  paragraph = 0;
  mode = Mode::Text;
  tagNameLen = 0;
  tagNameDone = false;
  tagClosing = false;
  tagSelfClosing = false;
  skipDepth = 0;
  entityLen = 0;
  heldC2 = false;
  lastWasSpace = true;
  emitted = 0;
  blockStart = 0;
  if (matched && !literal) std::fill_n(prefixes, matched + 1, Prefix{});
  matched = 0;
  continuation = 0;
  candidate = false;
  pendingCount = 0;
}

void BookTextScanner::endChapter(uint32_t chapterSize) {
  if (mode == Mode::Entity) flushEntity(false);
  if (heldC2) {
    heldC2 = false;
    emit(0xC2);
  }
  if (candidate) confirmCandidate(false);
  closePending();
  const float total = static_cast<float>(std::max(chapterSize, std::max<uint32_t>(1, bytesSeen)));
  for (size_t i = hits.size(); i && hits[i - 1].spineIndex == spine; --i) {
    auto& hit = hits[i - 1];
    hit.chapterProgress = static_cast<float>(hit.byteOffset) / total;
  }
}

size_t BookTextScanner::write(const uint8_t c) {
  if (limitReached() && pendingCount == 0) return 0;
  feed(c);
  return 1;
}

size_t BookTextScanner::write(const uint8_t* buffer, const size_t size) {
  // Returning less than size asks the reader to stop streaming this chapter.
  if (limitReached() && pendingCount == 0) return 0;
  for (size_t i = 0; i < size; ++i) {
    const uint8_t c = buffer[i];
    // Plain ASCII dominates novels. Avoid the markup and wildcard state machines
    // until a possible word start, whitespace, or trailing context needs attention.
    if (literal && mode == Mode::Text && !skipDepth && !heldC2 && !candidate && !pendingCount && c > ' ' && c < 128 &&
        c != '<' && c != '&' && !matched && foldAscii(c) != pattern[0]) {
      ++bytesSeen;
      lastWasSpace = false;
      ring[emitted++ % RING] = c;
    } else {
      feed(c);
    }
  }
  // Long chapters can take seconds; let the idle task run so the watchdog stays quiet.
  const uint32_t now = millis();
  if (now - lastYieldMs > 40) {
    delay(1);
    lastYieldMs = millis();
  }
  return size;
}

void BookTextScanner::feed(const uint8_t c) {
  ++bytesSeen;
  switch (mode) {
    case Mode::Cdata:
      // Only the final two brackets of ]]> are markup. Keep them across writes.
      if (c == '>' && cdataBrackets == 2) {
        mode = Mode::Text;
        return;
      }
      if (c == ']') {
        if (cdataBrackets < 2)
          ++cdataBrackets;
        else if (!skipDepth)
          emit(']');
        return;
      }
      while (cdataBrackets) {
        --cdataBrackets;
        if (!skipDepth) emit(']');
      }
      [[fallthrough]];
    case Mode::Text:
      if (mode == Mode::Text && c == '<') {
        mode = Mode::Tag;
        quote = attributeLength = 0;
        hidden = false;
        tagNameLen = 0;
        tagNameDone = false;
        tagClosing = false;
        tagSelfClosing = false;
        return;
      }
      if (mode == Mode::Text && c == '&') {
        mode = Mode::Entity;
        entityLen = 0;
        return;
      }
      if (skipDepth) return;
      // A raw soft hyphen (U+00AD, bytes C2 AD) is invisible and must not split words.
      if (heldC2) {
        heldC2 = false;
        if (c == 0xAD) return;
        if (c == 0xA0) {
          emit(' ');
          return;
        }
        emit(0xC2);
      }
      if (c == 0xC2) {
        heldC2 = true;
        return;
      }
      emit(c);
      return;

    case Mode::Comment:
      if (c == '>' && commentDashes >= 2) mode = Mode::Text;
      commentDashes = c == '-' ? std::min<int>(2, commentDashes + 1) : 0;
      return;

    case Mode::Tag:
      if (quote) {
        if (c == quote) quote = 0;
        return;
      }
      if (c == '"' || c == '\'') {
        quote = c;
        return;
      }
      if (attributeLength && (c == '=' || c <= ' ' || c == '>' || c == '/')) {
        if (attributeLength == 6 && std::memcmp(attribute, "hidden", 6) == 0) hidden = true;
        attributeLength = 0;
      }
      if (c == '>') {
        tagName[tagNameLen] = '\0';
        handleTagEnd();
        mode = Mode::Text;
        return;
      }
      if (!tagNameDone) {
        if (tagNameLen == 0 && c == '/' && !tagClosing) {
          tagClosing = true;
          return;
        }
        if (isWordByte(c) || c == '!' || c == '-' || c == '[') {
          if (tagNameLen < sizeof(tagName) - 1) tagName[tagNameLen++] = static_cast<char>(foldAscii(c));
          if (tagNameLen == 3 && std::memcmp(tagName, "!--", 3) == 0) {
            mode = Mode::Comment;
            commentDashes = 0;
          } else if (tagNameLen == 8 && std::memcmp(tagName, "![cdata[", 8) == 0) {
            mode = Mode::Cdata;
            cdataBrackets = 0;
          }
          return;
        }
        tagNameDone = true;
      }
      if (c > ' ' && c != '=' && c != '/' && attributeLength < sizeof(attribute)) {
        attribute[attributeLength++] = foldAscii(c);
      }
      tagSelfClosing = c == '/';
      return;

    case Mode::Entity:
      if (c == ';') {
        flushEntity(true);
        mode = Mode::Text;
        return;
      }
      if ((isWordByte(c) || c == '#') && entityLen < sizeof(entity) - 1) {
        entity[entityLen++] = static_cast<char>(c);
        return;
      }
      // Not an entity after all: emit what was collected, then reprocess c as text.
      flushEntity(false);
      mode = Mode::Text;
      --bytesSeen;
      feed(c);
      return;
  }
}

void BookTextScanner::flushEntity(const bool terminated) {
  entity[entityLen] = '\0';
  if (skipDepth) return;
  if (!terminated) {
    emit('&');
    for (size_t i = 0; i < entityLen; ++i) emit(entity[i]);
    return;
  }
  char buffer[sizeof(entity) + 2] = {};
  const char* decoded = buffer;
  if (entity[0] == '#') {
    const bool hex = entity[1] == 'x' || entity[1] == 'X';
    const auto code = std::strtoul(entity + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
    if (code && code <= 0x10ffff && (code < 0xd800 || code > 0xdfff)) utf8AppendCodepoint(buffer, code);
  } else if (isTag(entity, "apos")) {
    decoded = "'";
  } else {
    buffer[0] = '&';
    std::memcpy(buffer + 1, entity, entityLen);
    buffer[entityLen + 1] = ';';
    decoded = lookupHtmlEntity(buffer, entityLen + 2);
  }
  if (!decoded || !*decoded || isTag(decoded, "\xc2\xa0"))
    emit(' ');
  else if (!isTag(decoded, "\xc2\xad")) {
    while (*decoded) emit(static_cast<uint8_t>(*decoded++));
  }
}

void BookTextScanner::handleTagEnd() {
  if (skipDepth) {
    if (tagClosing)
      --skipDepth;
    else if (!tagSelfClosing && tagNameLen && tagName[0] != '!' && skipDepth < UINT16_MAX)
      ++skipDepth;
    return;
  }
  // Count <p> the same way the chapter parser numbers paragraphs, so a hit
  // can be resolved to the page holding that paragraph.
  if (!tagClosing && isTag(tagName, "p") && paragraph < UINT16_MAX - 1) ++paragraph;
  if (!tagClosing && (hidden || isTag(tagName, "head") || isTag(tagName, "script") || isTag(tagName, "style"))) {
    if (!tagSelfClosing) skipDepth = 1;
    return;
  }
  if (isTag(tagName, "br")) {
    emit(' ');
    return;
  }
  if (!isBlockTag(tagName)) return;
  emitBoundary();
}

void BookTextScanner::emitBoundary() {
  if (candidate) confirmCandidate(false);
  // A structural separator ends a word, but cannot itself satisfy '^'.
  lastWasSpace = true;
  if (matched && !literal) std::fill_n(prefixes, matched + 1, Prefix{});
  matched = 0;
  continuation = 0;
  closePending();
  blockStart = emitted;
}

void BookTextScanner::emit(uint8_t c) {
  if (c == '\n' || c == '\r' || c == '\t') c = ' ';
  if (c == ' ') {
    if (lastWasSpace) return;
    lastWasSpace = true;
  } else {
    lastWasSpace = false;
  }

  if (candidate) confirmCandidate(isWordByte(c));

  ring[emitted % RING] = c;
  ++emitted;
  if (pendingCount > 0) appendTrailing(c);

  const auto folded = foldAscii(c);
  if (!matched && !continuation && folded != pattern[0] && pattern[0] != '^') return;
  if (literal)
    advanceMatch(folded);
  else
    advanceWildcard(folded);
}

void BookTextScanner::advanceMatch(const uint8_t folded) {
  while (matched && pattern[matched] != folded) matched = failure[matched - 1];
  if (pattern[matched] == folded) ++matched;
  if (matched != patternLength) return;
  matched = failure[matched - 1];
  const uint32_t start = emitted - patternLength;
  if (start != blockStart && isWordByte(ringAt(start - 1))) return;
  candidate = true;
  candidateStart = start;
  candidateOffset = bytesSeen;
  candidateParagraph = paragraph;
}

void BookTextScanner::advanceWildcard(const uint8_t c) {
  // Advance once per UTF-8 character so '^' consumes a complete character.
  if (continuation && (c & 0xc0) == 0x80) {
    if (--continuation) return;
  } else {
    charBytes = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
    continuation = charBytes - 1;
    if (continuation) return;
  }
  const uint32_t start = emitted - charBytes;
  const bool allowStart = leadingWildcard || start == blockStart || !isWordByte(ringAt(start - 1));
  // Walk backwards so a prefix advanced on this character cannot consume it twice.
  const size_t last = matched;
  matched = 0;
  for (int i = static_cast<int>(last); i >= 0; --i) {
    const Prefix previous = prefixes[i];
    if (i ? !previous.length : !allowStart) continue;
    prefixes[i] = {};
    const size_t length = previous.length + charBytes;
    if (length >= RING) continue;
    size_t token = i;
    if (pattern[token] == '*') {
      if (previous.gap + charBytes <= MAX_WILDCARD_SPAN) {
        prefixes[i] = {static_cast<uint8_t>(length), static_cast<uint8_t>(previous.gap + charBytes)};
        matched = std::max(matched, token);
      }
      ++token;
    }
    if (pattern[token] == '^') {
      ++token;
    } else {
      size_t j = 0;
      while (j < charBytes && pattern[token + j] && pattern[token + j] == foldAscii(ringAt(start + j))) ++j;
      if (j != charBytes) continue;
      token += j;
    }
    if (token == patternLength) {
      candidate = true;
      candidateStart = emitted - length;
      candidateOffset = bytesSeen;
      candidateParagraph = paragraph;
    } else {
      prefixes[token] = {static_cast<uint8_t>(length), 0};
      matched = std::max(matched, token);
    }
  }
}

void BookTextScanner::confirmCandidate(const bool nextIsWordChar) {
  candidate = false;
  // A trailing '*' means the match can end mid-word, so it skips this boundary check.
  if ((nextIsWordChar && !trailingWildcard) || limitReached()) return;

  // A confirmed wildcard hit consumes its span. Discard older alternatives
  // so "a*b" cannot report the same start again at a later word ending.
  if (!literal && matched && !trailingWildcard) {
    std::fill_n(prefixes, matched + 1, Prefix{});
    matched = 0;
  }
  // Leading context: back to the block start or SNIPPET_BEFORE bytes, whichever is closer.
  uint32_t from = candidateStart > SNIPPET_BEFORE ? candidateStart - SNIPPET_BEFORE : 0;
  from = std::max(from, blockStart);
  if (emitted > RING - 1) from = std::max<uint32_t>(from, emitted - static_cast<uint32_t>(RING - 1));
  bool cutLeading = from > blockStart;
  if (cutLeading) {
    // Start at a whole word.
    uint32_t space = from;
    while (space < candidateStart && ringAt(space) != ' ') ++space;
    if (space < candidateStart) from = space + 1;
  }
  // Never start inside a multi-byte character.
  while (from < candidateStart && (ringAt(from) & 0xC0) == 0x80) ++from;

  auto* slot = hits.append();
  if (!slot) {
    failed = true;
    return;
  }
  Hit& hit = *slot;
  hit.spineIndex = spine;
  hit.paragraphIndex = candidateParagraph == 0 ? UINT16_MAX : candidateParagraph;
  hit.byteOffset = candidateOffset;
  // Preserve the match before spending the remaining space on context.
  const size_t span = emitted - candidateStart;
  if (span >= SNIPPET_BYTES || emitted - from > SNIPPET_BYTES - 3) from = candidateStart;
  size_t len = 0;
  if (cutLeading && emitted - from <= SNIPPET_BYTES - 3) {
    std::memcpy(hit.snippet, ELLIPSIS, 3);
    len = 3;
  }
  hit.snippetMatchOffset = len + candidateStart - from;
  hit.snippetMatchLength = span <= SNIPPET_BYTES ? static_cast<uint8_t>(span) : 0;
  for (uint32_t i = from; i < emitted && len < SNIPPET_BYTES; ++i) hit.snippet[len++] = ringAt(i);
  if (pendingCount < MAX_PENDING && len + 3 < SNIPPET_BYTES) {
    pending[pendingCount++] = {hits.size() - 1, len, std::min(SNIPPET_AFTER, SNIPPET_BYTES - len - 3)};
  } else {
    trimIncompleteUtf8Tail(hit.snippet, len);
  }
}

void BookTextScanner::appendTrailing(const uint8_t c) {
  size_t kept = 0;
  for (size_t i = 0; i < pendingCount; ++i) {
    Pending p = pending[i];
    char* snippet = hits[p.hitIndex].snippet;
    snippet[p.length++] = c;
    if (--p.remaining == 0) {
      trimIncompleteUtf8Tail(snippet, p.length);
      std::strcat(snippet, ELLIPSIS);
    } else {
      pending[kept++] = p;
    }
  }
  pendingCount = kept;
}

void BookTextScanner::closePending() {
  for (size_t i = 0; i < pendingCount; ++i) {
    auto& p = pending[i];
    char* snippet = hits[p.hitIndex].snippet;
    while (p.length && snippet[p.length - 1] == ' ') --p.length;
    trimIncompleteUtf8Tail(snippet, p.length);
  }
  pendingCount = 0;
}
