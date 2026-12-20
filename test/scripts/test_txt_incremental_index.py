#!/usr/bin/env python3
"""Exercise the production TXT index with deterministic page boundaries."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[2] / 'src/activities/reader/TxtReaderActivity.cpp').read_text()
start = source.index('void TxtReaderActivity::updatePageEstimate()')
end = source.index('uint16_t TxtReaderActivity::fitPageLineSpacing', start)
progress = source.index('void TxtReaderActivity::loadProgress()')
with tempfile.TemporaryDirectory() as folder:
    d = Path(folder)
    (d / 'methods.inc').write_text(source[start:end] + source[progress:source.index('bool TxtReaderActivity::loadPageIndexCache(', progress)])
    (d / 'run.cpp').write_text(r'''
#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#define LOG_ERR(...)
#define makeUniqueNoThrow std::make_unique
constexpr size_t CHUNK_SIZE = 8192;
void vTaskDelay(int) {}
bool openFile = false;
std::vector<uint8_t> progress;
struct HalFile {
  int read(uint8_t* p, size_t) {std::copy(progress.begin(), progress.end(), p);return progress.size();}
  void close() {openFile = false;}
};
struct FakeStorage {
  bool openFileForRead(const char*,const std::string&,HalFile&) {return openFile = !progress.empty();}
} Storage;
namespace OwnedFileSwap {bool recover(const std::string&){return true;}}
struct TxtReaderActivity {
  size_t getFileSize() const {return 975;}
  std::string getCachePath() const {return "";}
  TxtReaderActivity* txt=this;
  std::vector<size_t> pageOffsets{0};
  bool indexing=true, initialized=false, resumeFailed=false, idleIndexPaused=false;
  int currentPage=0,totalPages=1,writes=0,reads=0,failAt=-1,renderer=0;
  struct Feedback {void showIndexing(int){}} openingFeedback;
  void savePageIndexCache(){assert(!indexing && pageOffsets.size()==10);++writes;}
  bool loadPageAtOffset(size_t o, void*, size_t& next, uint8_t*) {
    assert(!openFile);
    next=std::min(o+100,getFileSize());
    return reads++!=failAt;
  }
  void updatePageEstimate();
  void appendBoundary(size_t);
  void extendIndex(size_t);
  void indexThrough(size_t);
  void loadProgress();
};
#include "methods.inc"
int main(){
  TxtReaderActivity r;
  r.loadProgress();
  assert(r.reads==0 && r.writes==0);
  r.appendBoundary(100);
  r.extendIndex(1);
  assert(r.indexing && r.pageOffsets.back()==200 && r.writes==0 && r.totalPages>3);
  r.extendIndex(100);
  assert(!r.indexing && r.totalPages==10 && r.writes==1);
  progress={2,0,194,1,0,0}; // byte 450 after a layout change
  TxtReaderActivity resume;
  resume.loadProgress();
  assert(resume.currentPage==4 && resume.indexing && !resume.writes);
  TxtReaderActivity interrupted;
  interrupted.failAt=1;
  interrupted.loadProgress();
  assert(interrupted.resumeFailed && !interrupted.writes);
  TxtReaderActivity idle;
  idle.initialized=true;
  idle.failAt=0;
  idle.extendIndex(1);
  assert(idle.indexing && idle.idleIndexPaused && !idle.resumeFailed && !idle.writes);
  idle.appendBoundary(100);
  assert(!idle.idleIndexPaused);
  idle.extendIndex(1);
  assert(idle.pageOffsets.back()==200 && idle.indexing);
  progress={6,0};
  TxtReaderActivity legacy;
  legacy.loadProgress();
  assert(legacy.currentPage==6 && legacy.pageOffsets.at(6)==600 && legacy.indexing);
  const auto reads=legacy.reads;
  legacy.loadProgress();
  assert(legacy.reads==reads);
  progress={8,0};
  legacy.loadProgress();
  assert(legacy.reads==reads+2 && legacy.pageOffsets.back()==800);
  progress={99,0};
  TxtReaderActivity eof;
  eof.loadProgress();
  assert(!eof.indexing && eof.writes==1 && eof.pageOffsets.size()==10);
}
''')
    subprocess.run(['c++','-std=c++20','-fsanitize=address,undefined',str(d/'run.cpp'),'-o',str(d/'run')],check=True)
    subprocess.run([str(d/'run')],check=True)
print('PASS: incremental TXT boundaries, byte and legacy resume, EOF and interrupted reads')
