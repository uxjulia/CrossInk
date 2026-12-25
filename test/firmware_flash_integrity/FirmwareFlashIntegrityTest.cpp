#include <FirmwareBoardTag.h>
#include <FirmwareFlasher.h>
#include <HalStorage.h>
#include <OtaBootSwitch.h>
#include <esp_ota_ops.h>
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <esp_app_desc.h>
#endif
#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
using firmware_flash::Result;
using firmware_flash::ValidatedImage;
constexpr unsigned chip = CONFIG_IDF_FIRMWARE_CHIP_ID;
constexpr unsigned slotSize = 0x20000;
esp_partition_t a, b, metadata;
const esp_partition_t *running, *boot, *next;
bool missingMetadata, runningUnreadable, switchFails;
uint8_t count, runningHeaderChip, runningMagic;
size_t eraseFail, writeFail, readFail, wrongByte;
unsigned erases, writes, reads, switches;
int stateResult;
esp_ota_img_states_t runningState;
std::vector<uint8_t> bytes;
std::array<uint8_t, slotSize> inactive;
int cases;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
constexpr char matchedIdf[] = "v6.1-803-g94639ab7251";
const char* installedIdf;
#endif

void reset(bool fromB = false) {
  a = {0, 16, 0x10000, slotSize, "ota0"};
  b = {0, 17, 0x30000, slotSize, "ota1"};
  metadata = {1, 0, 0xe000, 0x2000, "otadata"};
  running = boot = fromB ? &b : &a;
  next = fromB ? &a : &b;
  count = 2;
  stateResult = ESP_OK;
  runningState = ESP_OTA_IMG_VALID;
  missingMetadata = runningUnreadable = switchFails = false;
  eraseFail = writeFail = readFail = wrongByte = SIZE_MAX;
  erases = writes = reads = switches = 0;
  runningHeaderChip = chip;
  runningMagic = 0xe9;
  inactive.fill(0xa5);
  Storage.sd = &bytes;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  installedIdf = matchedIdf;
#endif
}

void prepare(bool trailer = true, unsigned candidateChip = chip, const char* tag = board_tag::TAG) {
  constexpr unsigned payload = 0x10281;  // final write/readback isn't sector aligned
  bytes.assign(32 + payload, 0);
  bytes[0] = 0xe9;
  bytes[1] = 1;
  bytes[12] = candidateChip;
  bytes[23] = trailer;
  std::memcpy(&bytes[28], &payload, sizeof(payload));
  for (size_t i = 32; i < bytes.size(); ++i) bytes[i] = static_cast<uint8_t>(i + i / 256);
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  esp_app_desc_t desc{};
  desc.magic_word = ESP_APP_DESC_MAGIC_WORD;
  std::memcpy(desc.idf_ver, matchedIdf, sizeof(matchedIdf));
  std::memcpy(bytes.data() + 32, &desc, sizeof(desc));
#endif
  if (tag) std::memcpy(bytes.data() + 32 + 4090, tag, strlen(tag));  // split tag between reads
  uint8_t checksum = 0xef;
  for (size_t i = 32; i < bytes.size(); ++i) checksum ^= bytes[i];
  bytes.resize((bytes.size() + 16) & ~size_t(15), 0);
  bytes.back() = checksum;
  if (trailer) {
    uint8_t digest[32];
    SHA256(bytes.data(), bytes.size(), digest);
    bytes.insert(bytes.end(), digest, digest + sizeof(digest));
  }
}

void expectPath(Result expected, bool preflightOnly = false) {
  const auto result = firmware_flash::flashFromSdPath("update.bin", nullptr, nullptr);
  assert(result == expected);
  if (preflightOnly) assert(erases == 0 && writes == 0 && reads == 0);
  assert(switches == (result == Result::OK || result == Result::OTADATA_FAIL ? 1u : 0u));
  ++cases;
}

void healthyImages() {
  // Both real slot directions; an erased selector on a two-slot/no-factory
  // layout returns ota0 as the IDF boot partition (selector behavior has separate tests).
  for (bool fromB : {false, true}) {
    for (bool trailer : {false, true}) {
      for (bool tagged : {false, true}) {
        reset(fromB);
        prepare(trailer, chip, tagged ? board_tag::TAG : nullptr);
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
        if (!tagged) {
          expectPath(Result::WRONG_BOARD, true);
          continue;
        }
#endif
        expectPath(Result::OK);
        assert(std::equal(bytes.begin(), bytes.end(), inactive.begin()));
        assert(writes == reads && reads > 16);
      }
    }
  }
}

void independentTargetAndValidation() {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  for (const char* version : {"v6.1-incompatible", static_cast<const char*>(nullptr)}) {
    reset();
    installedIdf = version;
    prepare();
    expectPath(Result::BOOTLOADER_MISMATCH, true);
  }
#endif
  const unsigned otherChip = chip == 5 ? 9 : 5;
  for (unsigned problem = 0; problem < 3; ++problem) {
    for (bool correct : {false, true}) {
      reset();
      runningUnreadable = problem == 0;
      if (problem == 1) runningHeaderChip = otherChip;
      if (problem == 2) runningMagic = 0xff;
      prepare(true, correct ? chip : otherChip);
      expectPath(correct ? Result::OK : Result::BAD_CHIP, !correct);
    }
  }
  reset();
  prepare(false, chip, "CROSSPOINT-BOARD-V1:sticky;");
  expectPath(Result::WRONG_BOARD, true);
  reset();
  prepare();
  bytes.back() ^= 1;
  expectPath(Result::BAD_SHA, true);
  reset();
  prepare(false);
  bytes.back() ^= 1;
  expectPath(Result::BAD_CHECKSUM, true);
  reset();
  prepare();
  bytes[1] = 0;
  expectPath(Result::BAD_SEGMENTS, true);
  reset();
  prepare();
  bytes.pop_back();
  expectPath(Result::BAD_SIZE, true);
}

void unsafeLayouts() {
  for (int scenario = 0; scenario < 14; ++scenario) {
    reset();
    prepare();
    switch (scenario) {
      case 0:
        running = nullptr;
        break;
      case 1:
        next = nullptr;
        break;
      case 2:
        next = running;
        break;
      case 3:
        count = 1;
        break;  // single OTA + factory/vendor safeboot
      case 4:
        count = 3;
        break;
      case 5:
        missingMetadata = true;
        break;
      case 6:
        metadata.size = 4096;
        break;
      case 7:
        b.address = a.address + 4096;
        break;
      case 8:
        metadata.address = b.address;
        break;
      case 9:
        boot = nullptr;
        break;
      case 10:
        boot = next;
        break;  // already-selected slot must survive a reset mid-write
      case 11:
        b.size--;
        break;
      case 12:
        runningState = ESP_OTA_IMG_PENDING_VERIFY;
        break;
      case 13:
        stateResult = -1;
        break;
    }
    expectPath(Result::NO_PARTITION, true);
  }
  reset();
  prepare();
  b.size = 0x10000;
  expectPath(Result::TOO_LARGE, true);
  reset();
  prepare();
  stateResult = ESP_ERR_NOT_FOUND;  // erased default selector
  expectPath(Result::OK);
  reset();
  prepare();
  runningState = ESP_OTA_IMG_NEW;  // vendor loader without pending-verify
  expectPath(Result::OK);
}

void ioAndInterruption() {
  for (int scenario = 0; scenario < 5; ++scenario) {
    reset();
    prepare();
    Result expected;
    switch (scenario) {
      case 0:
        eraseFail = 0x10000;
        expected = Result::ERASE_FAIL;
        break;
      case 1:
        writeFail = 0x2000;
        expected = Result::WRITE_FAIL;
        break;
      case 2:
        readFail = 0x1000;
        expected = Result::READ_FAIL;
        break;
      case 3:
        wrongByte = bytes.size() - 1;
        expected = Result::BAD_SHA;
        break;
      default:
        switchFails = true;
        expected = Result::OTADATA_FAIL;
    }
    expectPath(expected);
  }
  for (int scenario = 0; scenario < 4; ++scenario) {
    reset();
    prepare(false);
    HalFile f{&bytes};
    ValidatedImage validated;
    assert(firmware_flash::validateOpenImageFile(f, slotSize, validated) == Result::OK);
    uint8_t expectedDigest[32];
    SHA256(bytes.data(), bytes.size(), expectedDigest);
    assert(std::memcmp(validated.sha256, expectedDigest, sizeof(expectedDigest)) == 0);
    Result expected;
    switch (scenario) {
      case 0:
        // Same size and even same XOR. Digest must remain bound to the original SD bytes.
        bytes[300] ^= 1;
        bytes[301] ^= 1;
        expected = Result::BAD_SHA;
        break;
      case 1:
        bytes.resize(bytes.size() - 1);
        expected = Result::BAD_SIZE;
        break;
      case 2:
        f.stopAt = 10001;
        expected = Result::READ_FAIL;
        break;
      default:
        b.size = 0x10000;
        expected = Result::TOO_LARGE;
        break;
    }
    assert(firmware_flash::flashValidatedFile(f, validated, nullptr, nullptr) == expected);
    assert(switches == 0);
    if (expected == Result::TOO_LARGE || expected == Result::BAD_SIZE) assert(erases == 0);
    ++cases;
  }
}
}  // namespace

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
int esp_ota_get_bootloader_description(const esp_partition_t* bootloader, esp_bootloader_desc_t* desc) {
  assert(!bootloader);  // The primary bootloader, not the running app partition.
  if (!installedIdf) return ESP_ERR_NOT_FOUND;
  std::strncpy(desc->idf_ver, installedIdf, sizeof(desc->idf_ver));
  return ESP_OK;
}
#endif

const esp_partition_t* esp_ota_get_running_partition() { return running; }
const esp_partition_t* esp_ota_get_boot_partition() { return boot; }
const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) { return next; }
int esp_ota_get_state_partition(const esp_partition_t* p, esp_ota_img_states_t* out) {
  assert(p == running);
  *out = runningState;
  return stateResult;
}
uint8_t esp_ota_get_app_partition_count() { return count; }
const esp_partition_t* esp_partition_find_first(unsigned type, unsigned subtype, const char*) {
  if (type == 0) return subtype == 16 ? &a : (subtype == 17 && count != 1 ? &b : nullptr);
  return type == 1 && subtype == 0 && !missingMetadata ? &metadata : nullptr;
}
int esp_partition_read(const esp_partition_t* p, size_t offset, void* dst, size_t n) {
  if (p == running) {
    assert(!offset && n == 14);
    if (runningUnreadable) return -1;
    std::memset(dst, 0, n);
    static_cast<uint8_t*>(dst)[0] = runningMagic;
    static_cast<uint8_t*>(dst)[12] = runningHeaderChip;
    return ESP_OK;
  }
  assert(p == next && p != running && offset + n <= p->size);
  ++reads;
  if (offset == readFail) return -1;
  std::memcpy(dst, inactive.data() + offset, n);
  return ESP_OK;
}
int esp_partition_erase_range(const esp_partition_t* p, size_t offset, size_t n) {
  assert(p == next && p != running && offset + n <= p->size && !(offset % 4096) && !(n % 4096));
  ++erases;
  if (offset == eraseFail) return -1;
  std::fill_n(inactive.begin() + offset, n, 0xff);
  return ESP_OK;
}
int esp_partition_write(const esp_partition_t* p, size_t offset, const void* data, size_t n) {
  assert(p == next && p != running && offset + n <= p->size);
  ++writes;
  if (offset == writeFail) return -1;
  std::memcpy(inactive.data() + offset, data, n);
  if (wrongByte >= offset && wrongByte - offset < n) inactive[wrongByte] ^= 1;
  return ESP_OK;
}
bool ota_boot::switchTo(const esp_partition_t* p) {
  assert(p == next && p != running && reads > 0);
  ++switches;
  return !switchFails;
}

int main() {
  healthyImages();
  independentTargetAndValidation();
  unsafeLayouts();
  ioAndInterruption();
  std::printf("%d flash integrity scenarios passed for chip 0x%04x\n", cases, chip);
}
