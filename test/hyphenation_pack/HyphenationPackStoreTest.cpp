#include <AssetFlashLayout.h>
#include <HalStorage.h>
#include <HyphenationPackStore.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace hyphenation_pack;
namespace {
constexpr size_t PARTITION_SIZE = 0x360000;
constexpr size_t CAPACITY = PARTITION_SIZE - 2 * 65536;
using Bytes = std::vector<uint8_t>;
void put32(uint8_t* p, uint32_t n) {
  for (size_t i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(n >> (8 * i));
}
Bytes pack(const char* code) {
  // Empty levels tape, leaf at zero, root at one with a backward edge.
  Bytes bytes(PACK_HEADER_SIZE + 4);
  std::memcpy(bytes.data(), "CPHY\1", 5);
  std::memcpy(bytes.data() + 5, code, 2);
  bytes[7] = bytes[8] = 2;
  bytes[25] = 1;
  bytes[26] = 'a';
  bytes[27] = 255;
  put32(bytes.data() + 12, 1);
  put32(bytes.data() + 16, 4);
  put32(bytes.data() + 20, crc32(bytes.data() + PACK_HEADER_SIZE, 4));
  return bytes;
}
bool supported(const char* code, uint8_t prefix, uint8_t suffix) {
  return std::strcmp(code, "de") == 0 && prefix == 2 && suffix == 2;
}
bool community(const char* code, uint8_t prefix, uint8_t suffix) {
  return std::strcmp(code, "en") != 0 && prefix == 2 && suffix == 2;
}
Input input(Bytes& bytes) {
  return {&bytes, bytes.size(), [](void* p, size_t off, void* out, size_t size) {
            const auto& b = *static_cast<Bytes*>(p);
            if (off > b.size() || size > b.size() - off) return false;
            std::memcpy(out, b.data() + off, size);
            return true;
          }};
}
Flash flash(Bytes& bytes) {
  return {&bytes,
          CAPACITY,
          [](void* p, size_t off, void* out, size_t size) {
            std::memcpy(out, static_cast<Bytes*>(p)->data() + off, size);
            return true;
          },
          [](void* p, size_t off, const void* data, size_t size) {
            std::memcpy(static_cast<Bytes*>(p)->data() + off, data, size);
            return true;
          },
          [](void* p, size_t off, size_t size) {
            std::fill_n(static_cast<Bytes*>(p)->data() + off, size, 0xff);
            return true;
          },
          nullptr};
}
Store boot(Bytes& bank) {
  Store out;
  assert(out.begin(flash(bank), supported, 0, community) == Result::Ok);
  return out;
}
void write(const std::filesystem::path& path, const Bytes& bytes) {
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  assert(file.good());
}
Bytes read(const std::filesystem::path& path) {
  Bytes bytes(PARTITION_SIZE);
  std::ifstream file(path, std::ios::binary);
  file.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
  assert(file.good());
  return bytes;
}
void verifyIdentity(const char* code, uint32_t expected) {
  assert(getLanguagePatternIdentity(code) == expected);
  assert(HyphenationPackStore::isInstalled(code) == (expected != 0));
}
}  // namespace

int main(int argc, char** argv) {
  assert(argc == 2);
  const std::string mode = argv[1];
  char temporary[] = "/tmp/crossink-hyph-store-XXXXXX";
  assert(mkdtemp(temporary));
  const std::filesystem::path root(temporary);
  const auto flashPath = root / "factory.bin";
  const auto sdPath = root / ".crosspoint/asset-cache.bin";
  assert(setenv("CROSSINK_LANGUAGE_FLASH", flashPath.c_str(), 1) == 0);
  assert(setenv("CROSSINK_TEST_SD", temporary, 1) == 0);
  std::filesystem::create_directories(sdPath.parent_path());
  std::filesystem::create_directories(root / ".crossink/hyphenation");
  if (mode == "eager") {
    write(flashPath, Bytes(PARTITION_SIZE, 0xff));
    assert(!asset_flash_layout::hasShapingReservation());
    assert(HyphenationPackStore::begin());
    // C3 Indic font shaping must have its flash reservation before a lookup.
    assert(asset_flash_layout::hasShapingReservation());
    assert(getLanguagePatternIdentity("en") == 1);
    assert(getLanguagePatternIdentity("de") == 0);
    std::filesystem::remove_all(root);
    return 0;
  }

  if (mode == "install-sd") {
    const Bytes compactFlash(0x80000, 0xff);
    write(flashPath, compactFlash);
    const auto german = pack("de");
    write(root / ".crossink/hyphenation/hyph-de.cphyph", german);
    assert(HyphenationPackStore::begin());
    assert(!std::filesystem::exists(sdPath));
    assert(HyphenationPackStore::install("de") == Result::Ok);
    auto provisioned = read(sdPath);
    Entry entry;
    assert(boot(provisioned).find("de", entry));
    assert(std::filesystem::file_size(flashPath) == compactFlash.size());
    std::ifstream preserved(flashPath, std::ios::binary);
    assert(Bytes(std::istreambuf_iterator<char>(preserved), {}) == compactFlash);
    assert(HalFile::liveFiles == 0);
    verifyIdentity("de", 0);  // become active after reboot, like flash installs
    std::filesystem::remove_all(root);
    return 0;
  }

  Bytes region(PARTITION_SIZE, 0xff);
  uint32_t deIdentity = 0, zzIdentity = 0;
  auto german = pack("de");
  auto custom = pack("zz");
  if (mode != "blank" && mode != "install") {
    assert(boot(region).install(input(german)) == Result::Ok);
    assert(boot(region).install(input(custom)) == Result::Ok);
    auto seeded = boot(region);
    Entry entry;
    assert(seeded.find("de", entry));
    deIdentity = identity(entry);
    assert(seeded.find("zz", entry));
    zzIdentity = identity(entry);
    if (mode == "corrupt") region[seeded.bankOffset() + entry.offset] ^= 1;
  }
  const bool sdBacked = mode == "eager-sd";
  if (sdBacked) {
#if defined(SIMULATOR_DEVICE_METALIO_EINK4_PLUS)
    // Expanded Metalio Plus uses a 512 KiB flash cache and initializes eagerly.
    write(flashPath, Bytes(0x80000, 0xff));
#else
    write(flashPath, Bytes(0x40000, 0xff));  // native SD fallback for compact factory layout
#endif
    write(sdPath, region);
  } else {
    write(flashPath, mode == "deferred" ? Bytes(PARTITION_SIZE, 0xff) : region);
  }
  const auto germanPath = root / ".crossink/hyphenation/hyph-de.cphyph";
  write(germanPath, german);
  write(root / ".crossink/hyphenation/hyph-xy.cphyph", pack("xy"));

  assert(HyphenationPackStore::begin());
  if (sdBacked) {
    // Boot already validated the banks and copied their active contents to
    // PSRAM. One open to validate the SD image, one read session; no repeat.
    assert(HalStorage::opens == 2 && HalFile::reads > 0 && HalFile::liveFiles == 0);
  } else {
    assert(HalStorage::opens == 0 && HalFile::reads == 0);
  }
  assert(getLanguagePatternIdentity("en") == 1);
  assert(getLanguageHyphenatorForPrimaryTag("en"));
  if (!sdBacked) assert(HalStorage::opens == 0 && HalFile::reads == 0);

  if (mode == "list") {
    // Settings before any reader lookup must discover installed community
    // packs even without an SD source, while still enumerating local files.
    HyphenationPackStore::LocalPack local[10]{};
    assert(HyphenationPackStore::listLocalPacks(local, 10) == 2);
    assert(std::strcmp(local[0].code, "zz") == 0 && local[0].installed);
    assert(std::strcmp(local[1].code, "xy") == 0 && !local[1].installed);
    verifyIdentity("zz", zzIdentity);
  } else if (mode == "remove") {
    assert(HyphenationPackStore::remove("zz") == Result::Ok);
    verifyIdentity("zz", zzIdentity);  // active bank pinned until restart
    auto fresh = read(flashPath);
    Entry entry;
    assert(!boot(fresh).find("zz", entry));
    assert(boot(fresh).find("de", entry));
  } else if (mode == "install") {
    assert(HyphenationPackStore::install("de") == Result::Ok);
    verifyIdentity("de", 0);
    auto fresh = read(flashPath);
    Entry entry;
    assert(boot(fresh).find("de", entry));
  } else if (mode == "validate") {
    assert(HyphenationPackStore::validateSource("/.crossink/hyphenation/hyph-de.cphyph", "de") == Result::Ok);
    verifyIdentity("de", deIdentity);
  } else if (mode == "failed") {
    // Inject a failed flash read after the successful backend probe.
    std::filesystem::resize_file(flashPath, 0);
    verifyIdentity("de", 0);
    write(flashPath, region);
    verifyIdentity("de", 0);
    // An explicit validation can retry an unsuccessful read initialization.
    assert(HyphenationPackStore::validateSource("/.crossink/hyphenation/hyph-de.cphyph", "de") == Result::Ok);
    verifyIdentity("de", deIdentity);
  } else if (mode == "deferred") {
    // Test-only mutation: the partition is initially erased. If boot or the
    // built-in English lookup had scanned banks, it would have cached empty.
    write(flashPath, region);
    verifyIdentity("de", deIdentity);
    verifyIdentity("zz", zzIdentity);
  } else if (mode == "eager-sd") {
    // Break subsequent SD reads, as could happen under a reader's memory or
    // I/O pressure. The eager, boot-pinned snapshot must still serve lookups.
    const auto reads = HalFile::reads;
    HalFile::failRead = true;
    verifyIdentity("de", deIdentity);
    verifyIdentity("zz", zzIdentity);
    assert(HalFile::reads == reads);
    HalFile::failRead = false;
  } else if (mode == "concurrent") {
    std::atomic<bool> go{false};
    std::array<std::thread, 8> readers;
    for (auto& thread : readers)
      thread = std::thread([&] {
        while (!go.load()) std::this_thread::yield();
        verifyIdentity("de", deIdentity);
        verifyIdentity("zz", zzIdentity);
      });
    go.store(true);
    for (auto& thread : readers) thread.join();
  } else {
    verifyIdentity("de", deIdentity);
    verifyIdentity("zz", mode == "corrupt" ? 0 : zzIdentity);
  }
  assert(HalFile::liveFiles == 0);
  const auto reads = HalFile::reads;
  for (int i = 0; i < 100; ++i) {
    assert(getLanguagePatternIdentity("de") == deIdentity);
    assert(getLanguagePatternIdentity("qq") == 0);
  }
  assert(HalFile::reads == reads);
  std::filesystem::remove_all(root);
}
