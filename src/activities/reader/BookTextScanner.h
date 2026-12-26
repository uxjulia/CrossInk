#pragma once

#include <Print.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

// Streams one chapter's XHTML and finds whole-word, case-insensitive matches
// of a query in its visible text. Memory use is fixed: a small context ring
// plus the hits themselves, never the chapter.
//
// The query can use '*' for a free (zero or more characters, bounded by
// MAX_WILDCARD_SPAN) run and '^' for exactly one arbitrary character. A
// leading/trailing '*' also drops the whole-word boundary check on that
// side, since the match can then start or end mid-word.
class BookTextScanner final : public Print {
 public:
  static constexpr size_t MAX_HITS = 200;
  static constexpr size_t SNIPPET_BYTES = 80;
  struct Hit {
    uint32_t byteOffset = 0;
    float chapterProgress = 0;
    uint16_t spineIndex = 0;
    uint16_t paragraphIndex = UINT16_MAX;
    int16_t tocIndex = -1;
    uint8_t bookPercent = 0;
    uint8_t snippetMatchOffset = 0;
    uint8_t snippetMatchLength = 0;

    // A wildcard can span several rendered words. Resolve those words from
    // the actual hit, keeping any partial-word boundaries from the query.
    std::string previewQuery(const std::string& query) const {
      if (!snippetMatchLength || query.find_first_of("*^") == std::string::npos) return query;
      std::string text(snippet + snippetMatchOffset, snippetMatchLength);
      // Match setQuery's treatment of spaces around the keyboard input.
      if (query[query.find_first_not_of(' ')] == '*') text.insert(0, 1, '*');
      if (query[query.find_last_not_of(' ')] == '*') text.push_back('*');
      return text;
    }
    char snippet[SNIPPET_BYTES + 1] = {};
  };

  // Grow without moving earlier snippets or requiring a large contiguous allocation.
  class Results {
   public:
    size_t size() const { return count; }
    bool empty() const { return count == 0; }
    Hit& operator[](size_t i) const { return blocks[i / BLOCK][i % BLOCK]; }
    Hit* append();
    void swap(Results& other) {
      blocks.swap(other.blocks);
      std::swap(count, other.count);
    }

   private:
    static constexpr size_t BLOCK = 8;
    std::array<std::unique_ptr<Hit[]>, (MAX_HITS + BLOCK - 1) / BLOCK> blocks;
    size_t count = 0;
  };

  static constexpr size_t MAX_QUERY_BYTES = 64;
  // How far a '*' may stretch before a match attempt is abandoned. Keeps a
  // wildcard hit's snippet about as local as a plain one's, and bounds how far
  // the ring buffer's context lookback below has to reach back for it.
  static constexpr uint32_t MAX_WILDCARD_SPAN = 48;

  // Returns false when the query is empty or too long to search.
  bool setQuery(const std::string& query);
  void beginChapter(uint16_t spineIndex);
  // Finalizes snippets still waiting for trailing context.
  void endChapter(uint32_t chapterSize = 0);

  size_t write(uint8_t c) override;
  size_t write(const uint8_t* buffer, size_t size) override;

  bool limitReached() const { return failed || hits.size() >= MAX_HITS; }

  Results hits;
  bool failed = false;

 private:
  static constexpr size_t RING = 256;
  static constexpr size_t SNIPPET_BEFORE = 24;
  static constexpr size_t SNIPPET_AFTER = 36;
  static constexpr size_t MAX_PENDING = 4;

  enum class Mode : uint8_t { Text, Tag, Comment, Cdata, Entity };

  void feed(uint8_t c);
  void handleTagEnd();
  void emit(uint8_t c);
  void advanceMatch(uint8_t folded);
  void emitBoundary();
  void flushEntity(bool terminated);
  void confirmCandidate(bool nextIsWordChar);
  void appendTrailing(uint8_t c);
  void closePending();
  uint8_t ringAt(uint32_t absolute) const { return ring[absolute % RING]; }

  uint8_t pattern[MAX_QUERY_BYTES + 1] = {};
  size_t patternLength = 0;
  bool literal = false;
  // Literal queries use KMP. Wildcards retain overlapping candidate prefixes
  // and their byte lengths, bounded by the visible-text ring.
  uint8_t failure[MAX_QUERY_BYTES] = {};
  struct Prefix {
    uint8_t length = 0;
    uint8_t gap = 0;
  };
  Prefix prefixes[MAX_QUERY_BYTES] = {};
  uint8_t continuation = 0;
  uint8_t charBytes = 0;
  void advanceWildcard(uint8_t c);
  bool leadingWildcard = false;
  bool trailingWildcard = false;

  // Per chapter.
  uint16_t spine = 0;
  uint32_t bytesSeen = 0;
  uint16_t paragraph = 0;
  Mode mode = Mode::Text;
  char tagName[12] = {};
  uint8_t tagNameLen = 0;
  bool tagNameDone = false;
  bool tagClosing = false;
  bool tagSelfClosing = false;
  uint16_t skipDepth = 0;
  uint8_t quote = 0;
  uint8_t commentDashes = 0;
  uint8_t cdataBrackets = 0;
  bool hidden = false;
  uint8_t attributeLength = 0;
  char attribute[7] = {};
  char entity[12] = {};
  uint8_t entityLen = 0;
  bool lastWasSpace = true;
  bool heldC2 = false;  // first byte of a possible raw soft hyphen

  // Emitted visible text, as a ring of the most recent bytes.
  uint8_t ring[RING] = {};
  uint32_t emitted = 0;
  uint32_t blockStart = 0;  // emitted count at the current block's start
  size_t matched = 0;       // literal prefix length or highest active wildcard prefix
  bool candidate = false;   // a match ended on the previous byte; waiting for the next byte
  uint32_t candidateStart = 0;
  uint32_t candidateOffset = 0;
  uint16_t candidateParagraph = 0;

  struct Pending {
    size_t hitIndex;
    size_t length;
    size_t remaining;
  };
  Pending pending[MAX_PENDING] = {};
  size_t pendingCount = 0;
  uint32_t lastYieldMs = 0;
};
