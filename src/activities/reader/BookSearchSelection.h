#pragma once

#include "BookTextScanner.h"
// Move the same chunks between the list and preview. No second copy for stepping.
struct BookSearchSelection {
  int selected = -1;
  BookTextScanner::Results listHits;

  void releaseList() {
    selected = -1;
    BookTextScanner::Results{}.swap(listHits);
  }
};
