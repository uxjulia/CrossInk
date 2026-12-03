#!/usr/bin/env python3
"""Exercise the production recovery directory scanner and pagination with read-only storage."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / "src/activities/home/FileBrowserActivity.cpp").read_text()

def method(signature):
    start = source.index(signature)
    return source[start:source.index("\n}", start)+2]

scan = method("bool FileBrowserActivity::loadFilesIntoVector")
load = method("void FileBrowserActivity::loadFilesLocked()")
recovery = load[load.index("  if (mode == Mode::PickRecoveryFirmware)"):load.index("  if (!loadFilesIntoVector(INDEX_THRESHOLD")]
activate = method("void FileBrowserActivity::activateSelected()")
page = activate[activate.index("  if (mode == Mode::PickRecoveryFirmware"):activate.index("  const std::string entry")]
assert "recoveryOffset = 0;" in activate and "recoveryOffset = 0;" in method("void FileBrowserActivity::navigateBack()")
normal = load[load.index("  if (!loadFilesIntoVector(INDEX_THRESHOLD"):]
assert "fileIndex->open(basepath.c_str(), accept)" in normal
assert "if (mode != Mode::PickRecoveryFirmware)" in method("void FileBrowserActivity::onEnter()")

harness = r"""
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

enum class Mode { PickRecoveryFirmware, PickDirectory };
constexpr size_t INDEX_THRESHOLD = 200, RECOVERY_WINDOW = 32, NAME_BUFFER_SIZE = 64;
#define LOG_ERR(...) ((void)0)
#define tr(x) #x
constexpr unsigned FILE_BROWSER_APPEND_MIN_FREE_AFTER_ALLOC=49152, FILE_BROWSER_APPEND_MIN_MAX_ALLOC_AFTER_ALLOC=16384;
struct {unsigned heap=100000; unsigned getFreeHeap(){return heap;} unsigned getMaxAllocHeap(){return heap;}} ESP;
std::vector<std::pair<std::string,bool>> card;
bool readable = true, ioError = false, heapOk = true;
struct F {
  bool root = false, valid = false; size_t index = 0;
  operator bool() const { return valid; }
  bool isDirectory() const { return root || card.at(index).second; }
  void rewindDirectory() { index=0; }
  F openNextFile() { return index == card.size() ? F{} : F{false,true,index++}; }
  void getName(char* buf, size_t cap) { std::snprintf(buf,cap,"%s",card.at(index).first.c_str()); }
  void close() {}
};
struct { F open(const char*) { return {true,readable,0}; } } Storage; // No writable API.
namespace FsHelpers {
bool directoryIterationFailed(const F&) { return ioError; }
void sortFileList(std::vector<std::string>& files){ std::sort(files.begin(),files.end()); }
}
bool acceptFirmware(const char* n, bool d) { return *n!='.' && (d || std::string(n).find(".bin")!=std::string::npos); }
bool acceptDirectory(const char*, bool d) {return d;}
bool acceptCommon(const char*, bool) {return true;}
bool hasHeapForFileEntryAppend(const std::vector<std::string>&,size_t){return heapOk;}
struct RenderLock { template<typename T> explicit RenderLock(T&){} };
struct FileBrowserActivity {
  Mode mode = Mode::PickRecoveryFirmware; std::vector<std::string> files;
  std::unique_ptr<char[]> fileNameBuffer{new char[NAME_BUFFER_SIZE]};
  size_t recoveryOffset=0, selectorIndex=0, topIndex=0;
  bool fileListReadFailed=false, fileListMemoryLimited=false,recoveryMore=false;
  bool picksFirmware() const{return true;}
  std::string basepath="/";
  struct {void reset(){}} listNav;
  void requestUpdate(){}
  bool loadFilesIntoVector(size_t,bool&);
  void loadFilesLocked(){fileListReadFailed=fileListMemoryLimited=false;
  __RECOVERY__
  assert(false); // reaching normal listing would try to build a writable index.
  }
  void changePage() { __PAGE__ assert(false); }
};
__SCAN__
int main() {
  for(unsigned count: {0,1,31,32,33,64,201,232}) {
    card={{".crossink",false},{".crosspoint",true},{"ignore.epub",false},{std::string(63,'x'),true}};
    std::set<std::string> want,seen;
    for(unsigned i=0;i<count;++i){
      bool folder=i%6==0; std::string name="candidate"+std::to_string(i)+(folder?"":".bin");
      card.emplace_back(name,folder);want.insert(name+(folder?"/":""));
    }
    FileBrowserActivity b; b.loadFilesLocked();
    for(;;) {
      assert(b.files.size()<=RECOVERY_WINDOW+2 && !b.fileListReadFailed && !b.fileListMemoryLimited);
      for(auto& item:b.files) if(item!="STR_PREV_PAGE" && item!="STR_NEXT_PAGE") assert(seen.insert(item).second);
      if(!b.recoveryMore) break;
      b.selectorIndex=b.files.size()-1; b.changePage();
    }
    assert(seen==want);
    while(b.recoveryOffset) { assert(b.files.front()=="STR_PREV_PAGE"); b.selectorIndex=0; b.changePage(); }
    assert(count<=32 || b.files.back()=="STR_NEXT_PAGE");
  }
  FileBrowserActivity oom; ESP.heap=4; oom.loadFilesLocked(); assert(oom.fileListMemoryLimited && oom.files.empty()); ESP.heap=100000;
  FileBrowserActivity b;
  readable=false; b.loadFilesLocked(); assert(b.fileListReadFailed && b.files.empty()); readable=true;
  card={{"good.bin",false}}; ioError=true; b.loadFilesLocked(); assert(b.fileListReadFailed && b.files.empty()); ioError=false;
  heapOk=false; b.loadFilesLocked(); assert(b.fileListMemoryLimited && b.files.empty()); heapOk=true;
  b.fileNameBuffer.reset(); b.loadFilesLocked(); assert(b.fileListMemoryLimited && b.files.empty());
}
""".replace("__RECOVERY__", recovery).replace("__PAGE__", page).replace("__SCAN__", scan)

with tempfile.TemporaryDirectory() as directory:
    d = Path(directory)
    (d/"test.cpp").write_text(harness)
    subprocess.run([os.getenv("CXX", "c++"), "-std=c++17", "-fsanitize=address,undefined", str(d/"test.cpp"), "-o", str(d/"test")],check=True)
    subprocess.run([d/"test"],check=True)
print("PASS: 8 read-only listing sizes including empty and >200 entries, forward/back, root collisions, oversized entries, low memory, failed reads")
