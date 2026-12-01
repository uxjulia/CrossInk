#pragma once

// Speculate only within the visible section. Track a real backward page turn
// separately from jumps/reflows so opening an earlier position still reads forward.
class IdleTtfLookahead {
 public:
  void noteTurn(const bool forward, const int spine, const int page) {
    backwardTargetSpine_ = forward ? -1 : spine;
    backwardTargetPage_ = page;
  }

  void presented(const int spine, const int page, const int pageCount) {
    // A pending -1 page denotes the end of the previous section. Page zero
    // always starts forward, including a one-page chapter.
    if (page == 0) {
      backward_ = false;
    } else if (spine == backwardTargetSpine_ &&
               (page == backwardTargetPage_ || (backwardTargetPage_ == -1 && page == pageCount - 1))) {
      backward_ = true;
    } else if (spine != spine_ || page != page_) {
      backward_ = false;
    }
    backwardTargetSpine_ = -1;
    spine_ = spine;
    page_ = page;
    distance_ = 1;
  }

  bool matches(const int spine, const int page) const { return spine == spine_ && page == page_; }
  int spine() const { return spine_; }

  int targetPage(const int pageCount) const {
    if (page_ < 0 || page_ >= pageCount || distance_ > 5) return -1;
    if (backward_) return page_ >= distance_ ? page_ - distance_ : -1;
    return distance_ < pageCount - page_ ? page_ + distance_ : -1;
  }

  void advance() { ++distance_; }

 private:
  int spine_ = -1;
  int page_ = -1;
  int backwardTargetSpine_ = -1;
  int backwardTargetPage_ = -1;
  int distance_ = 1;
  bool backward_ = false;
};
